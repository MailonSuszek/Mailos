/* Mailos Beta v0.1 - controlador de interrupcoes programavel 8259 */
#ifndef MAILOS_PIC_H
#define MAILOS_PIC_H

#include "tipos.h"

void pic_mascarar(u8 irq);
void pic_desmascarar(u8 irq);

#endif
