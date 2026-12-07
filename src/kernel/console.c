/* Mailos Beta v0.1 - console do sistema
 * Saida simultanea em framebuffer VBE (quando disponivel), VGA texto e serial.
 * Decodifica UTF-8 para exibir acentos portugueses.
 */
#include "console.h"
#include "video.h"
#include "serial.h"
#include "string.h"
#include "io.h"

#define LARGURA_VGA 80
#define ALTURA_VGA  25
#define MEMORIA_VGA 0x000B8000

static volatile u16 *tela_vga = (volatile u16 *)MEMORIA_VGA;
static u8  atributo_atual = COR_PADRAO;
static int linha = 0;
static int coluna = 0;

static u32 utf8_pendente = 0;
static int utf8_restantes = 0;

static int largura_tela(void)
{
    return video_ativo() ? (int)video_colunas() : LARGURA_VGA;
}

static int altura_tela(void)
{
    return video_ativo() ? (int)video_linhas() : ALTURA_VGA;
}

/* Codigos Latin-1 -> glifo da fonte. A fonte so tem glifos ASCII de verdade
 * (os demais slots sao uma caixa vazia), entao os acentos portugueses viram a
 * letra-base: "Construção" aparece como "Construcao". */
static u8 latin1_para_cp437(u32 cp)
{
    switch (cp) {
        case 0xC1: case 0xC0: case 0xC2: case 0xC3: return 'A';
        case 0xC7: return 'C';
        case 0xC9: case 0xCA: return 'E';
        case 0xCD: return 'I';
        case 0xD3: case 0xD4: case 0xD5: return 'O';
        case 0xDA: case 0xDC: return 'U';
        case 0xE1: case 0xE0: case 0xE2: case 0xE3: return 'a';
        case 0xE7: return 'c';  /* ç */
        case 0xE9: case 0xEA: return 'e';
        case 0xED: return 'i';
        case 0xF3: case 0xF4: case 0xF5: return 'o';
        case 0xFA: case 0xFC: return 'u';
        case 0xA0: return ' ';
        case 0xBA: return 'o';
        case 0xAA: return 'a';
        default: break;
    }
    if (cp < 128) return (u8)cp;
    return '?';
}

