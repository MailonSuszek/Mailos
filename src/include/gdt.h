/* Mailos Beta v0.1 - GDT e TSS */
#ifndef MAILOS_GDT_H
#define MAILOS_GDT_H

#include "tipos.h"

#define SELETOR_CODIGO_NUCLEO 0x08
#define SELETOR_DADOS_NUCLEO  0x10
#define SELETOR_CODIGO_USUARIO 0x18
#define SELETOR_DADOS_USUARIO  0x20
#define SELETOR_TSS           0x28

typedef struct {
    u32 link;
    u32 esp0;
    u32 ss0;
    u32 esp1;
    u32 ss1;
    u32 esp2;
    u32 ss2;
    u32 cr3;
    u32 eip;
    u32 eflags;
    u32 eax, ecx, edx, ebx;
    u32 esp, ebp, esi, edi;
    u32 es, cs, ss, ds, fs, gs;
    u32 ldt;
    u16 trap;
    u16 iomap;
} __attribute__((packed)) tss_t;

void gdt_iniciar(void);
void gdt_definir_esp0(u32 esp0);
tss_t *gdt_tss(void);

#endif
