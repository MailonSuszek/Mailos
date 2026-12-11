/* Mailos Beta v0.1 - cliente HTTP/1.1 minimo sobre o TCP do nucleo
 *
 * Faz um GET, le a resposta e guarda o corpo no buffer do chamador.
 * Trata Content-Length, Transfer-Encoding: chunked e corpo ate fechar a
 * conexao. Nao segue redirect: devolve o status e o Location.
 */
#include "http.h"
#include "rede.h"
#include "tls.h"
#include "string.h"
#include "serial.h"
#include "console.h"
#include "operacao.h"

#define HTTP_RX_LOTE    512
#define HTTP_LINHA_MAX  4096
#define HTTP_PEDIDO_MAX 4096

typedef enum {
    ESTADO_STATUS,
    ESTADO_CABECALHOS,
    ESTADO_CORPO,
    ESTADO_CHUNK_TAMANHO,
    ESTADO_CHUNK_DADOS,
    ESTADO_CHUNK_FIM,
    ESTADO_FIM,
    ESTADO_ERRO
} estado_http_t;

static char minusculo(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

/* se a linha e "nome: valor" (sem diferenciar maiusculas), aponta o valor */
static int cabecalho_eh(const char *linha, const char *nome, const char **valor)
{
    u32 i = 0;
    while (nome[i]) {
        if (minusculo(linha[i]) != minusculo(nome[i])) return 0;
        i++;
    }
    if (linha[i] != ':') return 0;
    i++;
    while (linha[i] == ' ') i++;
    *valor = linha + i;
    return 1;
}

static void copiar_texto(char *destino, u32 tamanho, const char *origem)
{
    u32 i = 0;
    if (!tamanho) return;
    while (origem[i] && i + 1 < tamanho) {
        destino[i] = origem[i];
        i++;
    }
    destino[i] = 0;
}

static u32 texto_para_u32(const char *texto)
{
    u32 valor = 0;
    while (*texto >= '0' && *texto <= '9') {
        valor = valor * 10 + (u32)(*texto - '0');
        texto++;
    }
    return valor;
}

static u32 texto_para_hex(const char *texto)
{
    u32 valor = 0;
    for (;;) {
        char c = *texto;
        u32 digito;
        if (c >= '0' && c <= '9') digito = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') digito = (u32)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') digito = (u32)(c - 'A' + 10);
        else break;
        valor = valor * 16 + digito;
        texto++;
    }
    return valor;
}

static int enviar_pedido(u16 porta_local, const char *host, const char *caminho)
{
    char pedido[HTTP_PEDIDO_MAX];
    if (strlen(host) + strlen(caminho) + 100 > sizeof(pedido)) return -1;
    strcpy(pedido, "GET ");
    strcat(pedido, caminho);
    strcat(pedido, " HTTP/1.1\r\nHost: ");
    strcat(pedido, host);
    strcat(pedido, "\r\nUser-Agent: Mailos/0.1\r\nAccept: */*\r\n"
                   "Connection: close\r\n\r\n");
    return rede_tcp_enviar(porta_local, (const u8 *)pedido, (u32)strlen(pedido));
}

