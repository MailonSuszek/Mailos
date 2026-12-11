/* Mailos Beta v0.1 - API para aplicativos EXTERNOS (.app)
 *
 * Os .app instalados rodam na MESMA imagem do shell, mas sao compilados
 * separados: nao conhecem os simbolos das bibliotecas graficas do shell. O
 * shell passa esta tabela (ponteiros para as funcoes ja carregadas) no
 * momento de executar o app; o app declara so a estrutura e chama pela
 * tabela. Assim um .app baixado depois pode abrir janela e desenhar sem
 * depender de enderecos fixos.
 */
#ifndef MAILOS_API_APPS_H
#define MAILOS_API_APPS_H

#include "janela.jan"

#define API_APPS_VERSAO 1

typedef struct {
    unsigned int versao;   /* API_APPS_VERSAO */

    /* janelas (libjanela.jan) */
    int (*janela_abrir)(const char *titulo, int x, int y, int largura,
                        int altura);
    int (*janela_ativa)(int janela);
    int (*janela_superficie)(int janela, janela_superficie_t *saida);
    int (*janela_buffer)(int janela, fer_buffer_t *saida);
    int (*janela_atualizar)(int janela, int x, int y, int largura, int altura);
    int (*janela_evento_janela)(int janela, grafico_evento_t *saida);

    /* desenho (libfer.fer) */
    void (*fer_limpar)(fer_buffer_t *b, fer_cor_t cor);
    void (*fer_retangulo)(fer_buffer_t *b, int x, int y, int largura,
                          int altura, fer_cor_t cor);
    void (*fer_ponto)(fer_buffer_t *b, int x, int y, fer_cor_t cor);
} api_apps_t;

#endif
