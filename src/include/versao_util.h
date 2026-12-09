/* Mailos Beta v0.1 - identificacao versionada dos componentes
 *
 * UM modo so de versao: a construcao vem SEMPRE do sistema em execucao
 * (SYS_SOBRE, cujo valor nasce de src/include/versao.h no nucleo), no
 * formato do pacote de atualizacao: "0.24.2026" vira "0_24_2026".
 *
 * Todo componente que se identifica usa estes helpers no padrao
 * <nome>-<construcao>, ex.: "ultra-0_24_2026" ou "nucleo-0_24_2026".
 * Nenhum app guarda um numero fixo: trocar a construcao em versao.h muda
 * tudo automaticamente.
 */
#ifndef MAILOS_VERSAO_UTIL_H
#define MAILOS_VERSAO_UTIL_H

#include "mailos_abi.h"
#include "mailos_syscall.h"

/* Copia a construcao do sistema em execucao trocando '.' por '_'.
 * Saida vazia se o SYS_SOBRE falhar. */
static inline void versao_construcao(char *saida, int maximo)
{
    info_sistema_t sistema;
    int n = 0;
    if (!saida || maximo < 1) return;
    saida[0] = 0;
    sistema.origem = 0;
    if (mailos_syscall(SYS_SOBRE, (unsigned int)&sistema, 0, 0) != 0) return;
    for (int i = 0; sistema.construcao[i] && n < maximo - 1; i++) {
        char c = sistema.construcao[i];
        saida[n++] = (c == '.') ? '_' : c;
    }
    saida[n] = 0;
}

/* "<nome>-<construcao>", ex.: "ULTRA-0_24_2026" ou "nucleo-0_24_2026". */
static inline void versao_nome(char *saida, int maximo, const char *nome)
{
    int n = 0;
    if (!saida || maximo < 1) return;
    saida[0] = 0;
    if (nome) {
        while (*nome && n < maximo - 1) saida[n++] = *nome++;
    }
    if (n < maximo - 1) saida[n++] = '-';
    saida[n] = 0;
    versao_construcao(saida + n, maximo - n);
}

#endif
