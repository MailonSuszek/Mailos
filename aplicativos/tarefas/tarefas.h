/* Mailos Beta v0.1 - Tarefas: gerenciador de tarefas do sistema
 *
 * Aplicativo grafico de janela que mostra as tarefas (processos) do
 * escalonador do nucleo: PID, nome, estado, ticks de CPU e uso de CPU no
 * intervalo, alem da memoria fisica do sistema e do tempo ligado.
 * Somente leitura: o app nao encerra nem altera tarefas.
 *
 * Fontes em aplicativos/tarefas/:
 *   tarefas.sapp    entrada, instancias, amostragem e laco de eventos
 *   interface.sapp  fonte, texto, metricas e desenho da janela
 *
 * Compilado como executavel SEPARADO (/sapp/tarefas.sapp na ISO) e
 * carregado na area reservada da imagem quando o shell roda "tarefas".
 */
#ifndef MAILOS_TAREFAS_H
#define MAILOS_TAREFAS_H

#include "mailos_abi.h"
#include "mailos_syscall.h"
#include "fer.fer"

typedef unsigned int u32;
typedef unsigned char u8;

#define tar_syscall(num, a1, a2, a3) mailos_syscall((num), (a1), (a2), (a3))

#define TAR_MAX_INSTANCIAS 2
#define TAR_FONTE_TAMANHO  (256 * 24 * 2)
#define TAR_FILA_EVENTOS   16
/* frequencia do timer do nucleo (TIMER_FREQUENCIA em src/include/timer.h) */
#define TAR_TICKS_POR_SEGUNDO 100u

/* acoes do botao */
#define TAR_ACAO_ATUALIZAR 1

/* Fonte de texto: 12x24 do sistema (arquivo) ou 5x7 embutida (reserva). */
typedef struct {
    const unsigned char *dados;   /* 0 = usa a fonte 5x7 embutida */
    int largura, altura, escala;
} tar_fonte_t;

/* Estado de uma instancia do Gerenciador de Tarefas. */
typedef struct {
    int janela;
    int largura, altura;                 /* area interna atual */
    int precisa_redesenhar;
    int botao_hover;
    int botao_pressionado;

    /* amostra atual das tarefas do nucleo */
    info_tarefa_t tarefas[MAILOS_TAREFAS_MAXIMO];
    int total_tarefas;
    unsigned int cpu_pct[MAILOS_TAREFAS_MAXIMO];

    /* amostra anterior: base do calculo de CPU no intervalo */
    info_tarefa_t anterior[MAILOS_TAREFAS_MAXIMO];
    int anterior_total;
    unsigned int anterior_segundo;
    int amostra_ok;

    /* memoria fisica e tempo ligado */
    info_memoria_sistema_t memoria;
    int memoria_ok;
    unsigned int segundo;                /* segundo da ultima amostra */
    unsigned int segundos_ligado;

    char mensagem[96];
    int mensagem_erro;

    /* metricas do layout, recalculadas a cada desenho */
    int rodape_altura;
    int linha_altura;
    int lista_y, lista_altura, itens_visiveis;
    int rolagem;
    int botao_y, botao_altura;
    int botao_x, botao_largura;
    int col_pid, col_nome, col_estado, col_ticks, col_cpu;
} tar_estado_t;

extern tar_estado_t tar;
extern tar_fonte_t tar_fonte;

/* interface.sapp */
void tar_fonte_carregar(void);
int  tar_texto_altura(void);
int  tar_texto_avanco(void);
int  tar_texto_largura(const char *texto);
void tar_texto(fer_buffer_t *b, int x, int y, const char *texto, u32 cor);
void tar_texto_limite(fer_buffer_t *b, int x, int y, const char *texto,
                      u32 cor, int maximo);
void tar_numero_texto(u32 valor, char *saida, int maximo);
void tar_metricas(void);
int  tar_desenhar(void);

/* tarefas.sapp */
void tar_amostrar(void);                  /* le tarefas/memoria do nucleo */
int  tar_iniciar(void);                   /* abre uma instancia */
void tar_bombear(void);                   /* um passo de cada instancia */
int  tar_abertos(void);                   /* quantas instancias estao abertas */

#endif
