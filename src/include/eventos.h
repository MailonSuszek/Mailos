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
#include "mailos_abi.h"

#define EVENTOS_TAMANHO 128

/* O layout de evento_entrada_t e os codigos EVENTO_* sao compartilhados
 * com o espaco de usuario (mailos_abi.h). */
void eventos_iniciar(void);

/* Chamadas pelas interrupcoes (teclado/mouse). */
void eventos_tecla(int baixo, u32 codigo, int caractere, u32 modificadores);
void eventos_mouse_mover(int x, int y, int dx, int dy, u32 botoes);
void eventos_mouse_botao(u32 mudados, int x, int y, u32 botoes);
void eventos_mouse_roda(int delta, int x, int y);

/* Copia ate maximo eventos da fila (0 = fila vazia). */
int eventos_ler(evento_entrada_t *destino, int maximo);

#endif
