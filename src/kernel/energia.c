/* Mailos Beta v0.1 - desligamento e reinicio
 *
 * ACPI: FADT (PM1a/PM1b) e o SLP_TYP do estado S5 lido do DSDT - cada
 * firmware usa um valor proprio, entao o valor nunca pode ser fixo.
 * Fallback de portas legadas quando nao ha ACPI.
 */
#include "energia.h"
#include "io.h"
#include "string.h"
#include "vfs.h"
#include "mailos_abi.h"
#include "bootinfo.h"
#include "vmm.h"

static int energia_pendente;
static u32 pm1a_controle;
static u32 pm1b_controle;
static u8 slp_typa;
static u8 slp_typb;
static u8 smi_cmd;
static u8 acpi_habilitar;
static int acpi_presente;

static int soma_verificacao(const u8 *dados, u32 tamanho)
{
    u8 soma = 0;
    for (u32 i = 0; i < tamanho; i++) soma = (u8)(soma + dados[i]);
    return soma == 0;
}

/* Mapeia (identidade) a faixa de uma tabela ACPI se ela estiver dentro de
 * uma faixa do mapa E820. O firmware pode apontar tabelas para enderecos
 * altos (perto de 4 GB em maquinas com bastante RAM), fora do mapa
 * identidade do nucleo (1 GB) - acessar sem mapear causa falha de pagina.
 * Retorno: 1 = pode acessar, 0 = endereco invalido (nunca dereferenciar). */
static int acpi_mapear(u32 endereco, u32 tamanho)
{
    const info_memoria_t *mapa;
    u32 pagina;
    u32 total;
    int dentro = 0;

    if (!endereco || !tamanho || endereco + tamanho < endereco) return 0;
    mapa = bootinfo_memoria();
    if (!mapa) return 0;
    for (u32 i = 0; i < mapa->quantidade && i < 32; i++) {
        u64 inicio = mapa->entradas[i].base;
        u64 fim = inicio + mapa->entradas[i].tamanho;
        if ((u64)endereco >= inicio &&
            (u64)endereco + tamanho <= fim) {
            dentro = 1;
            break;
        }
    }
    if (!dentro) return 0;
    pagina = endereco & ~0xFFFu;
    total = ((endereco - pagina) + tamanho + 0xFFFu) & ~0xFFFu;
    vmm_mapear_faixa(pagina, pagina, total, VMM_PRESENTE | VMM_ESCRITA);
    return 1;
}

static const u8 *procurar_rsdp(void)
{
    u16 segmento_ebda;
    __asm__ volatile("movw 0x40E, %0" : "=r"(segmento_ebda));
    u32 ebda = (u32)segmento_ebda << 4;
    u32 faixas[2][2] = { { 0, 0 }, { 0xE0000, 0x100000 } };
    int total_faixas = 1;
    /* a EBDA apontada pelo BIOS tem que caber na memoria convencional:
     * um valor corrompido nao pode virar varredura de endereco invalido */
    if (ebda >= 0x8000 && ebda < 0x100000) {
        faixas[0][0] = ebda;
        faixas[0][1] = ebda + 1024;
        total_faixas = 2;
    }
    for (int f = 0; f < total_faixas; f++) {
        for (u32 endereco = faixas[f][0]; endereco + 20 <= faixas[f][1]; endereco += 16) {
            const u8 *p = (const u8 *)endereco;
            if (memcmp(p, "RSD PTR ", 8) == 0 && soma_verificacao(p, 20)) return p;
        }
    }
    /* alguns firmwares so tem a assinatura (sem checksum valido) */
    for (u32 endereco = 0xE0000; endereco + 20 <= 0x100000; endereco += 16) {
        const u8 *p = (const u8 *)endereco;
        if (memcmp(p, "RSD PTR ", 8) == 0) return p;
    }
    return NULL;
}

/* Le um inteiro AML (Zero/One/Byte/Word/DWord) e avanca o ponteiro. */
static u32 aml_inteiro(const u8 **ponteiro, const u8 *fim)
{
    const u8 *p = *ponteiro;
    u32 valor = 0;
    if (p >= fim) return 0;
    if (*p == 0x00) { valor = 0; p++; }
    else if (*p == 0x01) { valor = 1; p++; }
    else if (*p == 0xFF) { valor = 0xFF; p++; }
    else if (*p == 0x0A && p + 1 < fim) { valor = p[1]; p += 2; }
    else if (*p == 0x0B && p + 2 < fim) { valor = p[1] | ((u32)p[2] << 8); p += 3; }
    else if (*p == 0x0C && p + 4 < fim) {
        valor = p[1] | ((u32)p[2] << 8) | ((u32)p[3] << 16) | ((u32)p[4] << 24);
        p += 5;
    } else {
        p++;   /* valor inesperado: ignora */
    }
    *ponteiro = p;
    return valor;
}

/* Procura o objeto \_S5 no DSDT: e o SLP_TYP do estado S5 (desligar).
 * Cada firmware escolhe o valor; usar um fixo so funciona em um deles.
 * Retorno: 1 = achou. */
