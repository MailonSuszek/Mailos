/* Mailos Beta v0.1 - tabela de descritores globais */
#include "gdt.h"
#include "string.h"
#include "console.h"
#include "printf.h"

typedef struct {
    u16 limite_baixo;
    u16 base_baixo;
    u8  base_medio;
    u8  acesso;
    u8  granularidade;
    u8  base_alto;
} __attribute__((packed)) descritor_gdt_t;

typedef struct {
    u16 limite;
    u32 base;
} __attribute__((packed)) registro_gdt_t;

static descritor_gdt_t gdt[6];
static registro_gdt_t registro;
static tss_t tss;

extern void gdt_carregar(registro_gdt_t *registro);
extern void tss_carregar(u16 seletor);

static void definir_descritor(int indice, u32 base, u32 limite, u8 acesso, u8 gran)
{
    gdt[indice].limite_baixo = (u16)(limite & 0xFFFF);
    gdt[indice].base_baixo = (u16)(base & 0xFFFF);
    gdt[indice].base_medio = (u8)((base >> 16) & 0xFF);
    gdt[indice].acesso = acesso;
    gdt[indice].granularidade = (u8)(((limite >> 16) & 0x0F) | (gran & 0xF0));
    gdt[indice].base_alto = (u8)((base >> 24) & 0xFF);
}

void gdt_iniciar(void)
{
    memset(gdt, 0, sizeof(gdt));
    memset(&tss, 0, sizeof(tss));

    definir_descritor(1, 0, 0xFFFFF, 0x9A, 0xCF); /* codigo nucleo */
    definir_descritor(2, 0, 0xFFFFF, 0x92, 0xCF); /* dados nucleo */
    definir_descritor(3, 0, 0xFFFFF, 0xFA, 0xCF); /* codigo usuario */
    definir_descritor(4, 0, 0xFFFFF, 0xF2, 0xCF); /* dados usuario */

    tss.ss0 = SELETOR_DADOS_NUCLEO;
    tss.esp0 = 0x90000;
    tss.iomap = sizeof(tss);
    definir_descritor(5, (u32)&tss, sizeof(tss) - 1, 0x89, 0x00);

    registro.limite = sizeof(gdt) - 1;
    registro.base = (u32)&gdt;
    gdt_carregar(&registro);
    tss_carregar(SELETOR_TSS);
}

void gdt_definir_esp0(u32 esp0)
{
    tss.esp0 = esp0;
}

tss_t *gdt_tss(void)
{
    return &tss;
}
