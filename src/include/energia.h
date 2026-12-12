/* Mailos Beta v0.1 - gerenciamento de energia ACPI */
#ifndef MAILOS_ENERGIA_H
#define MAILOS_ENERGIA_H

#include "tipos.h"

void energia_iniciar(void);
void energia_desligar(void);
void energia_reiniciar(void);
void energia_solicitar(int acao);
int  energia_pendente_acao(void);
void energia_executar(int acao);

#endif
