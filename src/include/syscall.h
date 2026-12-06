/* Mailos Beta v0.1 - chamadas de sistema */
#ifndef MAILOS_SYSCALL_H
#define MAILOS_SYSCALL_H

#include "tipos.h"
#include "idt.h"
#include "mailos_abi.h"

/* Os numeros SYS_* e as estruturas compartilhadas com o espaco de usuario
 * ficam em mailos_abi.h; este cabecalho expoe apenas a porta do nucleo. */
void syscall_despachar(registros_t *registros);

#endif