int http_obter(http_pedido_t *pedido)
{
    if (!pedido || !pedido->host || !pedido->caminho || !pedido->corpo ||
        !pedido->capacidade) return -1;
    u32 porta = pedido->porta ? pedido->porta : HTTP_PORTA_PADRAO;
    if (porta > 0xFFFF) return -1;
    u32 timeout = pedido->timeout_ms ? pedido->timeout_ms : 10000;

    u32 ip;
    if (!rede_analisar_ip(pedido->host, &ip)) {
        if (rede_resolver(pedido->host, &ip, timeout) != 1) return -1;
    }
    int conexao = rede_tcp_conectar(ip, (u16)porta, 0, timeout);
    if (conexao < 0) return -2;
    u16 porta_local = (u16)conexao;

    if (enviar_pedido(porta_local, pedido->host, pedido->caminho) < 0) {
        rede_tcp_fechar(porta_local);
        return -3;
    }

    pedido->status = 0;
    pedido->total = 0;
    pedido->tipo[0] = 0;
    pedido->local[0] = 0;

    estado_http_t estado = ESTADO_STATUS;
    char linha[HTTP_LINHA_MAX];
    u32 tam_linha = 0;
    u8 lote[HTTP_RX_LOTE];
    u32 inicio = 0, fim = 0;
    u32 restante = 0, restante_chunk = 0, total = 0, guardado = 0;
    u32 esperado = 0;
    u32 crlf_lido = 0;
    int tem_comprimento = 0;
    int chunked = 0;
    int linha_estourou = 0;
    int local_truncado = 0;

    while (estado != ESTADO_FIM && estado != ESTADO_ERRO) {
        if (inicio >= fim) {
            int lido = rede_tcp_receber(porta_local, lote, sizeof(lote), timeout);
            if (lido > 0) {
                inicio = 0;
                fim = (u32)lido;
            } else if (lido == 0) {
                estado = ESTADO_ERRO; /* timeout */
                pedido->status = -5;
                break;
            } else if (estado == ESTADO_CORPO && !tem_comprimento) {
                estado = ESTADO_FIM;  /* corpo sem tamanho: vai ate fechar */
                break;
            } else {
                serial_escrever("[http dbg] conexao fechou no meio\n");
                console_escrever("[http dbg] conexao fechou no meio\n");
                estado = ESTADO_ERRO; /* fechou no meio da resposta */
                break;
            }
        }

        if (estado == ESTADO_CORPO) {
            u32 consumir = fim - inicio;
            if (tem_comprimento && consumir > restante) consumir = restante;
            u32 caber = pedido->capacidade - guardado;
            u32 copiar = consumir > caber ? caber : consumir;
            if (copiar) {
                memcpy(pedido->corpo + guardado, lote + inicio, copiar);
                guardado += copiar;
            }
            inicio += consumir;
            total += consumir;
            operacao_progresso(total, esperado, MAILOS_OPERACAO_FASE_BAIXAR);
            if (tem_comprimento) {
                restante -= consumir;
                if (!restante) estado = ESTADO_FIM;
            }
            continue;
        }

        if (estado == ESTADO_CHUNK_DADOS) {
            u32 disponivel = fim - inicio;
            u32 consumir = disponivel < restante_chunk ? disponivel : restante_chunk;
            u32 caber = pedido->capacidade - guardado;
            u32 copiar = consumir > caber ? caber : consumir;
            if (copiar) {
                memcpy(pedido->corpo + guardado, lote + inicio, copiar);
                guardado += copiar;
            }
            inicio += consumir;
            total += consumir;
            operacao_progresso(total, esperado, MAILOS_OPERACAO_FASE_BAIXAR);
            restante_chunk -= consumir;
            if (!restante_chunk) estado = ESTADO_CHUNK_FIM;
            continue;
        }

        u8 c = lote[inicio++];

        if (estado == ESTADO_CHUNK_FIM) {
            /* CRLF depois dos dados do chunk */
            if (c == '\r' || c == '\n') {
                if (++crlf_lido == 2) {
                    crlf_lido = 0;
                    tam_linha = 0;
                    estado = ESTADO_CHUNK_TAMANHO;
                }
            } else {
                estado = ESTADO_ERRO;
            }
            continue;
        }

        /* estados de linha: status, cabecalhos e tamanho do chunk */
        if (c != '\n') {
            if (tam_linha < HTTP_LINHA_MAX - 1) linha[tam_linha++] = (char)c;
            else linha_estourou = 1; /* excedente ignorado: marca truncamento */
            continue;
        }
        linha[tam_linha] = 0;
        if (tam_linha && linha[tam_linha - 1] == '\r') linha[--tam_linha] = 0;
        tam_linha = 0;
        if (linha_estourou) {
            /* so o Location importa: se foi ele que nao coube, o redirect
             * seria seguido com URL quebrada (404/403 no servidor) */
            const char *valor;
            if (cabecalho_eh(linha, "location", &valor)) local_truncado = 1;
            linha_estourou = 0;
        }

        if (estado == ESTADO_STATUS) {
            if (linha[0] != 'H' || linha[8] != ' ') {
                serial_escrever("[http dbg] status invalida: ");
                serial_escrever(linha);
                serial_escrever("\n");
                console_escrever("[http dbg] status invalida: ");
                console_escrever(linha);
                console_escrever("\n");
                estado = ESTADO_ERRO;
                continue;
            }
            pedido->status = (int)texto_para_u32(linha + 9);
            estado = ESTADO_CABECALHOS;
        } else if (estado == ESTADO_CABECALHOS) {
            if (!linha[0]) {
                if (local_truncado) {
                    serial_escrever("[http dbg] Location do redirect truncado\n");
                    console_escrever("http: Location do redirect maior que o buffer\n");
                    estado = ESTADO_ERRO;
                    continue;
                }
                if (chunked) estado = ESTADO_CHUNK_TAMANHO;
                else if (tem_comprimento && !restante) estado = ESTADO_FIM;
                else estado = ESTADO_CORPO;
                continue;
            }
            const char *valor;
            if (cabecalho_eh(linha, "content-length", &valor)) {
                restante = texto_para_u32(valor);
                esperado = restante;
                tem_comprimento = 1;
            } else if (cabecalho_eh(linha, "transfer-encoding", &valor)) {
                if (minusculo(valor[0]) == 'c') chunked = 1; /* chunked */
            } else if (cabecalho_eh(linha, "location", &valor)) {
                copiar_texto(pedido->local, sizeof(pedido->local), valor);
            } else if (cabecalho_eh(linha, "content-type", &valor)) {
                copiar_texto(pedido->tipo, sizeof(pedido->tipo), valor);
            }
        } else { /* ESTADO_CHUNK_TAMANHO */
            restante_chunk = texto_para_hex(linha);
            if (!restante_chunk) estado = ESTADO_FIM; /* ultimo chunk */
            else estado = ESTADO_CHUNK_DADOS;
        }
    }

    rede_tcp_fechar(porta_local);
    pedido->total = (int)total;
    if (estado == ESTADO_ERRO) {
        if (local_truncado) return -6;
        return pedido->status == -5 ? -5 : -4;
    }
    return 0;
}

