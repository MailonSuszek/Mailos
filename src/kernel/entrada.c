/* Mailos Beta v0.1 - fila circular de entrada */
#include "entrada.h"
#include "io.h"

static volatile char fila[ENTRADA_TAMANHO];
static volatile u16 inicio;
static volatile u16 fim;
static volatile u16 quantidade;

void entrada_iniciar(void)
{
    inicio = 0;
    fim = 0;
    quantidade = 0;
}

void entrada_inserir(char c)
{
    if (quantidade >= ENTRADA_TAMANHO) return;
    fila[fim] = c;
    fim = (u16)((fim + 1) % ENTRADA_TAMANHO);
    quantidade++;
}

int entrada_disponivel(void)
{
    return quantidade > 0;
}

int entrada_ler(void)
{
    u32 flags = desabilitar_interrupcoes();
    int valor = -1;
    if (quantidade > 0) {
        valor = (u8)fila[inicio];
        inicio = (u16)((inicio + 1) % ENTRADA_TAMANHO);
        quantidade--;
    }
    restaurar_flags(flags);
    return valor;
}

void entrada_limpar(void)
{
    u32 flags = desabilitar_interrupcoes();
    inicio = 0;
    fim = 0;
    quantidade = 0;
    restaurar_flags(flags);
}
