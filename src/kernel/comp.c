/* Mailos Beta v0.1 - .comp: cabecalho e descompactador LZSS
 *
 * O formato esta descrito em src/include/comp.h. A ferramenta do host que
 * gera os .comp e ferramentas/comp.py - os dois lados seguem os mesmos
 * parametros (janela 4096, minimo 3, maximo 18).
 */
#include "comp.h"
#include "string.h"

static u16 ler_u16(const u8 *p)
{
    return (u16)((u16)p[0] | ((u16)p[1] << 8));
}

static u32 ler_u32(const u8 *p)
{
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

int comp_cabecalho_ler(const u8 *bruto, comp_cabecalho_t *saida)
{
    if (!bruto || !saida) return -1;
    if (memcmp(bruto, COMP_MAGIA, 4) != 0) return -1;

    memset(saida, 0, sizeof(*saida));
    saida->versao = ler_u16(bruto + 4);
    saida->metodo = ler_u16(bruto + 6);
    saida->tamanho_original = ler_u32(bruto + 8);
    saida->tamanho_compactado = ler_u32(bruto + 12);
    saida->soma = ler_u32(bruto + 16);
    memcpy(saida->nome, bruto + 20, COMP_NOME_MAX - 1);

    if (saida->versao != COMP_VERSAO) return -1;
    if (saida->metodo != COMP_METODO_LZSS) return -1;
    if (!saida->tamanho_original || !saida->tamanho_compactado) return -1;
    return 0;
}

int comp_descompactar(const u8 *entrada, u32 tamanho_entrada,
                      u8 *saida, u32 capacidade,
                      u32 *tamanho_saida, u32 *soma_saida)
{
    u8 janela[COMP_JANELA];
    u32 lido = 0;
    u32 produzidos = 0;
    u32 soma = 0;
    int ok = 1;

    if (!entrada || !saida) return 0;
    memset(janela, 0, sizeof(janela));

    while (ok && produzidos < capacidade) {
        u8 flags;
        if (lido >= tamanho_entrada) { ok = 0; break; }
        flags = entrada[lido++];
        for (int bit = 0; bit < 8 && ok && produzidos < capacidade; bit++) {
            if (flags & (1u << bit)) {
                /* literal: um byte copiado direto */
                u8 c;
                if (lido >= tamanho_entrada) { ok = 0; break; }
                c = entrada[lido++];
                janela[produzidos & (COMP_JANELA - 1u)] = c;
                saida[produzidos++] = c;
                soma += c;
            } else {
                /* par: deslocamento (12 bits) + tamanho (4 bits, -3) */
                u32 deslocamento;
                u32 tamanho;
                if (lido + 2 > tamanho_entrada) { ok = 0; break; }
                deslocamento = (u32)entrada[lido] |
                               ((u32)(entrada[lido + 1] & 0xF0u) << 4);
                tamanho = (u32)(entrada[lido + 1] & 0x0Fu) + COMP_MINIMO;
                lido += 2;
                if (deslocamento == 0) { ok = 0; break; }
                for (u32 k = 0; k < tamanho && produzidos < capacidade; k++) {
                    u8 c = janela[(produzidos - deslocamento) &
                                  (COMP_JANELA - 1u)];
                    janela[produzidos & (COMP_JANELA - 1u)] = c;
                    saida[produzidos++] = c;
                    soma += c;
                }
            }
        }
    }

    if (tamanho_saida) *tamanho_saida = produzidos;
    if (soma_saida) *soma_saida = soma;
    return ok && produzidos == capacidade;
}
