/* Mailos Beta v0.1 - comunicacao entre tarefas */
#ifndef MAILOS_IPC_H
#define MAILOS_IPC_H

#include "tipos.h"

#define IPC_MAX_FILAS 16
#define IPC_MAX_MENSAGENS 16
#define IPC_TAMANHO_DADOS 64

typedef struct {
    u32 remetente;
    u32 tipo;
    u32 tamanho;
    u8 dados[IPC_TAMANHO_DADOS];
} mensagem_ipc_t;

void ipc_iniciar(void);
int  ipc_criar_fila(const char *nome);
int  ipc_fechar_fila(int identificador);
int  ipc_enviar(int identificador, u32 tipo, const void *dados, u32 tamanho, int bloquear);
int  ipc_receber(int identificador, mensagem_ipc_t *mensagem, int bloquear);
int  ipc_filas(void);
const char *ipc_nome(int identificador);
u32  ipc_mensagens(int identificador);
void ipc_listar(void);

#endif
