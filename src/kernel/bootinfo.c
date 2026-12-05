/* Mailos Beta v0.1 - leitura das informacoes do bootloader */
#include "bootinfo.h"
#include "console.h"
#include "printf.h"
#include "string.h"

#define ENDERECO_MEMORIA 0x00005000
#define ENDERECO_VIDEO   0x00006000
#define ENDERECO_ORIGEM  0x00004FEC  /* 1=ISO, 2=disco (gravado pelo estagio 2) */

static info_memoria_t mapa_memoria;
static info_video_t   informacao_video;
static int memoria_valida = 0;

void bootinfo_iniciar(void)
{
    info_memoria_t *origem = (info_memoria_t *)ENDERECO_MEMORIA;
    memset(&mapa_memoria, 0, sizeof(mapa_memoria));

    if (origem->magia == MAGIA_MEMORIA &&
        origem->quantidade > 0 && origem->quantidade <= 32) {
        mapa_memoria.magia = MAGIA_MEMORIA;
        mapa_memoria.quantidade = origem->quantidade;
        memcpy(mapa_memoria.entradas, origem->entradas,
               mapa_memoria.quantidade * sizeof(entrada_e820_t));
        memoria_valida = 1;
    } else {
        /* fallback conservador: 64 MB a partir de 1 MB */
        mapa_memoria.magia = MAGIA_MEMORIA;
        mapa_memoria.quantidade = 2;
        mapa_memoria.entradas[0].base = 0;
        mapa_memoria.entradas[0].tamanho = 0x9FC00;
        mapa_memoria.entradas[0].tipo = 1;
        mapa_memoria.entradas[1].base = 0x100000;
        mapa_memoria.entradas[1].tamanho = 64 MiB;
        mapa_memoria.entradas[1].tipo = 1;
        memoria_valida = 0;
    }

    memset(&informacao_video, 0, sizeof(informacao_video));
    volatile u32 *video = (volatile u32 *)ENDERECO_VIDEO;
    if (*video == MAGIA_VIDEO) {
        informacao_video.framebuffer = video[1];
        informacao_video.largura = (u16)(video[2] & 0xFFFF);
        informacao_video.altura  = (u16)((video[2] >> 16) & 0xFFFF);
        informacao_video.pitch   = (u16)(video[3] & 0xFFFF);
        informacao_video.bpp     = (u8)(video[3] >> 16);
        informacao_video.ativo   = (u8)(video[3] >> 24);
        if (informacao_video.bpp != 32 || informacao_video.largura < 320 ||
            informacao_video.altura < 200 || informacao_video.pitch == 0) {
            informacao_video.ativo = 0;
        }
    }
}

const info_memoria_t *bootinfo_memoria(void)
{
    return &mapa_memoria;
}

const info_video_t *bootinfo_video(void)
{
    return &informacao_video;
}

int bootinfo_origem_iso(void)
{
    return *(volatile u32 *)ENDERECO_ORIGEM == 1;
}

