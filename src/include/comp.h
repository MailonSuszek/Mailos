/* Mailos Beta v0.1 - formato .comp (arquivos compactados do sistema)
 *
 * Um .comp é um cabecalho de 40 bytes seguido por um fluxo LZSS:
 *
 *   offset  tamanho  campo
 *   0       4        magia "MCMP"
 *   4       2        versao (1)
 *   6       2        metodo (1 = LZSS)
 *   8       4        tamanho original (descompactado)
 *   12      4        tamanho compactado (bytes do fluxo LZSS)
 *   16      4        soma (checksum simples: soma dos bytes originais)
 *   20      20       nome do arquivo original (ex.: "calculadora.app")
 *   (numeros em little-endian)
 *
 * LZSS: janela de 4096 bytes (inicializada com zeros), casamento minimo 3,
 * maximo 18. Token classico: byte de flags (LSB primeiro; bit 1 = literal,
 * bit 0 = par) seguido do literal ou do par
 * [deslocamento baixo 8][deslocamento alto 4 | (tamanho - 3) 4].
 * O fluxo termina quando o tamanho original e atingido.
 */
#ifndef MAILOS_COMP_H
#define MAILOS_COMP_H

#include "tipos.h"

#define COMP_MAGIA            "MCMP"
#define COMP_VERSAO           1
#define COMP_METODO_LZSS      1
#define COMP_CABECALHO_TAMANHO 40
#define COMP_NOME_MAX         20
#define COMP_JANELA           4096u
#define COMP_MAXIMO           18u
#define COMP_MINIMO           3u

typedef struct {
    u16 versao;
    u16 metodo;
    u32 tamanho_original;
    u32 tamanho_compactado;
    u32 soma;
    char nome[COMP_NOME_MAX];
} comp_cabecalho_t;

/* Le e valida o cabecalho de 40 bytes. Retorno: 0 ok, -1 invalido. */
int comp_cabecalho_ler(const u8 *bruto, comp_cabecalho_t *saida);

/* Descompacta um fluxo LZSS ate preencher 'capacidade' bytes.
 * tamanho_saida recebe o total produzido e soma_saida o checksum simples
 * dos bytes produzidos. Retorno: 1 ok (produziu capacidade bytes),
 * 0 fluxo invalido/truncado (a saida parcial nao deve ser usada). */
int comp_descompactar(const u8 *entrada, u32 tamanho_entrada,
                      u8 *saida, u32 capacidade,
                      u32 *tamanho_saida, u32 *soma_saida);

#endif
