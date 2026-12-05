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

static const char *nome_estado(estado_tarefa_t estado)
{
    switch (estado) {
        case TAREFA_PRONTA: return "pronta";
        case TAREFA_EXECUTANDO: return "executando";
        case TAREFA_BLOQUEADA: return "bloqueada";
        case TAREFA_DORMINDO: return "dormindo";
        case TAREFA_MORTA: return "morta";
        default: return "livre";
    }
}

const char *scheduler_estado_nome(estado_tarefa_t estado)
{
    return nome_estado(estado);
}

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

const char *scheduler_nome_atual(void)
{
    return tarefa_atual ? tarefa_atual->nome : "nucleo";
}

tarefa_t *scheduler_tarefa_atual(void)
{
    return tarefa_atual;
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

int scheduler_encerrar(u32 pid)
{
    for (u32 i = 0; i < total_tarefas; i++) {
        tarefa_t *t = tarefas[i];
        if (!t || t->pid != pid) continue;
        if (t == tarefa_atual || t->ocioso) return 0;
        u32 flags = desabilitar_interrupcoes();
        t->estado = TAREFA_MORTA;
        restaurar_flags(flags);
        return 1;
    }
    return 0;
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

void scheduler_iniciar(void)
{
    escalonador_ativo = 1;
    interrupcoes_desabilitar();
    escalonar();
    /* a primeira tarefa habilita as interrupcoes em seu trampolim */
}

u32 scheduler_total_tarefas(void)
{
    return total_tarefas;
}

int scheduler_obter_info(u32 indice, info_tarefa_t *info)
{
    if (indice >= total_tarefas || !tarefas[indice] || !info) return 0;
    tarefa_t *t = tarefas[indice];
    info->pid = t->pid;
    strncpy(info->nome, t->nome, NOME_TAREFA - 1);
    info->nome[NOME_TAREFA - 1] = 0;
    info->estado = nome_estado(t->estado);
    info->ticks = t->ticks;
    info->prioridade = t->prioridade;
    info->ocioso = t->ocioso;
    return 1;
}

estado_tarefa_t scheduler_estado(u32 pid)
{
    for (u32 i = 0; i < total_tarefas; i++) {
        if (tarefas[i] && tarefas[i]->pid == pid) return tarefas[i]->estado;
    }
    return TAREFA_LIVRE;
}

u32 scheduler_ticks_totais(void) { return ticks_totais; }

tarefa_t *scheduler_por_pid(u32 pid)
{
    for (u32 i = 0; i < total_tarefas; i++) {
        if (tarefas[i] && tarefas[i]->pid == pid) return tarefas[i];
    }
    return NULL;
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

void fila_acordar_todos(fila_espera_t *fila)
{
    u32 flags = desabilitar_interrupcoes();
    tarefa_t *t;
    while ((t = fila_retirar(fila))) {
        if (t->estado != TAREFA_MORTA) t->estado = TAREFA_PRONTA;
    }
    restaurar_flags(flags);
}

int fila_vazia(const fila_espera_t *fila)
{
    return !fila || !fila->inicio;
}
