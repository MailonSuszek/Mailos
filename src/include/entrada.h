/* Mailos Beta v0.1 - fila unificada de entrada (teclado + serial) */
#ifndef MAILOS_ENTRADA_H
#define MAILOS_ENTRADA_H

#include "tipos.h"

#define ENTRADA_TAMANHO 512

void entrada_iniciar(void);
void entrada_inserir(char c);
int  entrada_disponivel(void);
int  entrada_ler(void);
void entrada_limpar(void);

/* teclas especiais entregues como bytes acima de 0x7F */
#define TECLA_ACIMA  0x90
#define TECLA_ABAIXO 0x91
#define TECLA_ESQ    0x92
#define TECLA_DIR    0x93
#define TECLA_HOME   0x94
#define TECLA_FIM    0x95
#define TECLA_DEL    0x7F

#endif
