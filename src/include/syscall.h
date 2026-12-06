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
    SYS_LISTAR_DISCOS = 27,
    SYS_FORMATAR_DISCO = 28,
    SYS_INSTALAR_SISTEMA = 29,
    SYS_DISCO_ULTRA_MONTADO = 30,
    SYS_REDE_INFO = 31,
    SYS_LISTAR_ATUALIZACOES = 32,
    SYS_APLICAR_ATUALIZACAO = 33,
    SYS_SOBRE = 34,
    SYS_GITHUB_BAIXAR_ATUALIZACAO = 35,
    SYS_GITHUB_LISTAR_ATUALIZACOES = 36,
    SYS_VIDEO_INFO = 37,
    SYS_VIDEO_ATUALIZAR = 38,
    SYS_LER_EVENTO = 39,
    SYS_VIDEO_CAPTURAR = 40,
    SYS_IPC_ENVIAR_MENSAGEM = 41,
    SYS_YIELD = SYS_CEDER
};

/* Dados do sistema para o comando "sobre" do shell (SYS_SOBRE). */
typedef struct {
    char versao[16];             /* versao do Mailos, ex.: "0.1" */
    char construcao[16];         /* construcao atual, ex.: "0.15.2026" */
    char ultima_atualizacao[64]; /* pacote aplicado; vazio = nunca atualizado */
    u32 origem;                  /* 1=iniciado pela ISO, 2=iniciado pelo disco */
} info_sistema_t;

void syscall_despachar(registros_t *registros);

#endif
