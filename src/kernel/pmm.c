/* Mailos Beta v0.1 - gerenciador de memoria fisica
 * Bitmap de 1 bit por pagina de 4 KB, cobrindo ate 1 GB.
 */
#include "pmm.h"
#include "bootinfo.h"
#include "string.h"
#include "console.h"
#include "printf.h"

#define PALAVRAS (PMM_PAGINAS / 32)

static u32 bitmap[PALAVRAS];
static u32 paginas_livres_total;
static u32 paginas_usadas_total;
static u32 dica_alocacao;

static inline int testar_bit(u32 pagina)
{
    return (bitmap[pagina / 32] & (1u << (pagina % 32))) != 0;
}

static inline void definir_bit(u32 pagina)
{
    bitmap[pagina / 32] |= (1u << (pagina % 32));
}

static inline void limpar_bit(u32 pagina)
{
    bitmap[pagina / 32] &= ~(1u << (pagina % 32));
}

void pmm_marcar_usada(u32 pagina)
{
    if (pagina >= PMM_PAGINAS) return;
    if (!testar_bit(pagina)) {
        definir_bit(pagina);
        if (paginas_livres_total) paginas_livres_total--;
        paginas_usadas_total++;
    }
}

void pmm_reservar_faixa(u64 base, u64 tamanho)
{
    if (tamanho == 0) return;
    u64 fim = base + tamanho;
    if (fim > PMM_LIMITE_FISICO) fim = PMM_LIMITE_FISICO;
    if (base >= fim) return;
    u32 primeira = (u32)(base / TAMANHO_PAGINA);
    u32 ultima = (u32)((fim + TAMANHO_PAGINA - 1) / TAMANHO_PAGINA);
    if (ultima > PMM_PAGINAS) ultima = PMM_PAGINAS;
    for (u32 p = primeira; p < ultima; p++) pmm_marcar_usada(p);
}

void pmm_iniciar(void)
{
    paginas_livres_total = 0;
    paginas_usadas_total = 0;
    dica_alocacao = 0;
    memset(bitmap, 0xFF, sizeof(bitmap)); /* tudo ocupado por padrao */

    const info_memoria_t *mapa = bootinfo_memoria();
    for (u32 i = 0; i < mapa->quantidade; i++) {
        const entrada_e820_t *e = &mapa->entradas[i];
        if (e->tipo != 1) continue;
        u64 base = e->base;
        u64 fim = e->base + e->tamanho;
        if (base >= PMM_LIMITE_FISICO) continue;
        if (fim > PMM_LIMITE_FISICO) fim = PMM_LIMITE_FISICO;
        u32 primeira = (u32)((base + TAMANHO_PAGINA - 1) / TAMANHO_PAGINA);
        u32 ultima = (u32)(fim / TAMANHO_PAGINA);
        for (u32 p = primeira; p < ultima; p++) {
            if (testar_bit(p)) {
                limpar_bit(p);
                paginas_livres_total++;
            }
        }
    }

    /* memoria baixa, nucleo, pilha, BIOS, VGA e framebuffer sao reservados */
    pmm_reservar_faixa(0, 0x100000);
    extern u8 __bss_end[];
    u32 fim_nucleo = (u32)__bss_end;
    pmm_reservar_faixa(0x10000, fim_nucleo - 0x10000 + 0x1000);
    pmm_reservar_faixa(0x90000, 0x10000); /* pilha de inicializacao */

    const info_video_t *v = bootinfo_video();
    if (v->ativo && v->framebuffer) {
        u32 tam = (u32)v->pitch * v->altura;
        pmm_reservar_faixa(v->framebuffer, tam);
    }

    paginas_usadas_total = PMM_PAGINAS - paginas_livres_total;
}

int pmm_pagina_livre(u32 pagina)
{
    return pagina < PMM_PAGINAS && !testar_bit(pagina);
}

u32 pmm_alocar_pagina(void)
{
    for (u32 tentativa = 0; tentativa < PMM_PAGINAS; tentativa++) {
        u32 pagina = dica_alocacao;
        dica_alocacao++;
        if (dica_alocacao >= PMM_PAGINAS) dica_alocacao = 0;
        if (testar_bit(pagina)) continue;
        definir_bit(pagina);
        paginas_livres_total--;
        paginas_usadas_total++;
        u32 endereco = pagina * TAMANHO_PAGINA;
        memset((void *)endereco, 0, TAMANHO_PAGINA);
        return endereco;
    }
    return 0;
}

u32 pmm_alocar_paginas(u32 quantidade)
{
    if (!quantidade || quantidade > PMM_PAGINAS) return 0;
    for (u32 inicio = 0; inicio + quantidade <= PMM_PAGINAS; inicio++) {
        u32 ok = 1;
        for (u32 i = 0; i < quantidade; i++) {
            if (testar_bit(inicio + i)) { ok = 0; inicio += i; break; }
        }
        if (!ok) continue;
        for (u32 i = 0; i < quantidade; i++) {
            definir_bit(inicio + i);
            memset((void *)((inicio + i) * TAMANHO_PAGINA), 0, TAMANHO_PAGINA);
        }
        paginas_livres_total -= quantidade;
        paginas_usadas_total += quantidade;
        return inicio * TAMANHO_PAGINA;
    }
    return 0;
}

void pmm_liberar_pagina(u32 endereco)
{
    u32 pagina = endereco / TAMANHO_PAGINA;
    if (pagina >= PMM_PAGINAS) return;
    if (testar_bit(pagina)) {
        limpar_bit(pagina);
        paginas_livres_total++;
        if (paginas_usadas_total) paginas_usadas_total--;
    }
}

void pmm_liberar_paginas(u32 endereco, u32 quantidade)
{
    for (u32 i = 0; i < quantidade; i++) {
        pmm_liberar_pagina(endereco + i * TAMANHO_PAGINA);
    }
}

u32 pmm_paginas_totais(void) { return PMM_PAGINAS; }
u32 pmm_paginas_livres(void) { return paginas_livres_total; }
u32 pmm_paginas_usadas(void) { return paginas_usadas_total; }
u32 pmm_bytes_totais(void) { return PMM_PAGINAS * TAMANHO_PAGINA; }
u32 pmm_bytes_livres(void) { return paginas_livres_total * TAMANHO_PAGINA; }

void pmm_estatisticas(u32 *total, u32 *livres, u32 *usadas)
{
    if (total) *total = paginas_livres_total + paginas_usadas_total;
    if (livres) *livres = paginas_livres_total;
    if (usadas) *usadas = paginas_usadas_total;
}
