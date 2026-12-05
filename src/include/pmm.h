/* Mailos Beta v0.1 - gerenciador de memoria fisica (bitmap de paginas) */
#ifndef MAILOS_PMM_H
#define MAILOS_PMM_H

#include "tipos.h"

#define PMM_LIMITE_FISICO (1024 MiB)
#define PMM_PAGINAS       (PMM_LIMITE_FISICO / TAMANHO_PAGINA)

void pmm_iniciar(void);
u32  pmm_alocar_pagina(void);
u32  pmm_alocar_paginas(u32 quantidade);
void pmm_liberar_pagina(u32 endereco);
void pmm_liberar_paginas(u32 endereco, u32 quantidade);
void pmm_reservar_faixa(u64 base, u64 tamanho);
void pmm_marcar_usada(u32 pagina);
u32  pmm_paginas_totais(void);
u32  pmm_paginas_livres(void);
u32  pmm_paginas_usadas(void);
u32  pmm_bytes_totais(void);
u32  pmm_bytes_livres(void);
void pmm_estatisticas(u32 *total, u32 *livres, u32 *usadas);
int  pmm_pagina_livre(u32 pagina);

#endif
