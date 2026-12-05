/* Mailos Beta v0.1 - driver da serial 16550 (COM1) */
#include "serial.h"
#include "io.h"
#include "entrada.h"

#define SERIAL_DLL 0
#define SERIAL_IER 1
#define SERIAL_FCR 2
#define SERIAL_LCR 3
#define SERIAL_MCR 4
#define SERIAL_LSR 5
#define SERIAL_MSR 6
#define SERIAL_SCR 7

static int serial_ok = 0;

void serial_iniciar(void)
{
    porta_escrever_b(SERIAL_PORTA + SERIAL_IER, 0x00);
    porta_escrever_b(SERIAL_PORTA + SERIAL_LCR, 0x80); /* DLAB */
    porta_escrever_b(SERIAL_PORTA + SERIAL_DLL, 0x01); /* 115200 bps */
    porta_escrever_b(SERIAL_PORTA + SERIAL_IER, 0x00);
    porta_escrever_b(SERIAL_PORTA + SERIAL_LCR, 0x03); /* 8N1 */
    porta_escrever_b(SERIAL_PORTA + SERIAL_FCR, 0xC7); /* FIFO */
    porta_escrever_b(SERIAL_PORTA + SERIAL_MCR, 0x0B); /* DTR/RTS/OUT2 */
    porta_escrever_b(SERIAL_PORTA + SERIAL_SCR, 0xA5);

    serial_ok = (porta_ler_b(SERIAL_PORTA + SERIAL_SCR) == 0xA5);
}

int serial_pronta_para_transmitir(void)
{
    return (porta_ler_b(SERIAL_PORTA + SERIAL_LSR) & 0x20) != 0;
}

void serial_escrever_caractere(char c)
{
    if (!serial_ok) return;
    for (u32 tentativa = 0; tentativa < 100000; tentativa++) {
        if (serial_pronta_para_transmitir()) break;
    }
    porta_escrever_b(SERIAL_PORTA, (u8)c);
}

void serial_escrever(const char *texto)
{
    if (!texto) return;
    while (*texto) serial_escrever_caractere(*texto++);
}

void serial_escrever_bytes(const void *dados, u32 tamanho)
{
    const u8 *p = (const u8 *)dados;
    for (u32 i = 0; i < tamanho; i++) serial_escrever_caractere((char)p[i]);
}

int serial_recebeu(void)
{
    return (porta_ler_b(SERIAL_PORTA + SERIAL_LSR) & 0x01) != 0;
}

char serial_ler(void)
{
    while (!serial_recebeu()) cpu_relaxar();
    return (char)porta_ler_b(SERIAL_PORTA);
}

void serial_habilitar_interrupcao(void)
{
    porta_escrever_b(SERIAL_PORTA + SERIAL_IER, 0x01);
}

void serial_interrupcao(void)
{
    while (1) {
        u8 iir = porta_ler_b(SERIAL_PORTA + 2);
        if (iir & 0x01) break; /* nenhuma interrupcao pendente */
        while (porta_ler_b(SERIAL_PORTA + SERIAL_LSR) & 0x01) {
            char c = (char)porta_ler_b(SERIAL_PORTA);
            entrada_inserir(c);
        }
    }
}
