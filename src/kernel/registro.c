/* Mailos Beta v0.1 - buffer circular de registro com espelho opcional */
#include "registro.h"
#include "printf.h"
#include "string.h"
#include "console.h"
#include "timer.h"
#include "io.h"
#include "stdarg.h"

#define REGISTRO_MAX 64

typedef struct {
    u32 sequencia;
    u32 segundos;
    int nivel;
    char texto[REGISTRO_TEXTO];
} entrada_registro_t;

static entrada_registro_t entradas[REGISTRO_MAX];
static u32 ultima_sequencia;
static int espelhar = 1;

static const char *nomes_nivel[] = { "INFO", "AVISO", "ERRO", "DEPURACAO" };

const char *registro_nivel_nome(int nivel)
{
    if (nivel < 0 || nivel > 3) return "?";
    return nomes_nivel[nivel];
}

void registro_iniciar(void)
{
    memset(entradas, 0, sizeof(entradas));
    ultima_sequencia = 0;
    espelhar = 1;
}

void registro_espelhar(int ativo)
{
    espelhar = ativo;
}

void registro_texto(int nivel, const char *texto)
{
    if (!texto) return;
    u32 flags = desabilitar_interrupcoes();
    ultima_sequencia++;
    entrada_registro_t *e = &entradas[(ultima_sequencia - 1) % REGISTRO_MAX];
    e->sequencia = ultima_sequencia;
    e->segundos = timer_segundos();
    e->nivel = nivel;
    strncpy(e->texto, texto, REGISTRO_TEXTO - 1);
    e->texto[REGISTRO_TEXTO - 1] = 0;
    restaurar_flags(flags);

    if (espelhar) {
        u8 antiga = console_cor_atual();
        console_cor(nivel == LOG_ERRO ? COR_ERRO :
                    nivel == LOG_AVISO ? COR_ALERTA :
                    nivel == LOG_DEPURACAO ? COR_CINZA_ESCURO : COR_CIANO_CLARO);
        console_printf("[%s] %s\n", registro_nivel_nome(nivel), texto);
        console_cor(antiga);
    }
}

void registro_escrever(int nivel, const char *formato, ...)
{
    char texto[REGISTRO_TEXTO];
    va_list args;
    va_start(args, formato);
    vsnprintf(texto, sizeof(texto), formato, args);
    va_end(args);
    registro_texto(nivel, texto);
}

u32 registro_total(void) { return ultima_sequencia; }

int registro_obter(u32 sequencia, u32 *segundos, int *nivel, char *texto, u32 tamanho)
{
    if (sequencia == 0 || sequencia > ultima_sequencia) return 0;
    if (ultima_sequencia - sequencia >= REGISTRO_MAX) return 0;
    entrada_registro_t *e = &entradas[(sequencia - 1) % REGISTRO_MAX];
    if (segundos) *segundos = e->segundos;
    if (nivel) *nivel = e->nivel;
    if (texto && tamanho) {
        strncpy(texto, e->texto, tamanho - 1);
        texto[tamanho - 1] = 0;
    }
    return 1;
}

void registro_recentes(u32 quantidade)
{
    if (!quantidade) quantidade = 10;
    if (quantidade > REGISTRO_MAX) quantidade = REGISTRO_MAX;
    u32 inicio = ultima_sequencia > quantidade ? ultima_sequencia - quantidade + 1 : 1;
    console_printf("Ultimos %u eventos do registro:\n", quantidade);
    for (u32 s = inicio; s <= ultima_sequencia; s++) {
        u32 segundos;
        int nivel;
        char texto[REGISTRO_TEXTO];
        if (!registro_obter(s, &segundos, &nivel, texto, sizeof(texto))) continue;
        console_printf("  [%5u s] [%-8s] %s\n", segundos, registro_nivel_nome(nivel), texto);
    }
}

void registro_limpar(void)
{
    u32 flags = desabilitar_interrupcoes();
    ultima_sequencia = 0;
    memset(entradas, 0, sizeof(entradas));
    restaurar_flags(flags);
}
