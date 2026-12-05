/* Mailos Beta v0.1 - biblioteca C minima do nucleo
 * Fornece alocacao dinamica apoiada no heap, conversoes, funcoes de
 * classificacao de caracteres e ordenacao generica.
 */
#include "libc.h"
#include "heap.h"
#include "string.h"

void *malloc(tamanho_t tamanho)
{
    return kmalloc(tamanho);
}

void *calloc(tamanho_t quantidade, tamanho_t tamanho_elemento)
{
    tamanho_t total = quantidade * tamanho_elemento;
    void *memoria = kmalloc(total);
    if (memoria) memset(memoria, 0, total);
    return memoria;
}

void *realloc(void *ponteiro, tamanho_t tamanho)
{
    return krealloc(ponteiro, tamanho);
}

void free(void *ponteiro)
{
    kfree(ponteiro);
}

int atoi(const char *texto)
{
    if (!texto) return 0;
    while (isspace((u8)*texto)) texto++;
    int sinal = 1;
    if (*texto == '-' || *texto == '+') {
        if (*texto == '-') sinal = -1;
        texto++;
    }
    int valor = 0;
    while (*texto >= '0' && *texto <= '9') {
        valor = valor * 10 + (*texto - '0');
        texto++;
    }
    return valor * sinal;
}

long atol(const char *texto)
{
    if (!texto) return 0;
    while (isspace((u8)*texto)) texto++;
    int sinal = 1;
    if (*texto == '-' || *texto == '+') {
        if (*texto == '-') sinal = -1;
        texto++;
    }
    long valor = 0;
    while (*texto >= '0' && *texto <= '9') {
        valor = valor * 10 + (*texto - '0');
        texto++;
    }
    return valor * sinal;
}

int abs(int valor)
{
    return valor < 0 ? -valor : valor;
}

int min(int a, int b) { return a < b ? a : b; }
int max(int a, int b) { return a > b ? a : b; }

static u32 semente_aleatoria = 0x4D41494Cu;

void srand(u32 semente)
{
    semente_aleatoria = semente ? semente : 1;
}

u32 aleatorio(u32 limite)
{
    semente_aleatoria = semente_aleatoria * 1103515245u + 12345u;
    if (!limite) return semente_aleatoria;
    return (semente_aleatoria >> 16) % limite;
}

int rand(void)
{
    return (int)(aleatorio(0x7FFFFFFFu));
}

int isdigit(int c) { return c >= '0' && c <= '9'; }
int isalpha(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
int isalnum(int c) { return isdigit(c) || isalpha(c); }
int isspace(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }
int isxdigit(int c)
{
    return isdigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
int toupper(int c) { return (c >= 'a' && c <= 'z') ? c - ('a' - 'A') : c; }
int tolower(int c) { return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c; }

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
