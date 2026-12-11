/* Mailos Beta v0.1 - gerenciador de memoria fisica (bitmap de paginas) */
#ifndef MAILOS_PMM_H
#define MAILOS_PMM_H

#include "tipos.h"

#define PMM_LIMITE_FISICO (1024 MiB)
#define PMM_PAGINAS       (PMM_LIMITE_FISICO / TAMANHO_PAGINA)

void pmm_iniciar(void);
u32  pmm_alocar_pagina(void);
void pmm_liberar_pagina(u32 endereco);
void pmm_reservar_faixa(u64 base, u64 tamanho);
void pmm_marcar_usada(u32 pagina);
u32  pmm_bytes_livres(void);
/* estatisticas em bytes: total = RAM utilizavel, livres, usadas */
void pmm_estatisticas(u32 *total, u32 *livres, u32 *usadas);

#endif
