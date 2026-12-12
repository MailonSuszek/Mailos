/* Mailos Beta v0.1 - Teclado virtual
 *
 * Aplicativo grafico de janela com um teclado na tela, para digitar com o
 * mouse (telas sem teclado fisico). Cada tecla clicada e injetada no sistema
 * como se viesse do teclado fisico (SYS_TECLA_INJETAR): o caractere entra na
 * linha do shell ou o evento vai para a janela em foco.
 *
 * A janela e aberta pela tecla TAB no shell (sem comando) e NUNCA recebe o
 * foco do teclado - clicar nas teclas nao tira o foco da janela que estava
 * em uso.
 *
 * Fontes em aplicativos/teclado/:
 *   teclado.sapp    instancias, eventos e injecao das teclas
 *   interface.sapp  layout das teclas e desenho da janela
 *
 * Compilado como executavel SEPARADO (/sapp/teclado.sapp na ISO) e
 * carregado na area reservada da imagem quando o shell inicia.
 */
#ifndef MAILOS_TECLADO_APP_H
#define MAILOS_TECLADO_APP_H

#include "mailos_abi.h"
#include "mailos_syscall.h"
#include "fer.fer"

typedef unsigned int u32;
typedef unsigned char u8;

#define teclado_syscall(num, a1, a2, a3) \
    mailos_syscall((num), (a1), (a2), (a3))

#define TEC_MAX_INSTANCIAS 1
#define TEC_FILA_EVENTOS   32
#define TEC_MAX_LINHAS     5
#define TEC_MAX_TECLAS     10

/* acoes de uma tecla */
#define TEC_ACAO_TEXTO     0
#define TEC_ACAO_MAIUSCULA 1

/* Uma tecla: rotulo desenhado, caractere injetado, codigo do evento (o
 * mesmo scancode do teclado fisico para as teclas especiais) e peso da
 * largura dentro da linha. */
typedef struct {
    const char *rotulo;
    int caractere;      /* 0 = tecla de acao */
    u32 codigo;
    int acao;
    int peso;
} tec_tecla_t;

/* Estado da instancia do teclado. */
typedef struct {
    int janela;
    int largura, altura;
    int precisa_redesenhar;
    int maiuscula;                       /* Shift ligado */
    int hover_linha, hover_tecla;         /* -1 = nenhuma */
    int pressionada_linha, pressionada_tecla;
} tec_estado_t;

extern tec_estado_t teclado;

/* interface.sapp */
int  tec_total_linhas(void);
int  tec_total_teclas(int linha);
const tec_tecla_t *tec_tecla(int linha, int indice);
void tec_retangulo(int linha, int indice, int *x, int *y, int *w, int *h);
int  tec_achar(int x, int y, int *linha, int *indice);
void tec_desenhar(void);

/* teclado.sapp */
int  teclado_iniciar(void);
void teclado_bombear(void);
int  teclado_abertos(void);

#endif
