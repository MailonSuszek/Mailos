/* Mailos Beta v0.1 - cliente HTTP/1.1 minimo (sobre o TCP do nucleo) */
#ifndef MAILOS_HTTP_H
#define MAILOS_HTTP_H

#include "tipos.h"

#define HTTP_PORTA_PADRAO 80
#define HTTP_TIPO_MAX     63
#define HTTP_LOCAL_MAX    4095

/* Pedido/resposta do cliente HTTP (GET). O chamador preenche os campos de
 * entrada e fornece o buffer do corpo; o kernel preenche os de saida.
 * A estrutura e espelhada no shell de usuario (src/userspace/shell.c):
 * qualquer mudanca aqui tem que ser copiada la, com o mesmo layout. */
typedef struct {
    /* entrada */
    const char *host;    /* nome DNS ou IP literal (ex.: "github.com") */
    const char *caminho; /* ex.: "/" ou "/repos/usuario/projeto/releases/latest" */
    u32 porta;           /* 0 = 80 */
    u8 *corpo;           /* onde guardar o corpo da resposta */
    u32 capacidade;      /* tamanho maximo guardado do corpo */
    u32 timeout_ms;      /* 0 = 10000 */
    /* saida */
    int status;          /* codigo HTTP (200, 301, ...) */
    int total;           /* bytes do corpo recebidos (pode passar da capacidade) */
    char tipo[HTTP_TIPO_MAX + 1];   /* Content-Type */
    char local[HTTP_LOCAL_MAX + 1]; /* Location (redirect) */
} http_pedido_t;

/* Faz um GET HTTP/1.1. Retorno: 0 = resposta lida (ver status),
 * -1 = rede/DNS, -2 = conexao, -3 = envio, -4 = resposta invalida/timeout,
 * -6 = Location do redirect nao coube no buffer (nao tente seguir). */
int http_obter(http_pedido_t *pedido);

/* Igual ao http_obter, mas por HTTPS (TLS 1.3, porta padrao 443).
 * O certificado do servidor nao e validado nesta etapa. */
int https_obter(http_pedido_t *pedido);

#endif
