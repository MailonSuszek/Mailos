/* Mailos Beta v0.1 - eventos de entrada (teclado + mouse)
 *
 * As interrupcoes do teclado e do mouse transformam os dados brutos em
 * eventos; os processos consomem pela chamada de sistema SYS_LER_EVENTO.
 * O layout de evento_entrada_t e compartilhado com o espaco de usuario
 * (bibliotecas/eventos.evt): nao mude a ordem dos campos.
 */
#ifndef MAILOS_EVENTOS_H
#define MAILOS_EVENTOS_H

#include "tipos.h"

#define EVENTOS_TAMANHO 128

/* tipos de evento */
#define EVENTO_TECLA_BAIXO  1
#define EVENTO_TECLA_CIMA   2
#define EVENTO_MOUSE_MOVER  3
#define EVENTO_MOUSE_BOTAO  4

/* modificadores do teclado */
#define EVENTO_MOD_SHIFT  (1u << 0)
#define EVENTO_MOD_CTRL   (1u << 1)
#define EVENTO_MOD_ALT    (1u << 2)
#define EVENTO_MOD_CAPS   (1u << 3)

/* botoes do mouse */
#define EVENTO_BOTAO_ESQ  (1u << 0)
#define EVENTO_BOTAO_DIR  (1u << 1)
#define EVENTO_BOTAO_MEIO (1u << 2)

/* codigos das teclas especiais (scancode com o prefixo estendido 0x100) */
#define EVENTO_CODIGO_ACIMA  0x148
#define EVENTO_CODIGO_ABAIXO 0x150
#define EVENTO_CODIGO_ESQ    0x14B
#define EVENTO_CODIGO_DIR    0x14D
#define EVENTO_CODIGO_HOME   0x147
#define EVENTO_CODIGO_FIM    0x14F
#define EVENTO_CODIGO_DEL    0x153

/* Um evento de entrada. */
typedef struct {
    u32 tipo;          /* EVENTO_... */
    u32 codigo;        /* scancode da tecla ou botoes do mouse que mudaram */
    int caractere;     /* ASCII traduzido (teclado); 0 se nao houver */
    int x;             /* mouse: posicao absoluta na tela */
    int y;
    int dx;            /* mouse: deslocamento desde o evento anterior */
    int dy;
    u32 modificadores; /* EVENTO_MOD_... */
    u32 botoes;        /* EVENTO_BOTAO_... pressionados */
    u32 ticks;         /* instante do evento (timer do nucleo) */
} evento_entrada_t;

/* contrato com o espaco de usuario (bibliotecas/eventos.evt) */
_Static_assert(sizeof(evento_entrada_t) == 40, "layout de evento_entrada_t mudou");

void eventos_iniciar(void);

/* Chamadas pelas interrupcoes (teclado/mouse). */
void eventos_tecla(int baixo, u32 codigo, int caractere, u32 modificadores);
void eventos_mouse_mover(int x, int y, int dx, int dy, u32 botoes);
void eventos_mouse_botao(u32 mudados, int x, int y, u32 botoes);

/* Copia ate maximo eventos da fila (0 = fila vazia). */
int eventos_ler(evento_entrada_t *destino, int maximo);

#endif
