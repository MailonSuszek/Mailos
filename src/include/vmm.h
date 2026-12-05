/* Mailos Beta v0.1 - memoria virtual e paginacao x86 */
#ifndef MAILOS_VMM_H
#define MAILOS_VMM_H

#include "tipos.h"

#define VMM_PRESENTE 0x001
#define VMM_ESCRITA  0x002
#define VMM_USUARIO  0x004
#define VMM_PCD      0x010
#define VMM_ACESSO   0x020
#define VMM_SUJO     0x040
#define VMM_GLOBAL   0x100

#define HEAP_VIRTUAL_BASE 0xC0000000u
#define HEAP_VIRTUAL_MAX  0xC4000000u
#define FB_VIRTUAL_BASE   0xF0000000u

void vmm_iniciar(void);
int  vmm_mapear(u32 fisico, u32 virtual, u32 flags);
int  vmm_mapear_usuario(u32 fisico, u32 virtual, u32 flags);
int  vmm_desmapear(u32 virtual);
void vmm_mapear_faixa(u32 fisico, u32 virtual, u32 tamanho, u32 flags);
void vmm_proteger(u32 virtual, u32 tamanho, u32 flags);
u32  vmm_virtual_para_fisico(u32 virtual);
void vmm_invalidar_tudo(void);
u32  vmm_diretorio_fisico(void);
void vmm_estatisticas(u32 *paginas_mapeadas);

#endif
