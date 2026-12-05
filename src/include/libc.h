/* Mailos Beta v0.1 - biblioteca C do nucleo */
#ifndef MAILOS_LIBC_H
#define MAILOS_LIBC_H

#include "tipos.h"
#include "stddef.h"

void *malloc(tamanho_t tamanho);
void *calloc(tamanho_t quantidade, tamanho_t tamanho_elemento);
void *realloc(void *ponteiro, tamanho_t tamanho);
void  free(void *ponteiro);

int   atoi(const char *texto);
long  atol(const char *texto);
int   abs(int valor);
int   min(int a, int b);
int   max(int a, int b);

void  srand(u32 semente);
int   rand(void);
u32   aleatorio(u32 limite);

int   isdigit(int c);
int   isalpha(int c);
int   isalnum(int c);
int   isspace(int c);
int   isxdigit(int c);
int   toupper(int c);
int   tolower(int c);

void  qsort(void *base, tamanho_t quantidade, tamanho_t tamanho,
            int (*comparar)(const void *, const void *));

#endif
