/* Mailos Beta v0.1 - Configuracoes (app de sistema)
 *
 * Aplicativo grafico que reune as funcionalidades que antes eram comandos
 * do shell: atualizar, rede, sistema e sobre. Fontes em
 * aplicativos/configuracoes/:
 *   configuracoes.sapp  entrada, instancias, eventos e acoes da janela
 *   interface.sapp      fonte, texto, layout e desenho da janela
 *   atualizar.sapp      consulta o GitHub Releases e instala o pacote .auto
 *   rede.sapp           le os dados da placa de rede (SYS_REDE_INFO)
 *   sistema.sapp        relogio, memoria livre, video e disco (SYS_*)
 *   aplicativos.sapp    lista os apps nativos (.sapp) e instalados (.app)
 *   sobre.sapp          le os dados do sistema (SYS_SOBRE)
 *
 * O app e compilado como executavel SEPARADO (/sapp/configuracoes.sapp na
 * ISO) e carregado na area reservada da imagem quando o shell roda
 * "configuracoes".
 */
#ifndef MAILOS_CONFIGURACOES_H
#define MAILOS_CONFIGURACOES_H

#include "mailos_abi.h"
#include "mailos_syscall.h"
#include "fer.fer"

typedef unsigned int u32;
typedef unsigned char u8;

#define cfg_syscall(num, a1, a2, a3) mailos_syscall((num), (a1), (a2), (a3))

#define CFG_MAX_INSTANCIAS 2
#define CFG_FONTE_TAMANHO  (256 * 24 * 2)
#define CFG_FILA_EVENTOS   16

/* secoes mostradas na barra lateral */
#define CFG_SECAO_ATUALIZAR  0
#define CFG_SECAO_REDE       1
#define CFG_SECAO_SISTEMA    2
#define CFG_SECAO_APLICATIVOS 3
#define CFG_SECAO_SOBRE      4
#define CFG_SECAO_TOTAL      5

/* origem do sistema (SYS_SOBRE) */
#define CFG_ORIGEM_ISO   1
#define CFG_ORIGEM_DISCO 2

/* dialogos de confirmacao */
#define CFG_DIALOGO_NENHUM   0
#define CFG_DIALOGO_INSTALAR 1
#define CFG_DIALOGO_REINICIAR 2

/* acoes dos botoes */
#define CFG_ACAO_VERIFICAR 1
#define CFG_ACAO_INSTALAR  2
#define CFG_ACAO_REINICIAR 3
#define CFG_ACAO_REDE      4

/* Fonte de texto: 12x24 do sistema (arquivo) ou 5x7 embutida (reserva). */
typedef struct {
    const unsigned char *dados;   /* 0 = usa a fonte 5x7 embutida */
    int largura, altura, escala;
} cfg_fonte_t;

/* Estado de uma instancia de Configuracoes. */
typedef struct {
    int janela;
    int largura, altura;            /* area interna atual */
    int secao;                     /* CFG_SECAO_* */
    int hover_secao;               /* secao sob o mouse (-1 = nenhuma) */
    int botao_hover;               /* botao sob o mouse (-1 = nenhum) */
    int botao_pressionado;
    int precisa_redesenhar;
    u32 origem;                    /* CFG_ORIGEM_* */

    char mensagem[128];            /* status/resultado da ultima acao */
    int mensagem_erro;

    /* Atualizar */
    pacote_atualizacao_t pacotes[ATUALIZACOES_MAXIMO];
    int total_pacotes;
    int pacote_selecionado;
    int pacote_hover;
    int rolagem_pacotes;
    int listou;                    /* ja consultou o GitHub nesta instancia */
    int instalado;                 /* pacote aplicado: oferece reiniciar */

    /* operacao demorada (consultar/baixar/aplicar) em andamento no nucleo */
    int operacao_ativa;
    int operacao_listando;
    operacao_status_t operacao;

    /* Rede */
    info_rede_t rede;
    int rede_ok;

    /* Sistema (relogio, memoria, video e disco montado) */
    char hora[32];
    u32 memoria_livre;
    info_video_modo_t video;
    int video_ok;
    char disco_montado[16];
    int disco_ok;

    /* Aplicativos (nativos .sapp e externos .app) */
    info_app_t apps[MAILOS_APPS_MAXIMO];
    int total_apps;
    int app_selecionado;            /* item clicado: mostra os detalhes (-1 = nenhum) */
    int apps_lista_y;               /* inicio da lista no desenho (usado no clique) */
    int apps_area_altura;           /* altura da area rolavel da lista */
    int apps_visiveis;             /* linhas que cabem na area */
    int apps_rolagem;              /* primeira linha visivel */

    /* Sobre */
    info_sistema_t sistema;
    int sistema_ok;

    /* dialogo de confirmacao */
    int dialogo;                   /* CFG_DIALOGO_* */
    int dialogo_hover;             /* 0 nenhum; 1 cancelar; 2 confirmar */
    int dlg_x, dlg_y, dlg_largura, dlg_altura;
    int dlg_cancelar_x, dlg_cancelar_y, dlg_cancelar_largura, dlg_cancelar_altura;
    int dlg_confirmar_x, dlg_confirmar_y, dlg_confirmar_largura, dlg_confirmar_altura;

    /* metricas do layout, recalculadas a cada desenho */
    int rodape_altura;
    int barra_lateral;
    int secao_y[CFG_SECAO_TOTAL], secao_altura;
    int conteudo_x, conteudo_y, conteudo_largura, conteudo_altura;
    int linha_altura;
    int lista_y, lista_altura, itens_visiveis;
    int botao_y, botao_altura;
    int botao_x[4], botao_largura[4], botao_acao[4], botoes_visiveis;
} cfg_estado_t;

extern cfg_estado_t cfg;
extern cfg_fonte_t cfg_fonte;

/* interface.sapp */
void cfg_fonte_carregar(void);
int  cfg_texto_altura(void);
int  cfg_texto_avanco(void);
int  cfg_texto_largura(const char *texto);
void cfg_texto(fer_buffer_t *b, int x, int y, const char *texto, u32 cor);
void cfg_texto_limite(fer_buffer_t *b, int x, int y, const char *texto,
                      u32 cor, int maximo);
void cfg_numero_texto(u32 valor, char *saida, int maximo);
void cfg_ip_texto(u32 ip, char *saida, int maximo);
void cfg_mac_texto(const u8 *mac, char *saida, int maximo);
void cfg_tamanho_texto(u32 bytes, char *saida, int maximo);
void cfg_metricas(void);
int  cfg_desenhar(void);
int  cfg_apps_barra_clique(int x, int y);

/* atualizar.sapp */
void cfg_atualizar_consultar(void);
void cfg_atualizar_aplicar(void);
void cfg_atualizar_pendente(void);
void cfg_operacao_passo(void);

/* rede.sapp */
void cfg_rede_consultar(void);

/* sistema.sapp */
void cfg_sistema_consultar(void);

/* aplicativos.sapp */
void cfg_apps_consultar(void);
int  cfg_app_comando(const char *nome, char *saida, int maximo);

/* sobre.sapp */
void cfg_sobre_consultar(void);

/* configuracoes.sapp */
void cfg_definir_mensagem(const char *texto, int erro);
void cfg_abrir_secao(int secao);
int  cfg_iniciar(void);   /* abre uma instancia; retorna o id ou -1 */
void cfg_bombear(void);   /* um passo de cada instancia aberta */
int  cfg_abertos(void);   /* quantas instancias estao abertas */

#endif
