/* Mailos Beta v0.1 - escalonador de tarefas de nucleo */
#ifndef MAILOS_SCHEDULER_H
#define MAILOS_SCHEDULER_H

#include "tipos.h"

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

typedef struct {
    u32 pid;
    char nome[NOME_TAREFA];
    const char *estado;
    u32 ticks;
    u32 prioridade;
    int ocioso;
} info_tarefa_t;

void scheduler_inicializar(void);
void scheduler_iniciar(void);
void scheduler_tick(void);
void scheduler_preemptir(void);
void scheduler_ceder(void);
void scheduler_dormir(u32 ticks);
int  scheduler_pid_atual(void);
const char *scheduler_nome_atual(void);
tarefa_t *scheduler_tarefa_atual(void);
void scheduler_encerrar_atual(void);
int  scheduler_encerrar(u32 pid);

tarefa_t *tarefa_criar(const char *nome, void (*entrada)(void *), void *argumento);
void tarefa_executar_inicial(void);
u32 scheduler_total_tarefas(void);
int scheduler_obter_info(u32 indice, info_tarefa_t *info);
estado_tarefa_t scheduler_estado(u32 pid);
const char *scheduler_estado_nome(estado_tarefa_t estado);
u32 scheduler_ticks_totais(void);
tarefa_t *scheduler_por_pid(u32 pid);

/* filas de espera usadas por mutexes, semaforos e IPC */
void fila_iniciar(fila_espera_t *fila);
void fila_adicionar(fila_espera_t *fila, tarefa_t *tarefa);
tarefa_t *fila_retirar(fila_espera_t *fila);
void fila_bloquear_atual(fila_espera_t *fila);
void fila_acordar_um(fila_espera_t *fila);
void fila_acordar_todos(fila_espera_t *fila);
int  fila_vazia(const fila_espera_t *fila);

#endif