static int procurar_s5(u32 endereco, u8 *typa, u8 *typb)
{
    const u8 *dsdt = (const u8 *)endereco;
    const u8 *fim;
    const u8 *p;
    u32 tamanho;

    if (!endereco || !acpi_mapear(endereco, 8)) return 0;
    if (memcmp(dsdt, "DSDT", 4) != 0) return 0;
    tamanho = *(const u32 *)(dsdt + 4);
    if (tamanho < 36 || tamanho > 0x100000) return 0;
    if (!acpi_mapear(endereco, tamanho)) return 0;
    fim = dsdt + tamanho;

    for (p = dsdt + 36; p + 4 < fim; p++) {
        if (p[0] != '_' || p[1] != 'S' || p[2] != '5' || p[3] != '_') continue;
        p += 4;
        while (p < fim && *p != 0x12) p++;      /* PackageOp */
        if (p >= fim) return 0;
        p++;
        {
            u8 primeiro = *p++;                 /* PkgLength (1 a 4 bytes) */
            p += (primeiro >> 6);
        }
        p++;                                   /* NumElements */
        *typa = (u8)aml_inteiro(&p, fim);
        *typb = (u8)aml_inteiro(&p, fim);
        return 1;
    }
    return 0;
}

void energia_iniciar(void)
{
    acpi_presente = 0;
    pm1a_controle = 0;
    pm1b_controle = 0;
    slp_typa = 0;
    slp_typb = 0;
    smi_cmd = 0;
    acpi_habilitar = 0;

    const u8 *rsdp = procurar_rsdp();
    if (!rsdp) return;
    u32 rsdt = *(const u32 *)(rsdp + 16);
    if (!acpi_mapear(rsdt, 8)) return;
    const u8 *tabela = (const u8 *)rsdt;
    if (memcmp(tabela, "RSDT", 4) != 0) return;
    u32 comprimento = *(const u32 *)(tabela + 4);
    if (comprimento < 36 || comprimento > 0x10000) return;
    if (!acpi_mapear(rsdt, comprimento)) return;
    u32 entradas = (comprimento - 36) / 4;
    for (u32 i = 0; i < entradas; i++) {
        u32 endereco = *(const u32 *)(tabela + 36 + i * 4);
        if (!endereco) continue;
        if (!acpi_mapear(endereco, 8)) continue;
        const u8 *fadt = (const u8 *)endereco;
        u32 fadt_tamanho;
        if (memcmp(fadt, "FACP", 4) != 0) continue;
        fadt_tamanho = *(const u32 *)(fadt + 4);
        if (fadt_tamanho < 68 || fadt_tamanho > 0x10000) continue;
        if (!acpi_mapear(endereco, fadt_tamanho)) continue;
        u32 pm1a = *(const u32 *)(fadt + 64);
        if (!pm1a) continue;

        pm1a_controle = pm1a;
        pm1b_controle = fadt_tamanho >= 72 ? *(const u32 *)(fadt + 68) : 0;
        /* SLP_TYP do S5 vem do DSDT; sem ele nao ha desligamento confiavel */
        {
            u32 dsdt = *(const u32 *)(fadt + 40);
            if (!dsdt && fadt_tamanho >= 148) dsdt = *(const u32 *)(fadt + 140);
            procurar_s5(dsdt, &slp_typa, &slp_typb);
        }
        smi_cmd = fadt_tamanho >= 52 ? fadt[48] : 0;       /* SMI_CMD (low) */
        acpi_habilitar = fadt_tamanho >= 53 ? fadt[52] : 0; /* ACPI_ENABLE */
        acpi_presente = 1;
        if (smi_cmd && acpi_habilitar)
            porta_escrever_b(smi_cmd, acpi_habilitar);
        return;
    }
}

/* O pedido de desligar/reiniciar fica pendente ate o shell mostrar a
 * mensagem no console (atras das janelas abertas) e chamar
 * SYS_ENERGIA_EXECUTAR. Assim o nucleo nao escreve por cima das janelas. */
void energia_solicitar(int acao)
{
    energia_pendente = acao;
}

int energia_pendente_acao(void)
{
    return energia_pendente;
}

void energia_executar(int acao)
{
    energia_pendente = 0;
    if (acao == MAILOS_ENERGIA_REINICIAR) {
        /* se ha atualizacao baixada esperando, aplica agora: a sessao em
         * uso continua normalmente ate o reinicio */
        vfs_aplicar_pendente();
        energia_reiniciar();
    } else {
        energia_desligar();
    }
}

void energia_desligar(void)
{
    vfs_sincronizar();
    for (volatile u32 i = 0; i < 8000000; i++) cpu_relaxar();

    if (acpi_presente && pm1a_controle) {
        /* garante SCI_EN: sem ele o firmware ignora o pedido de sleep */
        u16 atual = porta_ler_w((u16)pm1a_controle);
        if (!(atual & 1u)) porta_escrever_w((u16)pm1a_controle, (u16)(atual | 1u));
        porta_escrever_w((u16)pm1a_controle, (u16)((slp_typa << 10) | 0x2000));
        if (pm1b_controle)
            porta_escrever_w((u16)pm1b_controle,
                             (u16)((slp_typb << 10) | 0x2000));
        for (volatile u32 i = 0; i < 8000000; i++) cpu_relaxar();
    }
    /* fallback de portas legadas quando o ACPI nao esta disponivel */
    porta_escrever_w(0x0604, 0x2000);
    porta_escrever_w(0xB004, 0x2000);
    for (volatile u32 i = 0; i < 8000000; i++) cpu_relaxar();
    /* nao desligou: volta ao shell, que mostra o aviso no console */
}

void energia_reiniciar(void)
{
    vfs_sincronizar();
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
