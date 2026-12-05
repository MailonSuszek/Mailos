/* Mailos Beta v0.1 - driver ATA PIO em modo LBA28
 * Funciona com discos IDE/SATA em modo de compatibilidade (QEMU).
 */
#include "ata.h"
#include "disco.h"
#include "io.h"
#include "string.h"
#include "console.h"
#include "printf.h"

#define ATA_REG_DADOS  0
#define ATA_REG_ERRO   1
#define ATA_REG_CONT   2
#define ATA_REG_LBA0   3
#define ATA_REG_LBA1   4
#define ATA_REG_LBA2   5
#define ATA_REG_DRIVE  6
#define ATA_REG_STATUS 7
#define ATA_REG_COMANDO 7

#define ATA_BSY  0x80
#define ATA_DRDY 0x40
#define ATA_DF   0x20
#define ATA_DRQ  0x08
#define ATA_ERR  0x01

typedef struct {
    barramento_ata_t barramento;
    int unidade;
    dispositivo_bloco_t bloco;
} disco_ata_t;

static disco_ata_t discos[4];
static int total_discos;
static int ata_disponivel;

static void atraso_400ns(const barramento_ata_t *b)
{
    for (int i = 0; i < 4; i++) porta_ler_b(b->porta_base + ATA_REG_STATUS);
}

static int esperar_status(const barramento_ata_t *b, u8 mascara, u8 valor, u32 limite)
{
    for (u32 i = 0; i < limite; i++) {
        u8 status = porta_ler_b(b->porta_base + ATA_REG_STATUS);
        if (status == 0xFF) return -1;
        if (!(status & ATA_BSY) && (status & mascara) == valor) return 0;
        if (status & (ATA_ERR | ATA_DF)) return -1;
    }
    return -1;
}

static int ata_identificar(const barramento_ata_t *b, int unidade, u16 *saida)
{
    u8 drive = (u8)(0xA0 | (unidade ? 0x10 : 0));
    porta_escrever_b(b->porta_base + ATA_REG_DRIVE, drive);
    atraso_400ns(b);
    porta_escrever_b(b->porta_base + ATA_REG_CONT, 0);
    porta_escrever_b(b->porta_base + ATA_REG_LBA0, 0);
    porta_escrever_b(b->porta_base + ATA_REG_LBA1, 0);
    porta_escrever_b(b->porta_base + ATA_REG_LBA2, 0);
    porta_escrever_b(b->porta_base + ATA_REG_COMANDO, 0xEC);

    u8 status = porta_ler_b(b->porta_base + ATA_REG_STATUS);
    if (status == 0 || status == 0xFF) return 0;
    if (esperar_status(b, ATA_DRQ, ATA_DRQ, 1000000) != 0) return 0;
    portas_ler_w(b->porta_base + ATA_REG_DADOS, saida, 256);
    return 1;
}

static int ata_ler(dispositivo_bloco_t *dispositivo, u32 lba, u32 quantidade, void *destino)
{
    disco_ata_t *d = (disco_ata_t *)dispositivo->privado;
    const barramento_ata_t *b = &d->barramento;
    u8 *saida = (u8 *)destino;
    while (quantidade) {
        u32 lote = quantidade > 128 ? 128 : quantidade;
        if (lba + lote > 0x0FFFFFFF) return 0;
        porta_escrever_b(b->porta_base + ATA_REG_DRIVE,
                         (u8)(0xE0 | (d->unidade ? 0x10 : 0) | ((lba >> 24) & 0x0F)));
        atraso_400ns(b);
        porta_escrever_b(b->porta_base + ATA_REG_CONT, (u8)lote);
        porta_escrever_b(b->porta_base + ATA_REG_LBA0, (u8)(lba & 0xFF));
        porta_escrever_b(b->porta_base + ATA_REG_LBA1, (u8)((lba >> 8) & 0xFF));
        porta_escrever_b(b->porta_base + ATA_REG_LBA2, (u8)((lba >> 16) & 0xFF));
        porta_escrever_b(b->porta_base + ATA_REG_COMANDO, 0x20);
        for (u32 setor = 0; setor < lote; setor++) {
            if (esperar_status(b, ATA_DRQ, ATA_DRQ, 2000000) != 0) return 0;
            portas_ler_w(b->porta_base + ATA_REG_DADOS, saida, 256);
            saida += TAMANHO_SETOR;
        }
        lba += lote;
        quantidade -= lote;
    }
    return 1;
}