static void serial_emitir_cp(u32 cp)
{
    char b[4];
    if (cp == '\n') {
        serial_escrever_caractere('\r');
        serial_escrever_caractere('\n');
        return;
    }
    if (cp == '\b') {
        serial_escrever_caractere('\b');
        serial_escrever_caractere(' ');
        serial_escrever_caractere('\b');
        return;
    }
    if (cp < 0x80) {
        serial_escrever_caractere((char)cp);
    } else if (cp < 0x800) {
        b[0] = (char)(0xC0 | (cp >> 6));
        b[1] = (char)(0x80 | (cp & 0x3F));
        b[2] = 0;
        serial_escrever(b);
    } else {
        b[0] = (char)(0xE0 | (cp >> 12));
        b[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        b[2] = (char)(0x80 | (cp & 0x3F));
        b[3] = 0;
        serial_escrever(b);
    }
}

static void vga_colocar(u8 c, u8 attr)
{
    if (linha < 0) linha = 0;
    if (linha >= ALTURA_VGA) {
        for (int l = 1; l < ALTURA_VGA; l++) {
            for (int c2 = 0; c2 < LARGURA_VGA; c2++) {
                tela_vga[(l - 1) * LARGURA_VGA + c2] = tela_vga[l * LARGURA_VGA + c2];
            }
        }
        for (int c2 = 0; c2 < LARGURA_VGA; c2++) {
            tela_vga[(ALTURA_VGA - 1) * LARGURA_VGA + c2] =
                (u16)' ' | ((u16)atributo_atual << 8);
        }
        linha = ALTURA_VGA - 1;
    }
    tela_vga[linha * LARGURA_VGA + coluna] = (u16)c | ((u16)attr << 8);
}

static void vga_emitir_cp(u32 cp)
{
    if (cp == '\n') {
        coluna = 0;
        linha++;
        if (linha >= ALTURA_VGA) {
            linha = ALTURA_VGA;
            vga_colocar(' ', atributo_atual);
        }
        return;
    }
    if (cp == '\r') {
        coluna = 0;
        return;
    }
    if (cp == '\b') {
        if (coluna > 0) coluna--;
        else if (linha > 0) { linha--; coluna = LARGURA_VGA - 1; }
        tela_vga[linha * LARGURA_VGA + coluna] = (u16)' ' | ((u16)atributo_atual << 8);
        return;
    }
    if (cp == '\t') {
        for (int i = 0; i < 4; i++) vga_emitir_cp(' ');
        return;
    }
    if (cp < 32 || cp > 0x10FFFF) return;

    u8 c = (u32)cp < 256 ? latin1_para_cp437(cp) : '?';
    vga_colocar(c, atributo_atual);
    coluna++;
    if (coluna >= LARGURA_VGA) {
        coluna = 0;
        linha++;
        if (linha >= ALTURA_VGA) {
            vga_colocar(' ', atributo_atual);
        }
    }
}

static void video_emitir_cp(u32 cp)
{
    int largura = largura_tela();
    int altura = altura_tela();


    if (cp == '\n') {
        coluna = 0;
        linha++;
        if (linha >= altura) {
            video_rolar(atributo_atual);
            linha = altura - 1;
        }
            return;
    }
    if (cp == '\r') {
        coluna = 0;
            return;
    }
    if (cp == '\b') {
        if (coluna > 0) coluna--;
        else if (linha > 0) { linha--; coluna = largura - 1; }
        video_celula((u32)coluna, (u32)linha, ' ', atributo_atual);
            return;
    }
    if (cp == '\t') {
        for (int i = 0; i < 4; i++) video_emitir_cp(' ');
        return;
    }
    if (cp < 32 || cp > 0x10FFFF) return;

    u8 c = (u32)cp < 256 ? (u8)cp : '?';
    video_celula((u32)coluna, (u32)linha, c, atributo_atual);
    coluna++;
    if (coluna >= largura) {
        coluna = 0;
        linha++;
        if (linha >= altura) {
            video_rolar(atributo_atual);
            linha = altura - 1;
        }
    }
}

static void emitir_codigo(u32 cp)
{
    serial_emitir_cp(cp);
    if (video_ativo()) video_emitir_cp(cp);
    else vga_emitir_cp(cp);
}


void console_escrever_caractere(char c)
{
    u8 b = (u8)c;
    if (utf8_restantes == 0) {
        if (b < 0x80) {
            emitir_codigo(b);
        } else if ((b & 0xE0) == 0xC0) {
            utf8_pendente = b & 0x1F;
            utf8_restantes = 1;
        } else if ((b & 0xF0) == 0xE0) {
            utf8_pendente = b & 0x0F;
            utf8_restantes = 2;
        } else if ((b & 0xF8) == 0xF0) {
            utf8_pendente = b & 0x07;
            utf8_restantes = 3;
        } else {
            emitir_codigo('?');
        }
        return;
    }
    if ((b & 0xC0) == 0x80) {
        utf8_pendente = (utf8_pendente << 6) | (b & 0x3F);
        utf8_restantes--;
        if (utf8_restantes == 0) {
            u32 cp = utf8_pendente;
            utf8_pendente = 0;
            if (cp > 0x10FFFF) cp = '?';
            emitir_codigo(cp);
        }
        return;
    }
    emitir_codigo('?');
    utf8_restantes = 0;
    utf8_pendente = 0;
    console_escrever_caractere(c);
}

void console_escrever(const char *texto)
{
    if (!texto) return;
    while (*texto) console_escrever_caractere(*texto++);
}

void console_limpar(void)
{
    u16 vazio = (u16)' ' | ((u16)atributo_atual << 8);
    for (int i = 0; i < LARGURA_VGA * ALTURA_VGA; i++) tela_vga[i] = vazio;
    if (video_ativo()) video_limpar(atributo_atual);
    linha = 0;
    coluna = 0;
}

void console_cor(u8 cor)
{
    atributo_atual = cor;
}


void console_iniciar(void)
{
    atributo_atual = COR_PADRAO;
    utf8_pendente = 0;
    utf8_restantes = 0;
    linha = 0;
    coluna = 0;
    video_iniciar();
    console_limpar();
}
