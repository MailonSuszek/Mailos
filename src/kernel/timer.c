/* Mailos Beta v0.1 - PIT 8253/8254 a 100 Hz */
#include "timer.h"
#include "io.h"
#include "scheduler.h"
#include "usuario.h"
#include "rede.h"
#include "usb.h"

static volatile u32 ticks;
static volatile u32 segundos;

void (*timer_gancho_espera)(void);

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
    usuario_tick();
    /* O driver e1000 e por polling: sem o daemon de rede (o escalonador
     * nao esta ativo nesta construcao), os pacotes sao processados aqui,
     * no contexto da IRQ do timer, a cada 2 ticks (20 ms em 100 Hz).
     * rede_processar() tem guarda contra reentrada. */
    if ((ticks & 1u) == 0 && rede_presente()) rede_processar();
    usb_processar();
}

u32 timer_ticks(void) { return ticks; }
u32 timer_segundos(void) { return segundos; }

void timer_esperar_ticks(u32 quantidade)
{
    u32 alvo = ticks + quantidade;
    while ((s32)(ticks - alvo) < 0) {
        /* sti antes do hlt: quem chama a partir de uma syscall roda com
         * as interrupcoes desligadas (a stub de int 0x80 faz cli), e um
         * hlt com IF=0 nunca acordaria. O sti so vale apos o hlt, entao
         * nao ha janela perdida entre a checagem e a parada. */
        __asm__ volatile("sti; hlt");
        if (timer_gancho_espera) timer_gancho_espera();
    }
}
