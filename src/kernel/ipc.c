/* Mailos Beta v0.1 - filas de mensagens com bloqueio cooperativo */
#include "ipc.h"
#include "scheduler.h"
#include "string.h"
#include "io.h"
#include "console.h"
#include "printf.h"

typedef struct {
    int usado;
    char nome[24];
    mensagem_ipc_t mensagens[IPC_MAX_MENSAGENS];
    u32 inicio;
    u32 fim;
    u32 quantidade;
    u32 enviadas;
    u32 recebidas;
    fila_espera_t espera_dados;
    fila_espera_t espera_espaco;
} fila_ipc_t;

static fila_ipc_t filas[IPC_MAX_FILAS];

void ipc_iniciar(void)
{
    memset(filas, 0, sizeof(filas));
    for (int i = 0; i < IPC_MAX_FILAS; i++) {
        fila_iniciar(&filas[i].espera_dados);
        fila_iniciar(&filas[i].espera_espaco);
    }
}

int ipc_criar_fila(const char *nome)
{
    for (int i = 0; i < IPC_MAX_FILAS; i++) {
        if (filas[i].usado) continue;
        memset(&filas[i], 0, sizeof(filas[i]));
        filas[i].usado = 1;
        if (nome) strncpy(filas[i].nome, nome, sizeof(filas[i].nome) - 1);
        else strcpy(filas[i].nome, "fila");
        fila_iniciar(&filas[i].espera_dados);
        fila_iniciar(&filas[i].espera_espaco);
        return i;
    }
    return -1;
}

int ipc_fechar_fila(int identificador)
{
    if (identificador < 0 || identificador >= IPC_MAX_FILAS) return 0;
    if (!filas[identificador].usado) return 0;
    u32 flags = desabilitar_interrupcoes();
    filas[identificador].usado = 0;
    fila_acordar_todos(&filas[identificador].espera_dados);
    fila_acordar_todos(&filas[identificador].espera_espaco);
    restaurar_flags(flags);
    return 1;
}

int ipc_enviar(int identificador, u32 tipo, const void *dados, u32 tamanho, int bloquear)
{
    if (identificador < 0 || identificador >= IPC_MAX_FILAS) return -1;
    if (tamanho > IPC_TAMANHO_DADOS) tamanho = IPC_TAMANHO_DADOS;
    for (;;) {
        u32 flags = desabilitar_interrupcoes();
        fila_ipc_t *f = &filas[identificador];
        if (!f->usado) { restaurar_flags(flags); return -1; }
        if (f->quantidade < IPC_MAX_MENSAGENS) {
            mensagem_ipc_t *m = &f->mensagens[f->fim];
            m->remetente = (u32)scheduler_pid_atual();
            m->tipo = tipo;
            m->tamanho = tamanho;
            if (tamanho && dados) memcpy(m->dados, dados, tamanho);
            f->fim = (f->fim + 1) % IPC_MAX_MENSAGENS;
            f->quantidade++;
            f->enviadas++;
            fila_acordar_um(&f->espera_dados);
            restaurar_flags(flags);
            return 0;
        }
        if (!bloquear) { restaurar_flags(flags); return -2; }
        if (scheduler_tarefa_atual()) {
            fila_bloquear_atual(&f->espera_espaco);
        }
        restaurar_flags(flags);
    }
}

int ipc_receber(int identificador, mensagem_ipc_t *mensagem, int bloquear)
{
    if (identificador < 0 || identificador >= IPC_MAX_FILAS || !mensagem) return -1;
    for (;;) {
        u32 flags = desabilitar_interrupcoes();
        fila_ipc_t *f = &filas[identificador];
        if (!f->usado) { restaurar_flags(flags); return -1; }
        if (f->quantidade > 0) {
            *mensagem = f->mensagens[f->inicio];
            f->inicio = (f->inicio + 1) % IPC_MAX_MENSAGENS;
            f->quantidade--;
            f->recebidas++;
            fila_acordar_um(&f->espera_espaco);
            restaurar_flags(flags);
            return 0;
        }
        if (!bloquear) { restaurar_flags(flags); return -2; }
        if (scheduler_tarefa_atual()) {
            fila_bloquear_atual(&f->espera_dados);
        }
        restaurar_flags(flags);
    }
}

int ipc_filas(void)
{
    int total = 0;
    for (int i = 0; i < IPC_MAX_FILAS; i++) if (filas[i].usado) total++;
    return total;
}

const char *ipc_nome(int identificador)
{
    if (identificador < 0 || identificador >= IPC_MAX_FILAS) return "";
    return filas[identificador].nome;
}

u32 ipc_mensagens(int identificador)
{
    if (identificador < 0 || identificador >= IPC_MAX_FILAS) return 0;
    return filas[identificador].quantidade;
}

void ipc_listar(void)
{
    console_printf("Filas de mensagens IPC: %d\n", ipc_filas());
    for (int i = 0; i < IPC_MAX_FILAS; i++) {
        if (!filas[i].usado) continue;
        console_printf("  [%d] %-16s mensagens=%u enviadas=%u recebidas=%u\n",
                       i, filas[i].nome, filas[i].quantidade,
                       filas[i].enviadas, filas[i].recebidas);
    }
}
