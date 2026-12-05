/* Mailos Beta v0.1 - desligamento e reinicio
 * Usa ACPI (FADT/PM1a) quando disponivel e metodos de fallback do QEMU.
 */
#include "energia.h"
#include "io.h"
#include "string.h"
#include "console.h"
#include "printf.h"
#include "vfs.h"

static u32 pm1a_controle;
static u8 slp_typa;
static u8 smi_cmd;
static u8 acpi_habilitar;
static int acpi_presente;

static int soma_verificacao(const u8 *dados, u32 tamanho)
{
    u8 soma = 0;
    for (u32 i = 0; i < tamanho; i++) soma = (u8)(soma + dados[i]);
    return soma == 0;
}

static const u8 *procurar_rsdp(void)
{
    u16 segmento_ebda;
    __asm__ volatile("movw 0x40E, %0" : "=r"(segmento_ebda));
    u32 ebda = (u32)segmento_ebda << 4;
    u32 faixas[2][2] = { { ebda, ebda + 1024 }, { 0xE0000, 0x100000 } };
    for (int f = 0; f < 2; f++) {
        for (u32 endereco = faixas[f][0]; endereco + 20 <= faixas[f][1]; endereco += 16) {
            const u8 *p = (const u8 *)endereco;
            if (memcmp(p, "RSD PTR ", 8) == 0 && soma_verificacao(p, 20)) return p;
        }
    }
    /* QEMU tambem aceita a assinatura sem checagem rigorosa */
    for (u32 endereco = 0xE0000; endereco + 20 <= 0x100000; endereco += 16) {
        const u8 *p = (const u8 *)endereco;
        if (memcmp(p, "RSD PTR ", 8) == 0) return p;
    }
    return NULL;
}

void energia_iniciar(void)
{
    acpi_presente = 0;
    pm1a_controle = 0;
    slp_typa = 0;
    smi_cmd = 0;
    acpi_habilitar = 0;

    const u8 *rsdp = procurar_rsdp();
    if (!rsdp) return;
    u32 rsdt = *(const u32 *)(rsdp + 16);
    if (!rsdt) return;
    const u8 *tabela = (const u8 *)rsdt;
    if (memcmp(tabela, "RSDT", 4) != 0) return;
    u32 comprimento = *(const u32 *)(tabela + 4);
    if (comprimento < 36 || comprimento > 0x10000) return;
    u32 entradas = (comprimento - 36) / 4;
    for (u32 i = 0; i < entradas; i++) {
        u32 endereco = *(const u32 *)(tabela + 36 + i * 4);
        if (!endereco) continue;
        const u8 *fadt = (const u8 *)endereco;
        if (memcmp(fadt, "FACP", 4) != 0) continue;
        u32 pm1a = *(const u32 *)(fadt + 64);
        if (!pm1a) continue;
        pm1a_controle = pm1a;
        /* QEMU usa SLP_TYP=0 para o estado S5; o tipo real fica no DSDT. */
        slp_typa = 0;
        smi_cmd = fadt[0x32];
        acpi_habilitar = fadt[0x33];
        acpi_presente = 1;
        if (smi_cmd && acpi_habilitar)
            porta_escrever_b(smi_cmd, acpi_habilitar);
        return;
    }
}

int energia_acpi_presente(void) { return acpi_presente; }

void energia_listar(void)
{
    if (acpi_presente) {
        console_printf("ACPI ativo: PM1a=0x%04x, SLP_TYPa=%u\n", pm1a_controle, slp_typa);
    } else {
        console_printf("ACPI nao localizado; usando metodos de fallback.\n");
    }
}

void energia_desligar(void)
{
    vfs_sincronizar();
    console_cor(COR_ALERTA);
    console_printf("\nDesligando o Mailos...\n");
    for (volatile u32 i = 0; i < 8000000; i++) cpu_relaxar();

    if (acpi_presente && pm1a_controle) {
        porta_escrever_w((u16)pm1a_controle, (u16)((slp_typa << 10) | 0x2000));
        for (volatile u32 i = 0; i < 8000000; i++) cpu_relaxar();
    }
    /* fallback usado pelo QEMU quando o ACPI nao esta disponivel */
    porta_escrever_w(0x0604, 0x2000);
    porta_escrever_w(0xB004, 0x2000);
    for (volatile u32 i = 0; i < 8000000; i++) cpu_relaxar();

    console_cor(COR_ERRO);
    console_printf("Nao foi possivel desligar automaticamente. Pare o QEMU.\n");
    console_cor(COR_PADRAO);
    for (;;) __asm__ volatile("cli; hlt");
}

void energia_reiniciar(void)
{
    vfs_sincronizar();
    console_cor(COR_ALERTA);
    console_printf("\nReiniciando o Mailos...\n");
    for (volatile u32 i = 0; i < 8000000; i++) cpu_relaxar();
    porta_escrever_b(0x64, 0xFE);
    porta_escrever_l(0xCF9, 0x06);
    for (volatile u32 i = 0; i < 8000000; i++) cpu_relaxar();
    /* ultimo recurso: falha tripla */
    static struct { u16 limite; u32 base; } idt_nulo = { 0, 0 };
    __asm__ volatile("lidt %0" : : "m"(idt_nulo));
    __asm__ volatile("int $0x03");
    for (;;) __asm__ volatile("cli; hlt");
}
