/* Mailos Beta v0.1 - daemons do sistema */
#ifndef MAILOS_DAEMONS_H
#define MAILOS_DAEMONS_H

#include "tipos.h"

void daemons_iniciar(void);
void daemons_listar(void);
void daemon_hora_atual(char *destino, u32 tamanho);
u32  daemon_ticks_executados(void);

#endif
