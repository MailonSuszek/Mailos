/* Mailos Beta v0.1 - operacoes demoradas (download/instalacao)
 *
 * O pedido do app (SYS_OPERACAO_INICIAR) vira uma tarefa de nucleo que faz o
 * trabalho bloqueante (GitHub + VFS) enquanto o app continua rodando e
 * desenhando a barra de progresso. O progresso vem dos ganchos chamados pelo
 * HTTP (bytes baixados) e pelo VFS (entradas instaladas).
 */
#ifndef MAILOS_OPERACAO_H
#define MAILOS_OPERACAO_H

#include "tipos.h"
#include "mailos_abi.h"

/* syscall.c: pedido do app */
int  operacao_iniciar(int tipo, const char *nome, u32 tamanho_esperado);
void operacao_passo(void);
void operacao_estado(operacao_status_t *saida);
int  operacao_lista(pacote_atualizacao_t *saida, u32 maximo);

/* ganchos de progresso (http.c e vfs.c) */
void operacao_progresso(u32 feitos, u32 total, int fase);
void operacao_progresso_habilitar(int ativo);

#endif
