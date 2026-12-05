/* Mailos Beta v0.1 - cliente TLS 1.3 minimo */
#ifndef MAILOS_TLS_H
#define MAILOS_TLS_H

#include "tipos.h"

#define TLS_PORTA_PADRAO 443
#define TLS_MAX_REGISTRO 512 /* texto claro maximo enviado por registro */

typedef struct {
    u16 porta_local;
    /* chaves do handshake */
    u8  chave_cliente[16], iv_cliente[12];
    u8  chave_servidor[16], iv_servidor[12];
    u64 sequencia_cliente, sequencia_servidor;
    /* chaves de aplicacao */
    u8  app_chave_cliente[16], app_iv_cliente[12];
    u8  app_chave_servidor[16], app_iv_servidor[12];
    u64 app_sequencia_cliente, app_sequencia_servidor;
    /* buffer do registro (kmalloc em tls_conectar, liberado em tls_fechar) */
    u8  *buffer_registro;
    u32 pendente_inicio, pendente_fim;
    int pronto;
} tls_sessao_t;

/* Conecta em host:porta (ip ja resolvido) e faz o handshake TLS 1.3.
 * ATENCAO: nesta etapa o certificado do servidor NAO e validado.
 * Retorno: 0 ok; -1 parametros; -2 TCP; -3 handshake/memoria. */
int  tls_conectar(tls_sessao_t *sessao, const char *host, u32 ip,
                  u16 porta, u32 timeout_ms);

/* Dados de aplicacao (registros tipo 23). tls_receber: >0 bytes, 0 em
 * timeout/fim, -1 em erro. tls_enviar: bytes enviados ou -1. */
int  tls_enviar(tls_sessao_t *sessao, const u8 *dados, u32 tamanho);
int  tls_receber(tls_sessao_t *sessao, u8 *dados, u32 capacidade, u32 timeout_ms);

/* Encerra a conexao TCP e libera o buffer da sessao. */
int  tls_fechar(tls_sessao_t *sessao);

#endif
