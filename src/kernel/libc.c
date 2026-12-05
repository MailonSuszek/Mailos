/* Mailos Beta v0.1 - biblioteca C minima do nucleo
 * Fornece alocacao dinamica apoiada no heap, conversoes, funcoes de
 * classificacao de caracteres e ordenacao generica.
 */
#include "libc.h"
#include "heap.h"
#include "string.h"














static void trocar_bytes(u8 *a, u8 *b, tamanho_t tamanho)
{
    while (tamanho--) {
        u8 temporario = *a;
        *a++ = *b;
        *b++ = temporario;
    }
}

void qsort(void *base, tamanho_t quantidade, tamanho_t tamanho,
           int (*comparar)(const void *, const void *))
{
    if (!base || !comparar || tamanho == 0) return;
    u8 *inicio = (u8 *)base;
    /* insercao: estavel e suficiente para os volumes tratados pelo nucleo */
    for (tamanho_t i = 1; i < quantidade; i++) {
        tamanho_t j = i;
        while (j > 0 && comparar(inicio + (j - 1) * tamanho,
                                 inicio + j * tamanho) > 0) {
            trocar_bytes(inicio + (j - 1) * tamanho,
                         inicio + j * tamanho, tamanho);
            j--;
        }
    }
}
