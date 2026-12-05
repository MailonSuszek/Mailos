/* Mailos Beta v0.1 - IDT e interrupcoes */
#ifndef MAILOS_IDT_H
#define MAILOS_IDT_H

#include "tipos.h"

typedef struct {
    u32 edi, esi, ebp, esp_ignorado, ebx, edx, ecx, eax;
    u32 vetor;
    u32 erro;
    u32 eip;
    u32 cs;
    u32 eflags;
    u32 esp_usuario;
    u32 ss_usuario;
} registros_t;

void idt_iniciar(void);
void idt_definir_porta(u8 vetor, u32 funcao, u16 seletor, u8 tipo);
void interrupcoes_iniciar(void);
void tratar_interrupcao(registros_t *registros);
const char *excecao_nome(u32 vetor);

#endif
