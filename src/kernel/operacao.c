/* Mailos Beta v0.1 - operacoes demoradas: baixar/instalar em segundo plano
 *
 * O escalonador de tarefas do nucleo nao esta ativo nesta construcao, entao o
 * trabalho bloqueante (GitHub + VFS) roda numa CORROTINA de nucleo propria:
 * o app chama SYS_OPERACAO_ESTADO repetidamente e cada chamada retoma a
 * corrotina ate o proximo ponto de progresso, quando ela devolve o controle.
 * Assim o app redesenha a barra de progresso enquanto o download/instalacao
 * acontece.
 */
#include "operacao.h"
#include "github.h"
#include "vfs.h"
#include "heap.h"
#include "string.h"
#include "io.h"
#include "timer.h"

#define OPERACAO_PILHA (16 * 1024)

extern void trocar_contexto(u32 *salvar_esp, u32 novo_esp);

/* contexto da corrotina e de quem a retoma (a syscall do app) */
static u32 esp_corrotina;
static u32 esp_chamador;
static u8 *pilha_corrotina;
static int corrotina_ativa;
static int corrotina_rodando;   /* 1 = executando de fato (nao suspensa) */

static char pedido_nome[64];
static int pedido_tipo;

static volatile int estado;
static volatile int fase;
static volatile u32 feitos;
static volatile u32 total;
static volatile int resultado;
static char nome_salvo[64];

/* tamanho do pacote informado pelo app (reserva quando o HTTP nao manda
 * Content-Length, ex. resposta chunked) */
static volatile u32 total_esperado;
static u32 ultimo_rendido;

/* lista de pacotes do GitHub (resultado das operacoes de consulta) */
static pacote_atualizacao_t lista_operacao[ATUALIZACOES_MAXIMO];
static int lista_total;
static int lista_valida;

/* 1 = o download do asset em curso pode reportar progresso */
static volatile int baixando_habilitado;

static void operacao_executar(int tipo, const char *nome);

/* Devolve o controle a syscall que retomou a corrotina. */
static void operacao_yield(void)
{
    if (!corrotina_ativa || !corrotina_rodando) return;
    corrotina_rodando = 0;
    trocar_contexto(&esp_corrotina, esp_chamador);
    corrotina_rodando = 1;
}

/* So rende quando o progresso mudou o bastante: cada troca de contexto custa
 * um redesenho inteiro da janela do app. */
static int operacao_hora_de_rendir(void)
{
    u32 referencia = total ? total : total_esperado;
    u32 passo = referencia / 100u;
    if (passo < 512u) passo = 512u;
    if (feitos < ultimo_rendido) ultimo_rendido = 0;   /* operacao nova */
    if (feitos - ultimo_rendido < passo) return 0;
    ultimo_rendido = feitos;
    return 1;
}

/* Junta "base + parte" (o espaco de usuario freestanding nao tem strncat). */
static void juntar(char *destino, const char *base, const char *parte,
                   u32 tamanho)
{
    u32 n = 0;
    while (base[n] && n + 1 < tamanho) { destino[n] = base[n]; n++; }
    for (u32 i = 0; parte[i] && n + 1 < tamanho; i++) destino[n++] = parte[i];
    destino[n] = 0;
}

static void operacao_executar(int tipo, const char *nome)
{
    int r;

    estado = MAILOS_OPERACAO_RODANDO;
    fase = MAILOS_OPERACAO_FASE_BAIXAR;
    feitos = 0;
    total = 0;
    resultado = 0;
    nome_salvo[0] = 0;

    if (tipo == MAILOS_OPERACAO_LISTAR_APPS ||
        tipo == MAILOS_OPERACAO_LISTAR_ATUALIZACOES) {
        lista_valida = 0;
        if (tipo == MAILOS_OPERACAO_LISTAR_APPS)
            r = github_listar_apps(lista_operacao, ATUALIZACOES_MAXIMO);
        else
            r = github_listar_atualizacoes(0, lista_operacao, ATUALIZACOES_MAXIMO);
        resultado = r;
        fase = 0;
        if (r >= 0) {
            lista_total = r;
            lista_valida = 1;
            estado = MAILOS_OPERACAO_PRONTA;
        } else {
            estado = MAILOS_OPERACAO_ERRO;
        }
        return;
    }

    if (tipo == MAILOS_OPERACAO_ATUALIZACAO) {
        /* so baixa: a aplicacao fica para o reinicio (SYS_REINICIAR), para a
         * sessao em uso continuar funcionando normalmente */
        r = github_baixar_atualizacao(0, nome, nome_salvo, sizeof(nome_salvo));
        if (r == 0) r = vfs_marcar_atualizacao_pendente(nome_salvo);
    } else {
        r = github_baixar_app(nome, nome_salvo, sizeof(nome_salvo));
        if (r == 0) {
            char caminho[128];
            juntar(caminho, "/atualização/", nome_salvo, sizeof(caminho));
            fase = MAILOS_OPERACAO_FASE_INSTALAR;
            feitos = 0;
            total = 0;
            r = vfs_instalar_app(caminho, 0, 0);
        }
    }

    resultado = r;
    fase = 0;
    if (r == 0) {
        feitos = 1;
        total = 1;
        estado = MAILOS_OPERACAO_PRONTA;
    } else {
        estado = MAILOS_OPERACAO_ERRO;
    }
}