static int enviar_pedido_tls(tls_sessao_t *sessao, const char *host, const char *caminho)
{
    char pedido[HTTP_PEDIDO_MAX];
    if (strlen(host) + strlen(caminho) + 100 > sizeof(pedido)) return -1;
    strcpy(pedido, "GET ");
    strcat(pedido, caminho);
    strcat(pedido, " HTTP/1.1\r\nHost: ");
    strcat(pedido, host);
    strcat(pedido, "\r\nUser-Agent: Mailos/0.1\r\nAccept: */*\r\n"
                   "Connection: close\r\n\r\n");
    return tls_enviar(sessao, (const u8 *)pedido, (u32)strlen(pedido));
}

int https_obter(http_pedido_t *pedido)
{
    if (!pedido || !pedido->host || !pedido->caminho || !pedido->corpo ||
        !pedido->capacidade) return -1;
    u32 porta = pedido->porta ? pedido->porta : 443;
    if (porta > 0xFFFF) return -1;
    u32 timeout = pedido->timeout_ms ? pedido->timeout_ms : 15000;

    u32 ip;
    if (!rede_analisar_ip(pedido->host, &ip)) {
        if (rede_resolver(pedido->host, &ip, timeout) != 1) return -1;
    }

    tls_sessao_t sessao;
    if (tls_conectar(&sessao, pedido->host, ip, (u16)porta, timeout) != 0)
        return -2;

    if (enviar_pedido_tls(&sessao, pedido->host, pedido->caminho) < 0) {
        tls_fechar(&sessao);
        return -3;
    }

    pedido->status = 0;
    pedido->total = 0;
    pedido->tipo[0] = 0;
    pedido->local[0] = 0;

    estado_http_t estado = ESTADO_STATUS;
    char linha[HTTP_LINHA_MAX];
    u32 tam_linha = 0;
    u8 lote[HTTP_RX_LOTE];
    u32 inicio = 0, fim = 0;
    u32 restante = 0, restante_chunk = 0, total = 0, guardado = 0;
    u32 esperado = 0;
    u32 crlf_lido = 0;
    int tem_comprimento = 0;
    int chunked = 0;
    int linha_estourou = 0;
    int local_truncado = 0;

    while (estado != ESTADO_FIM && estado != ESTADO_ERRO) {
        if (inicio >= fim) {
            int lido = tls_receber(&sessao, lote, sizeof(lote), timeout);
            if (lido > 0) {
                inicio = 0;
                fim = (u32)lido;
            } else if (lido == 0) {
                estado = ESTADO_ERRO; /* timeout */
                pedido->status = -5;
                break;
            } else if (estado == ESTADO_CORPO && !tem_comprimento) {
                estado = ESTADO_FIM;  /* corpo sem tamanho: vai ate fechar */
                break;
            } else {
                serial_escrever("[http dbg] conexao fechou no meio\n");
                console_escrever("[http dbg] conexao fechou no meio\n");
                estado = ESTADO_ERRO; /* fechou no meio da resposta */
                break;
            }
        }

        if (estado == ESTADO_CORPO) {
            u32 consumir = fim - inicio;
            if (tem_comprimento && consumir > restante) consumir = restante;
            u32 caber = pedido->capacidade - guardado;
            u32 copiar = consumir > caber ? caber : consumir;
            if (copiar) {
                memcpy(pedido->corpo + guardado, lote + inicio, copiar);
                guardado += copiar;
            }
            inicio += consumir;
            total += consumir;
            operacao_progresso(total, esperado, MAILOS_OPERACAO_FASE_BAIXAR);
            if (tem_comprimento) {
                restante -= consumir;
                if (!restante) estado = ESTADO_FIM;
            }
            continue;
        }

        if (estado == ESTADO_CHUNK_DADOS) {
            u32 disponivel = fim - inicio;
            u32 consumir = disponivel < restante_chunk ? disponivel : restante_chunk;
            u32 caber = pedido->capacidade - guardado;
            u32 copiar = consumir > caber ? caber : consumir;
            if (copiar) {
                memcpy(pedido->corpo + guardado, lote + inicio, copiar);
                guardado += copiar;
            }
            inicio += consumir;
            total += consumir;
            operacao_progresso(total, esperado, MAILOS_OPERACAO_FASE_BAIXAR);
            restante_chunk -= consumir;
            if (!restante_chunk) estado = ESTADO_CHUNK_FIM;
            continue;
        }

        u8 c = lote[inicio++];

        if (estado == ESTADO_CHUNK_FIM) {
            if (c == '\r' || c == '\n') {
                if (++crlf_lido == 2) {
                    crlf_lido = 0;
                    tam_linha = 0;
                    estado = ESTADO_CHUNK_TAMANHO;
                }
            } else {
                estado = ESTADO_ERRO;
            }
            continue;
        }

        if (c != '\n') {
            if (tam_linha < HTTP_LINHA_MAX - 1) linha[tam_linha++] = (char)c;
            else linha_estourou = 1; /* excedente ignorado: marca truncamento */
            continue;
        }
        linha[tam_linha] = 0;
        if (tam_linha && linha[tam_linha - 1] == '\r') linha[--tam_linha] = 0;
        tam_linha = 0;
        if (linha_estourou) {
            /* so o Location importa: se foi ele que nao coube, o redirect
             * seria seguido com URL quebrada (404/403 no servidor) */
            const char *valor;
            if (cabecalho_eh(linha, "location", &valor)) local_truncado = 1;
            linha_estourou = 0;
        }

        if (estado == ESTADO_STATUS) {
            if (linha[0] != 'H' || linha[8] != ' ') {
                serial_escrever("[http dbg] status invalida: ");
                serial_escrever(linha);
                serial_escrever("\n");
                console_escrever("[http dbg] status invalida: ");
                console_escrever(linha);
                console_escrever("\n");
                estado = ESTADO_ERRO;
                continue;
            }
            pedido->status = (int)texto_para_u32(linha + 9);
            estado = ESTADO_CABECALHOS;
        } else if (estado == ESTADO_CABECALHOS) {
            if (!linha[0]) {
                if (local_truncado) {
                    serial_escrever("[http dbg] Location do redirect truncado\n");
                    console_escrever("http: Location do redirect maior que o buffer\n");
                    estado = ESTADO_ERRO;
                    continue;
                }
                if (chunked) estado = ESTADO_CHUNK_TAMANHO;
                else if (tem_comprimento && !restante) estado = ESTADO_FIM;
                else estado = ESTADO_CORPO;
                continue;
            }
            const char *valor;
            if (cabecalho_eh(linha, "content-length", &valor)) {
                restante = texto_para_u32(valor);
                esperado = restante;
                tem_comprimento = 1;
            } else if (cabecalho_eh(linha, "transfer-encoding", &valor)) {
                if (minusculo(valor[0]) == 'c') chunked = 1;
            } else if (cabecalho_eh(linha, "location", &valor)) {
                copiar_texto(pedido->local, sizeof(pedido->local), valor);
            } else if (cabecalho_eh(linha, "content-type", &valor)) {
                copiar_texto(pedido->tipo, sizeof(pedido->tipo), valor);
            }
        } else {
            restante_chunk = texto_para_hex(linha);
            if (!restante_chunk) estado = ESTADO_FIM;
            else estado = ESTADO_CHUNK_DADOS;
        }
    }

    tls_fechar(&sessao);
    pedido->total = (int)total;
    if (estado == ESTADO_ERRO) {
        if (local_truncado) return -6;
        return pedido->status == -5 ? -5 : -4;
    }
    return 0;
}
