/* Mailos Beta v0.1 - saida grafica VBE 32 bpp
 * Renderizacao de texto em modo de video (framebuffer VBE) usando fonte
 * bitmap 16x32 carregada do arquivo src/fonts/mailos-16x32.fnt (embutido).
 */
#include "video.h"
#include "bootinfo.h"
#include "string.h"

/* Fonte 12x24 (256 glifos x 48 bytes: 24 linhas x 2 bytes) embutida (fonte.asm). */
extern const u8 fonte_mailos_12x24[256 * 24 * 2];

#define LARGURA_CARACTERE 12
#define ALTURA_CARACTERE  24

static u8 *framebuffer;
static u32 largura;
static u32 altura;
static u32 pitch;
static int ativo;

static const u32 paleta[16] = {
    0x000000, 0x0000AA, 0x00AA00, 0x00AAAA,
    0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF,
    0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF
};

u32 video_cor_rgb(u8 indice)
{
    return paleta[indice & 0x0F];
}

void video_iniciar(void)
{
    const info_video_t *v = bootinfo_video();
    framebuffer = NULL;
    ativo = 0;
    if (v && v->ativo && v->framebuffer && v->bpp == 32 && v->pitch >= v->largura * 4) {
        framebuffer = (u8 *)(u32)v->framebuffer;
        largura = v->largura;
        altura = v->altura;
        pitch = v->pitch;
        ativo = 1;
        video_limpar(0x07);
    }
}

int video_ativo(void) { return ativo; }
u32 video_largura(void) { return largura; }
u32 video_altura(void) { return altura; }
u32 video_colunas(void) { return largura / LARGURA_CARACTERE; }
u32 video_linhas(void) { return altura / ALTURA_CARACTERE; }

void video_pixel(u32 x, u32 y, u32 rgb)
{
    if (!ativo || x >= largura || y >= altura) return;
    u32 *p = (u32 *)(framebuffer + y * pitch + x * 4);
    *p = rgb & 0x00FFFFFF;
}

void video_retangulo(u32 x, u32 y, u32 w, u32 h, u32 rgb)
{
    if (!ativo) return;
    if (x >= largura || y >= altura) return;
    if (x + w > largura) w = largura - x;
    if (y + h > altura) h = altura - y;
    for (u32 linha = 0; linha < h; linha++) {
        u32 *p = (u32 *)(framebuffer + (y + linha) * pitch + x * 4);
        for (u32 coluna = 0; coluna < w; coluna++) p[coluna] = rgb & 0x00FFFFFF;
    }
}

void video_celula(u32 coluna, u32 linha, u8 caractere, u8 atributo)
{
    if (!ativo) return;
    if (coluna >= video_colunas() || linha >= video_linhas()) return;
    u32 fg = paleta[atributo & 0x0F];
    u32 bg = paleta[(atributo >> 4) & 0x0F];
    u32 x = coluna * LARGURA_CARACTERE;
    u32 y = linha * ALTURA_CARACTERE;
    const u8 *glifo = &fonte_mailos_12x24[(u32)caractere * 24 * 2];
    for (u32 l = 0; l < ALTURA_CARACTERE; l++) {
        u16 bits = ((u16)glifo[l * 2] << 8) | glifo[l * 2 + 1];
        u32 *p = (u32 *)(framebuffer + (y + l) * pitch + x * 4);
        for (u32 c = 0; c < LARGURA_CARACTERE; c++) {
            p[c] = (bits & (0x8000u >> c)) ? fg : bg;
        }
    }
}

void video_limpar(u8 atributo)
{
    if (!ativo) return;
    u32 bg = paleta[(atributo >> 4) & 0x0F];
    for (u32 y = 0; y < altura; y++) {
        u32 *p = (u32 *)(framebuffer + y * pitch);
        for (u32 x = 0; x < largura; x++) p[x] = bg;
    }
}

void video_rolar(u8 atributo)
{
    if (!ativo) return;
    u32 linhas = video_linhas();
    u32 bytes_linha = largura * 4;
    u8 *destino = framebuffer;
    u8 *origem = framebuffer + ALTURA_CARACTERE * pitch;
    u32 total = (linhas - 1) * ALTURA_CARACTERE;
    for (u32 l = 0; l < total; l++) {
        memcpy(destino + l * pitch, origem + l * pitch, bytes_linha);
    }
    u32 bg = paleta[(atributo >> 4) & 0x0F];
    for (u32 l = (linhas - 1) * ALTURA_CARACTERE; l < linhas * ALTURA_CARACTERE; l++) {
        u32 *p = (u32 *)(framebuffer + l * pitch);
        for (u32 x = 0; x < largura; x++) p[x] = bg;
    }
}

void video_cursor(u32 coluna, u32 linha, u8 atributo, int visivel)
{
    if (!ativo || !visivel) return;
    if (coluna >= video_colunas() || linha >= video_linhas()) return;
    u32 cor = paleta[atributo & 0x0F];
    u32 x = coluna * LARGURA_CARACTERE;
    u32 y = linha * ALTURA_CARACTERE + ALTURA_CARACTERE - 2;
    video_retangulo(x, y, LARGURA_CARACTERE, 2, cor);
}

void video_texto(u32 x, u32 y, const char *texto, u32 rgb, u32 fundo)
{
    if (!ativo || !texto) return;
    u32 coluna = x;
    u32 linha = y;
    while (*texto) {
        u8 c = (u8)*texto++;
        if (c == '\n') { coluna = x; linha += ALTURA_CARACTERE; continue; }
        if (coluna + LARGURA_CARACTERE > largura) { coluna = x; linha += ALTURA_CARACTERE; }
        if (linha + ALTURA_CARACTERE > altura) break;
        const u8 *glifo = &fonte_mailos_12x24[(u32)c * 24 * 2];
        for (u32 l = 0; l < ALTURA_CARACTERE; l++) {
            u16 bits = ((u16)glifo[l * 2] << 8) | glifo[l * 2 + 1];
            u32 *p = (u32 *)(framebuffer + (linha + l) * pitch + coluna * 4);
            for (u32 c2 = 0; c2 < LARGURA_CARACTERE; c2++) {
                p[c2] = (bits & (0x8000u >> c2)) ? rgb : fundo;
            }
        }
        coluna += LARGURA_CARACTERE;
    }
}
