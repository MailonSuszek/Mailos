/* Mailos Beta v0.1 - video framebuffer VBE */
#ifndef MAILOS_VIDEO_H
#define MAILOS_VIDEO_H

#include "tipos.h"

void video_iniciar(void);
int  video_ativo(void);
u32  video_colunas(void);
u32  video_linhas(void);
void video_limpar(u8 atributo);
void video_celula(u32 coluna, u32 linha, u8 caractere, u8 atributo);
void video_rolar(u8 atributo);
void video_cursor(u32 coluna, u32 linha, u8 atributo, int visivel);
void video_retangulo(u32 x, u32 y, u32 largura, u32 altura, u32 rgb);

#endif
