/* Mailos Beta v0.1 - Ultra: Gerenciador de Discos (app de sistema)
 *
 * Aplicativo grafico de gerenciamento de discos, no modelo do Gerenciador
 * de Arquivos (arquivos). Fontes em aplicativos/ultra/:
 *   ultra.sapp      entrada, instancias e laco cooperativo de eventos
 *   interface.sapp  fonte, texto, layout e desenho da janela
 *   discos.sapp     listagem dos discos e operacoes (formatar/instalar)
 *
 * O app e compilado como executavel SEPARADO (/sapp/ultra.sapp na ISO) e
 * carregado na area reservada da imagem quando o shell roda "ultra".
 *
 * ISO: lista discos, formata e instala o Mailos.
 * Instalado no disco: apenas lista discos (somente leitura).
 */
#ifndef MAILOS_ULTRA_H
#define MAILOS_ULTRA_H

#include "mailos_abi.h"
#include "mailos_syscall.h"
#include "fer.fer"

typedef unsigned int u32;
typedef unsigned char u8;

#define ultra_syscall(num, a1, a2, a3) mailos_syscall((num), (a1), (a2), (a3))

#define ULTRA_MAX_DISCOS    8
#define ULTRA_FONTE_TAMANHO (256 * 24 * 2)
#define ULTRA_MAX_INSTANCIAS 2

/* modos da janela */
#define ULTRA_MODO_LISTA    0
#define ULTRA_MODO_FORMATAR 1   /* dialogo de confirmacao */
#define ULTRA_MODO_INSTALAR 2   /* dialogo de confirmacao */
#define ULTRA_MODO_REINICIAR 3  /* apos instalar: avisa para retirar o CD e reiniciar */

/* origem do sistema (SYS_SOBRE) */
#define ULTRA_ORIGEM_ISO   1
#define ULTRA_ORIGEM_DISCO 2

/* Fonte de texto: 12x24 do sistema (arquivo) ou 5x7 embutida (reserva). */
typedef struct {
    const unsigned char *dados;   /* 0 = usa a fonte 5x7 embutida */
    int largura, altura, escala;
} ultra_fonte_t;

/* Estado de uma instancia do Ultra. */
typedef struct {
    int janela;
    int largura, altura;                 /* area interna atual */
    info_disco_t discos[ULTRA_MAX_DISCOS];
    int total_discos;
    int selecionado;
    int hover;                           /* disco sob o mouse (-1 = nenhum) */
    int botao_hover;                     /* botao da barra sob o mouse */
    int botao_pressionado;
    int precisa_redesenhar;
    u32 origem;                          /* 1 = ISO, 2 = disco */
    int modo;                            /* ULTRA_MODO_* */
    int liberar_instalar;                /* 1 = formatou o disco selecionado */
    int dialogo_hover;                   /* 0 nenhum; 1 cancelar; 2 confirmar */
    char mensagem[96];                   /* status/resultado da ultima acao */
    int mensagem_erro;
    /* metricas do layout, recalculadas a cada desenho */
    int barra_altura;
    int botao_y, botao_altura;
    int botao_x[3], botao_largura[3], botoes_visiveis;
    int linha_altura;
    int topo_lista, altura_lista, itens_visiveis;
    int rodape_altura;
    int dlg_x, dlg_y, dlg_largura, dlg_altura;
    int dlg_cancelar_x, dlg_cancelar_y, dlg_cancelar_largura, dlg_cancelar_altura;
    int dlg_confirmar_x, dlg_confirmar_y, dlg_confirmar_largura, dlg_confirmar_altura;
} ultra_estado_t;

extern ultra_estado_t ultra;
extern ultra_fonte_t ultra_fonte;

/* interface.sapp */
void ultra_fonte_carregar(void);
int  ultra_texto_altura(void);
int  ultra_texto_avanco(void);
int  ultra_texto_largura(const char *texto);
void ultra_texto(fer_buffer_t *b, int x, int y, const char *texto, u32 cor);
void ultra_texto_limite(fer_buffer_t *b, int x, int y, const char *texto,
                        u32 cor, int maximo);
void ultra_metricas(void);
int  ultra_desenhar(void);

/* discos.sapp */
void ultra_listar_discos(void);
int  ultra_botao_ativo(int indice);   /* botoes so liberam na ordem certa */
void ultra_formatar_selecionado(void);
void ultra_instalar_selecionado(void);

/* ultra.sapp */
void ultra_definir_mensagem(const char *texto, int erro);
int  ultra_iniciar(void);   /* abre uma instancia; retorna o id ou -1 */
void ultra_bombear(void);   /* um passo de cada instancia aberta */
int  ultra_abertos(void);   /* quantas instancias estao abertas */

#endif
