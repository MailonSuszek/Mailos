/* Mailos Beta v0.1 - video framebuffer VBE */
#ifndef MAILOS_VIDEO_H
#define MAILOS_VIDEO_H

#include "tipos.h"
#include "mailos_abi.h"

/* info_video_modo_t, video_quadro_t e video_captura_t sao compartilhadas
 * com o espaco de usuario (mailos_abi.h). */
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
/* Desenha pixels 0x00RRGGBB em (x,y), ampliando por 'escala' inteira.
 * 'passo' e o numero de pixels por linha na origem. */
int  video_imagem(u32 x, u32 y, u32 largura, u32 altura,
                  const u32 *pixels, u32 passo, u32 escala);

#endif
