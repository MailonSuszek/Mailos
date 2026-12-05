/* Mailos Beta v0.1 - PIT 8253/8254 a 100 Hz */
#include "timer.h"
#include "io.h"
#include "scheduler.h"

static volatile u32 ticks;
static volatile u32 segundos;

void timer_iniciar(void)
{
    u32 divisor = 1193182 / TIMER_FREQUENCIA;
    porta_escrever_b(0x43, 0x36);
    porta_escrever_b(0x40, (u8)(divisor & 0xFF));
    porta_escrever_b(0x40, (u8)((divisor >> 8) & 0xFF));
    ticks = 0;
    segundos = 0;
}

void timer_interrupcao(void)
{
    ticks++;
    if ((ticks % TIMER_FREQUENCIA) == 0) segundos++;
    scheduler_tick();
}

u32 timer_ticks(void) { return ticks; }
u32 timer_segundos(void) { return segundos; }
u64 timer_milissegundos(void) { return (u64)ticks * (1000 / TIMER_FREQUENCIA); }

void timer_esperar_ticks(u32 quantidade)
{
    u32 alvo = ticks + quantidade;
    while ((s32)(ticks - alvo) < 0) {
        __asm__ volatile("hlt");
    }
}
