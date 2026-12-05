/* Mailos Beta v0.1 - criptografia base do TLS
 * SHA-256 (+HMAC/HKDF), AES-128-GCM, X25519 e aleatoriedade semeada.
 */
#ifndef MAILOS_CRYPTO_H
#define MAILOS_CRYPTO_H

#include "tipos.h"

/* ------------------------------ SHA-256 ------------------------------ */
typedef struct {
    u32 estado[8];
    u64 total;
    u8  bloco[64];
    u32 usado;
} sha256_ctx_t;

void sha256_iniciar(sha256_ctx_t *ctx);
void sha256_atualizar(sha256_ctx_t *ctx, const void *dados, u32 tamanho);
void sha256_finalizar(sha256_ctx_t *ctx, u8 saida[32]);
void sha256(const void *dados, u32 tamanho, u8 saida[32]);

/* --------------------------- HMAC e HKDF ---------------------------- */
void hmac_sha256(const u8 *chave, u32 tam_chave,
                 const u8 *dados, u32 tam_dados, u8 saida[32]);

/* HKDF (RFC 5869): extracao e expansao. */
void hkdf_extracao(const u8 *sal, u32 tam_sal,
                   const u8 *ikm, u32 tam_ikm, u8 prk[32]);
void hkdf_expansao(const u8 *prk, const u8 *info, u32 tam_info,
                   u8 *saida, u32 tam_saida);

/* --------------------------- AES-128-GCM ---------------------------- */
typedef struct {
    u32 chaves[44];
} aes128_ctx_t;

void aes128_expandir_chave(aes128_ctx_t *ctx, const u8 chave[16]);
void aes128_encriptar_bloco(const aes128_ctx_t *ctx,
                            const u8 entrada[16], u8 saida[16]);

/* GCM com IV de 96 bits e etiqueta de 16 bytes. Encriptar grava o texto
 * cifrado em saida e a etiqueta; decriptar so devolve 1 se a etiqueta
 * conferir (nesse caso saida tem o texto claro). */
void aes128_gcm_encriptar(const aes128_ctx_t *ctx, const u8 iv[12],
                          const u8 *dados, u32 tamanho,
                          const u8 *aad, u32 tam_aad,
                          u8 *saida, u8 etiqueta[16]);
int  aes128_gcm_decriptar(const aes128_ctx_t *ctx, const u8 iv[12],
                          const u8 *dados, u32 tamanho,
                          const u8 *aad, u32 tam_aad,
                          u8 *saida, const u8 etiqueta[16]);

/* ------------------------------ X25519 ------------------------------ */
/* saida = escalar * ponto (Diffie-Hellman sobre Curve25519, RFC 7748). */
void x25519(u8 saida[32], const u8 escalar[32], const u8 ponto[32]);

/* -------------------------- aleatoriedade --------------------------- */
/* Semeia o gerador do nucleo (mistura com a semente atual). */
void crypto_semear(const void *dados, u32 tamanho);
/* Preenche saida com bytes pseudoaleatorios (expansao SHA-256). */
void crypto_aleatorio(u8 *saida, u32 tamanho);

#endif
