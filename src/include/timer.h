/* Mailos Beta v0.1 - temporizador programavel (PIT) */
#ifndef MAILOS_TIMER_H
#define MAILOS_TIMER_H

#include "tipos.h"

#define TIMER_FREQUENCIA 100

void timer_iniciar(void);
void timer_interrupcao(void);
u32  timer_ticks(void);
u32  timer_segundos(void);
u64  timer_milissegundos(void);
void timer_esperar_ticks(u32 ticks);

#endif
