/* Mailos Beta v0.1 - acesso a portas de E/S e registradores */
#ifndef MAILOS_IO_H
#define MAILOS_IO_H

#include "tipos.h"

static inline void porta_escrever_b(u16 porta, u8 valor)
{
    __asm__ volatile("outb %0, %1" : : "a"(valor), "Nd"(porta) : "memory");
}

static inline u8 porta_ler_b(u16 porta)
{
    u8 valor;
    __asm__ volatile("inb %1, %0" : "=a"(valor) : "Nd"(porta) : "memory");
    return valor;
}

static inline void porta_escrever_w(u16 porta, u16 valor)
{
    __asm__ volatile("outw %0, %1" : : "a"(valor), "Nd"(porta) : "memory");
}

static inline u16 porta_ler_w(u16 porta)
{
    u16 valor;
    __asm__ volatile("inw %1, %0" : "=a"(valor) : "Nd"(porta) : "memory");
    return valor;
}

static inline void porta_escrever_l(u16 porta, u32 valor)
{
    __asm__ volatile("outl %0, %1" : : "a"(valor), "Nd"(porta) : "memory");
}

static inline u32 porta_ler_l(u16 porta)
{
    u32 valor;
    __asm__ volatile("inl %1, %0" : "=a"(valor) : "Nd"(porta) : "memory");
    return valor;
}

static inline void esperar_io(void)
{
    porta_escrever_b(0x80, 0);
}

static inline void portas_ler_w(u16 porta, void *destino, u32 quantidade)
{
    u16 *d = (u16 *)destino;
    for (u32 i = 0; i < quantidade; i++) d[i] = porta_ler_w(porta);
}

static inline void portas_escrever_w(u16 porta, const void *origem, u32 quantidade)
{
    const u16 *o = (const u16 *)origem;
    for (u32 i = 0; i < quantidade; i++) porta_escrever_w(porta, o[i]);
}

static inline void portas_ler_l(u16 porta, void *destino, u32 quantidade)
{
    u32 *d = (u32 *)destino;
    for (u32 i = 0; i < quantidade; i++) d[i] = porta_ler_l(porta);
}

static inline void portas_escrever_l(u16 porta, const void *origem, u32 quantidade)
{
    const u32 *o = (const u32 *)origem;
    for (u32 i = 0; i < quantidade; i++) porta_escrever_l(porta, o[i]);
}

static inline void interrupcoes_desabilitar(void)
{
    __asm__ volatile("cli" : : : "memory");
}

static inline void interrupcoes_habilitar(void)
{
    __asm__ volatile("sti" : : : "memory");
}

static inline u32 salvar_flags(void)
{
    u32 flags;
    __asm__ volatile("pushfl; popl %0" : "=r"(flags) : : "memory");
    return flags;
}

static inline void restaurar_flags(u32 flags)
{
    __asm__ volatile("pushl %0; popfl" : : "r"(flags) : "memory");
}

static inline u32 desabilitar_interrupcoes(void)
{
    u32 flags = salvar_flags();
    interrupcoes_desabilitar();
    return flags;
}

static inline void parar_cpu(void)
{
    __asm__ volatile("cli; hlt" : : : "memory");
}

static inline u32 ler_cr0(void)
{
    u32 valor;
    __asm__ volatile("mov %%cr0, %0" : "=r"(valor));
    return valor;
}

static inline void escrever_cr0(u32 valor)
{
    __asm__ volatile("mov %0, %%cr0" : : "r"(valor) : "memory");
}

static inline u32 ler_cr2(void)
{
    u32 valor;
    __asm__ volatile("mov %%cr2, %0" : "=r"(valor));
    return valor;
}

static inline u32 ler_cr3(void)
{
    u32 valor;
    __asm__ volatile("mov %%cr3, %0" : "=r"(valor));
    return valor;
}

static inline void escrever_cr3(u32 valor)
{
    __asm__ volatile("mov %0, %%cr3" : : "r"(valor) : "memory");
}

static inline void invalidar_pagina(u32 endereco)
{
    __asm__ volatile("invlpg (%0)" : : "r"(endereco) : "memory");
}

static inline void cpu_relaxar(void)
{
    __asm__ volatile("pause" : : : "memory");
}

static inline u64 ler_tsc(void)
{
    u32 baixo, alto;
    __asm__ volatile("rdtsc" : "=a"(baixo), "=d"(alto));
    return ((u64)alto << 32) | baixo;
}

#endif
