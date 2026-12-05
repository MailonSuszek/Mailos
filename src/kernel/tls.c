/* Mailos Beta v0.1 - cliente TLS 1.3 minimo
 *
 * Handshake do cliente (sem PSK, sem HelloRetryRequest, sem renegociacao):
 *   ClientHello -> ServerHello -> {EncryptedExtensions, Certificate,
 *   CertificateVerify, Finished} -> Finished do cliente.
 * Camada de registros com AES-128-GCM (TLS_AES_128_GCM_SHA256).
 *
 * ATENCAO: nesta etapa o certificado do servidor NAO e validado (a cadeia
 * X.509 e apenas ignorada). Sem isso o canal nao protege contra MITM;
 * a validacao entra na proxima etapa.
 */
#include "tls.h"
#include "crypto.h"
#include "rede.h"
#include "string.h"
#include "heap.h"

#define TLS_MAX_CIFRADO (16384 + 256)

#define TIPO_HANDSHAKE 22
#define TIPO_ALERTA    21
#define TIPO_APP       23

/* ------------------------------- utilidades ------------------------------ */

static void xor_nonce(const u8 iv[12], u64 sequencia, u8 nonce[12])
{
    memcpy(nonce, iv, 12);
    for (int i = 0; i < 8; i++)
        nonce[11 - i] ^= (u8)(sequencia >> (i * 8));
}

static int receber_exato(tls_sessao_t *s, u8 *destino, u32 tamanho, u32 timeout)
{
    u32 total = 0;
    while (total < tamanho) {
        int lido = rede_tcp_receber(s->porta_local, destino + total,
                                    tamanho - total, timeout);
        if (lido <= 0) return 0;
        total += (u32)lido;
    }
    return 1;
}

/* HKDF-Expand-Label do TLS 1.3 (RFC 8446, secao 7.1) */
static void expandir_rotulo(const u8 *segredo, const char *rotulo,
                            const u8 *contexto, u32 tam_contexto,
                            u8 *saida, u32 tam_saida)
{
    u8 info[96];
    u32 tam_rotulo = (u32)strlen(rotulo);
    u32 pos = 0;
    info[pos++] = (u8)(tam_saida >> 8);
    info[pos++] = (u8)(tam_saida & 0xFF);
    info[pos++] = (u8)(6 + tam_rotulo);
    memcpy(info + pos, "tls13 ", 6);
    pos += 6;
    memcpy(info + pos, rotulo, tam_rotulo);
    pos += tam_rotulo;
    info[pos++] = (u8)tam_contexto;
    if (tam_contexto) {
        memcpy(info + pos, contexto, tam_contexto);
        pos += tam_contexto;
    }
    hkdf_expansao(segredo, info, pos, saida, tam_saida);
}

/* ----------------------------- camada de registros ------------------------ */

static int enviar_registro(tls_sessao_t *s, const u8 *dados, u32 tamanho,
                           u8 tipo, const u8 chave[16], const u8 iv[12],
                           u64 *sequencia)
{
    u8 buffer[5 + TLS_MAX_REGISTRO + 1 + 16];
    if (tamanho > TLS_MAX_REGISTRO) return 0;
    u32 cifrado = tamanho + 1;
    u32 registro = cifrado + 16;
    buffer[0] = TIPO_APP;
    buffer[1] = 0x03;
    buffer[2] = 0x03;
    buffer[3] = (u8)(registro >> 8);
    buffer[4] = (u8)(registro & 0xFF);
    memcpy(buffer + 5, dados, tamanho);
    buffer[5 + tamanho] = tipo;

    u8 nonce[12];
    xor_nonce(iv, *sequencia, nonce);
    (*sequencia)++;

    aes128_ctx_t ctx;
    u8 etiqueta[16];
    aes128_expandir_chave(&ctx, chave);
    aes128_gcm_encriptar(&ctx, nonce, buffer + 5, cifrado, buffer, 5,
                         buffer + 5, etiqueta);
    memcpy(buffer + 5 + cifrado, etiqueta, 16);
    return rede_tcp_enviar(s->porta_local, buffer, 5 + registro) ==
           (int)(5 + registro);
}

/* Le um registro cifrado e devolve o conteudo em plano. Retorno: bytes (>0),
 * 0 em timeout/fim da conexao, -1 em registro invalido. */
