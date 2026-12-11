/* Mailos Beta v0.1 - temporizador programavel (PIT) */
#ifndef MAILOS_TIMER_H
#define MAILOS_TIMER_H

#include "tipos.h"

#define TIMER_FREQUENCIA 100

void timer_iniciar(void);
void timer_interrupcao(void);
u32  timer_ticks(void);
u32  timer_segundos(void);
void timer_esperar_ticks(u32 ticks);

/* Gancho opcional chamado a cada tick esperado (a corrotina de operacoes
 * usa para devolver a CPU ao app enquanto espera rede/disco). */
extern void (*timer_gancho_espera)(void);

#endif
