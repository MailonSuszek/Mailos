/* Mailos Beta v0.1 - relogio de tempo real CMOS */
#ifndef MAILOS_RELOGIO_H
#define MAILOS_RELOGIO_H

#include "tipos.h"

typedef struct {
    u8 segundo;
    u8 minuto;
    u8 hora;
    u8 dia;
    u8 mes;
    u16 ano;
    u8 dia_semana;
} data_hora_t;

void relogio_iniciar(void);
void relogio_ler(data_hora_t *saida);
void relogio_formatar(char *destino, u32 tamanho);
void relogio_formatar_data(char *destino, u32 tamanho);
void relogio_formatar_hora(char *destino, u32 tamanho);
const char *relogio_dia_semana(u8 dia);

#endif
