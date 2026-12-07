/* Mailos Beta v0.1 - fila circular de eventos de entrada
 *
 * O teclado e o mouse (interrupcoes) inserem eventos; os processos
 * consomem pela chamada de sistema SYS_LER_EVENTO. O layout do evento e
 * compartilhado com o espaco de usuario (bibliotecas/eventos.evt).
 */
#include "eventos.h"
#include "io.h"
#include "timer.h"

static volatile evento_entrada_t fila[EVENTOS_TAMANHO];
static volatile u16 inicio;
static volatile u16 fim;
static volatile u16 quantidade;

void eventos_iniciar(void)
{
    inicio = 0;
    fim = 0;
    quantidade = 0;
}

static void evento_inserir(u32 tipo, u32 codigo, int caractere,
                           int x, int y, int dx, int dy,
                           u32 modificadores, u32 botoes)
{
    u32 flags = desabilitar_interrupcoes();
    if (quantidade < EVENTOS_TAMANHO) {
        evento_entrada_t *evento = (evento_entrada_t *)&fila[fim];
        evento->tipo = tipo;
        evento->codigo = codigo;
        evento->caractere = caractere;
        evento->x = x;
        evento->y = y;
        evento->dx = dx;
        evento->dy = dy;
        evento->modificadores = modificadores;
        evento->botoes = botoes;
        evento->ticks = timer_ticks();
        fim = (u16)((fim + 1) % EVENTOS_TAMANHO);
        quantidade++;
    } else if (tipo == EVENTO_MOUSE_MOVER && quantidade > 0) {
        /* Fila cheia: se o ultimo evento tambem e movimento, substitui pela
         * posicao mais recente. O mouse usa coordenadas absolutas, entao o
         * cursor (e a janela arrastada) nunca fica preso numa posicao velha. */
        u16 anterior = (u16)((fim + EVENTOS_TAMANHO - 1) % EVENTOS_TAMANHO);
        evento_entrada_t *evento = (evento_entrada_t *)&fila[anterior];
        if (evento->tipo == EVENTO_MOUSE_MOVER) {
            evento->codigo = codigo;
            evento->caractere = caractere;
            evento->x = x;
            evento->y = y;
            evento->dx = dx;
            evento->dy = dy;
            evento->modificadores = modificadores;
            evento->botoes = botoes;
            evento->ticks = timer_ticks();
        }
    }
    restaurar_flags(flags);
}

void eventos_tecla(int baixo, u32 codigo, int caractere, u32 modificadores)
{
    evento_inserir(baixo ? EVENTO_TECLA_BAIXO : EVENTO_TECLA_CIMA,
                   codigo, caractere, 0, 0, 0, 0, modificadores, 0);
}

void eventos_mouse_mover(int x, int y, int dx, int dy, u32 botoes)
{
    evento_inserir(EVENTO_MOUSE_MOVER, 0, 0, x, y, dx, dy, 0, botoes);
}

void eventos_mouse_botao(u32 mudados, int x, int y, u32 botoes)
{
    evento_inserir(EVENTO_MOUSE_BOTAO, mudados, 0, x, y, 0, 0, 0, botoes);
}

void eventos_mouse_roda(int delta, int x, int y)
{
    evento_inserir(EVENTO_MOUSE_RODA, 0, 0, x, y, 0, delta, 0, 0);
}

int eventos_ler(evento_entrada_t *destino, int maximo)
{
    int n = 0;
    u32 flags;
    if (!destino || maximo <= 0) return 0;
    flags = desabilitar_interrupcoes();
    while (n < maximo && quantidade > 0) {
        destino[n++] = *(const evento_entrada_t *)&fila[inicio];
        inicio = (u16)((inicio + 1) % EVENTOS_TAMANHO);
        quantidade--;
    }
    restaurar_flags(flags);
    return n;
}
