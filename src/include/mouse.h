/* Mailos Beta v0.1 - mouse PS/2 */
#ifndef MAILOS_MOUSE_H
#define MAILOS_MOUSE_H

#include "tipos.h"

void mouse_iniciar(void);
void mouse_interrupcao(void);

/* Move o ponteiro por um delta e atualiza os botoes - usado tambem pelo
 * mouse USB (HID), que entrega relatorios prontos em vez de pacotes PS/2.
 * dx/dy seguem o relatorio HID (y positivo = para baixo). */
void mouse_relativo(int dx, int dy, u32 botoes);

/* 1 se o mouse/touchpad PS/2 foi inicializado. */
int mouse_presente(void);

#endif
