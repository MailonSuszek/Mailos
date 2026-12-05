/* Mailos Beta v0.1 - porta serial COM1 */
#ifndef MAILOS_SERIAL_H
#define MAILOS_SERIAL_H

#include "tipos.h"

#define SERIAL_PORTA 0x3F8

void serial_iniciar(void);
void serial_escrever_caractere(char c);
void serial_escrever(const char *texto);
void serial_escrever_bytes(const void *dados, u32 tamanho);
int  serial_recebeu(void);
char serial_ler(void);
void serial_habilitar_interrupcao(void);
void serial_interrupcao(void);
int  serial_pronta_para_transmitir(void);

#endif
