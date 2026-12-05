/* Mailos Beta v0.1 - biblioteca de strings do nucleo */
#ifndef MAILOS_STRING_H
#define MAILOS_STRING_H

#include "tipos.h"

void *memset(void *destino, int valor, tamanho_t n);
void *memcpy(void *destino, const void *origem, tamanho_t n);
void *memmove(void *destino, const void *origem, tamanho_t n);
int   memcmp(const void *a, const void *b, tamanho_t n);
tamanho_t strlen(const char *s);
char *strcpy(char *destino, const char *origem);
char *strncpy(char *destino, const char *origem, tamanho_t n);
char *strcat(char *destino, const char *origem);
char *strncat(char *destino, const char *origem, tamanho_t n);
int   strcmp(const char *a, const char *b);
int   strncmp(const char *a, const char *b, tamanho_t n);
char *strchr(const char *s, int c);
char *strrchr(const char *s, int c);
char *strstr(const char *palheiro, const char *agulha);
char *strdup(const char *s);
int   strpara_numero(const char *s, u32 *resultado, u32 base);
void  numero_para_str(u32 valor, char *buf, u32 base, int largura, int zeros);
void  inteiro_para_str(int valor, char *buf);

#endif
