/* Mailos Beta v0.1 - driver de teclado PS/2 (conjunto 1, layout US) */
#include "teclado.h"
#include "entrada.h"
#include "io.h"
#include "console.h"
#include "printf.h"
#include "eventos.h"

static int shift_esq, shift_dir, ctrl, alt, caps, extendido;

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
    for (u32 i = 0; i < 100000 && (porta_ler_b(0x64) & 0x01); i++)
        (void)porta_ler_b(0x60);
    shift_esq = shift_dir = ctrl = alt = caps = extendido = 0;
}

/* Mascara a IRQ1 no PIC: o teclado fica sem efeito durante a inicializacao
 * (logo, splash) e so passa a valer quando o shell vai aparecer. */
void teclado_desabilitar(void)
{
    u8 mascara = porta_ler_b(0x21);
    porta_escrever_b(0x21, (u8)(mascara | 0x02));
}

/* Antes do shell: descarta o que foi digitado enquanto a IRQ estava
 * mascarada e libera o teclado. */
void teclado_habilitar(void)
{
    shift_esq = shift_dir = ctrl = alt = caps = extendido = 0;
    for (u32 i = 0; i < 100000 && (porta_ler_b(0x64) & 0x01); i++)
        (void)porta_ler_b(0x60);
    {
        u8 mascara = porta_ler_b(0x21);
        porta_escrever_b(0x21, (u8)(mascara & (u8)~0x02));
    }
}

static u32 teclado_modificadores(void)
{
    u32 mods = 0;
    if (shift_esq || shift_dir) mods |= EVENTO_MOD_SHIFT;
    if (ctrl) mods |= EVENTO_MOD_CTRL;
    if (alt) mods |= EVENTO_MOD_ALT;
    if (caps) mods |= EVENTO_MOD_CAPS;
    return mods;
}

void teclado_interrupcao(void)
{
    u8 estado = porta_ler_b(0x64);
    if (!(estado & 0x01)) return;
    if (estado & 0x20) return;         /* byte do mouse: deixa para a IRQ12 */
    u8 codigo = porta_ler_b(0x60);

    if (codigo == 0xE0) { extendido = 1; return; }
    if (codigo == 0xE1) { extendido = 0; return; }

    int solto = (codigo & 0x80) != 0;
    u8 base = (u8)(codigo & 0x7F);
    u32 identificador = extendido ? (0x100u | base) : (u32)base;

    if (extendido) {
        extendido = 0;
        switch (base) {
            case 0x1D: ctrl = solto ? 0 : 1; break;
            case 0x38: alt = solto ? 0 : 1; break;
            default: break;
        }
        if (!solto) {
            /* mantem a fila de caracteres usada pelo shell */
            switch (base) {
                case 0x48: entrada_inserir(TECLA_ACIMA); break;
                case 0x50: entrada_inserir(TECLA_ABAIXO); break;
                case 0x4B: entrada_inserir(TECLA_ESQ); break;
                case 0x4D: entrada_inserir(TECLA_DIR); break;
                case 0x47: entrada_inserir(TECLA_HOME); break;
                case 0x4F: entrada_inserir(TECLA_FIM); break;
                case 0x53: entrada_inserir(TECLA_DEL); break;
                default: break;
            }
        }
        eventos_tecla(!solto, identificador, 0, teclado_modificadores());
        return;
    }

    switch (base) {
        case 0x2A: shift_esq = solto ? 0 : 1; break;
        case 0x36: shift_dir = solto ? 0 : 1; break;
        case 0x1D: ctrl = solto ? 0 : 1; break;
        case 0x38: alt = solto ? 0 : 1; break;
        case 0x3A: if (!solto) caps = !caps; break;
        default: break;
    }

    int caractere = 0;
    if (!solto) {
        char c = 0;
        if (shift_esq || shift_dir) {
            c = mapa_shift[base];
        } else {
            c = mapa_normal[base];
            if (caps && c >= 'a' && c <= 'z') c = (char)(c - 32);
        }
        if (ctrl && c >= 'a' && c <= 'z') c = (char)(c - 'a' + 1);
        if (c) {
            entrada_inserir(c);
            caractere = (u8)c;
        }
    }
    eventos_tecla(!solto, identificador, caractere, teclado_modificadores());
}

/* Injeta uma tecla como se viesse do teclado fisico: entra na fila de
 * caracteres do shell e na fila de eventos das janelas. Usado pelo teclado
 * virtual (teclado.sapp) pela chamada SYS_TECLA_INJETAR. */
void teclado_injetar(u32 codigo, int caractere, u32 modificadores)
{
    if (caractere) entrada_inserir((char)caractere);
    eventos_tecla(1, codigo, caractere, modificadores);
}

