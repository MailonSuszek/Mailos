/* Mailos Beta v0.1 - Imagem: visualizador de imagens MIMG (.img)
 *
 * Aplicativo grafico de janela que mostra uma imagem .img (formato MIMG,
 * ver mailos_abi.h). Somente leitura: abre o arquivo pedido, decodifica e
 * desenha escalado para caber na area interna da janela.
 *
 * Fontes em aplicativos/imagem/:
 *   imagem.sapp      entrada, instancias e laco cooperativo de eventos
 *   interface.sapp  fonte, texto, metricas e desenho da janela
 *
 * Compilado como executavel SEPARADO (/sapp/imagem.sapp na ISO) e carregado
 * na sua area reservada da imagem quando o shell atende um pedido do
 * Gerenciador de Arquivos (duplo clique num arquivo .img).
 */
#ifndef MAILOS_IMAGEM_H
#define MAILOS_IMAGEM_H

#include "mailos_abi.h"
#include "mailos_syscall.h"
#include "fer.fer"

typedef unsigned int u32;
typedef unsigned char u8;

#define imagem_syscall(num, a1, a2, a3) mailos_syscall((num), (a1), (a2), (a3))

#define IMAGEM_MAX_INSTANCIAS 2
#define IMAGEM_CAMINHO_MAX    256
#define IMAGEM_FONTE_TAMANHO  (256 * 24 * 2)
/* limite do arquivo que o visualizador carrega no heap do usuario */
#define IMAGEM_TAMANHO_MAXIMO (2 * 1024 * 1024)

/* Fonte de texto: 12x24 do sistema (arquivo) ou 5x7 embutida (reserva). */
typedef struct {
    const unsigned char *dados;   /* 0 = usa a fonte 5x7 embutida */
    int largura, altura, escala;
} imagem_fonte_t;

/* Estado de uma instancia do visualizador. */
typedef struct {
    int janela;
    int largura, altura;                 /* area interna atual */
    int precisa_redesenhar;
    char caminho[IMAGEM_CAMINHO_MAX];
    char nome[64];
    u8 *dados;                           /* arquivo .img no heap do usuario */
    u32 dados_tamanho;
    int imagem_ok;
    int imagem_largura, imagem_altura, imagem_passo;
    char mensagem[80];
    int mensagem_erro;
    /* metricas do layout, recalculadas a cada desenho */
    int rodape_altura;
} imagem_estado_t;

extern imagem_estado_t imagem;
extern imagem_fonte_t imagem_fonte;

/* interface.sapp */
void imagem_fonte_carregar(void);
int  imagem_texto_altura(void);
int  imagem_texto_avanco(void);
int  imagem_texto_largura(const char *texto);
void imagem_texto(fer_buffer_t *b, int x, int y, const char *texto, u32 cor);
void imagem_texto_limite(fer_buffer_t *b, int x, int y, const char *texto,
                       u32 cor, int maximo);
void imagem_metricas(void);
int  imagem_desenhar(void);

/* imagem.sapp */
int  imagem_iniciar(const char *caminho);  /* abre uma instancia com o arquivo */
void imagem_bombear(void);                 /* um passo de cada instancia aberta */
int  imagem_abertos(void);                 /* quantas instancias estao abertas */

#endif
