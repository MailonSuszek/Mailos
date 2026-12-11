/* Mailos Beta v0.1 - Pacotes (app de sistema)
 *
 * Gerencia os aplicativos EXTERNOS (.app) publicados nos Releases do
 * repositorio Mailos-pacotes (GitHub):
 *   - lista os pacotes disponiveis (SYS_GITHUB_LISTAR_APPS);
 *   - baixa o escolhido (SYS_GITHUB_BAIXAR_APP);
 *   - instala na pasta /aplicativos (SYS_INSTALAR_APP).
 *
 * Fontes em aplicativos/pacote/:
 *   pacote.sapp     entrada, instancias, eventos e acoes da janela
 *   interface.sapp  fonte, texto, layout e desenho da janela
 *
 * E compilado como executavel SEPARADO (/sapp/pacote.sapp na ISO) e
 * carregado na area reservada da imagem quando o shell roda "pac".
 */
#ifndef MAILOS_PACOTE_H
#define MAILOS_PACOTE_H

#include "mailos_abi.h"
#include "mailos_syscall.h"
#include "fer.fer"

typedef unsigned int u32;
typedef unsigned char u8;

#define pac_syscall(num, a1, a2, a3) mailos_syscall((num), (a1), (a2), (a3))

#define PAC_MAX_INSTANCIAS 2
#define PAC_FONTE_TAMANHO  (256 * 24 * 2)
#define PAC_FILA_EVENTOS   16

/* acoes dos botoes */
#define PAC_ACAO_VERIFICAR 1
#define PAC_ACAO_INSTALAR  2
#define PAC_ACAO_ABRIR     3
#define PAC_ACAO_DESINSTALAR 4

/* Fonte de texto: 12x24 do sistema (arquivo) ou 5x7 embutida (reserva). */
typedef struct {
    const unsigned char *dados;   /* 0 = usa a fonte 5x7 embutida */
    int largura, altura, escala;
} pac_fonte_t;

/* Estado de uma instancia do app Pacotes. */
typedef struct {
    int janela;
    int largura, altura;          /* area interna atual */
    int precisa_redesenhar;
    int botao_hover;
    int botao_pressionado;

    char mensagem[160];           /* status/resultado da ultima acao */
    int mensagem_erro;

    /* lista de pacotes disponiveis no GitHub */
    pacote_atualizacao_t pacotes[ATUALIZACOES_MAXIMO];
    int total_pacotes;
    int item_selecionado;
    int item_hover;
    int rolagem;
    int listou;                   /* ja consultou o GitHub nesta instancia */
    int instalado;                /* pacote instalado com sucesso */

    /* operacao demorada (baixar/instalar) em andamento no nucleo */
    int operacao_ativa;
    int operacao_atualizando;
    int operacao_listando;
    operacao_status_t operacao;

    /* metricas do layout, recalculadas a cada desenho */
    int rodape_altura;
    int linha_altura;
    int lista_y, lista_altura, itens_visiveis;
    int botao_y, botao_altura;
    int botao_x[4], botao_largura[4], botao_acao[4], botoes_visiveis;
} pac_estado_t;

extern pac_estado_t pac;
extern pac_fonte_t pac_fonte;

/* interface.sapp */
void pac_fonte_carregar(void);
int  pac_texto_altura(void);
int  pac_texto_avanco(void);
int  pac_texto_largura(const char *texto);
void pac_texto(fer_buffer_t *b, int x, int y, const char *texto, u32 cor);
void pac_texto_limite(fer_buffer_t *b, int x, int y, const char *texto,
                      u32 cor, int maximo);
void pac_numero_texto(u32 valor, char *saida, int maximo);
void pac_tamanho_texto(u32 bytes, char *saida, int maximo);
void pac_metricas(void);
int  pac_desenhar(void);

/* pacote.sapp */
void pac_definir_mensagem(const char *texto, int erro);
int  pac_iniciar(void);   /* abre uma instancia; retorna o id ou -1 */
void pac_bombear(void);   /* um passo de cada instancia aberta */
int  pac_abertos(void);   /* quantas instancias estao abertas */
/* 0 = nao instalado, 1 = instalado e atual, 2 = ha pacote novo */
int  pac_estado_pacote(int indice);

/* shell.c: executa um .app externo instalado pelo nome do arquivo. */
int  shell_executar_app_externo(const char *nome);

#endif
