/* Mailos Beta v0.1 - driver NVMe
 * Implementa o controlador NVMe com fila administrativa e uma fila de E/S,
 * ambos por polling. O driver le e grava setores de 512 bytes e registra o
 * namespace 1 na camada de blocos (nvme0).
 */
#include "nvme.h"
#include "pci.h"
#include "pmm.h"
#include "vmm.h"
#include "disco.h"
#include "string.h"
#include "console.h"
#include "printf.h"
#include "timer.h"
#include "registro.h"

#define NVME_MAX_DISCOS 2
#define NVME_ENTRADAS_ADMIN 8
#define NVME_ENTRADAS_IO    8
#define NVME_SETOR          512
#define NVME_SETORES_PAGINA 8

/* registradores do controlador */
#define NVME_CAP  0x00
#define NVME_VS   0x08
#define NVME_CC   0x14
#define NVME_CSTS 0x1C
#define NVME_AQA  0x24
#define NVME_ASQ  0x28
#define NVME_ACQ  0x30

#define NVME_CC_EN       (1u << 0)
#define NVME_CC_IOSQES   (6u << 16) /* 64 bytes */
#define NVME_CC_IOCQES   (4u << 20) /* 16 bytes */
#define NVME_CSTS_RDY    (1u << 0)

typedef struct {
    u32 nsid;
    u32 setores;
    char modelo[48];
    char numero_serie[24];
    volatile u8 *mmio;
    u32 stride;
    u8 *admin_sq;
    u8 *admin_cq;
    u8 *io_sq;
    u8 *io_cq;
    u8 *buffer;
    u8 *identificacao;
    u32 admin_tail;
    u32 admin_head;
    u32 admin_fase;
    u32 io_tail;
    u32 io_head;
    u32 io_fase;
    int ativo;
} nvme_disco_t;

static volatile u8 *mmio;
static nvme_disco_t discos[NVME_MAX_DISCOS];
static dispositivo_bloco_t nvme_blocos[NVME_MAX_DISCOS];
static u32 total_discos;
static u32 ultima_cap_baixa;
static u32 ultima_cap_alta;
static int controladora_presente;

static u32 reg_ler32(u32 deslocamento)
{
    return *(volatile u32 *)(mmio + deslocamento);
}

static void reg_escrever32(u32 deslocamento, u32 valor)
{
    *(volatile u32 *)(mmio + deslocamento) = valor;
}

static u64 reg_ler64(u32 deslocamento)
{
    u64 baixo = *(volatile u32 *)(mmio + deslocamento);
    u64 alto = *(volatile u32 *)(mmio + deslocamento + 4);
    return baixo | (alto << 32);
}

static void reg_escrever64(u32 deslocamento, u64 valor)
{
    *(volatile u32 *)(mmio + deslocamento) = (u32)(valor & 0xFFFFFFFFu);
    *(volatile u32 *)(mmio + deslocamento + 4) = (u32)(valor >> 32);
}

static volatile u32 *porta_sq(u32 fila)
{
    return (volatile u32 *)(mmio + 0x1000 + (2 * fila) * discos[0].stride);
}

static volatile u32 *porta_cq(u32 fila)
{
    return (volatile u32 *)(mmio + 0x1000 + (2 * fila + 1) * discos[0].stride);
}

static int esperar_rdy(int ativo)
{
    u32 inicio = timer_ticks();
    while ((u32)(timer_ticks() - inicio) < 100) { /* ate 1 segundo */
        int pronto = (reg_ler32(NVME_CSTS) & NVME_CSTS_RDY) != 0;
        if (pronto == ativo) return 1;
        __asm__ volatile("pause");
    }
    return 0;
}