/* Entrada da corrotina: roda o trabalho inteiro, rendendo nos pontos de
 * progresso. Ao terminar, volta para a syscall e nunca mais e retomada. */
static void operacao_inicio_corrotina(void)
{
    __asm__ volatile("sti; cld");
    corrotina_ativa = 1;
    /* durante as esperas de rede/disco a CPU volta para o app: o mouse e as
     * janelas continuam funcionando enquanto a operacao roda */
    timer_gancho_espera = operacao_yield;
    operacao_executar(pedido_tipo, pedido_nome);
    timer_gancho_espera = 0;
    corrotina_ativa = 0;
    trocar_contexto(&esp_corrotina, esp_chamador);
    for (;;) { }
}

int operacao_iniciar(int tipo, const char *nome, u32 tamanho_esperado)
{
    int lista = tipo == MAILOS_OPERACAO_LISTAR_APPS ||
                tipo == MAILOS_OPERACAO_LISTAR_ATUALIZACOES;
    if (tipo != MAILOS_OPERACAO_ATUALIZACAO && tipo != MAILOS_OPERACAO_APP &&
        !lista)
        return -1;
    if (!nome || strlen(nome) >= sizeof(pedido_nome)) return -1;
    if (!lista && !nome[0]) return -1;
    if (estado == MAILOS_OPERACAO_RODANDO) return -1;

    if (!pilha_corrotina) {
        pilha_corrotina = (u8 *)kmalloc(OPERACAO_PILHA);
        if (!pilha_corrotina) return -1;
    }

    strcpy(pedido_nome, nome);
    pedido_tipo = tipo;
    total_esperado = tamanho_esperado;
    ultimo_rendido = 0;
    estado = MAILOS_OPERACAO_RODANDO;
    fase = MAILOS_OPERACAO_FASE_BAIXAR;
    feitos = 0;
    total = 0;
    resultado = 0;
    nome_salvo[0] = 0;

    /* quadro inicial da corrotina: mesmos registradores salvos por
     * trocar_contexto (edi, esi, ebx, ebp) e o endereco de entrada */
    {
        u32 topo = (u32)(pilha_corrotina + OPERACAO_PILHA) & ~15u;
        u32 *quadro = (u32 *)(topo - 20);
        quadro[0] = 0; /* edi */
        quadro[1] = 0; /* esi */
        quadro[2] = 0; /* ebx */
        quadro[3] = 0; /* ebp */
        quadro[4] = (u32)operacao_inicio_corrotina;
        esp_corrotina = (u32)quadro;
    }
    return 0;
}

/* Retoma a corrotina por um pedaco (chamado por SYS_OPERACAO_ESTADO). */
void operacao_passo(void)
{
    if (estado != MAILOS_OPERACAO_RODANDO || !esp_corrotina ||
        corrotina_rodando)
        return;
    corrotina_rodando = 1;
    trocar_contexto(&esp_chamador, esp_corrotina);
    corrotina_rodando = 0;
}

void operacao_estado(operacao_status_t *saida)
{
    if (!saida) return;
    u32 flags = desabilitar_interrupcoes();
    saida->estado = estado;
    saida->fase = fase;
    saida->feitos = feitos;
    saida->total = total;
    saida->resultado = resultado;
    strncpy(saida->nome_salvo, nome_salvo, sizeof(saida->nome_salvo) - 1);
    saida->nome_salvo[sizeof(saida->nome_salvo) - 1] = 0;
    restaurar_flags(flags);
}

void operacao_progresso(u32 novos_feitos, u32 novo_total, int nova_fase)
{
    if (estado != MAILOS_OPERACAO_RODANDO) return;
    if (nova_fase == MAILOS_OPERACAO_FASE_BAIXAR && !baixando_habilitado) return;
    fase = nova_fase;
    feitos = novos_feitos;
    total = novo_total ? novo_total : total_esperado;
    if (operacao_hora_de_rendir()) operacao_yield();
}

void operacao_progresso_habilitar(int ativo)
{
    baixando_habilitado = ativo ? 1 : 0;
    if (ativo) {
        feitos = 0;
        total = total_esperado;
        ultimo_rendido = 0;
    }
}

/* Resultado da ultima consulta ao GitHub (copia ate 'maximo' pacotes).
 * Retorno: quantidade copiada ou -1 se nao ha lista valida. */
int operacao_lista(pacote_atualizacao_t *saida, u32 maximo)
{
    u32 n;
    if (!saida || !maximo || !lista_valida) return -1;
    n = (u32)lista_total;
    if (n > maximo) n = maximo;
    for (u32 i = 0; i < n; i++) saida[i] = lista_operacao[i];
    return (int)n;
}