static int receber_registro(tls_sessao_t *s, u8 *plano, u32 capacidade,
                            int *tipo_interno, int aplicacao, u32 timeout)
{
    for (;;) {
        u8 cabecalho[5];
        if (!receber_exato(s, cabecalho, 5, timeout)) return 0;
        u32 tam = ((u32)cabecalho[3] << 8) | cabecalho[4];
        if (cabecalho[0] == 20) { /* change_cipher_spec: ignora */
            u8 lixo[64];
            if (tam > sizeof(lixo) || !receber_exato(s, lixo, tam, timeout)) return -1;
            continue;
        }
        if (cabecalho[0] != TIPO_APP) return -1;
        if (tam < 17 || tam > TLS_MAX_CIFRADO) return -1;
        if (!receber_exato(s, plano, tam, timeout)) return 0;

        const u8 *chave = aplicacao ? s->app_chave_servidor : s->chave_servidor;
        const u8 *iv = aplicacao ? s->app_iv_servidor : s->iv_servidor;
        u64 *sequencia = aplicacao ? &s->app_sequencia_servidor
                                   : &s->sequencia_servidor;
        u8 nonce[12];
        xor_nonce(iv, *sequencia, nonce);
        (*sequencia)++;

        aes128_ctx_t ctx;
        u8 etiqueta[16];
        aes128_expandir_chave(&ctx, chave);
        memcpy(etiqueta, plano + tam - 16, 16);
        /* decifra no proprio buffer (o GCM le o cifrado antes de escrever) */
        if (!aes128_gcm_decriptar(&ctx, nonce, plano, tam - 16, cabecalho, 5,
                                 plano, etiqueta))
            return -1;
        u32 conteudo = tam - 16;
        while (conteudo && plano[conteudo - 1] == 0) conteudo--;
        if (!conteudo) return -1;
        *tipo_interno = plano[conteudo - 1];
        conteudo--;
        if (conteudo > capacidade) conteudo = capacidade;
        return (int)conteudo;
    }
}

/* ------------------------------- ClientHello ------------------------------ */

static int montar_client_hello(u8 *saida, u32 maximo, const char *host,
                               const u8 chave_publica[32])
{
    u8 aleatorio[32];
    u8 sessao[32];
    crypto_aleatorio(aleatorio, sizeof(aleatorio));
    crypto_aleatorio(sessao, sizeof(sessao));

    static const u16 algoritmos[] = {
        0x0403, /* ecdsa_secp256r1_sha256 */
        0x0804, /* rsa_pss_rsae_sha256 */
        0x0401, /* rsa_pkcs1_sha256 */
        0x0503, /* ecdsa_secp384r1_sha384 */
        0x0805  /* rsa_pss_rsae_sha384 */
    };
    u32 tam_host = (u32)strlen(host);
    u32 tam_alg = (u32)sizeof(algoritmos);
    if (tam_host > 200) return 0;

    u32 tam_ext = (4 + 2 + 1 + 2 + tam_host)  /* server_name */
                  + (4 + 2 + 2)              /* supported_groups */
                  + (4 + 2 + tam_alg)        /* signature_algorithms */
                  + (4 + 2 + 2 + 2 + 32)     /* key_share */
                  + (4 + 1 + 2);             /* supported_versions */
    u32 corpo = 2 + 32 + 1 + 32 + 2 + 2 + 1 + 1 + 2 + tam_ext;
    u32 total = 4 + corpo;
    if (total > maximo) return 0;

    u32 pos = 0;
    saida[pos++] = 1; /* ClientHello */
    saida[pos++] = (u8)(corpo >> 16);
    saida[pos++] = (u8)(corpo >> 8);
    saida[pos++] = (u8)corpo;
    saida[pos++] = 0x03;
    saida[pos++] = 0x03;
    memcpy(saida + pos, aleatorio, 32);
    pos += 32;
    saida[pos++] = 32;
    memcpy(saida + pos, sessao, 32);
    pos += 32;
    saida[pos++] = 0;
    saida[pos++] = 2; /* suites */
    saida[pos++] = 0x13;
    saida[pos++] = 0x01; /* TLS_AES_128_GCM_SHA256 */
    saida[pos++] = 1;
    saida[pos++] = 0; /* compressao nula */
    saida[pos++] = (u8)(tam_ext >> 8);
    saida[pos++] = (u8)tam_ext;

    /* server_name */
    saida[pos++] = 0; saida[pos++] = 0;
    u32 sn = 2 + 1 + 2 + tam_host;
    saida[pos++] = (u8)(sn >> 8); saida[pos++] = (u8)sn;
    u32 sl = 1 + 2 + tam_host;
    saida[pos++] = (u8)(sl >> 8); saida[pos++] = (u8)sl;
    saida[pos++] = 0;
    saida[pos++] = (u8)(tam_host >> 8); saida[pos++] = (u8)tam_host;
    memcpy(saida + pos, host, tam_host);
    pos += tam_host;

    /* supported_groups: x25519 */
    saida[pos++] = 0; saida[pos++] = 10;
    saida[pos++] = 0; saida[pos++] = 4;
    saida[pos++] = 0; saida[pos++] = 2;
    saida[pos++] = 0; saida[pos++] = 29;

    /* signature_algorithms */
    saida[pos++] = 0; saida[pos++] = 13;
    saida[pos++] = 0; saida[pos++] = (u8)(2 + tam_alg);
    saida[pos++] = (u8)(tam_alg >> 8); saida[pos++] = (u8)tam_alg;
    for (u32 i = 0; i < tam_alg / 2; i++) {
        saida[pos++] = (u8)(algoritmos[i] >> 8);
        saida[pos++] = (u8)algoritmos[i];
    }

    /* key_share: x25519 */
    saida[pos++] = 0; saida[pos++] = 51;
    saida[pos++] = 0; saida[pos++] = 38;
    saida[pos++] = 0; saida[pos++] = 36;
    saida[pos++] = 0; saida[pos++] = 29;
    saida[pos++] = 0; saida[pos++] = 32;
    memcpy(saida + pos, chave_publica, 32);
    pos += 32;

    /* supported_versions: TLS 1.3 */
    saida[pos++] = 0; saida[pos++] = 43;
    saida[pos++] = 0; saida[pos++] = 3;
    saida[pos++] = 2;
    saida[pos++] = 0x03; saida[pos++] = 0x04;
    return (int)pos;
}

