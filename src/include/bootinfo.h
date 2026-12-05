/* Mailos Beta v0.1 - informacoes passadas pelo bootloader */
#ifndef MAILOS_BOOTINFO_H
#define MAILOS_BOOTINFO_H

#include "tipos.h"

#define MAGIA_MEMORIA 0x504D454Du  /* "PMEM" */
#define MAGIA_VIDEO   0x44495631u  /* "VID1" */

typedef struct {
    u64 base;
    u64 tamanho;
    u32 tipo;
    u32 atributos;
} __attribute__((packed)) entrada_e820_t;

typedef struct {
    u32 magia;
    u32 quantidade;
    entrada_e820_t entradas[32];
} info_memoria_t;

typedef struct {
    u32 framebuffer;
    u16 largura;
    u16 altura;
    u16 pitch;
    u8  bpp;
    u8  ativo;
} info_video_t;

void bootinfo_iniciar(void);
const info_memoria_t *bootinfo_memoria(void);
const info_video_t *bootinfo_video(void);
int bootinfo_origem_iso(void);  /* 1=iniciado pela ISO, 0=pelo disco */

#endif
