/* Mailos Beta v0.1 - mouse PS/2 */
#ifndef MAILOS_MOUSE_H
#define MAILOS_MOUSE_H

#include "tipos.h"

void mouse_iniciar(void);
void mouse_interrupcao(void);
int  mouse_x(void);
int  mouse_y(void);
int  mouse_botoes(void);
int  mouse_presente(void);

#endif
