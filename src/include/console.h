/* Mailos Beta v0.1 - console do sistema (VGA texto / framebuffer) */
#ifndef MAILOS_CONSOLE_H
#define MAILOS_CONSOLE_H

#include "tipos.h"

enum {
    COR_PRETO = 0,
    COR_AZUL,
    COR_VERDE,
    COR_CIANO,
    COR_VERMELHO,
    COR_MAGENTA,
    COR_MARROM,
    COR_CINZA_CLARO,
    COR_CINZA_ESCURO,
    COR_AZUL_CLARO,
    COR_VERDE_CLARO,
    COR_CIANO_CLARO,
    COR_VERMELHO_CLARO,
    COR_MAGENTA_CLARO,
    COR_AMARELO,
    COR_BRANCO
};

#define COR_PADRAO        ((COR_CINZA_CLARO) | ((COR_PRETO) << 4))
#define COR_TITULO        ((COR_CIANO_CLARO) | ((COR_AZUL) << 4))
#define COR_SUCESSO       ((COR_VERDE_CLARO) | ((COR_PRETO) << 4))
#define COR_ERRO          ((COR_VERMELHO_CLARO) | ((COR_PRETO) << 4))
#define COR_ALERTA        ((COR_AMARELO) | ((COR_PRETO) << 4))
#define COR_DESTAQUE      ((COR_BRANCO) | ((COR_AZUL) << 4))
#define COR_FUNDO         ((COR_CINZA_CLARO) | ((COR_PRETO) << 4))

void console_iniciar(void);
void console_limpar(void);
void console_escrever(const char *texto);
void console_escrever_caractere(char c);
void console_escrever_codigo(u32 codigo);
void console_printf(const char *formato, ...);
void console_cor(u8 cor);
u8   console_cor_atual(void);
void console_atualizar_cursor(void);
void console_rolar(void);
void console_titulo(const char *texto);

#endif