static int ata_escrever(dispositivo_bloco_t *dispositivo, u32 lba, u32 quantidade, const void *origem)
{
    disco_ata_t *d = (disco_ata_t *)dispositivo->privado;
    const barramento_ata_t *b = &d->barramento;
    const u8 *entrada = (const u8 *)origem;
    while (quantidade) {
        u32 lote = quantidade > 128 ? 128 : quantidade;
        porta_escrever_b(b->porta_base + ATA_REG_DRIVE,
                         (u8)(0xE0 | (d->unidade ? 0x10 : 0) | ((lba >> 24) & 0x0F)));
        atraso_400ns(b);
        porta_escrever_b(b->porta_base + ATA_REG_CONT, (u8)lote);
        porta_escrever_b(b->porta_base + ATA_REG_LBA0, (u8)(lba & 0xFF));
        porta_escrever_b(b->porta_base + ATA_REG_LBA1, (u8)((lba >> 8) & 0xFF));
        porta_escrever_b(b->porta_base + ATA_REG_LBA2, (u8)((lba >> 16) & 0xFF));
        porta_escrever_b(b->porta_base + ATA_REG_COMANDO, 0x30);
        for (u32 setor = 0; setor < lote; setor++) {
            if (esperar_status(b, ATA_DRQ, ATA_DRQ, 2000000) != 0) return 0;
            portas_escrever_w(b->porta_base + ATA_REG_DADOS, entrada, 256);
            entrada += TAMANHO_SETOR;
        }
        porta_escrever_b(b->porta_base + ATA_REG_COMANDO, 0xE7); /* flush */
        esperar_status(b, ATA_DRDY, ATA_DRDY, 2000000);
        lba += lote;
        quantidade -= lote;
    }
    return 1;
}

static void copiar_modelo(const u16 *ident, char *destino, u32 tamanho)
{
    u32 pos = 0;
    for (int i = 27; i <= 46 && pos + 1 < tamanho; i++) {
        destino[pos++] = (char)(ident[i] >> 8);
        destino[pos++] = (char)(ident[i] & 0xFF);
    }
    while (pos > 0 && (destino[pos - 1] == ' ' || destino[pos - 1] == 0)) pos--;
    destino[pos] = 0;
    for (u32 i = 0; i < pos; i++) {
        if (destino[i] < 32) destino[i] = ' ';
    }
}

static void registrar_disco(const barramento_ata_t *b, int unidade, const u16 *ident)
{
    if (total_discos >= 4) return;
    u32 setores = ((u32)ident[61] << 16) | ident[60];
    if (!setores) return;
    if (total_discos >= (int)(sizeof(discos) / sizeof(discos[0]))) return;

    disco_ata_t *d = &discos[total_discos++];
    memset(d, 0, sizeof(*d));
    d->barramento = *b;
    d->unidade = unidade;

    d->bloco.presente = 1;
    d->bloco.somente_leitura = 0;
    d->bloco.setores = setores;
    d->bloco.tamanho_setor = TAMANHO_SETOR;
    d->bloco.ler = ata_ler;
    d->bloco.escrever = ata_escrever;
    d->bloco.privado = d;
    strcpy(d->bloco.nome, b->porta_base == ATA_PRIMARIO ?
           (unidade ? "ata0e" : "ata0m") :
           (unidade ? "ata1e" : "ata1m"));
    copiar_modelo(ident, d->bloco.modelo, sizeof(d->bloco.modelo));

    disco_registrar(&d->bloco);
    ata_disponivel = 1;
    console_printf("[ata] %s: %u setores (%u MB) %s\n",
                   d->bloco.nome, setores, setores / 2048, d->bloco.modelo);
}

static void varrer_barramento(u16 base, u16 controle, int irq)
{
    barramento_ata_t b = { base, controle, irq, 0 };
    for (int unidade = 0; unidade < 2; unidade++) {
        u16 ident[256];
        if (ata_identificar(&b, unidade, ident)) {
            u16 capacidades = ident[49];
            if (!(capacidades & 0x0200)) continue; /* sem LBA */
            registrar_disco(&b, unidade, ident);
        }
    }
}

void ata_iniciar(void)
{
    total_discos = 0;
    ata_disponivel = 0;
    varrer_barramento(ATA_PRIMARIO, 0x3F6, 14);
    varrer_barramento(ATA_SECUNDARIO, 0x376, 15);
    if (!ata_disponivel) console_printf("[ata] nenhum disco ATA encontrado.\n");
}

int ata_presente(void) { return ata_disponivel; }
