/* Mailos Beta v0.1 - video framebuffer VBE */
#ifndef MAILOS_VIDEO_H
#define MAILOS_VIDEO_H

#include "tipos.h"

/* Modo de video atual, para o espaco de usuario (espelhado em fer.fer). */
typedef struct {
    u32 largura;
    u32 altura;
    u32 pitch;   /* bytes por linha do framebuffer */
    u32 bpp;     /* bits por pixel (32) */
    int ativo;
} info_video_modo_t;

/* Quadro de pixels 0x00RRGGBB vindo do espaco de usuario: copia
 * largura x altura a partir de pixels (passo = pixels por linha na
 * origem, 0 = largura) para a tela em (x, y). */
typedef struct {
    const u32 *pixels;
    u32 x, y;
    u32 largura, altura;
    u32 passo;
} video_quadro_t;

/* Captura (leitura) de uma area da tela para o espaco de usuario:
 * o inverso do video_quadro_t (usado por compositores para salvar o
 * fundo antes de desenhar sobre ele). */
typedef struct {
    u32 x, y;
    u32 largura, altura;
    u32 passo;   /* pixels por linha no destino (0 = largura) */
    u32 *destino;
} video_captura_t;

void video_iniciar(void);
int  video_ativo(void);
u32  video_colunas(void);
u32  video_linhas(void);
void video_limpar(u8 atributo);
void video_celula(u32 coluna, u32 linha, u8 caractere, u8 atributo);
void video_rolar(u8 atributo);
void video_cursor(u32 coluna, u32 linha, u8 atributo, int visivel);
void video_retangulo(u32 x, u32 y, u32 largura, u32 altura, u32 rgb);
int  video_obter_modo(info_video_modo_t *modo);
int  video_atualizar(const video_quadro_t *quadro);
int  video_capturar(const video_captura_t *captura);

#endif
