/* Mailos Beta v0.1 - dispositivo de bloco e cache de buffers */
#include "disco.h"
#include "string.h"
#include "console.h"
#include "printf.h"
#include "io.h"

static dispositivo_bloco_t *dispositivos[MAX_DISPOSITIVOS_BLOCO];
static u32 total_dispositivos;

void disco_iniciar(void)
{
    total_dispositivos = 0;
    for (u32 i = 0; i < MAX_DISPOSITIVOS_BLOCO; i++) dispositivos[i] = NULL;
}

int disco_registrar(dispositivo_bloco_t *dispositivo)
{
    if (!dispositivo || total_dispositivos >= MAX_DISPOSITIVOS_BLOCO) return 0;
    dispositivo->tamanho_setor = TAMANHO_SETOR;
    dispositivos[total_dispositivos++] = dispositivo;
    return 1;
}

u32 disco_total(void) { return total_dispositivos; }

dispositivo_bloco_t *disco_obter(u32 indice)
{
    return indice < total_dispositivos ? dispositivos[indice] : NULL;
}

dispositivo_bloco_t *disco_principal(void)
{
    for (u32 i = 0; i < total_dispositivos; i++) {
        if (dispositivos[i] && dispositivos[i]->presente && !dispositivos[i]->somente_leitura) {
            return dispositivos[i];
        }
    }
    return total_dispositivos ? dispositivos[0] : NULL;
}

dispositivo_bloco_t *disco_por_nome(const char *nome)
{
    if (!nome) return NULL;
    for (u32 i = 0; i < total_dispositivos; i++) {
        if (dispositivos[i] && strcmp(dispositivos[i]->nome, nome) == 0) return dispositivos[i];
    }
    return NULL;
}

int disco_ler(dispositivo_bloco_t *dispositivo, u32 lba, u32 quantidade, void *destino)
{
    if (!dispositivo || !dispositivo->ler || !dispositivo->presente) return 0;
    if (lba + quantidade > dispositivo->setores) return 0;
    return dispositivo->ler(dispositivo, lba, quantidade, destino);
}

int disco_escrever(dispositivo_bloco_t *dispositivo, u32 lba, u32 quantidade, const void *origem)
{
    if (!dispositivo || !dispositivo->escrever || !dispositivo->presente) return 0;
    if (dispositivo->somente_leitura) return 0;
    if (lba + quantidade > dispositivo->setores) return 0;
    return dispositivo->escrever(dispositivo, lba, quantidade, origem);
}

void disco_listar(void)
{
    console_printf("Dispositivos de bloco: %u\n", total_dispositivos);
    for (u32 i = 0; i < total_dispositivos; i++) {
        dispositivo_bloco_t *d = dispositivos[i];
        if (!d) continue;
        console_printf("  %s  %u setores (%u KB)  %s\n",
                       d->nome, d->setores, d->setores / 2, d->modelo);
    }
}

/* ------------------------------------------------------------------ */
/* cache de buffers: 64 quadros com mapeamento direto                  */
/* ------------------------------------------------------------------ */

#define QUADROS_CACHE 64

typedef struct {
    dispositivo_bloco_t *dispositivo;
    u32 lba;
    u8 dados[TAMANHO_SETOR];
    int valido;
    int sujo;
    u32 uso;
} quadro_cache_t;

static quadro_cache_t cache[QUADROS_CACHE];
static u32 relogio_cache;
static u32 acertos_cache;
static u32 erros_cache;

void cache_iniciar(void)
{
    memset(cache, 0, sizeof(cache));
    relogio_cache = 0;
    acertos_cache = 0;
    erros_cache = 0;
}

static quadro_cache_t *localizar(dispositivo_bloco_t *d, u32 lba, int *acerto)
{
    u32 base = (lba ^ ((u32)d >> 4)) % QUADROS_CACHE;
    for (u32 i = 0; i < QUADROS_CACHE; i++) {
        quadro_cache_t *q = &cache[(base + i) % QUADROS_CACHE];
        if (q->valido && q->dispositivo == d && q->lba == lba) {
            q->uso = ++relogio_cache;
            *acerto = 1;
            return q;
        }
    }
    /* procura um quadro livre, depois o menos usado */
    quadro_cache_t *vitima = NULL;
    for (u32 i = 0; i < QUADROS_CACHE; i++) {
        quadro_cache_t *q = &cache[i];
        if (!q->valido) { vitima = q; break; }
    }
    if (!vitima) {
        vitima = &cache[0];
        for (u32 i = 1; i < QUADROS_CACHE; i++) {
            if (cache[i].uso < vitima->uso) vitima = &cache[i];
        }
    }
    if (vitima->valido && vitima->sujo && vitima->dispositivo) {
        disco_escrever(vitima->dispositivo, vitima->lba, 1, vitima->dados);
    }
    vitima->dispositivo = d;
    vitima->lba = lba;
    vitima->valido = 0;
    vitima->sujo = 0;
    *acerto = 0;
    return vitima;
}

int cache_ler(dispositivo_bloco_t *dispositivo, u32 lba, void *destino)
{
    if (!dispositivo || !destino) return 0;
    u32 flags = desabilitar_interrupcoes();
    int acerto = 0;
    quadro_cache_t *q = localizar(dispositivo, lba, &acerto);
    if (!acerto) {
        if (!disco_ler(dispositivo, lba, 1, q->dados)) {
            restaurar_flags(flags);
            return 0;
        }
        q->valido = 1;
        erros_cache++;
    } else {
        acertos_cache++;
    }
    q->uso = ++relogio_cache;
    memcpy(destino, q->dados, TAMANHO_SETOR);
    restaurar_flags(flags);
    return 1;
}

int cache_escrever(dispositivo_bloco_t *dispositivo, u32 lba, const void *origem)
{
    if (!dispositivo || !origem) return 0;
    u32 flags = desabilitar_interrupcoes();
    int acerto = 0;
    quadro_cache_t *q = localizar(dispositivo, lba, &acerto);
    if (!acerto && !disco_ler(dispositivo, lba, 1, q->dados)) {
        /* permite criar um setor novo mesmo sem leitura previa */
        memset(q->dados, 0, TAMANHO_SETOR);
    }
    memcpy(q->dados, origem, TAMANHO_SETOR);
    q->valido = 1;
    q->sujo = 1;
    q->uso = ++relogio_cache;
    if (acerto) acertos_cache++;
    else erros_cache++;
    restaurar_flags(flags);
    return 1;
}

void cache_sincronizar(void)
{
    u32 flags = desabilitar_interrupcoes();
    for (u32 i = 0; i < QUADROS_CACHE; i++) {
        quadro_cache_t *q = &cache[i];
        if (q->valido && q->sujo && q->dispositivo) {
            disco_escrever(q->dispositivo, q->lba, 1, q->dados);
            q->sujo = 0;
        }
    }
    restaurar_flags(flags);
}

void cache_invalidar(dispositivo_bloco_t *dispositivo)
{
    u32 flags = desabilitar_interrupcoes();
    for (u32 i = 0; i < QUADROS_CACHE; i++) {
        if (cache[i].dispositivo == dispositivo) {
            cache[i].valido = 0;
            cache[i].sujo = 0;
        }
    }
    restaurar_flags(flags);
}

void cache_estatisticas(u32 *acertos, u32 *erros, u32 *sujos)
{
    if (acertos) *acertos = acertos_cache;
    if (erros) *erros = erros_cache;
    u32 s = 0;
    for (u32 i = 0; i < QUADROS_CACHE; i++) if (cache[i].sujo) s++;
    if (sujos) *sujos = s;
}
