/* Mailos Beta v0.1 - protocolo entre o shell, o servidor grafico e libjanela
 *
 * E um contrato de usuario (ring 3 -> ring 3), separado da ABI do nucleo:
 * as mensagens viajam pela fila IPC "grafico" e a tabela de superficies fica
 * na imagem compartilhada pelos processos de usuario.
 */
#ifndef MAILOS_GRAFICO_PROTOCOLO_H
#define MAILOS_GRAFICO_PROTOCOLO_H

#define JANELA_MAXIMO 2

/* tipos de mensagem da fila "grafico" */
#define GRAF_SUPERFICIE        3
#define GRAF_LIMPAR            4
#define GRAF_PAUSAR            5
#define GRAF_RETOMAR           6
#define GRAF_JANELA_ABRIR      7
#define GRAF_CONTEUDO_ATUALIZAR 8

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

#endif