static int enviar_admin(nvme_disco_t *d, u8 opcode, u32 nsid, u32 cdw10, u32 cdw11,
                        void *buffer, u32 *resultado)
{
    u8 *entrada = d->admin_sq + d->admin_tail * 64;
    memset(entrada, 0, 64);
    *(u32 *)(entrada + 0) = opcode | (d->admin_tail << 16);
    *(u32 *)(entrada + 4) = nsid;
    *(u64 *)(entrada + 24) = (u64)(u32)buffer;
    *(u32 *)(entrada + 40) = cdw10;
    *(u32 *)(entrada + 44) = cdw11;

    d->admin_tail = (d->admin_tail + 1) % NVME_ENTRADAS_ADMIN;
    *porta_sq(0) = d->admin_tail;

    u32 inicio = timer_ticks();
    while ((u32)(timer_ticks() - inicio) < 100) {
        u8 *conclusao = d->admin_cq + d->admin_head * 16;
        u32 estado = *(u32 *)(conclusao + 12);
        if ((estado & 0x10000u) == (d->admin_fase ? 0x10000u : 0)) {
            u32 codigo = (estado >> 17) & 0x7FFF;
            if (resultado) *resultado = *(u32 *)conclusao;
            d->admin_head = (d->admin_head + 1) % NVME_ENTRADAS_ADMIN;
            if (d->admin_head == 0) d->admin_fase ^= 1;
            *porta_cq(0) = d->admin_head;
            if (codigo) {
                registro_escrever(LOG_AVISO, "NVMe: admin op=0x%02x status=0x%x",
                                  opcode, codigo);
            }
            return codigo == 0;
        }
        __asm__ volatile("pause");
    }
    registro_escrever(LOG_AVISO,
                      "NVMe: tempo esgotado op=0x%02x CC=0x%08x CSTS=0x%08x CQ=%08x %08x %08x %08x",
                      opcode, reg_ler32(NVME_CC), reg_ler32(NVME_CSTS),
                      *(u32 *)(d->admin_cq + 0), *(u32 *)(d->admin_cq + 4),
                      *(u32 *)(d->admin_cq + 8), *(u32 *)(d->admin_cq + 12));
    return 0;
}

static int enviar_io(nvme_disco_t *d, u8 opcode, u32 lba, u32 quantidade, void *buffer)
{
    u8 *entrada = d->io_sq + d->io_tail * 64;
    memset(entrada, 0, 64);
    *(u32 *)(entrada + 0) = opcode | (d->io_tail << 16);
    *(u32 *)(entrada + 4) = d->nsid;
    *(u64 *)(entrada + 24) = (u64)(u32)buffer;
    *(u32 *)(entrada + 40) = lba;
    *(u32 *)(entrada + 44) = 0;
    *(u32 *)(entrada + 48) = quantidade - 1; /* NLB em blocos de 0 a N-1 */

    d->io_tail = (d->io_tail + 1) % NVME_ENTRADAS_IO;
    *porta_sq(1) = d->io_tail;

    u32 inicio = timer_ticks();
    while ((u32)(timer_ticks() - inicio) < 100) {
        u8 *conclusao = d->io_cq + d->io_head * 16;
        u32 estado = *(u32 *)(conclusao + 12);
        if ((estado & 0x10000u) == (d->io_fase ? 0x10000u : 0)) {
            u32 codigo = (estado >> 17) & 0x7FFF;
            d->io_head = (d->io_head + 1) % NVME_ENTRADAS_IO;
            if (d->io_head == 0) d->io_fase ^= 1;
            *porta_cq(1) = d->io_head;
            if (codigo) {
                registro_escrever(LOG_AVISO, "NVMe: E/S op=0x%02x status=0x%x",
                                  opcode, codigo);
            }
            return codigo == 0;
        }
        __asm__ volatile("pause");
    }
    registro_escrever(LOG_AVISO,
                      "NVMe: E/S tempo esgotado op=0x%02x CQ=%08x %08x %08x %08x",
                      opcode, *(u32 *)(d->io_cq + 0), *(u32 *)(d->io_cq + 4),
                      *(u32 *)(d->io_cq + 8), *(u32 *)(d->io_cq + 12));
    return 0;
}

static int criar_fila_io(nvme_disco_t *d)
{
    u32 resultado = 0;
    if (!enviar_admin(d, 0x05, 0,
                       1 | ((NVME_ENTRADAS_IO - 1) << 16), 1,
                       d->io_cq, &resultado)) return 0; /* Create I/O CQ */
    if (!enviar_admin(d, 0x01, 0,
                       1 | ((NVME_ENTRADAS_IO - 1) << 16),
                       (1u << 0) | (1u << 16), d->io_sq, &resultado)) return 0; /* Create I/O SQ */
    return 1;
}

