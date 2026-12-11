/* Mailos Beta v0.1 - escalonador preemptivo round-robin de tarefas */
#include "scheduler.h"
#include "heap.h"
#include "string.h"
#include "io.h"
#include "console.h"
#include "printf.h"
#include "timer.h"

struct tarefa {
    u32 pid;
    char nome[NOME_TAREFA];
    estado_tarefa_t estado;
    u32 esp;
    u8 *pilha_base;
    u32 pilha_tamanho;
    void (*entrada)(void *);
    void *argumento;
    u32 ticks;
    u32 prioridade;
    u32 tempo_acordar;
    int ocioso;
    int teste_protecao;
    char cwd[128];
    tarefa_t *proxima_fila;
    u32 page_directory;
};

static tarefa_t *tarefas[MAX_TAREFAS];
static u32 total_tarefas;
static tarefa_t *tarefa_atual;
static u32 proximo_pid = 1;
static int escalonador_ativo;
static u32 esp_descarte;
static u32 ticks_totais;

extern void trocar_contexto(u32 *salvar_esp, u32 novo_esp);
extern void tarefa_trampolim(void);


static tarefa_t *escolher_proxima(void)
{
    if (!total_tarefas) return NULL;
    u32 inicio = 0;
    if (tarefa_atual) {
        for (u32 i = 0; i < total_tarefas; i++) {
            if (tarefas[i] == tarefa_atual) { inicio = i + 1; break; }
        }
    }
    /* primeira passagem: ignora a tarefa ociosa */
    for (u32 passo = 0; passo < total_tarefas; passo++) {
        u32 indice = (inicio + passo) % total_tarefas;
        tarefa_t *t = tarefas[indice];
        if (!t || t->ocioso) continue;
        if (t->estado == TAREFA_PRONTA || t->estado == TAREFA_EXECUTANDO) return t;
    }
    /* segunda passagem: aceita a ociosa */
    for (u32 passo = 0; passo < total_tarefas; passo++) {
        u32 indice = (inicio + passo) % total_tarefas;
        tarefa_t *t = tarefas[indice];
        if (!t) continue;
        if (t->estado == TAREFA_PRONTA || t->estado == TAREFA_EXECUTANDO) return t;
    }
    return NULL;
}

static void escalonar(void)
{
    if (!escalonador_ativo) return;
    if (tarefa_atual && tarefa_atual->estado == TAREFA_EXECUTANDO) {
        tarefa_atual->estado = TAREFA_PRONTA;
    }
    tarefa_t *proxima = escolher_proxima();
    if (!proxima) {
        if (tarefa_atual) tarefa_atual->estado = TAREFA_EXECUTANDO;
        return;
    }
    if (proxima == tarefa_atual) {
        tarefa_atual->estado = TAREFA_EXECUTANDO;
        return;
    }
    tarefa_t *anterior = tarefa_atual;
    tarefa_atual = proxima;
    proxima->estado = TAREFA_EXECUTANDO;
    u32 *local_salvar = anterior ? &anterior->esp : &esp_descarte;
    trocar_contexto(local_salvar, proxima->esp);
    /* ao retornar aqui, esta tarefa foi escolhida novamente */
}

void scheduler_tick(void)
{
    ticks_totais++;
    if (!escalonador_ativo) return;
    if (tarefa_atual) tarefa_atual->ticks++;
    u32 agora = timer_ticks();
    for (u32 i = 0; i < total_tarefas; i++) {
        tarefa_t *t = tarefas[i];
        if (!t) continue;
        if (t->estado == TAREFA_DORMINDO && (s32)(agora - t->tempo_acordar) >= 0) {
            t->estado = TAREFA_PRONTA;
        }
    }
}

void scheduler_preemptir(void)
{
    if (!escalonador_ativo) return;
    escalonar();
}

void scheduler_ceder(void)
{
    u32 flags = desabilitar_interrupcoes();
    if (!escalonador_ativo) { restaurar_flags(flags); return; }
    escalonar();
    restaurar_flags(flags);
}

void scheduler_dormir(u32 ticks)
{
    if (!escalonador_ativo || !tarefa_atual) {
        timer_esperar_ticks(ticks);
        return;
    }
    u32 flags = desabilitar_interrupcoes();
    tarefa_atual->estado = TAREFA_DORMINDO;
    tarefa_atual->tempo_acordar = timer_ticks() + ticks;
    escalonar();
    restaurar_flags(flags);
}

int scheduler_pid_atual(void)
{
    return tarefa_atual ? (int)tarefa_atual->pid : 0;
}


tarefa_t *scheduler_tarefa_atual(void)
{
    return tarefa_atual;
}

/* Copia a visao das tarefas para o app Gerenciador de Tarefas. Roda com
 * interrupcoes desligadas para a lista nao mudar no meio da copia. Tarefas
 * livres e mortas ficam de fora. */