static int enviar_client_hello(tls_sessao_t *s, const char *host,
                               sha256_ctx_t *transcricao, u8 chave_privada[32])
{
    u8 base[32];
    u8 chave_publica[32];
    u8 mensagem[400];
    memset(base, 0, sizeof(base));
    base[0] = 9;
    crypto_aleatorio(chave_privada, 32);
    x25519(chave_publica, chave_privada, base);

    int tam = montar_client_hello(mensagem, sizeof(mensagem), host, chave_publica);
    if (tam <= 0) return 0;

    u8 cabecalho[5];
    cabecalho[0] = TIPO_HANDSHAKE;
    cabecalho[1] = 0x03;
    cabecalho[2] = 0x01; /* primeiro ClientHello: versao legada 0x0301 */
    cabecalho[3] = (u8)(tam >> 8);
    cabecalho[4] = (u8)(tam & 0xFF);
    if (rede_tcp_enviar(s->porta_local, cabecalho, 5) != 5) return 0;
    if (rede_tcp_enviar(s->porta_local, mensagem, (u32)tam) != tam) return 0;
    sha256_atualizar(transcricao, mensagem, (u32)tam);
    return 1;
}

/* ------------------------------- ServerHello ------------------------------ */

static int analisar_server_hello(const u8 *mensagem, u32 tamanho,
                                 u8 chave_servidor[32])
{
    if (tamanho < 4 + 2 + 32 + 1 + 2 + 1 + 2) return 0;
    u32 pos = 4;
    pos += 2;  /* legacy_version */
    pos += 32; /* random */
    u32 tam_sessao = mensagem[pos++];
    if (pos + tam_sessao + 3 > tamanho) return 0;
    pos += tam_sessao;
    u32 cifra = ((u32)mensagem[pos] << 8) | mensagem[pos + 1];
    pos += 2;
    if (cifra != 0x1301) return 0;
    pos++; /* compressao */
    u32 tam_ext = ((u32)mensagem[pos] << 8) | mensagem[pos + 1];
    pos += 2;
    if (pos + tam_ext > tamanho) tam_ext = tamanho - pos;
    u32 fim = pos + tam_ext;
    int achou_versao = 0;
    int achou_chave = 0;
    while (pos + 4 <= fim) {
        u32 tipo = ((u32)mensagem[pos] << 8) | mensagem[pos + 1];
        u32 len = ((u32)mensagem[pos + 2] << 8) | mensagem[pos + 3];
        pos += 4;
        if (pos + len > fim) return 0;
        if (tipo == 0x002b) {
            achou_versao = len == 2 && mensagem[pos] == 0x03 &&
                           mensagem[pos + 1] == 0x04;
        } else if (tipo == 0x0033) {
            if (len >= 4 + 32) {
                u32 grupo = ((u32)mensagem[pos] << 8) | mensagem[pos + 1];
                u32 tam = ((u32)mensagem[pos + 2] << 8) | mensagem[pos + 3];
                if (grupo == 29 && tam == 32) {
                    memcpy(chave_servidor, mensagem + pos + 4, 32);
                    achou_chave = 1;
                }
            }
        } else if (tipo == 0x0029) {
            return 0; /* servidor escolheu PSK que nao oferecemos */
        }
        pos += len;
    }
    return achou_versao && achou_chave;
}

