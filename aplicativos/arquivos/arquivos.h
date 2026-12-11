/* Mailos Beta v0.1 - Gerenciador de Arquivos (app de sistema)
 *
 * Declaracoes compartilhadas pelos fontes do aplicativo:
 *   arquivos.sapp    entrada e laco de eventos (arquivos_executar)
 *   interface.sapp   fonte, texto, layout e desenho da janela
 *   navegacao.sapp   listagem do VFS, caminho e historico
 *   icones.sapp      icone de cada pasta/extensao de arquivo
 *
 * O app e compilado como executavel SEPARADO (/sapp/arquivos.sapp na ISO) e
 * carregado na area reservada da imagem quando o shell roda "arquivos".
 */
#ifndef MAILOS_ARQUIVOS_H
#define MAILOS_ARQUIVOS_H

#include "mailos_abi.h"
#include "mailos_syscall.h"
#include "fer.fer"

typedef unsigned int u32;
typedef unsigned char u8;

#define arq_syscall(num, a1, a2, a3) mailos_syscall((num), (a1), (a2), (a3))

#define ARQ_ENTRADAS_MAXIMO  128
#define ARQ_HISTORICO_MAXIMO 24
#define ARQ_CAMINHO_MAXIMO   256
#define ARQ_FONTE_TAMANHO    (256 * 24 * 2)
#define ARQ_MOVER_MAXIMO     20
#define ARQ_MOVER_LISTA_MAXIMO 64
#define ARQ_NOME_MAXIMO      55

/* Fonte de texto: 12x24 do sistema (arquivo) ou 5x7 embutida (reserva). */
typedef struct {
    const unsigned char *dados;   /* 0 = usa a fonte 5x7 embutida */
    int largura, altura, escala;
} arq_fonte_t;

/* Estado do Gerenciador de Arquivos (definido em arquivos.sapp). */
typedef struct {
    int janela;
    int largura, altura;                 /* area interna atual */
    vfs_info_t entradas[ARQ_ENTRADAS_MAXIMO];
    int total_entradas;
    int selecionado;
    int rolagem;
    int hover;
    unsigned int ultimo_clique_ticks;     /* duplo clique: instante do ultimo */
    int ultimo_clique_indice;            /* e o item clicado */
    int botao_pressionado;               /* 1 entre BOTAO_BAIXO e BOTAO_CIMA */
    int precisa_redesenhar;
    char caminho[ARQ_CAMINHO_MAXIMO];
    char raiz[ARQ_CAMINHO_MAXIMO];        /* meio de boot: "/" ou "/iso" */
    char historico[ARQ_HISTORICO_MAXIMO][ARQ_CAMINHO_MAXIMO];
    int historico_pos;
    int historico_total;
    char mensagem_erro[64];
    /* exclusao: somente pacotes .auto em /atualização no disco */
    char aviso[80];                      /* mensagem do rodape */
    int aviso_erro;
    int dialogo_exclusao;                /* 1 = confirmacao aberta */
    int exclusao_pacote;                 /* 1 = o item e um pacote .auto */
    int dialogo_hover;                   /* 0 nenhum; 1 cancelar; 2 confirmar */
    int dlg_x, dlg_y, dlg_largura, dlg_altura;
    int dlg_cancelar_x, dlg_cancelar_y, dlg_cancelar_largura, dlg_cancelar_altura;
    int dlg_excluir_x, dlg_excluir_y, dlg_excluir_largura, dlg_excluir_altura;
    int botao_excluir_x, botao_excluir_y, botao_excluir_largura, botao_excluir_altura;
    int botao_novo_x, botao_novo_y, botao_novo_largura, botao_novo_altura;
    int botao_pasta_x, botao_pasta_y, botao_pasta_largura, botao_pasta_altura;
    int botao_mover_x, botao_mover_y, botao_mover_largura, botao_mover_altura;
    int botao_renomear_x, botao_renomear_y, botao_renomear_largura, botao_renomear_altura;
    /* renomear: novo nome de um item dentro de /usuario */
    int dialogo_renomear;                /* 1 = renomeacao aberta */
    int renomear_origem;                 /* indice do item selecionado ao abrir */
    char renomear_nome[64];              /* parte editavel do nome (sem a extensao) */
    char renomear_extensao[64];          /* extensao fixa de arquivo, ex. ".txt" */
    int renomear_tamanho;
    int renomear_tocado;                 /* 1 = usuario ja alterou o nome */
    int ren_x, ren_y, ren_largura, ren_altura;
    int ren_campo_x, ren_campo_y, ren_campo_largura, ren_campo_altura;
    int ren_cancelar_x, ren_cancelar_y, ren_cancelar_largura, ren_cancelar_altura;
    int ren_confirmar_x, ren_confirmar_y, ren_confirmar_largura, ren_confirmar_altura;
    /* mover: escolha da pasta de destino dentro de /usuario */
    int dialogo_mover;                   /* 1 = escolha de destino aberta */
    int mover_origem;                    /* indice do item selecionado ao abrir */
    int mover_total;
    int mover_selecionado;
    int mover_rolagem;
    int mover_hover;                     /* linha sob o mouse, -1 nenhuma */
    char mover_destinos[ARQ_MOVER_MAXIMO][ARQ_CAMINHO_MAXIMO];
    int dlgm_x, dlgm_y, dlgm_largura, dlgm_altura;
    int dlgm_topo_lista, dlgm_linha_altura, dlgm_itens_visiveis;
    int dlgm_cancelar_x, dlgm_cancelar_y, dlgm_cancelar_largura, dlgm_cancelar_altura;
    int dlgm_mover_x, dlgm_mover_y, dlgm_mover_largura, dlgm_mover_altura;
    /* metricas do layout, recalculadas a cada desenho */
    int barra_altura;
    int linha_altura;
    int rodape_altura;
    int topo_lista;
    int altura_lista;
    int itens_visiveis;
} arq_estado_t;

