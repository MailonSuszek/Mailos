/* Mailos Beta v0.1 - Docs: leitor/editor de texto (.txt)
 *
 * Aplicativo grafico de janela que mostra um arquivo de texto puro. Abre o
 * arquivo pedido, carrega no heap do usuario e desenha linha a linha, com
 * rolagem pelo teclado (setas, Home/End, Page Up/Down) e pela roda do mouse.
 * Documentos dentro de /usuario no disco tambem podem ser editados; na ISO,
 * /iso/usuario fica na RAM e some ao reiniciar. O botao Salvar
 * (ou Ctrl+S) grava o texto no mesmo arquivo e fecha a janela. A janela
 * e "fantasma": nao conta no limite das janelas normais, igual ao
 * visualizador de imagens.
 *
 * Fontes em aplicativos/docs/:
 *   docs.sapp     entrada, instancias e laco cooperativo de eventos
 *   interface.sapp  fonte, texto, metricas e desenho da janela
 *
 * Compilado como executavel SEPARADO (/sapp/docs.sapp na ISO) e carregado
 * na sua area reservada da imagem quando o shell atende um pedido do
 * Gerenciador de Arquivos (duplo clique num arquivo .txt).
 */
#ifndef MAILOS_DOCS_H
#define MAILOS_DOCS_H

#include "mailos_abi.h"
#include "mailos_syscall.h"
#include "fer.fer"

typedef unsigned int u32;
typedef unsigned char u8;

#define docs_syscall(num, a1, a2, a3) mailos_syscall((num), (a1), (a2), (a3))

#define DOCS_MAX_INSTANCIAS 2
#define DOCS_CAMINHO_MAX    256
#define DOCS_FONTE_TAMANHO  (256 * 24 * 2)
/* limite do arquivo que o docs carrega no heap do usuario */
#define DOCS_TAMANHO_MAXIMO (1024 * 1024)

/* Fonte de texto: 12x24 do sistema (arquivo) ou 5x7 embutida (reserva). */
typedef struct {
    const unsigned char *dados;   /* 0 = usa a fonte 5x7 embutida */
    int largura, altura, escala;
} docs_fonte_t;

/* Estado de uma instancia do docs. */
typedef struct {
    int janela;
    int largura, altura;                 /* area interna atual */
    int precisa_redesenhar;
    char caminho[DOCS_CAMINHO_MAX];
    char nome[64];
    char *dados;                         /* texto do arquivo no heap do usuario */
    u32 dados_tamanho;
    u32 dados_capacidade;                /* bytes alocados em dados (com o '\0') */
    u32 cursor;                          /* posicao de edicao (byte, limite UTF-8) */
    int texto_ok;
    int editavel;                        /* 1 = documento dentro de /usuario */
    int modificado;                      /* 1 = alteracoes ainda nao salvas */
    int ir_para_fim;                     /* rolagem acompanha o fim apos editar */
    int total_linhas;
    int linhas_visiveis;
    int rolagem;                         /* primeira linha visivel */
    char mensagem[80];
    int mensagem_erro;
    /* metricas do layout, recalculadas a cada desenho */
    int rodape_altura;
    int margem;
    int botao_salvar_x, botao_salvar_y, botao_salvar_largura, botao_salvar_altura;
} docs_estado_t;

extern docs_estado_t docs;
extern docs_fonte_t docs_fonte;

/* interface.sapp */
void docs_fonte_carregar(void);
int  docs_texto_altura(void);
int  docs_texto_avanco(void);
int  docs_texto_largura(const char *texto);
void docs_texto(fer_buffer_t *b, int x, int y, const char *texto, u32 cor);
void docs_texto_limite(fer_buffer_t *b, int x, int y, const char *texto,
                         u32 cor, int maximo);
void docs_posicionar_cursor(int x, int y);
void docs_metricas(void);
int  docs_desenhar(void);

/* docs.sapp */
int  docs_iniciar(const char *caminho);  /* abre uma instancia com o arquivo */
void docs_bombear(void);                 /* um passo de cada instancia aberta */
int  docs_abertos(void);                 /* quantas instancias estao abertas */

#endif
