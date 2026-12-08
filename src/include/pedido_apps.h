/* Mailos Beta v0.1 - pedidos entre aplicativos de usuario
 *
 * O Gerenciador de Arquivos nao carrega outros apps: ele deixa um pedido
 * nesta area (definida no shell, sempre residente na imagem) e o shell, na
 * ociosidade, carrega o .sapp necessario e atende. Todos os processos de
 * usuario rodam na mesma imagem, entao a memoria e comum.
 */
#ifndef MAILOS_PEDIDO_APPS_H
#define MAILOS_PEDIDO_APPS_H

#define PEDIDO_CAMINHO_MAX 256

typedef struct {
    int abrir_foto;                     /* 1 = abrir o visualizador de fotos */
    char caminho[PEDIDO_CAMINHO_MAX];    /* arquivo .img pedido */
} pedido_apps_t;

/* Definido em src/userspace/shell.c. */
extern pedido_apps_t pedido_apps;

#endif
