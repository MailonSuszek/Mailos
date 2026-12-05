/* Mailos Beta v0.1 - controladora SATA AHCI
 * O driver usa a interface AHCI padrao: command list, FIS receive area,
 * command table com PRDT e um buffer de 4 KB para transferencias DMA.
 * Cada disco SATA e registrado na camada de blocos como sata0, sata1...
 */
#include "ahci.h"
#include "pci.h"
#include "pmm.h"
#include "vmm.h"
#include "disco.h"
#include "string.h"
#include "console.h"
#include "printf.h"
#include "timer.h"
#include "io.h"
#include "registro.h"

#define AHCI_MAX_DISCOS 4
#define AHCI_SLOT 0
#define AHCI_TAMANHO_BUFFER 4096

/* registradores genericos */
#define AHCI_CAP  0x00
#define AHCI_GHC  0x04
#define AHCI_IS   0x08
#define AHCI_PI   0x0C
#define AHCI_VS   0x10

/* registradores de porta */
#define PORTA_CLB  0x00
#define PORTA_CLBU 0x04
#define PORTA_FB   0x08
#define PORTA_FBU  0x0C
#define PORTA_IS   0x10
#define PORTA_IE   0x14
#define PORTA_CMD  0x18
#define PORTA_TFD  0x20
#define PORTA_SIG  0x24
#define PORTA_SSTS 0x28
#define PORTA_SCTL 0x2C
#define PORTA_SERR 0x30
#define PORTA_SACT 0x34
#define PORTA_CI   0x38

#define CMD_ST   (1u << 0)
#define CMD_SUD  (1u << 1)
#define CMD_POD  (1u << 2)
#define CMD_CLO  (1u << 3)
#define CMD_FRE  (1u << 4)
#define CMD_FR   (1u << 14)
#define CMD_CR   (1u << 15)

#define TFD_ERR  (1u << 0)
#define TFD_DRQ  (1u << 3)
#define TFD_BSY  (1u << 7)

typedef struct {
    u32 assinatura;
    u32 setores;
    char modelo[48];
    char numero_serie[24];
    volatile u32 *porta;
    u8 *lista_comandos;
    u8 *area_fis;
    u8 *tabela;
    u8 *buffer;
    int ativo;
} ahci_disco_t;

static volatile u32 *abar;
dispositivo_bloco_t ahci_blocos[AHCI_MAX_DISCOS];
static ahci_disco_t discos[AHCI_MAX_DISCOS];
static u32 total_discos;
static u32 total_portas;
static int controladora_presente;

static u32 ler_reg(volatile u32 *base, u32 deslocamento)
{
    return base[deslocamento / 4];
}

static void escrever_reg(volatile u32 *base, u32 deslocamento, u32 valor)
{
    base[deslocamento / 4] = valor;
}

static int esperar(volatile u32 *base, u32 deslocamento, u32 mascara, int definir)
{
    for (u32 i = 0; i < 2000000; i++) {
        int estado = (ler_reg(base, deslocamento) & mascara) != 0;
        if (estado == definir) return 1;
    }
    return 0;
}

static void inverter_texto_ata(const u16 *origem, char *destino, u32 palavras)
{
    u32 posicao = 0;
    for (u32 i = 0; i < palavras; i++) {
        destino[posicao++] = (char)(origem[i] >> 8);
        destino[posicao++] = (char)(origem[i] & 0xFF);
    }
    destino[posicao] = 0;
    while (posicao > 0 && (destino[posicao - 1] == ' ' || destino[posicao - 1] == 0)) {
        destino[--posicao] = 0;
    }
}

static void preparar_fis(ahci_disco_t *d, u8 comando, u32 lba, u32 quantidade)
{
    u8 *fis = d->tabela;
    memset(fis, 0, 64);
    fis[0] = 0x27;              /* H2D Register FIS */
    fis[1] = 0x80;              /* comando */
    fis[2] = comando;
    fis[4] = (u8)(lba & 0xFF);
    fis[5] = (u8)((lba >> 8) & 0xFF);
    fis[6] = (u8)((lba >> 16) & 0xFF);
    fis[7] = 0x40;              /* LBA mode */
    fis[8] = (u8)((lba >> 24) & 0xFF);
    fis[9] = 0;
    fis[10] = 0;
    fis[12] = (u8)(quantidade & 0xFF);
    fis[13] = (u8)((quantidade >> 8) & 0xFF);
}

