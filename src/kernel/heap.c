/* Mailos Beta v0.1 - heap do nucleo
 * Regiao virtual 0xC0000000 com blocos contiguos mapeados sob demanda.
 */
#include "heap.h"
#include "vmm.h"
#include "pmm.h"
#include "string.h"
#include "io.h"
#include "console.h"

#define BLOCO_MAGIA 0x4D414C4Cu
#define EXPANSAO_PADRAO (64 * 1024u)

typedef struct bloco_heap {
    u32 magia;
    u32 tamanho;              /* tamanho util */
    u32 livre;
    struct bloco_heap *proximo;
} bloco_heap_t;

static bloco_heap_t *primeiro_bloco;
static u32 heap_fim_virtual;
static u32 heap_total_mapeado;
static u32 heap_blocos;

static void heap_expandir(u32 minimo)
{
    u32 total = EXPANSAO_PADRAO;
    if (minimo + sizeof(bloco_heap_t) > total) {
        total = (minimo + sizeof(bloco_heap_t) + TAMANHO_PAGINA - 1) &
                ~(TAMANHO_PAGINA - 1);
    }
    if (heap_fim_virtual + total > HEAP_VIRTUAL_MAX) return;
    if (heap_fim_virtual == 0) heap_fim_virtual = HEAP_VIRTUAL_BASE;

    u32 paginas = total / TAMANHO_PAGINA;
    for (u32 i = 0; i < paginas; i++) {
        u32 fisico = pmm_alocar_pagina();
        if (!fisico) return;
        if (!vmm_mapear(fisico, heap_fim_virtual + i * TAMANHO_PAGINA,
                        VMM_PRESENTE | VMM_ESCRITA)) {
            pmm_liberar_pagina(fisico);
            return;
        }
    }

    bloco_heap_t *novo = (bloco_heap_t *)heap_fim_virtual;
    novo->magia = BLOCO_MAGIA;
    novo->tamanho = total - sizeof(bloco_heap_t);
    novo->livre = 1;
    novo->proximo = NULL;

    if (!primeiro_bloco) {
        primeiro_bloco = novo;
    } else {
        bloco_heap_t *b = primeiro_bloco;
        while (b->proximo) b = b->proximo;
        b->proximo = novo;
    }

    heap_fim_virtual += total;
    heap_total_mapeado += total;
    heap_blocos++;
}

void heap_iniciar(void)
{
    primeiro_bloco = NULL;
    heap_fim_virtual = 0;
    heap_total_mapeado = 0;
    heap_blocos = 0;
    heap_expandir(EXPANSAO_PADRAO);
}

static void fundir_blocos(void)
{
    bloco_heap_t *b = primeiro_bloco;
    while (b && b->proximo) {
        if (b->livre && b->proximo->livre &&
            (u8 *)b + sizeof(bloco_heap_t) + b->tamanho == (u8 *)b->proximo) {
            b->tamanho += sizeof(bloco_heap_t) + b->proximo->tamanho;
            b->proximo = b->proximo->proximo;
            heap_blocos--;
        } else {
            b = b->proximo;
        }
    }
}

void *kmalloc(tamanho_t tamanho)
{
    if (!tamanho) return NULL;
    tamanho = (tamanho + 15) & ~15u;
    u32 flags = desabilitar_interrupcoes();

    for (int tentativa = 0; tentativa < 2; tentativa++) {
        bloco_heap_t *b = primeiro_bloco;
        while (b) {
            if (b->livre && b->tamanho >= tamanho) {
                u32 sobra = b->tamanho - tamanho;
                if (sobra >= sizeof(bloco_heap_t) + 16) {
                    bloco_heap_t *novo = (bloco_heap_t *)((u8 *)b +
                        sizeof(bloco_heap_t) + tamanho);
                    novo->magia = BLOCO_MAGIA;
                    novo->tamanho = sobra - sizeof(bloco_heap_t);
                    novo->livre = 1;
                    novo->proximo = b->proximo;
                    b->proximo = novo;
                    b->tamanho = tamanho;
                    heap_blocos++;
                }
                b->livre = 0;
                restaurar_flags(flags);
                return (void *)((u8 *)b + sizeof(bloco_heap_t));
            }
            b = b->proximo;
        }
        /* precisa crescer */
        if (tentativa == 0) heap_expandir(tamanho);
    }
    restaurar_flags(flags);
    return NULL;
}

void *kzalloc(tamanho_t tamanho)
{
    void *p = kmalloc(tamanho);
    if (p) memset(p, 0, tamanho);
    return p;
}

void kfree(void *ponteiro)
{
    if (!ponteiro) return;
    u32 flags = desabilitar_interrupcoes();
    bloco_heap_t *b = primeiro_bloco;
    u8 *alvo = (u8 *)ponteiro - sizeof(bloco_heap_t);
    while (b) {
        if ((u8 *)b == alvo && b->magia == BLOCO_MAGIA) {
            b->livre = 1;
            fundir_blocos();
            break;
        }
        b = b->proximo;
    }
    restaurar_flags(flags);
}

void *krealloc(void *ponteiro, tamanho_t tamanho)
{
    if (!ponteiro) return kmalloc(tamanho);
    if (!tamanho) { kfree(ponteiro); return NULL; }
    bloco_heap_t *b = (bloco_heap_t *)((u8 *)ponteiro - sizeof(bloco_heap_t));
    if (b->magia != BLOCO_MAGIA) return NULL;
    if (b->tamanho >= tamanho) return ponteiro;
    void *novo = kmalloc(tamanho);
    if (!novo) return NULL;
    memcpy(novo, ponteiro, b->tamanho);
    kfree(ponteiro);
    return novo;
}

static void contabilizar(u32 *total, u32 *livre, u32 *usado, u32 *blocos)
{
    u32 t = 0, l = 0;
    u32 n = 0;
    for (bloco_heap_t *b = primeiro_bloco; b; b = b->proximo) {
        n++;
        t += b->tamanho;
        if (b->livre) l += b->tamanho;
    }
    if (total) *total = t;
    if (livre) *livre = l;
    if (usado) *usado = t - l;
    if (blocos) *blocos = n;
}

u32 heap_total(void) { u32 t; contabilizar(&t, NULL, NULL, NULL); return t; }
u32 heap_livre(void) { u32 l; contabilizar(NULL, &l, NULL, NULL); return l; }
u32 heap_usado(void) { u32 u; contabilizar(NULL, NULL, &u, NULL); return u; }

void heap_estatisticas(u32 *total, u32 *livre, u32 *usado, u32 *blocos)
{
    contabilizar(total, livre, usado, blocos);
}
