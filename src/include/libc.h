/* Mailos Beta v0.1 - biblioteca C do nucleo */
#ifndef MAILOS_LIBC_H
#define MAILOS_LIBC_H

#include "tipos.h"
#include "stddef.h"





void  qsort(void *base, tamanho_t quantidade, tamanho_t tamanho,
            int (*comparar)(const void *, const void *));

#endif
