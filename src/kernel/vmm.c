/* Mailos Beta v0.1 - paginacao de 32 bits
 * Mapa identidade de 0..1 GB para o nucleo, com paginas de 4 KB.
 * O framebuffer e mapeado no endereco fisico informado pelo VBE.
 * A heap usa uma regiao virtual propria em 0xC0000000.
 */
#include "vmm.h"
#include "pmm.h"
#include "bootinfo.h"
#include "string.h"
#include "console.h"
#include "printf.h"
#include "io.h"

extern u8 __texto_inicio[];
extern u8 __rodata_fim[];
extern u8 __bss_end[];

static u32 diretorio[1024] __attribute__((aligned(4096)));
static u32 paginas_mapeadas;
static int paginacao_ativa;

static u32 *tabela_existente(u32 virtual, int criar)
{
    u32 indice = virtual >> 22;
    u32 entrada = diretorio[indice];
    if (entrada & VMM_PRESENTE) {
        return (u32 *)(entrada & 0xFFFFF000u);
    }
    if (!criar) return NULL;
    u32 fisico = pmm_alocar_pagina();
    if (!fisico) return NULL;
    memset((void *)fisico, 0, TAMANHO_PAGINA);
    diretorio[indice] = fisico | VMM_PRESENTE | VMM_ESCRITA;
    return (u32 *)fisico;
}

int vmm_mapear(u32 fisico, u32 virtual, u32 flags)
{
    u32 *tabela = tabela_existente(virtual, 1);
    if (!tabela) return 0;
    u32 indice = (virtual >> 12) & 0x3FF;
    u32 antiga = tabela[indice];
    if (!(antiga & VMM_PRESENTE)) paginas_mapeadas++;
    tabela[indice] = (fisico & 0xFFFFF000u) | (flags & 0xFFF) | VMM_PRESENTE;
    if (paginacao_ativa) invalidar_pagina(virtual);
    return 1;
}

int vmm_desmapear(u32 virtual)
{
    u32 *tabela = tabela_existente(virtual, 0);
    if (!tabela) return 0;
    u32 indice = (virtual >> 12) & 0x3FF;
    if (tabela[indice] & VMM_PRESENTE) {
        tabela[indice] = 0;
        if (paginas_mapeadas) paginas_mapeadas--;
        if (paginacao_ativa) invalidar_pagina(virtual);
    }
    return 1;
}

void vmm_mapear_faixa(u32 fisico, u32 virtual, u32 tamanho, u32 flags)
{
    u32 paginas = (tamanho + TAMANHO_PAGINA - 1) / TAMANHO_PAGINA;
    for (u32 i = 0; i < paginas; i++) {
        vmm_mapear(fisico + i * TAMANHO_PAGINA,
                   virtual + i * TAMANHO_PAGINA, flags);
    }
}

void vmm_proteger(u32 virtual, u32 tamanho, u32 flags)
{
    u32 inicio = virtual & 0xFFFFF000u;
    u32 fim = (virtual + tamanho + TAMANHO_PAGINA - 1) & 0xFFFFF000u;
    for (u32 endereco = inicio; endereco < fim; endereco += TAMANHO_PAGINA) {
        u32 *tabela = tabela_existente(endereco, 0);
        if (!tabela) continue;
        u32 indice = (endereco >> 12) & 0x3FF;
        if (!(tabela[indice] & VMM_PRESENTE)) continue;
        u32 fisico = tabela[indice] & 0xFFFFF000u;
        tabela[indice] = fisico | (flags & 0xFFF) | VMM_PRESENTE;
        if (paginacao_ativa) invalidar_pagina(endereco);
    }
}

u32 vmm_virtual_para_fisico(u32 virtual)
{
    u32 indice_dir = virtual >> 22;
    if (!(diretorio[indice_dir] & VMM_PRESENTE)) return 0;
    u32 *tabela = (u32 *)(diretorio[indice_dir] & 0xFFFFF000u);
    u32 entrada = tabela[(virtual >> 12) & 0x3FF];
    if (!(entrada & VMM_PRESENTE)) return 0;
    return (entrada & 0xFFFFF000u) | (virtual & 0xFFF);
}