static int identificar_namespace(nvme_disco_t *d)
{
    u8 *identificacao = d->identificacao;
    memset(identificacao, 0, TAMANHO_PAGINA);
    u32 resultado = 0;
    if (!enviar_admin(d, 0x06, 1, 0, 0, identificacao, &resultado)) {
        registro_escrever(LOG_AVISO, "NVMe: falha no Identify Namespace (resultado=%u)", resultado);
        return 0;
    }
    u64 nsze = *(u64 *)identificacao;
    if (nsze > 0xFFFFFFFFu) nsze = 0xFFFFFFFFu;
    d->setores = (u32)nsze;
    u8 flbas = identificacao[26] & 0x0F;
    u32 lbaf = *(u32 *)(identificacao + 128 + flbas * 4);
    u32 lbads = (lbaf >> 16) & 0xFF;
    if (lbads != 9) {
        registro_escrever(LOG_AVISO, "NVMe: setor de %u bytes nao suportado", 1u << lbads);
        return 0;
    }
    if (!d->setores) {
        registro_escrever(LOG_AVISO, "NVMe: namespace 1 sem setores");
        return 0;
    }
    return 1;
}

static int nvme_ler(dispositivo_bloco_t *b, u32 lba, u32 quantidade, void *destino)
{
    nvme_disco_t *d = (nvme_disco_t *)b->privado;
    if (!d || !d->ativo || quantidade > NVME_SETORES_PAGINA) return 0;
    if (!enviar_io(d, 0x02, lba, quantidade, d->buffer)) return 0;
    memcpy(destino, d->buffer, quantidade * NVME_SETOR);
    return 1;
}

static int nvme_escrever(dispositivo_bloco_t *b, u32 lba, u32 quantidade, const void *origem)
{
    nvme_disco_t *d = (nvme_disco_t *)b->privado;
    if (!d || !d->ativo || quantidade > NVME_SETORES_PAGINA) return 0;
    memcpy(d->buffer, origem, quantidade * NVME_SETOR);
    return enviar_io(d, 0x01, lba, quantidade, d->buffer);
}

static int inicializar_namespace(void)
{
    nvme_disco_t *d = &discos[0];
    if (!identificar_namespace(d)) return 0;
    if (!criar_fila_io(d)) {
        registro_escrever(LOG_AVISO, "NVMe: falha ao criar filas de E/S");
        return 0;
    }

    dispositivo_bloco_t *b = &nvme_blocos[0];
    snprintf(b->nome, sizeof(b->nome), "nvme0");
    snprintf(b->modelo, sizeof(b->modelo), "%s", d->modelo);
    b->setores = d->setores;
    b->tamanho_setor = NVME_SETOR;
    b->presente = 1;
    b->somente_leitura = 0;
    b->ler = nvme_ler;
    b->escrever = nvme_escrever;
    b->privado = d;
    disco_registrar(b);
    total_discos = 1;
    return 1;
}

