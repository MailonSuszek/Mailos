/* Mailos Beta v0.1 - formatacao de texto */
#ifndef MAILOS_PRINTF_H
#define MAILOS_PRINTF_H

#include "tipos.h"
#include "stdarg.h"

int vsnprintf(char *destino, tamanho_t tamanho, const char *formato, va_list args);
int snprintf(char *destino, tamanho_t tamanho, const char *formato, ...);
int sprintf(char *destino, const char *formato, ...);
void console_printf(const char *formato, ...);

#endif
