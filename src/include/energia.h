/* Mailos Beta v0.1 - gerenciamento de energia ACPI */
#ifndef MAILOS_ENERGIA_H
#define MAILOS_ENERGIA_H

#include "tipos.h"

void energia_iniciar(void);
int  energia_acpi_presente(void);
void energia_desligar(void);
void energia_reiniciar(void);
void energia_listar(void);

#endif
