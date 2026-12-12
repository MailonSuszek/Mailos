/* Mailos Beta v0.1 - protocolo entre o shell, o servidor grafico e libjanela
 *
 * E um contrato de usuario (ring 3 -> ring 3), separado da ABI do nucleo:
 * as mensagens viajam pela fila IPC "grafico" e a tabela de superficies fica
 * na imagem compartilhada pelos processos de usuario.
 */
#ifndef MAILOS_GRAFICO_PROTOCOLO_H
#define MAILOS_GRAFICO_PROTOCOLO_H

/* Janelas normais (aplicativos) e janelas "fantasma" (visualizador de
 * imagens): as fantasma NAO contam no limite das normais - com dois apps
 * abertos uma imagem ainda abre. */
#define JANELA_MAXIMO   2
#define JANELA_FANTASMA 2
#define JANELA_TOTAL    (JANELA_MAXIMO + JANELA_FANTASMA)

/* tipos de mensagem da fila "grafico" */
#define GRAF_SUPERFICIE        3
#define GRAF_LIMPAR            4
#define GRAF_PAUSAR            5
#define GRAF_RETOMAR           6
#define GRAF_JANELA_ABRIR      7
#define GRAF_CONTEUDO_ATUALIZAR 8
#define GRAF_JANELA_FECHAR     9
#define GRAF_JANELA_ABRIR_FANTASMA 10
/* janela do teclado virtual: aparece na pilha mas NUNCA recebe o foco do
 * teclado - as teclas injetadas continuam indo para a janela em foco/shell */
#define GRAF_JANELA_ABRIR_TECLADO  11

/* dados da mensagem GRAF_SUPERFICIE */
typedef struct {
    int x, y, largura, altura;
    unsigned int cor;
} superficie_pedido_t;

/* Estado da area interna de uma janela, publicado pelo servidor grafico.
 * O buffer tem passo proprio (pixels por linha). */
typedef struct {
    int ativa;
    int largura, altura;
    int passo;
    unsigned int *pixels;
} janela_superficie_t;

/* Titulo desenhado na barra da janela (GRAF_JANELA_ABRIR). */
#define GRAF_TITULO_MAX 32

/* ------------------------------------------------------------------------- */
/* Eventos: o servidor grafico e o dono do mouse/teclado; ele entrega os     */
/* eventos da janela para o aplicativo por esta fila compartilhada.          */
/* ------------------------------------------------------------------------- */
#define GRAF_EVENTOS_MAXIMO 64

#define GRAF_EVENTO_MOVER       0   /* cursor andou sobre a area interna */
#define GRAF_EVENTO_BOTAO_BAIXO  1   /* botao esquerdo pressionado */
#define GRAF_EVENTO_BOTAO_CIMA   2   /* botao esquerdo solto */
#define GRAF_EVENTO_TECLA       3   /* tecla pressionada (codigo/caractere) */
#define GRAF_EVENTO_RODA        4   /* roda do mouse (codigo = notches; + = baixo) */

typedef struct {
    int janela;                  /* indice da janela dona do evento */
    unsigned int tipo;           /* GRAF_EVENTO_* */
    int x, y;                    /* relativos a area interna da janela */
    int codigo;                  /* tecla: codigo do evento (EVENTO_CODIGO_*) */
    int caractere;               /* tecla: caractere ASCII (pode ser 0) */
    unsigned int modificadores;  /* tecla: EVENTO_MOD_* */
    unsigned int ticks;          /* instante do evento (duplo clique etc.) */
} grafico_evento_t;

/* Estado compartilhado definido no servidor grafico (servidor_grafico.c) e
 * lido pelo aplicativo (libjanela.jan). Todos os processos de usuario rodam
 * na mesma imagem, entao a memoria e comum. */
extern volatile grafico_evento_t grafico_eventos[GRAF_EVENTOS_MAXIMO];
extern volatile unsigned int grafico_eventos_inicio;
extern volatile unsigned int grafico_eventos_fim;
extern volatile unsigned int grafico_janelas_criadas;
extern volatile int grafico_ultima_janela;

#endif