/* Mapeia uma pagina como ACESSIVEL A USUARIO (ring 3): bit U/S no diretorio
 * e na tabela. Usado pelo espaco de usuario (shell em ring 3). */
int vmm_mapear_usuario(u32 fisico, u32 virtual, u32 flags)
{
    u32 indice_dir = virtual >> 22;
    u32 *tabela;
    if (diretorio[indice_dir] & VMM_PRESENTE) {
        tabela = (u32 *)(diretorio[indice_dir] & 0xFFFFF000u);
        diretorio[indice_dir] |= VMM_USUARIO;
    } else {
        u32 nova = pmm_alocar_pagina();
        if (!nova) return 0;
        memset((void *)nova, 0, TAMANHO_PAGINA);
        tabela = (u32 *)nova;
        diretorio[indice_dir] = nova | VMM_PRESENTE | VMM_ESCRITA | VMM_USUARIO;
    }
    u32 indice = (virtual >> 12) & 0x3FF;
    if (!(tabela[indice] & VMM_PRESENTE)) paginas_mapeadas++;
    tabela[indice] = (fisico & 0xFFFFF000u) | (flags & 0xFFF) | VMM_PRESENTE | VMM_USUARIO;
    if (paginacao_ativa) invalidar_pagina(virtual);
    return 1;
}

void vmm_invalidar_tudo(void)
{
    escrever_cr3((u32)diretorio);
}

u32 vmm_diretorio_fisico(void)
{
    return (u32)diretorio;
}

void vmm_estatisticas(u32 *mapeadas)
{
    if (mapeadas) *mapeadas = paginas_mapeadas;
}

void vmm_iniciar(void)
{
    memset(diretorio, 0, sizeof(diretorio));
    paginas_mapeadas = 0;
    paginacao_ativa = 0;

    /* mapa identidade dos primeiros 1 GB (256 tabelas de 4 MB) */
    for (u32 i = 0; i < 256; i++) {
        u32 fisico_tabela = pmm_alocar_pagina();
        if (!fisico_tabela) {
            console_printf("ERRO: sem memoria para tabelas de pagina.\n");
            return;
        }
        u32 *tabela = (u32 *)fisico_tabela;
        for (u32 j = 0; j < 1024; j++) {
            u32 endereco = i * 0x400000u + j * TAMANHO_PAGINA;
            tabela[j] = endereco | VMM_PRESENTE | VMM_ESCRITA;
            paginas_mapeadas++;
        }
        diretorio[i] = fisico_tabela | VMM_PRESENTE | VMM_ESCRITA;
    }

    /* framebuffer VBE, mapeado tambem pelo endereco fisico */
    const info_video_t *v = bootinfo_video();
    if (v->ativo && v->framebuffer) {
        u32 tamanho = (u32)v->pitch * v->altura;
        vmm_mapear_faixa(v->framebuffer, v->framebuffer, tamanho,
                         VMM_PRESENTE | VMM_ESCRITA | VMM_PCD);
        /* alias em 0xF0000000 para o console grafico */
        vmm_mapear_faixa(v->framebuffer, FB_VIRTUAL_BASE, tamanho,
                         VMM_PRESENTE | VMM_ESCRITA | VMM_PCD);
    }

    /* texto e rodata do nucleo somente leitura */
    u32 inicio_texto = (u32)__texto_inicio & 0xFFFFF000u;
    u32 fim_rodata = ((u32)__rodata_fim + TAMANHO_PAGINA - 1) & 0xFFFFF000u;
    for (u32 endereco = inicio_texto; endereco < fim_rodata; endereco += TAMANHO_PAGINA) {
        u32 *tabela = tabela_existente(endereco, 0);
        if (!tabela) continue;
        u32 indice = (endereco >> 12) & 0x3FF;
        tabela[indice] &= ~VMM_ESCRITA;
    }

    /* a pagina zero permanece mapeada: a BIOS usa a faixa 0x400-0x4FF */

    escrever_cr3((u32)diretorio);
    u32 cr0 = ler_cr0();
    escrever_cr0(cr0 | 0x80000000u | 0x00010000u); /* PG | WP */
    paginacao_ativa = 1;
    VAZIO(__bss_end);
}