void nvme_iniciar(void)
{
    mmio = NULL;
    total_discos = 0;
    controladora_presente = 0;
    memset(discos, 0, sizeof(discos));
    memset(nvme_blocos, 0, sizeof(nvme_blocos));

    const dispositivo_pci_t *pci = pci_procurar(0x01, 0x08);
    if (!pci) {
        registro_escrever(LOG_AVISO, "NVMe: controlador PCI nao encontrado");
        return;
    }
    u32 bar_baixo = pci->bar[0] & 0xFFFFFFF0u;
    u32 bar_alto = (pci->bar[0] & 0x4) ? pci->bar[1] : 0;
    registro_escrever(LOG_INFO, "NVMe PCI %02x:%02x.%u bar0=0x%08x bar1=0x%08x",
                      pci->barramento, pci->slot, pci->funcao, pci->bar[0], pci->bar[1]);
    if (!bar_baixo) {
        registro_escrever(LOG_AVISO, "NVMe: BAR0 invalido");
        return;
    }
    vmm_mapear_faixa(bar_baixo, bar_baixo, 0x10000,
                     VMM_PRESENTE | VMM_ESCRITA | VMM_PCD);
    pci_habilitar_barramento(pci->barramento, pci->slot, pci->funcao);
    mmio = (volatile u8 *)bar_baixo;
    (void)bar_alto;

    u64 cap = reg_ler64(NVME_CAP);
    ultima_cap_baixa = (u32)cap;
    ultima_cap_alta = (u32)(cap >> 32);
    u32 dstrd = (u32)((cap >> 32) & 0x0F);
    u32 stride = 4u << dstrd;
    if (stride < 4) stride = 4;

    /* desabilita o controlador e espera ficar parado */
    u32 cc = reg_ler32(NVME_CC);
    reg_escrever32(NVME_CC, cc & ~NVME_CC_EN);
    if (!esperar_rdy(0)) {
        registro_escrever(LOG_AVISO, "NVMe: controlador nao parou (CC=0x%08x CSTS=0x%08x)",
                          reg_ler32(NVME_CC), reg_ler32(NVME_CSTS));
        return;
    }

    nvme_disco_t *d = &discos[0];
    d->mmio = mmio;
    d->stride = stride;
    d->admin_sq = (u8 *)pmm_alocar_pagina();
    d->admin_cq = (u8 *)pmm_alocar_pagina();
    d->io_sq = (u8 *)pmm_alocar_pagina();
    d->io_cq = (u8 *)pmm_alocar_pagina();
    d->buffer = (u8 *)pmm_alocar_pagina();
    d->identificacao = (u8 *)pmm_alocar_pagina();
    if (!d->admin_sq || !d->admin_cq || !d->io_sq || !d->io_cq ||
        !d->buffer || !d->identificacao) return;
    memset(d->admin_sq, 0, TAMANHO_PAGINA);
    memset(d->admin_cq, 0, TAMANHO_PAGINA);
    memset(d->io_sq, 0, TAMANHO_PAGINA);
    memset(d->io_cq, 0, TAMANHO_PAGINA);
    memset(d->buffer, 0, TAMANHO_PAGINA);
    memset(d->identificacao, 0, TAMANHO_PAGINA);
    d->admin_tail = d->admin_head = 0;
    d->admin_fase = 1;
    d->io_tail = d->io_head = 0;
    d->io_fase = 1;

    reg_escrever32(0x0C, 0xFFFFFFFFu); /* INTMS: mascara todas as interrupcoes */
    reg_escrever32(NVME_AQA, (NVME_ENTRADAS_ADMIN - 1) | ((NVME_ENTRADAS_ADMIN - 1) << 16));
    reg_escrever64(NVME_ASQ, (u64)(u32)d->admin_sq);
    reg_escrever64(NVME_ACQ, (u64)(u32)d->admin_cq);

    cc = NVME_CC_EN | NVME_CC_IOSQES | NVME_CC_IOCQES;
    reg_escrever32(NVME_CC, cc);
    if (!esperar_rdy(1)) {
        registro_escrever(LOG_AVISO, "NVMe: controlador nao ficou pronto (CC=0x%08x CSTS=0x%08x)",
                          reg_ler32(NVME_CC), reg_ler32(NVME_CSTS));
        return;
    }

    /* identifica o controlador para obter modelo e serie */
    u8 *ident = d->identificacao;
    memset(ident, 0, TAMANHO_PAGINA);
    u32 resultado = 0;
    if (!enviar_admin(d, 0x06, 0, 1, 0, ident, &resultado)) {
        registro_escrever(LOG_AVISO, "NVMe: falha no Identify Controller (resultado=%u)", resultado);
        return;
    }
    for (u32 i = 0; i < 40; i++) d->modelo[i] = (char)ident[24 + i];
    d->modelo[40] = 0;
    for (u32 i = 0; i < 20; i++) d->numero_serie[i] = (char)ident[4 + i];
    d->numero_serie[20] = 0;
    for (u32 i = 39; i > 0 && d->modelo[i] == ' '; i--) d->modelo[i] = 0;
    for (u32 i = 19; i > 0 && d->numero_serie[i] == ' '; i--) d->numero_serie[i] = 0;

    d->nsid = 1;
    d->ativo = 1;
    controladora_presente = 1;
    if (inicializar_namespace()) {
        registro_escrever(LOG_INFO, "NVMe pronto: %s, %u setores",
                          d->modelo, d->setores);
    } else {
        controladora_presente = 1;
        registro_escrever(LOG_AVISO, "NVMe presente, mas sem namespace utilizavel");
    }
}

int nvme_presente(void) { return controladora_presente; }
u32 nvme_discos(void) { return total_discos; }

void nvme_listar(void)
{
    if (!controladora_presente) {
        console_printf("NVMe: nao encontrado\n");
        return;
    }
    console_printf("NVMe: CAP=0x%08x%08x\n", ultima_cap_alta, ultima_cap_baixa);
    for (u32 i = 0; i < total_discos; i++) {
        console_printf("  nvme%u  %u setores (%u MB)  %s\n",
                       i, discos[i].setores, discos[i].setores / 2048,
                       discos[i].modelo);
        if (discos[i].numero_serie[0])
            console_printf("         serie: %s\n", discos[i].numero_serie);
    }
}