int scheduler_listar_tarefas(info_tarefa_t *saida, int maximo)
{
    int total = 0;
    u32 flags;

    if (!saida || maximo <= 0) return 0;
    flags = desabilitar_interrupcoes();
    for (u32 i = 0; i < total_tarefas && total < maximo; i++) {
        tarefa_t *t = tarefas[i];
        info_tarefa_t *info;
        if (!t) continue;
        if (t->estado == TAREFA_LIVRE || t->estado == TAREFA_MORTA) continue;
        info = &saida[total++];
        info->pid = t->pid;
        strncpy(info->nome, t->nome, MAILOS_TAREFA_NOME_MAX - 1);
        info->nome[MAILOS_TAREFA_NOME_MAX - 1] = 0;
        info->estado = (unsigned int)t->estado;
        info->ticks = t->ticks;
        info->prioridade = t->prioridade;
        info->ocioso = t->ocioso;
    }
    restaurar_flags(flags);
    return total;
}

void scheduler_encerrar_atual(void)
{
    u32 flags = desabilitar_interrupcoes();
    if (tarefa_atual) tarefa_atual->estado = TAREFA_MORTA;
    escalonar();
    /* uma tarefa morta nunca deve voltar a executar */
    VAZIO(flags);
    for (;;) {
        __asm__ volatile("cli; hlt");
    }
}


tarefa_t *tarefa_criar(const char *nome, void (*entrada)(void *), void *argumento)
{
    if (total_tarefas >= MAX_TAREFAS) return NULL;
    tarefa_t *t = (tarefa_t *)kzalloc(sizeof(tarefa_t));
    if (!t) return NULL;

    t->pilha_tamanho = PILHA_TAREFA;
    t->pilha_base = (u8 *)kmalloc(t->pilha_tamanho);
    if (!t->pilha_base) {
        kfree(t);
        return NULL;
    }

    t->pid = proximo_pid++;
    strncpy(t->nome, nome ? nome : "tarefa", NOME_TAREFA - 1);
    t->estado = TAREFA_PRONTA;
    t->entrada = entrada;
    t->argumento = argumento;
    t->prioridade = 1;
    t->page_directory = 0;
    strcpy(t->cwd, "/");

    u32 topo = (u32)(t->pilha_base + t->pilha_tamanho);
    topo &= ~15u;
    u32 *quadro = (u32 *)(topo - 20);
    quadro[0] = 0; /* edi */
    quadro[1] = 0; /* esi */
    quadro[2] = 0; /* ebx */
    quadro[3] = 0; /* ebp */
    quadro[4] = (u32)tarefa_trampolim;
    t->esp = (u32)quadro;

    u32 indice = 0;
    while (indice < total_tarefas && tarefas[indice]) indice++;
    if (indice >= MAX_TAREFAS) {
        kfree(t->pilha_base);
        kfree(t);
        return NULL;
    }
    tarefas[indice] = t;
    if (indice >= total_tarefas) total_tarefas = indice + 1;
    return t;
}

void tarefa_executar_inicial(void)
{
    tarefa_t *t = tarefa_atual;
    if (t && t->entrada) t->entrada(t->argumento);
    scheduler_encerrar_atual();
}

static void tarefa_ociosa(void *argumento)
{
    VAZIO(argumento);
    for (;;) {
        __asm__ volatile("sti; hlt");
    }
}

void scheduler_inicializar(void)
{
    for (u32 i = 0; i < MAX_TAREFAS; i++) tarefas[i] = NULL;
    total_tarefas = 0;
    tarefa_atual = NULL;
    proximo_pid = 1;
    escalonador_ativo = 0;
    ticks_totais = 0;
    tarefa_t *ociosa = tarefa_criar("ocioso", tarefa_ociosa, NULL);
    if (ociosa) ociosa->ocioso = 1;
}







void fila_iniciar(fila_espera_t *fila)
{
    if (!fila) return;
    fila->inicio = NULL;
    fila->fim = NULL;
}

void fila_adicionar(fila_espera_t *fila, tarefa_t *tarefa)
{
    if (!fila || !tarefa) return;
    tarefa->proxima_fila = NULL;
    if (!fila->inicio) {
        fila->inicio = tarefa;
        fila->fim = tarefa;
    } else {
        fila->fim->proxima_fila = tarefa;
        fila->fim = tarefa;
    }
}

tarefa_t *fila_retirar(fila_espera_t *fila)
{
    if (!fila || !fila->inicio) return NULL;
    tarefa_t *t = fila->inicio;
    fila->inicio = t->proxima_fila;
    if (!fila->inicio) fila->fim = NULL;
    t->proxima_fila = NULL;
    return t;
}

void fila_bloquear_atual(fila_espera_t *fila)
{
    if (!tarefa_atual) return;
    u32 flags = desabilitar_interrupcoes();
    tarefa_atual->estado = TAREFA_BLOQUEADA;
    fila_adicionar(fila, tarefa_atual);
    escalonar();
    restaurar_flags(flags);
}

void fila_acordar_um(fila_espera_t *fila)
{
    u32 flags = desabilitar_interrupcoes();
    tarefa_t *t = fila_retirar(fila);
    while (t && t->estado == TAREFA_MORTA) t = fila_retirar(fila);
    if (t && t->estado != TAREFA_MORTA) t->estado = TAREFA_PRONTA;
    restaurar_flags(flags);
}