extern arq_estado_t arq;
extern arq_fonte_t arq_fonte;

/* interface.sapp */
void arq_fonte_carregar(void);
int  arq_texto_altura(void);
int  arq_texto_avanco(void);
int  arq_texto_largura(const char *texto);
void arq_texto(fer_buffer_t *b, int x, int y, const char *texto, u32 cor);
void arq_texto_limite(fer_buffer_t *b, int x, int y, const char *texto,
                     u32 cor, int maximo);
void arq_texto_caminho(fer_buffer_t *b, int x, int y, const char *texto,
                      u32 cor, int maximo);
void arq_linha(fer_buffer_t *b, int x0, int y0, int x1, int y1, u32 cor);
void arq_circulo(fer_buffer_t *b, int centro_x, int centro_y, int raio, u32 cor);
void arq_contorno(fer_buffer_t *b, int x, int y, int largura, int altura, u32 cor);
void arq_metricas(void);
int  arq_tamanho_botao_barra(void);
int  arq_tamanho_icone(void);
int  arq_thumb_altura(void);
int  arq_thumb_y(void);
int  arq_desenhar(void);

/* icones.sapp */
int  arq_categoria(const char *nome);
void arq_icone(fer_buffer_t *b, int x, int y, int tamanho,
               const vfs_info_t *entrada);

/* navegacao.sapp */
void arq_listar(void);
void arq_recarregar(void);
void arq_navegar(const char *novo, int registrar);
void arq_voltar(void);
void arq_avancar(void);
void arq_subir(void);
void arq_juntar_caminho(const char *base, const char *nome, char *saida,
                       int maximo);
void arq_formatar_tamanho(u32 bytes, char *saida, int maximo);

/* arquivos.sapp */
int  arq_pode_excluir(int indice);  /* 1 = pacote .auto no disco ou item gravavel de usuario */
int  arq_pode_criar_documento(void); /* 1 = pasta usuario/docs (ISO: arquivo na RAM) */
int  arq_pode_criar_pasta(void);    /* 1 = pasta dentro de usuario (ISO: RAM) */
int  arq_pode_mover(int indice);    /* 1 = item dentro de usuario (raiz e leitura) */
int  arq_pode_renomear(int indice); /* 1 = item dentro de usuario pode ser renomeado */
#define ARQ_MAX_INSTANCIAS 2
int  arquivos_iniciar(void);   /* abre uma instancia; retorna o id ou -1 */
void arquivos_bombear(void);   /* um passo de cada instancia aberta */
int  arquivos_abertos(void);   /* quantas instancias estao abertas */

#endif
