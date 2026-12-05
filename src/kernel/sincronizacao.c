/* Mailos Beta v0.1 - primitivas de sincronizacao bloqueantes */
#include "sincronizacao.h"
#include "string.h"
#include "io.h"

void mutex_iniciar(mutex_t *m, const char *nome)
{
    if (!m) return;
    memset(m, 0, sizeof(*m));
    if (nome) strncpy(m->nome, nome, sizeof(m->nome) - 1);
    fila_iniciar(&m->espera);
}

void mutex_travar(mutex_t *m)
{
    if (!m) return;
    for (;;) {
        u32 flags = desabilitar_interrupcoes();
        if (!m->bloqueado) {
            m->bloqueado = 1;
            m->dono = (u32)scheduler_pid_atual();
            restaurar_flags(flags);
            return;
        }
        if (scheduler_tarefa_atual()) {
            fila_bloquear_atual(&m->espera);
        }
        restaurar_flags(flags);
    }
}

int mutex_tentar(mutex_t *m)
{
    if (!m) return 0;
    u32 flags = desabilitar_interrupcoes();
    int ok = 0;
    if (!m->bloqueado) {
        m->bloqueado = 1;
        m->dono = (u32)scheduler_pid_atual();
        ok = 1;
    }
    restaurar_flags(flags);
    return ok;
}

void mutex_destravar(mutex_t *m)
{
    if (!m) return;
    u32 flags = desabilitar_interrupcoes();
    m->bloqueado = 0;
    m->dono = 0;
    fila_acordar_um(&m->espera);
    restaurar_flags(flags);
}

void semaforo_iniciar(semaforo_t *s, const char *nome, int valor)
{
    if (!s) return;
    memset(s, 0, sizeof(*s));
    if (nome) strncpy(s->nome, nome, sizeof(s->nome) - 1);
    s->valor = valor;
    s->maximo = 0x7FFFFFFF;
    fila_iniciar(&s->espera);
}

void semaforo_esperar(semaforo_t *s)
{
    if (!s) return;
    for (;;) {
        u32 flags = desabilitar_interrupcoes();
        if (s->valor > 0) {
            s->valor--;
            restaurar_flags(flags);
            return;
        }
        if (scheduler_tarefa_atual()) {
            fila_bloquear_atual(&s->espera);
        }
        restaurar_flags(flags);
    }
}

int semaforo_tentar(semaforo_t *s)
{
    if (!s) return 0;
    u32 flags = desabilitar_interrupcoes();
    int ok = 0;
    if (s->valor > 0) { s->valor--; ok = 1; }
    restaurar_flags(flags);
    return ok;
}

void semaforo_postar(semaforo_t *s)
{
    if (!s) return;
    u32 flags = desabilitar_interrupcoes();
    s->valor++;
    fila_acordar_um(&s->espera);
    restaurar_flags(flags);
}