static int executar_comando(ahci_disco_t *d, u8 comando, u32 lba, u32 quantidade,
                            void *buffer, int escrita)
{
    volatile u32 *p = d->porta;
    if (!d->ativo) return 0;
    if (!esperar(p, PORTA_TFD, TFD_BSY, 0)) return 0;

    preparar_fis(d, comando, lba, quantidade);

    u8 *prdt = d->tabela + 128;
    memset(prdt, 0, 16);
    *(u32 *)(prdt + 0) = (u32)buffer;
    *(u32 *)(prdt + 4) = 0;
    *(u32 *)(prdt + 8) = 0;
    *(u32 *)(prdt + 12) = (quantidade * 512 - 1) | (1u << 31);

    u8 *cabecalho = d->lista_comandos + AHCI_SLOT * 32;
    memset(cabecalho, 0, 32);
    u16 sinalizadores = 5; /* tamanho do CFIS em dwords */
    if (escrita) sinalizadores |= (1u << 6);
    *(u16 *)(cabecalho + 0) = sinalizadores;
    *(u16 *)(cabecalho + 2) = 1; /* um PRDT */
    *(u32 *)(cabecalho + 8) = (u32)d->tabela;
    *(u32 *)(cabecalho + 12) = 0;

    escrever_reg(p, PORTA_IS, 0xFFFFFFFFu);
    escrever_reg(p, PORTA_SERR, 0xFFFFFFFFu);
    escrever_reg(p, PORTA_CI, 1u << AHCI_SLOT);

    for (u32 i = 0; i < 4000000; i++) {
        if (!(ler_reg(p, PORTA_CI) & (1u << AHCI_SLOT))) {
            u32 tfd = ler_reg(p, PORTA_TFD);
            u32 ist = ler_reg(p, PORTA_IS);
            if ((tfd & (TFD_ERR | TFD_BSY)) || (ist & (1u << 30))) return 0;
            return 1;
        }
    }
    return 0;
}

static void identificar_disco(ahci_disco_t *d)
{
    if (!executar_comando(d, 0xEC, 0, 1, d->buffer, 0)) return; /* IDENTIFY DEVICE */
    const u16 *palavras = (const u16 *)d->buffer;
    inverter_texto_ata(&palavras[27], d->modelo, 20);
    inverter_texto_ata(&palavras[10], d->numero_serie, 10);
    u64 total = (u32)palavras[60] | ((u32)palavras[61] << 16);
    if (total == 0) {
        total = (u64)((u32)palavras[100] | ((u32)palavras[101] << 16)) |
                ((u64)((u32)palavras[102] | ((u32)palavras[103] << 16)) << 32);
    }
    if (total > 0xFFFFFFFFu) total = 0xFFFFFFFFu;
    d->setores = (u32)total;
}

static int inicializar_porta(u32 indice, volatile u32 *porta)
{
    u32 assinatura = ler_reg(porta, PORTA_SIG);
    if (assinatura != 0x00000101) return 0; /* apenas SATA/ATA direto */

    volatile u32 *p = porta;
    u32 cmd = ler_reg(p, PORTA_CMD);
    cmd &= ~CMD_ST;
    escrever_reg(p, PORTA_CMD, cmd);
    if (!esperar(p, PORTA_CMD, CMD_CR, 0)) return 0;
    cmd = ler_reg(p, PORTA_CMD);
    cmd &= ~CMD_FRE;
    escrever_reg(p, PORTA_CMD, cmd);
    if (!esperar(p, PORTA_CMD, CMD_FR, 0)) return 0;

    ahci_disco_t *d = &discos[total_discos];
    memset(d, 0, sizeof(*d));
    d->porta = porta;
    d->assinatura = assinatura;
    d->lista_comandos = (u8 *)pmm_alocar_pagina();
    d->area_fis = (u8 *)pmm_alocar_pagina();
    d->tabela = (u8 *)pmm_alocar_pagina();
    d->buffer = (u8 *)pmm_alocar_pagina();
    if (!d->lista_comandos || !d->area_fis || !d->tabela || !d->buffer) return 0;
    memset(d->lista_comandos, 0, TAMANHO_PAGINA);
    memset(d->area_fis, 0, TAMANHO_PAGINA);
    memset(d->tabela, 0, TAMANHO_PAGINA);
    memset(d->buffer, 0, TAMANHO_PAGINA);

    escrever_reg(p, PORTA_CLB, (u32)d->lista_comandos);
    escrever_reg(p, PORTA_CLBU, 0);
    escrever_reg(p, PORTA_FB, (u32)d->area_fis);
    escrever_reg(p, PORTA_FBU, 0);
    escrever_reg(p, PORTA_IE, 0);
    escrever_reg(p, PORTA_IS, 0xFFFFFFFFu);
    escrever_reg(p, PORTA_SERR, 0xFFFFFFFFu);

    cmd = ler_reg(p, PORTA_CMD);
    cmd |= CMD_FRE | CMD_POD;
    escrever_reg(p, PORTA_CMD, cmd);
    if (!esperar(p, PORTA_CMD, CMD_FR, 1)) return 0;
    cmd = ler_reg(p, PORTA_CMD);
    cmd |= CMD_ST;
    escrever_reg(p, PORTA_CMD, cmd);
    if (!esperar(p, PORTA_TFD, TFD_BSY, 0)) return 0;

    d->ativo = 1;
    identificar_disco(d);
    if (d->setores == 0) {
        d->ativo = 0;
        return 0;
    }

    /* preenche o descritor de bloco exposto a camada de disco */
    dispositivo_bloco_t *b = &ahci_blocos[total_discos];
    memset(b, 0, sizeof(*b));
    snprintf(b->nome, sizeof(b->nome), "sata%u", indice);
    snprintf(b->modelo, sizeof(b->modelo), "%s", d->modelo);
    b->setores = d->setores;
    b->tamanho_setor = 512;
    b->presente = 1;
    b->somente_leitura = 0;
    b->privado = d;

    total_discos++;
    return 1;
}

