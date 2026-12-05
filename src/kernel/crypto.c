/* Mailos Beta v0.1 - criptografia base do TLS
 *
 * SHA-256 (com HMAC e HKDF), AES-128-GCM e X25519, alem de um gerador
 * pseudoaleatorio simples semeado pelo nucleo. Sem libc: so a memoria do
 * string.h do nucleo.
 */
#include "crypto.h"
#include "string.h"

/* ================================ SHA-256 ================================ */

static const u32 sha256_k[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u,
    0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u,
    0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
    0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
    0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au,
    0x5b9cca4fu, 0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

static u32 rot_direita(u32 x, u32 n)
{
    return (x >> n) | (x << (32 - n));
}

static void sha256_processar(sha256_ctx_t *ctx, const u8 *bloco)
{
    u32 w[64];
    for (u32 i = 0; i < 16; i++) {
        w[i] = ((u32)bloco[i * 4] << 24) | ((u32)bloco[i * 4 + 1] << 16) |
               ((u32)bloco[i * 4 + 2] << 8) | bloco[i * 4 + 3];
    }
    for (u32 i = 16; i < 64; i++) {
        u32 s0 = rot_direita(w[i - 15], 7) ^ rot_direita(w[i - 15], 18) ^ (w[i - 15] >> 3);
        u32 s1 = rot_direita(w[i - 2], 17) ^ rot_direita(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    u32 a = ctx->estado[0], b = ctx->estado[1], c = ctx->estado[2], d = ctx->estado[3];
    u32 e = ctx->estado[4], f = ctx->estado[5], g = ctx->estado[6], h = ctx->estado[7];
    for (u32 i = 0; i < 64; i++) {
        u32 s1 = rot_direita(e, 6) ^ rot_direita(e, 11) ^ rot_direita(e, 25);
        u32 ch = (e & f) ^ (~e & g);
        u32 t1 = h + s1 + ch + sha256_k[i] + w[i];
        u32 s0 = rot_direita(a, 2) ^ rot_direita(a, 13) ^ rot_direita(a, 22);
        u32 mj = (a & b) ^ (a & c) ^ (b & c);
        u32 t2 = s0 + mj;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    ctx->estado[0] += a; ctx->estado[1] += b;
    ctx->estado[2] += c; ctx->estado[3] += d;
    ctx->estado[4] += e; ctx->estado[5] += f;
    ctx->estado[6] += g; ctx->estado[7] += h;
}

void sha256_iniciar(sha256_ctx_t *ctx)
{
    ctx->estado[0] = 0x6a09e667u; ctx->estado[1] = 0xbb67ae85u;
    ctx->estado[2] = 0x3c6ef372u; ctx->estado[3] = 0xa54ff53au;
    ctx->estado[4] = 0x510e527fu; ctx->estado[5] = 0x9b05688cu;
    ctx->estado[6] = 0x1f83d9abu; ctx->estado[7] = 0x5be0cd19u;
    ctx->total = 0;
    ctx->usado = 0;
}

void sha256_atualizar(sha256_ctx_t *ctx, const void *dados, u32 tamanho)
{
    const u8 *entrada = (const u8 *)dados;
    ctx->total += tamanho;
    while (tamanho) {
        u32 lote = 64 - ctx->usado;
        if (lote > tamanho) lote = tamanho;
        memcpy(ctx->bloco + ctx->usado, entrada, lote);
        ctx->usado += lote;
        entrada += lote;
        tamanho -= lote;
        if (ctx->usado == 64) {
            sha256_processar(ctx, ctx->bloco);
            ctx->usado = 0;
        }
    }
}

void sha256_finalizar(sha256_ctx_t *ctx, u8 saida[32])
{
    u64 bits = ctx->total * 8;
    u8 um = 0x80;
    u8 zero = 0;
    sha256_atualizar(ctx, &um, 1);
    while (ctx->usado != 56) sha256_atualizar(ctx, &zero, 1);
    u8 comprimento[8];
    for (int i = 0; i < 8; i++) comprimento[i] = (u8)(bits >> (56 - i * 8));
    sha256_atualizar(ctx, comprimento, 8);
    for (int i = 0; i < 8; i++) {
        saida[i * 4]     = (u8)(ctx->estado[i] >> 24);
        saida[i * 4 + 1] = (u8)(ctx->estado[i] >> 16);
        saida[i * 4 + 2] = (u8)(ctx->estado[i] >> 8);
        saida[i * 4 + 3] = (u8)ctx->estado[i];
    }
}

void sha256(const void *dados, u32 tamanho, u8 saida[32])
{
    sha256_ctx_t ctx;
    sha256_iniciar(&ctx);
    sha256_atualizar(&ctx, dados, tamanho);
    sha256_finalizar(&ctx, saida);
}

/* ============================ HMAC e HKDF =============================== */

typedef struct {
    sha256_ctx_t interno;
    sha256_ctx_t externo;
} hmac_ctx_t;

static void hmac_iniciar(hmac_ctx_t *h, const u8 *chave, u32 tam_chave)
{
    u8 k[64];
    u8 ipad[64];
    u8 opad[64];
    memset(k, 0, sizeof(k));
    if (tam_chave > sizeof(k)) sha256(chave, tam_chave, k);
    else if (tam_chave) memcpy(k, chave, tam_chave);
    for (u32 i = 0; i < sizeof(k); i++) {
        ipad[i] = (u8)(k[i] ^ 0x36);
        opad[i] = (u8)(k[i] ^ 0x5C);
    }
    sha256_iniciar(&h->interno);
    sha256_atualizar(&h->interno, ipad, sizeof(ipad));
    sha256_iniciar(&h->externo);
    sha256_atualizar(&h->externo, opad, sizeof(opad));
}

static void hmac_atualizar(hmac_ctx_t *h, const void *dados, u32 tamanho)
{
    sha256_atualizar(&h->interno, dados, tamanho);
}

static void hmac_finalizar(hmac_ctx_t *h, u8 saida[32])
{
    u8 interno[32];
    sha256_finalizar(&h->interno, interno);
    sha256_atualizar(&h->externo, interno, sizeof(interno));
    sha256_finalizar(&h->externo, saida);
}

void hmac_sha256(const u8 *chave, u32 tam_chave,
                 const u8 *dados, u32 tam_dados, u8 saida[32])
{
    hmac_ctx_t h;
    hmac_iniciar(&h, chave, tam_chave);
    hmac_atualizar(&h, dados, tam_dados);
    hmac_finalizar(&h, saida);
}

void hkdf_extracao(const u8 *sal, u32 tam_sal,
                   const u8 *ikm, u32 tam_ikm, u8 prk[32])
{
    static const u8 sal_zero[32];
    if (!sal || !tam_sal) {
        sal = sal_zero;
        tam_sal = sizeof(sal_zero);
    }
    hmac_sha256(sal, tam_sal, ikm, tam_ikm, prk);
}

void hkdf_expansao(const u8 *prk, const u8 *info, u32 tam_info,
                   u8 *saida, u32 tam_saida)
{
    u8 t[32];
    u32 tam_t = 0;
    u32 gerado = 0;
    u8 contador = 1;
    while (gerado < tam_saida) {
        hmac_ctx_t h;
        hmac_iniciar(&h, prk, 32);
        if (tam_t) hmac_atualizar(&h, t, tam_t);
        if (info && tam_info) hmac_atualizar(&h, info, tam_info);
        hmac_atualizar(&h, &contador, 1);
        hmac_finalizar(&h, t);
        tam_t = sizeof(t);
        u32 lote = tam_saida - gerado;
        if (lote > sizeof(t)) lote = sizeof(t);
        memcpy(saida + gerado, t, lote);
        gerado += lote;
        contador++;
    }
}

/* ============================= AES-128-GCM ============================== */

static u8 aes_sbox[256];
static int aes_sbox_pronta;

static u8 multiplicar_gf(u8 a, u8 b)
{
    u8 p = 0;
    for (int i = 0; i < 8; i++) {
        if (b & 1) p ^= a;
        u8 alto = (u8)(a & 0x80);
        a = (u8)(a << 1);
        if (alto) a ^= 0x1B;
        b = (u8)(b >> 1);
    }
    return p;
}

static void preparar_sbox(void)
{
    if (aes_sbox_pronta) return;
    aes_sbox[0] = 0x63;
    for (u32 x = 1; x < 256; x++) {
        u8 inverso = 0;
        for (u32 y = 1; y < 256; y++) {
            if (multiplicar_gf((u8)x, (u8)y) == 1) { inverso = (u8)y; break; }
        }
        u8 s = inverso;
        u8 r1 = (u8)((s << 1) | (s >> 7));
        u8 r2 = (u8)((r1 << 1) | (r1 >> 7));
        u8 r3 = (u8)((r2 << 1) | (r2 >> 7));
        u8 r4 = (u8)((r3 << 1) | (r3 >> 7));
        aes_sbox[x] = (u8)(s ^ r1 ^ r2 ^ r3 ^ r4 ^ 0x63);
    }
    aes_sbox_pronta = 1;
}

static u8 xtime(u8 x)
{
    return (u8)((x << 1) ^ ((x & 0x80) ? 0x1B : 0));
}

static u32 subpalavra(u32 w)
{
    return ((u32)aes_sbox[(w >> 24) & 0xFF] << 24) |
           ((u32)aes_sbox[(w >> 16) & 0xFF] << 16) |
           ((u32)aes_sbox[(w >> 8) & 0xFF] << 8) |
           (u32)aes_sbox[w & 0xFF];
}

static u32 rotpalavra(u32 w)
{
    return (w << 8) | (w >> 24);
}

void aes128_expandir_chave(aes128_ctx_t *ctx, const u8 chave[16])
{
    preparar_sbox();
    for (int i = 0; i < 4; i++) {
        ctx->chaves[i] = ((u32)chave[i * 4] << 24) |
                         ((u32)chave[i * 4 + 1] << 16) |
                         ((u32)chave[i * 4 + 2] << 8) |
                         chave[i * 4 + 3];
    }
    u8 rcon = 1;
    for (int i = 4; i < 44; i++) {
        u32 t = ctx->chaves[i - 1];
        if (i % 4 == 0) {
            t = subpalavra(rotpalavra(t)) ^ ((u32)rcon << 24);
            rcon = xtime(rcon);
        }
        ctx->chaves[i] = ctx->chaves[i - 4] ^ t;
    }
}

void aes128_encriptar_bloco(const aes128_ctx_t *ctx,
                            const u8 entrada[16], u8 saida[16])
{
    u8 s[16];
    u8 t[16];
    memcpy(s, entrada, 16);
    for (int c = 0; c < 4; c++) {
        u32 k = ctx->chaves[c];
        s[c * 4]     ^= (u8)(k >> 24);
        s[c * 4 + 1] ^= (u8)(k >> 16);
        s[c * 4 + 2] ^= (u8)(k >> 8);
        s[c * 4 + 3] ^= (u8)k;
    }
    for (int rodada = 1; rodada <= 10; rodada++) {
        for (int i = 0; i < 16; i++) s[i] = aes_sbox[s[i]]; /* SubBytes */
        for (int c = 0; c < 4; c++)                          /* ShiftRows */
            for (int lin = 0; lin < 4; lin++)
                t[c * 4 + lin] = s[((c + lin) % 4) * 4 + lin];
        memcpy(s, t, 16);
        if (rodada != 10) {                                  /* MixColumns */
            for (int c = 0; c < 4; c++) {
                u8 a0 = s[c * 4], a1 = s[c * 4 + 1];
                u8 a2 = s[c * 4 + 2], a3 = s[c * 4 + 3];
                s[c * 4]     = (u8)(xtime(a0) ^ xtime(a1) ^ a1 ^ a2 ^ a3);
                s[c * 4 + 1] = (u8)(a0 ^ xtime(a1) ^ xtime(a2) ^ a2 ^ a3);
                s[c * 4 + 2] = (u8)(a0 ^ a1 ^ xtime(a2) ^ xtime(a3) ^ a3);
                s[c * 4 + 3] = (u8)(xtime(a0) ^ a0 ^ a1 ^ a2 ^ xtime(a3));
            }
        }
        for (int c = 0; c < 4; c++) {                        /* AddRoundKey */
            u32 k = ctx->chaves[rodada * 4 + c];
            s[c * 4]     ^= (u8)(k >> 24);
            s[c * 4 + 1] ^= (u8)(k >> 16);
            s[c * 4 + 2] ^= (u8)(k >> 8);
            s[c * 4 + 3] ^= (u8)k;
        }
    }
    memcpy(saida, s, 16);
}

/* multiplica x (128 bits, ordem de bits do GCM) por h no corpo GF(2^128) */
static void ghash_multiplicar(u8 x[16], const u8 h[16])
{
    u8 z[16];
    u8 v[16];
    memset(z, 0, sizeof(z));
    memcpy(v, h, sizeof(v));
    for (int i = 0; i < 128; i++) {
        int bit = (x[i / 8] >> (7 - (i % 8))) & 1;
        if (bit) for (int j = 0; j < 16; j++) z[j] ^= v[j];
        int lsb = v[15] & 1;
        for (int j = 15; j > 0; j--) v[j] = (u8)((v[j] >> 1) | (v[j - 1] << 7));
        v[0] >>= 1;
        if (lsb) v[0] ^= 0xE1;
    }
    memcpy(x, z, sizeof(z));
}

static void ghash(u8 y[16], const u8 h[16], const u8 *dados, u32 tamanho)
{
    while (tamanho) {
        u8 bloco[16];
        u32 lote = tamanho < 16 ? tamanho : 16;
        memset(bloco, 0, sizeof(bloco));
        memcpy(bloco, dados, lote);
        for (int i = 0; i < 16; i++) y[i] ^= bloco[i];
        ghash_multiplicar(y, h);
        dados += lote;
        tamanho -= lote;
    }
}

static void gcm_incrementar(u8 contador[16])
{
    for (int i = 15; i >= 12; i--) {
        if (++contador[i]) break;
    }
}

static void gcm_etiqueta(const aes128_ctx_t *ctx, const u8 h[16], const u8 j0[16],
                         const u8 *aad, u32 tam_aad,
                         const u8 *cifrado, u32 tamanho, u8 etiqueta[16])
{
    u8 y[16];
    u8 comprimento[16];
    memset(y, 0, sizeof(y));
    ghash(y, h, aad, tam_aad);
    ghash(y, h, cifrado, tamanho);
    memset(comprimento, 0, sizeof(comprimento));
    u64 bits_aad = (u64)tam_aad * 8;
    u64 bits_dados = (u64)tamanho * 8;
    for (int i = 0; i < 8; i++) {
        comprimento[i] = (u8)(bits_aad >> (56 - i * 8));
        comprimento[8 + i] = (u8)(bits_dados >> (56 - i * 8));
    }
    for (int i = 0; i < 16; i++) y[i] ^= comprimento[i];
    ghash_multiplicar(y, h);
    u8 e_j0[16];
    aes128_encriptar_bloco(ctx, j0, e_j0);
    for (int i = 0; i < 16; i++) etiqueta[i] = (u8)(y[i] ^ e_j0[i]);
}

/* base do GCM: prepara H e J0 e faz o CTR (encriptar/decriptar e o mesmo) */
static void gcm_preparar(const aes128_ctx_t *ctx, const u8 iv[12],
                         u8 h[16], u8 j0[16])
{
    u8 zero[16];
    memset(zero, 0, sizeof(zero));
    aes128_encriptar_bloco(ctx, zero, h);
    memcpy(j0, iv, 12);
    j0[12] = 0; j0[13] = 0; j0[14] = 0; j0[15] = 1;
}

static void gcm_ctr(const aes128_ctx_t *ctx, const u8 j0[16],
                    const u8 *entrada, u32 tamanho, u8 *saida)
{
    u8 contador[16];
    u8 fluxo[16];
    u32 pos = 16; /* forca gerar o primeiro bloco */
    memcpy(contador, j0, 16);
    gcm_incrementar(contador);
    for (u32 i = 0; i < tamanho; i++) {
        if (pos == 16) {
            aes128_encriptar_bloco(ctx, contador, fluxo);
            gcm_incrementar(contador);
            pos = 0;
        }
        saida[i] = (u8)(entrada[i] ^ fluxo[pos++]);
    }
}

void aes128_gcm_encriptar(const aes128_ctx_t *ctx, const u8 iv[12],
                          const u8 *dados, u32 tamanho,
                          const u8 *aad, u32 tam_aad,
                          u8 *saida, u8 etiqueta[16])
{
    u8 h[16];
    u8 j0[16];
    gcm_preparar(ctx, iv, h, j0);
    gcm_ctr(ctx, j0, dados, tamanho, saida);
    gcm_etiqueta(ctx, h, j0, aad, tam_aad, saida, tamanho, etiqueta);
}

int aes128_gcm_decriptar(const aes128_ctx_t *ctx, const u8 iv[12],
                         const u8 *dados, u32 tamanho,
                         const u8 *aad, u32 tam_aad,
                         u8 *saida, const u8 etiqueta[16])
{
    u8 h[16];
    u8 j0[16];
    u8 esperada[16];
    gcm_preparar(ctx, iv, h, j0);
    gcm_etiqueta(ctx, h, j0, aad, tam_aad, dados, tamanho, esperada);
    u8 diferenca = 0;
    for (int i = 0; i < 16; i++) diferenca |= (u8)(esperada[i] ^ etiqueta[i]);
    if (diferenca) return 0;
    gcm_ctr(ctx, j0, dados, tamanho, saida);
    return 1;
}

/* ================================ X25519 ================================ */

typedef s64 gf[16]; /* elemento de GF(2^255-19) em 16 limbs de 16 bits */

static const gf constante_121665 = { 0xDB41, 1 };

static void car25519(gf o)
{
    for (int i = 0; i < 16; i++) {
        o[i] += (s64)1 << 16;
        s64 c = o[i] >> 16;
        o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
        o[i] -= c << 16;
    }
}

static void sel25519(gf p, gf q, int b)
{
    s64 c = ~(s64)(b - 1);
    for (int i = 0; i < 16; i++) {
        s64 t = c & (p[i] ^ q[i]);
        p[i] ^= t;
        q[i] ^= t;
    }
}

static void soma25519(gf o, const gf a, const gf b)
{
    for (int i = 0; i < 16; i++) o[i] = a[i] + b[i];
}

static void sub25519(gf o, const gf a, const gf b)
{
    for (int i = 0; i < 16; i++) o[i] = a[i] - b[i];
}

static void mul25519(gf o, const gf a, const gf b)
{
    s64 t[31];
    for (int i = 0; i < 31; i++) t[i] = 0;
    for (int i = 0; i < 16; i++)
        for (int j = 0; j < 16; j++) t[i + j] += a[i] * b[j];
    for (int i = 0; i < 15; i++) t[i] += 38 * t[i + 16];
    for (int i = 0; i < 16; i++) o[i] = t[i];
    car25519(o);
    car25519(o);
}

static void quad25519(gf o, const gf a)
{
    mul25519(o, a, a);
}

static void inverter25519(gf o, const gf i)
{
    gf c;
    for (int a = 0; a < 16; a++) c[a] = i[a];
    for (int a = 253; a >= 0; a--) {
        quad25519(c, c);
        if (a != 2 && a != 4) mul25519(c, c, i);
    }
    for (int a = 0; a < 16; a++) o[a] = c[a];
}

static void empacotar25519(u8 *o, const gf n)
{
    gf m;
    gf t;
    for (int i = 0; i < 16; i++) t[i] = n[i];
    car25519(t);
    car25519(t);
    car25519(t);
    for (int j = 0; j < 2; j++) {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; i++) {
            m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
            m[i - 1] &= 0xffff;
        }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        int b = (int)((m[15] >> 16) & 1);
        m[14] &= 0xffff;
        sel25519(t, m, 1 - b);
    }
    for (int i = 0; i < 16; i++) {
        o[2 * i] = (u8)(t[i] & 0xff);
        o[2 * i + 1] = (u8)(t[i] >> 8);
    }
}

static void desempacotar25519(gf o, const u8 *n)
{
    for (int i = 0; i < 16; i++)
        o[i] = n[2 * i] + ((s64)n[2 * i + 1] << 8);
    o[15] &= 0x7fff;
}

void x25519(u8 saida[32], const u8 escalar[32], const u8 ponto[32])
{
    u8 z[32];
    s64 x[80];
    gf a, b, c, d, e, f;
    for (int i = 0; i < 32; i++) z[i] = escalar[i];
    z[31] = (u8)((z[31] & 127) | 64);
    z[0] &= 248;

    desempacotar25519(x, ponto);
    for (int i = 0; i < 16; i++) {
        b[i] = x[i];
        c[i] = 0;
        d[i] = 0;
        a[i] = 0;
    }
    a[0] = 1;
    d[0] = 1;
    for (int i = 254; i >= 0; i--) {
        int r = (z[i >> 3] >> (i & 7)) & 1;
        sel25519(a, b, r);
        sel25519(c, d, r);
        soma25519(e, a, c);
        sub25519(a, a, c);
        soma25519(c, b, d);
        sub25519(b, b, d);
        quad25519(d, e);
        quad25519(f, a);
        mul25519(a, c, a);
        mul25519(c, b, e);
        soma25519(e, a, c);
        sub25519(a, a, c);
        quad25519(b, a);
        sub25519(c, d, f);
        mul25519(a, c, constante_121665);
        soma25519(a, a, d);
        mul25519(c, c, a);
        mul25519(a, d, f);
        mul25519(d, b, x);
        quad25519(b, e);
        sel25519(a, b, r);
        sel25519(c, d, r);
    }
    for (int i = 0; i < 16; i++) {
        x[i + 16] = a[i];
        x[i + 32] = c[i];
        x[i + 48] = b[i];
        x[i + 64] = d[i];
    }
    inverter25519(x + 32, x + 32);
    mul25519(x + 16, x + 16, x + 32);
    empacotar25519(saida, x + 16);
}

/* ============================ aleatoriedade ============================= */

static u8 semente[32];
static u32 contador_aleatorio;

void crypto_semear(const void *dados, u32 tamanho)
{
    sha256_ctx_t ctx;
    sha256_iniciar(&ctx);
    sha256_atualizar(&ctx, semente, sizeof(semente));
    if (dados && tamanho) sha256_atualizar(&ctx, dados, tamanho);
    sha256_finalizar(&ctx, semente);
}

void crypto_aleatorio(u8 *saida, u32 tamanho)
{
    while (tamanho) {
        sha256_ctx_t ctx;
        u8 bloco[32];
        sha256_iniciar(&ctx);
        sha256_atualizar(&ctx, semente, sizeof(semente));
        sha256_atualizar(&ctx, &contador_aleatorio, sizeof(contador_aleatorio));
        sha256_finalizar(&ctx, bloco);
        contador_aleatorio++;
        u32 lote = tamanho < sizeof(bloco) ? tamanho : sizeof(bloco);
        memcpy(saida, bloco, lote);
        saida += lote;
        tamanho -= lote;
    }
}