static int ler_server_hello(tls_sessao_t *s, sha256_ctx_t *transcricao,
                            u8 chave_servidor[32], u32 timeout)
{
    u8 mensagem[512];
    u32 total = 0;
    for (;;) {
        if (total >= 4) {
            u32 tam_msg = ((u32)mensagem[1] << 16) | ((u32)mensagem[2] << 8) |
                          mensagem[3];
            if (total >= 4 + tam_msg) break;
        }
        u8 cabecalho[5];
        if (!receber_exato(s, cabecalho, 5, timeout)) return 0;
        u32 tam = ((u32)cabecalho[3] << 8) | cabecalho[4];
        if (cabecalho[0] == 20) { /* CCS */
            u8 lixo[64];
            if (tam > sizeof(lixo) || !receber_exato(s, lixo, tam, timeout)) return 0;
            continue;
        }
        if (cabecalho[0] != TIPO_HANDSHAKE || total + tam > sizeof(mensagem)) return 0;
        if (!receber_exato(s, mensagem + total, tam, timeout)) return 0;
        total += tam;
    }
    u32 tam_msg = ((u32)mensagem[1] << 16) | ((u32)mensagem[2] << 8) | mensagem[3];
    if (mensagem[0] != 2) return 0;
    sha256_atualizar(transcricao, mensagem, 4 + tam_msg);
    return analisar_server_hello(mensagem, 4 + tam_msg, chave_servidor);
}

/* --------------------------- fluxo do servidor ---------------------------- */

typedef struct {
    tls_sessao_t *sessao;
    u8  *dados;
    u32 inicio;
    u32 fim;
} leitor_tls_t;

static int leitor_encher(leitor_tls_t *l, u32 timeout)
{
    if (l->inicio < l->fim) return 1;
    int tipo = 0;
    int lido = receber_registro(l->sessao, l->dados, TLS_MAX_CIFRADO, &tipo,
                                0, timeout);
    if (lido <= 0) return 0;
    if (tipo != TIPO_HANDSHAKE) return 0;
    l->inicio = 0;
    l->fim = (u32)lido;
    return 1;
}

static int leitor_ler(leitor_tls_t *l, u8 *destino, u32 tamanho, u32 timeout)
{
    while (tamanho) {
        if (!leitor_encher(l, timeout)) return 0;
        u32 lote = l->fim - l->inicio;
        if (lote > tamanho) lote = tamanho;
        memcpy(destino, l->dados + l->inicio, lote);
        l->inicio += lote;
        destino += lote;
        tamanho -= lote;
    }
    return 1;
}

static int leitor_pular(leitor_tls_t *l, u32 quantidade, u32 timeout,
                        sha256_ctx_t *transcricao)
{
    u8 lixo[128];
    while (quantidade) {
        u32 lote = quantidade > sizeof(lixo) ? sizeof(lixo) : quantidade;
        if (!leitor_ler(l, lixo, lote, timeout)) return 0;
        if (transcricao) sha256_atualizar(transcricao, lixo, lote);
        quantidade -= lote;
    }
    return 1;
}

/* Le e valida o Finished do servidor, atualizando a transcricao com todas
 * as mensagens do voo (EncryptedExtensions, Certificate, CertificateVerify
 * e Finished). O certificado nao e validado nesta etapa. */
