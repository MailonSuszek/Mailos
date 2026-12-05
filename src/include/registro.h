/* Mailos Beta v0.1 - registro central de eventos */
#ifndef MAILOS_REGISTRO_H
#define MAILOS_REGISTRO_H

#include "tipos.h"

#define REGISTRO_TEXTO 160

enum {
    LOG_INFO = 0,
    LOG_AVISO = 1,
    LOG_ERRO = 2,
    LOG_DEPURACAO = 3
};

void registro_iniciar(void);
void registro_escrever(int nivel, const char *formato, ...);
void registro_texto(int nivel, const char *texto);
u32  registro_total(void);
int  registro_obter(u32 sequencia, u32 *segundos, int *nivel, char *texto, u32 tamanho);
void registro_recentes(u32 quantidade);
void registro_espelhar(int ativo);
const char *registro_nivel_nome(int nivel);
void registro_limpar(void);

#endif