static int ahci_ler(dispositivo_bloco_t *b, u32 lba, u32 quantidade, void *destino)
{
    ahci_disco_t *d = (ahci_disco_t *)b->privado;
    u8 *saida = (u8 *)destino;
    if (quantidade > 8) return 0;
    if (!executar_comando(d, 0x25, lba, quantidade, d->buffer, 0)) return 0; /* READ DMA EXT */
    memcpy(saida, d->buffer, quantidade * 512);
    return 1;
}

static int ahci_escrever(dispositivo_bloco_t *b, u32 lba, u32 quantidade, const void *origem)
{
    ahci_disco_t *d = (ahci_disco_t *)b->privado;
    const u8 *entrada = (const u8 *)origem;
    if (quantidade > 8) return 0;
    memcpy(d->buffer, entrada, quantidade * 512);
    return executar_comando(d, 0x35, lba, quantidade, d->buffer, 1); /* WRITE DMA EXT */
}

static void configurar_blocos(void)
{
    for (u32 i = 0; i < total_discos; i++) {
        ahci_blocos[i].ler = ahci_ler;
        ahci_blocos[i].escrever = ahci_escrever;
        disco_registrar(&ahci_blocos[i]);
    }
}

void ahci_iniciar(void)
{
    abar = NULL;
    total_discos = 0;
    total_portas = 0;
    controladora_presente = 0;
    memset(discos, 0, sizeof(discos));
    memset(ahci_blocos, 0, sizeof(ahci_blocos));

    const dispositivo_pci_t *pci = pci_procurar(0x01, 0x06);
    if (!pci) return;
    u32 bar = pci->bar[5] & 0xFFFFFFF0u;
    if (!bar) return;
    vmm_mapear_faixa(bar, bar, 0x4000, VMM_PRESENTE | VMM_ESCRITA | VMM_PCD);
    pci_habilitar_barramento(pci->barramento, pci->slot, pci->funcao);
    abar = (volatile u32 *)bar;

    u32 cap = ler_reg(abar, AHCI_CAP);
    u32 pi = ler_reg(abar, AHCI_PI);
    total_portas = (cap & 0x1F) + 1;
    if (total_portas > 32) total_portas = 32;
    escrever_reg(abar, AHCI_GHC, ler_reg(abar, AHCI_GHC) | (1u << 31)); /* AHCI enable */

    for (u32 i = 0; i < 32 && total_discos < AHCI_MAX_DISCOS; i++) {
        if (!(pi & (1u << i))) continue;
        inicializar_porta(i, (volatile u32 *)((u8 *)abar + 0x100 + i * 0x80));
    }

    controladora_presente = 1;
    configurar_blocos();
    char texto[48];
    snprintf(texto, sizeof(texto), "AHCI com %u disco(s) SATA", total_discos);
    registro_escrever(LOG_INFO, "%s", texto);
}

int ahci_presente(void) { return controladora_presente; }
u32 ahci_portas(void) { return total_portas; }
u32 ahci_discos(void) { return total_discos; }

void ahci_listar(void)
{
    if (!controladora_presente) {
        console_printf("SATA AHCI: nao encontrado\n");
        return;
    }
    console_printf("SATA AHCI: %u portas implementadas, %u disco(s)\n",
                   total_portas, total_discos);
    for (u32 i = 0; i < total_discos; i++) {
        ahci_disco_t *d = &discos[i];
        console_printf("  sata%u  %u setores (%u MB)  %s\n",
                       i, d->setores, d->setores / 2048,
                       d->modelo[0] ? d->modelo : "disco SATA");
        if (d->numero_serie[0]) console_printf("         serie: %s\n", d->numero_serie);
    }
}
