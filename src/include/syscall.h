/* Mailos Beta v0.1 - chamadas de sistema */
#ifndef MAILOS_SYSCALL_H
#define MAILOS_SYSCALL_H

#include "tipos.h"
#include "idt.h"

enum {
    SYS_SAIR = 0,
    SYS_ESCREVER = 1,
    SYS_LER = 2,
    SYS_CEDER = 3,
    SYS_OBTER_PID = 4,
    SYS_DORMIR = 5,
    SYS_ABRIR = 6,
    SYS_FECHAR = 7,
    SYS_LER_ARQUIVO = 8,
    SYS_ESCREVER_ARQUIVO = 9,
    SYS_OBTER_TEMPO = 10,
    SYS_MEMORIA = 11,
    SYS_TAREFA_ATUAL = 12,
    SYS_LER_TECLA = 13,
    SYS_ALOCAR = 14,
    SYS_LIBERAR = 15,
    SYS_CRIAR_ARQUIVO = 16,
    SYS_REMOVER_ARQUIVO = 17,
    SYS_DESLIGAR = 18,
    SYS_REINICIAR = 19,
    SYS_ESTAT = 20,
    SYS_MUDAR_DIRETORIO = 21,
    SYS_IPC_CRIAR = 22,
    SYS_IPC_ENVIAR = 23,
    SYS_IPC_RECEBER = 24,
    SYS_HORA_TEXTO = 25,
    SYS_LIMPAR = 26,
    SYS_YIELD = SYS_CEDER
};

void syscall_despachar(registros_t *registros);
int  syscall_escrever(const char *texto);
int  syscall_chamar(u32 numero, u32 a1, u32 a2, u32 a3);

#endif
