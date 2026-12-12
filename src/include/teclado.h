/* Mailos Beta v0.1 - teclado PS/2 */
#ifndef MAILOS_TECLADO_H
#define MAILOS_TECLADO_H

#include "tipos.h"

void teclado_iniciar(void);
void teclado_interrupcao(void);
/* IRQ1 fica mascarada ate o shell aparecer (a logo nao aceita teclado). */
void teclado_desabilitar(void);
void teclado_habilitar(void);
/* Injeta uma tecla como se viesse do teclado fisico (teclado virtual):
 * entra na fila de caracteres do shell e na fila de eventos das janelas. */
void teclado_injetar(u32 codigo, int caractere, u32 modificadores);

#endif