static int ler_flash_servidor(tls_sessao_t *s, sha256_ctx_t *transcricao,
                              const u8 segredo_servidor_hs[32], u32 timeout)
{
    leitor_tls_t leitor;
    leitor.sessao = s;
    leitor.dados = s->buffer_registro;
    leitor.inicio = 0;
    leitor.fim = 0;

    for (;;) {
        u8 cabecalho[4];
        if (!leitor_ler(&leitor, cabecalho, 4, timeout)) return 0;
        u8 tipo = cabecalho[0];
        u32 tam = ((u32)cabecalho[1] << 16) | ((u32)cabecalho[2] << 8) |
                  cabecalho[3];
        if (tam > 0x20000) return 0;
        if (tipo == 20) { /* Finished */
            u8 corpo[32];
            if (tam != 32 || !leitor_ler(&leitor, corpo, 32, timeout)) return 0;
            sha256_ctx_t copia = *transcricao;
            u8 hash_atual[32];
            sha256_finalizar(&copia, hash_atual);
            u8 chave_finished[32];
            u8 esperado[32];
            expandir_rotulo(segredo_servidor_hs, "finished", 0, 0,
                            chave_finished, 32);
            hmac_sha256(chave_finished, 32, hash_atual, 32, esperado);
            if (memcmp(esperado, corpo, 32) != 0) return 0;
            sha256_atualizar(transcricao, cabecalho, 4);
            sha256_atualizar(transcricao, corpo, 32);
            return 1;
        }
        /* EncryptedExtensions (8), Certificate (11),
         * CertificateRequest (13) e CertificateVerify (15) */
        if (tipo != 8 && tipo != 11 && tipo != 13 && tipo != 15) return 0;
        sha256_atualizar(transcricao, cabecalho, 4);
        if (!leitor_pular(&leitor, tam, timeout, transcricao)) return 0;
    }
}

/* ------------------------------- interface ------------------------------- */

int tls_conectar(tls_sessao_t *s, const char *host, u32 ip, u16 porta,
                 u32 timeout_ms)
{
    if (!s || !host || !*host || !ip) return -1;
    if (!porta) porta = TLS_PORTA_PADRAO;
    if (!timeout_ms) timeout_ms = 15000;
    memset(s, 0, sizeof(*s));

    int conexao = rede_tcp_conectar(ip, porta, 0, timeout_ms);
    if (conexao < 0) return -2;
    s->porta_local = (u16)conexao;
    s->buffer_registro = (u8 *)kmalloc(TLS_MAX_CIFRADO);
    if (!s->buffer_registro) {
        rede_tcp_fechar(s->porta_local);
        return -3;
    }

    sha256_ctx_t transcricao;
    sha256_iniciar(&transcricao);

    u8 chave_privada[32];
    if (!enviar_client_hello(s, host, &transcricao, chave_privada)) goto falha;

    u8 chave_servidor_publica[32];
    if (!ler_server_hello(s, &transcricao, chave_servidor_publica, timeout_ms))
        goto falha;

    /* segredo compartilhado X25519 */
    u8 compartilhado[32];
    x25519(compartilhado, chave_privada, chave_servidor_publica);

    /* hash da transcricao ate o ServerHello */
    u8 hash_sh[32];
    {
        sha256_ctx_t copia = transcricao;
        sha256_finalizar(&copia, hash_sh);
    }

    /* key schedule (RFC 8446, secao 7.1) */
    u8 hash_vazio[32];
    u8 zeros[32];
    memset(zeros, 0, sizeof(zeros));
    sha256("", 0, hash_vazio);

    u8 segredo_early[32];
    u8 derivado[32];
    u8 segredo_hs[32];
    hkdf_extracao(0, 0, zeros, 32, segredo_early);
    expandir_rotulo(segredo_early, "derived", hash_vazio, 32, derivado, 32);
    hkdf_extracao(derivado, 32, compartilhado, 32, segredo_hs);

    u8 segredo_cliente_hs[32];
    u8 segredo_servidor_hs[32];
    expandir_rotulo(segredo_hs, "c hs traffic", hash_sh, 32,
                    segredo_cliente_hs, 32);
    expandir_rotulo(segredo_hs, "s hs traffic", hash_sh, 32,
                    segredo_servidor_hs, 32);
    expandir_rotulo(segredo_cliente_hs, "key", 0, 0, s->chave_cliente, 16);
    expandir_rotulo(segredo_cliente_hs, "iv", 0, 0, s->iv_cliente, 12);
    expandir_rotulo(segredo_servidor_hs, "key", 0, 0, s->chave_servidor, 16);
    expandir_rotulo(segredo_servidor_hs, "iv", 0, 0, s->iv_servidor, 12);

    if (!ler_flash_servidor(s, &transcricao, segredo_servidor_hs, timeout_ms))
        goto falha;

    /* chaves de aplicacao (transcricao ate o Finished do servidor) */
    u8 hash_ate_sf[32];
    {
        sha256_ctx_t copia = transcricao;
        sha256_finalizar(&copia, hash_ate_sf);
    }
    u8 derivado2[32];
    u8 segredo_mestre[32];
    expandir_rotulo(segredo_hs, "derived", hash_vazio, 32, derivado2, 32);
    hkdf_extracao(derivado2, 32, zeros, 32, segredo_mestre);

    u8 segredo_app_cliente[32];
    u8 segredo_app_servidor[32];
    expandir_rotulo(segredo_mestre, "c ap traffic", hash_ate_sf, 32,
                    segredo_app_cliente, 32);
    expandir_rotulo(segredo_mestre, "s ap traffic", hash_ate_sf, 32,
                    segredo_app_servidor, 32);
    expandir_rotulo(segredo_app_cliente, "key", 0, 0, s->app_chave_cliente, 16);
    expandir_rotulo(segredo_app_cliente, "iv", 0, 0, s->app_iv_cliente, 12);
    expandir_rotulo(segredo_app_servidor, "key", 0, 0, s->app_chave_servidor, 16);
    expandir_rotulo(segredo_app_servidor, "iv", 0, 0, s->app_iv_servidor, 12);

    /* Finished do cliente (chaves de handshake) */
    u8 hash_cf[32];
    {
        sha256_ctx_t copia = transcricao;
        sha256_finalizar(&copia, hash_cf);
    }
    u8 chave_finished[32];
    u8 verificado[32];
    u8 mensagem[36];
    expandir_rotulo(segredo_cliente_hs, "finished", 0, 0, chave_finished, 32);
    hmac_sha256(chave_finished, 32, hash_cf, 32, verificado);
    mensagem[0] = 20;
    mensagem[1] = 0;
    mensagem[2] = 0;
    mensagem[3] = 32;
    memcpy(mensagem + 4, verificado, 32);
    if (!enviar_registro(s, mensagem, sizeof(mensagem), TIPO_HANDSHAKE,
                         s->chave_cliente, s->iv_cliente,
                         &s->sequencia_cliente))
        goto falha;

    s->pronto = 1;
    return 0;

falha:
    rede_tcp_fechar(s->porta_local);
    kfree(s->buffer_registro);
    s->buffer_registro = 0;
    return -3;
}

