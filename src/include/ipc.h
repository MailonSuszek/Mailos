/* Mailos Beta v0.1 - comunicacao entre tarefas */
#ifndef MAILOS_IPC_H
#define MAILOS_IPC_H

#include "tipos.h"
#include "mailos_abi.h"

#define IPC_MAX_FILAS 16
#define IPC_MAX_MENSAGENS 16

void ipc_iniciar(void);
int  ipc_criar_fila(const char *nome);
int  ipc_enviar(int identificador, u32 tipo, const void *dados, u32 tamanho, int bloquear);
int  ipc_receber(int identificador, mensagem_ipc_t *mensagem, int bloquear);

#endif
