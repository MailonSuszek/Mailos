/* Mailos Beta v0.1 - driver de teclado PS/2 (conjunto 1, layout US) */
#include "teclado.h"
#include "entrada.h"
#include "io.h"
#include "console.h"
#include "printf.h"

static int shift_esq, shift_dir, ctrl, caps, extendido;

static const char mapa_normal[128] = {
    0, 0x1B, '1','2','3','4','5','6','7','8','9','0','-','=', '\b',
    '\t','q','w','e','r','t','y','u','i','o','p','[',']','\n',
    0,'a','s','d','f','g','h','j','k','l',';','\'','`',
    0,'\\','z','x','c','v','b','n','m',',','.','/',
    0,'*',0,' ',0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
};

static const char mapa_shift[128] = {
    0, 0x1B, '!','@','#','$','%','^','&','*','(',')','_','+', '\b',
    '\t','Q','W','E','R','T','Y','U','I','O','P','{','}','\n',
    0,'A','S','D','F','G','H','J','K','L',':','"','~',
    0,'|','Z','X','C','V','B','N','M','<','>','?',
    0,'*',0,' ',0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
};

void teclado_iniciar(void)
{
    while (porta_ler_b(0x64) & 0x01) porta_ler_b(0x60);
    shift_esq = shift_dir = ctrl = caps = extendido = 0;
}

static void emitir(int codigo)
{
    if (!codigo) return;
    char c = (char)codigo;
    if (ctrl && c >= 'a' && c <= 'z') c = (char)(c - 'a' + 1);
    entrada_inserir(c);
}

void teclado_interrupcao(void)
{
    u8 estado = porta_ler_b(0x64);
    if (!(estado & 0x01)) return;
    u8 codigo = porta_ler_b(0x60);

    if (codigo == 0xE0) { extendido = 1; return; }
    if (codigo == 0xE1) { extendido = 0; return; }

    if (extendido) {
        extendido = 0;
        switch (codigo) {
            case 0x48: entrada_inserir(TECLA_ACIMA); break;
            case 0x50: entrada_inserir(TECLA_ABAIXO); break;
            case 0x4B: entrada_inserir(TECLA_ESQ); break;
            case 0x4D: entrada_inserir(TECLA_DIR); break;
            case 0x47: entrada_inserir(TECLA_HOME); break;
            case 0x4F: entrada_inserir(TECLA_FIM); break;
            case 0x53: entrada_inserir(TECLA_DEL); break;
            case 0x1D: ctrl = 1; break;
            case 0x9D: ctrl = 0; break;
            default: break;
        }
        return;
    }

    if (codigo & 0x80) {
        u8 solto = (u8)(codigo & 0x7F);
        if (solto == 0x2A) shift_esq = 0;
        else if (solto == 0x36) shift_dir = 0;
        else if (solto == 0x1D) ctrl = 0;
        return;
    }

    switch (codigo) {
        case 0x2A: shift_esq = 1; return;
        case 0x36: shift_dir = 1; return;
        case 0x1D: ctrl = 1; return;
        case 0x3A: caps = !caps; return;
        case 0x3B: case 0x3C: case 0x3D: case 0x3E: case 0x3F:
        case 0x40: case 0x41: case 0x42: case 0x43: case 0x44:
            return; /* teclas de funcao */
        default: break;
    }

    char c = 0;
    if (shift_esq || shift_dir) c = mapa_shift[codigo];
    else {
        c = mapa_normal[codigo];
        if (caps && c >= 'a' && c <= 'z') c = (char)(c - 32);
    }
    emitir(c);
}

int teclado_shift(void) { return shift_esq || shift_dir; }
int teclado_ctrl(void) { return ctrl; }
int teclado_caps(void) { return caps; }
