/* Mailos Beta v0.1 - teclado PS/2 */
#ifndef MAILOS_TECLADO_H
#define MAILOS_TECLADO_H

#include "tipos.h"

void teclado_iniciar(void);
void teclado_interrupcao(void);
int  teclado_shift(void);
int  teclado_ctrl(void);
int  teclado_caps(void);

#endif
