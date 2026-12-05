/* Mailos Beta v0.1 - mutexes e semaforos */
#ifndef MAILOS_SINCRONIZACAO_H
#define MAILOS_SINCRONIZACAO_H

#include "tipos.h"
#include "scheduler.h"

typedef struct {
    char nome[24];
    int bloqueado;
    u32 dono;
    fila_espera_t espera;
} mutex_t;

typedef struct {
    char nome[24];
    int valor;
    u32 maximo;
    fila_espera_t espera;
} semaforo_t;

void mutex_iniciar(mutex_t *m, const char *nome);
void mutex_travar(mutex_t *m);
int  mutex_tentar(mutex_t *m);
void mutex_destravar(mutex_t *m);

void semaforo_iniciar(semaforo_t *s, const char *nome, int valor);
void semaforo_esperar(semaforo_t *s);
int  semaforo_tentar(semaforo_t *s);
void semaforo_postar(semaforo_t *s);

#endif
