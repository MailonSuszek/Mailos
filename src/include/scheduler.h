/* Mailos Beta v0.1 - escalonador de tarefas de nucleo */
#ifndef MAILOS_SCHEDULER_H
#define MAILOS_SCHEDULER_H

#include "tipos.h"
#include "mailos_abi.h"

#define MAX_TAREFAS 32
#define PILHA_TAREFA (16 * 1024)
#define NOME_TAREFA 32

typedef enum {
    TAREFA_LIVRE = 0,
    TAREFA_PRONTA,
    TAREFA_EXECUTANDO,
    TAREFA_BLOQUEADA,
    TAREFA_DORMINDO,
    TAREFA_MORTA
} estado_tarefa_t;

typedef struct tarefa tarefa_t;

typedef struct fila_espera {
    tarefa_t *inicio;
    tarefa_t *fim;
} fila_espera_t;

void scheduler_inicializar(void);
void scheduler_tick(void);
void scheduler_preemptir(void);
void scheduler_ceder(void);
void scheduler_dormir(u32 ticks);
int  scheduler_pid_atual(void);
tarefa_t *scheduler_tarefa_atual(void);
void scheduler_encerrar_atual(void);

/* Preenche a lista das tarefas ativas (somente leitura) para o espaco de
 * usuario - usado por SYS_LISTAR_TAREFAS/Gerenciador de Tarefas.
 * Retorno: quantidade preenchida (<= maximo). */
int scheduler_listar_tarefas(info_tarefa_t *saida, int maximo);

tarefa_t *tarefa_criar(const char *nome, void (*entrada)(void *), void *argumento);
void tarefa_executar_inicial(void);

/* filas de espera usadas pelo escalonador e pelo IPC */
void fila_iniciar(fila_espera_t *fila);
void fila_adicionar(fila_espera_t *fila, tarefa_t *tarefa);
tarefa_t *fila_retirar(fila_espera_t *fila);
void fila_bloquear_atual(fila_espera_t *fila);
void fila_acordar_um(fila_espera_t *fila);

#endif
