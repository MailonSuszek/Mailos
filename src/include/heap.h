/* Mailos Beta v0.1 - alocador de memoria do nucleo */
#ifndef MAILOS_HEAP_H
#define MAILOS_HEAP_H

#include "tipos.h"

void  heap_iniciar(void);
void *kmalloc(tamanho_t tamanho);
void *kzalloc(tamanho_t tamanho);
void *krealloc(void *ponteiro, tamanho_t tamanho);
void  kfree(void *ponteiro);

#endif