int tls_enviar(tls_sessao_t *s, const u8 *dados, u32 tamanho)
{
    if (!s || !s->pronto || !dados || !tamanho) return -1;
    u32 enviado = 0;
    while (enviado < tamanho) {
        u32 lote = tamanho - enviado;
        if (lote > TLS_MAX_REGISTRO) lote = TLS_MAX_REGISTRO;
        if (!enviar_registro(s, dados + enviado, lote, TIPO_APP,
                             s->app_chave_cliente, s->app_iv_cliente,
                             &s->app_sequencia_cliente))
            return -1;
        enviado += lote;
    }
    return (int)enviado;
}

int tls_receber(tls_sessao_t *s, u8 *dados, u32 capacidade, u32 timeout_ms)
{
    if (!s || !s->pronto || !dados || !capacidade) return -1;
    for (;;) {
        if (s->pendente_inicio < s->pendente_fim) {
            u32 lote = s->pendente_fim - s->pendente_inicio;
            if (lote > capacidade) lote = capacidade;
            memcpy(dados, s->buffer_registro + s->pendente_inicio, lote);
            s->pendente_inicio += lote;
            return (int)lote;
        }
        int tipo = 0;
        int lido = receber_registro(s, s->buffer_registro, TLS_MAX_CIFRADO,
                                    &tipo, 1, timeout_ms ? timeout_ms : 10000);
        if (lido < 0) return -1;
        if (lido == 0) return 0;
        if (tipo == TIPO_ALERTA) return -1;
        if (tipo == TIPO_APP) {
            s->pendente_inicio = 0;
            s->pendente_fim = (u32)lido;
        }
        /* handshake pos-handshake (NewSessionTicket/KeyUpdate): ignora */
    }
}

int tls_fechar(tls_sessao_t *s)
{
    if (!s) return -1;
    if (s->porta_local) rede_tcp_fechar(s->porta_local);
    if (s->buffer_registro) kfree(s->buffer_registro);
    s->buffer_registro = 0;
    s->pronto = 0;
    return 0;
}
