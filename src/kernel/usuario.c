/* Mailos Beta v0.1 - espaco de usuario (ring 3)
 * Move o shell para ring 3: programa SEPARADO (arquivo proprio /usr/shell.usr
 * carregado pelo bootloader para memoria fisica, NAO embutido no nucleo),
 * paginas U/S, syscalls int 0x80.
 */
#include "tipos.h"
#include "gdt.h"
#include "vmm.h"
#include "pmm.h"
#include "string.h"

#define USUARIO_CODIGO_BASE 0x40000000u
#define USUARIO_PILHA_BASE  0x50000000u
#define USUARIO_PILHA_PAG   8u                 /* 32 KB de pilha de usuario */

/* bootloader (estagio 2) carregou o arquivo separado do shell aqui */
#define USUARIO_SHELL_FISICO 0x00080000u
#define USUARIO_SHELL_RESERVA 0x00010000u      /* 64 KB reservados */
#define USUARIO_SHELL_TAM    0x0004FF8u        /* tamanho gravado pelo bootloader */

extern void entrar_usuario(u32 eip, u32 esp, u32 cs, u32 ss);

void usuario_shell_iniciar(void)
{
    const u8 *origem = (const u8 *)USUARIO_SHELL_FISICO;
    u32 tamanho = *(const u32 *)USUARIO_SHELL_TAM;
    if (tamanho == 0 || tamanho > USUARIO_SHELL_RESERVA) {
        /* shell separado nao foi encontrado na ISO; nada a fazer no minimo */
        for (;;) { }
    }

    /* 1. mapeia o codigo/dados do shell (arquivo separado) em paginas U/S.
     * O binario plano nao inclui o .bss: mapeia a reserva inteira (64 KB),
     * copiando o arquivo e zerando o resto, senao qualquer variavel static
     * do shell cairia em pagina nao mapeada. */
    u32 paginas = (tamanho + TAMANHO_PAGINA - 1) / TAMANHO_PAGINA;
    u32 total_paginas = (USUARIO_SHELL_RESERVA + TAMANHO_PAGINA - 1) / TAMANHO_PAGINA;
    for (u32 i = 0; i < total_paginas; i++) {
        u32 fisico = pmm_alocar_pagina();
        if (!fisico) return;
        memset((void *)fisico, 0, TAMANHO_PAGINA);
        if (i < paginas) {
            u32 restante = tamanho - i * TAMANHO_PAGINA;
            u32 pedaco = restante > TAMANHO_PAGINA ? TAMANHO_PAGINA : restante;
            memcpy((void *)fisico, origem + i * TAMANHO_PAGINA, pedaco);
        }
        vmm_mapear_usuario(fisico, USUARIO_CODIGO_BASE + i * TAMANHO_PAGINA, VMM_ESCRITA);
    }

    /* 2. mapeia paginas de pilha de usuario */
    for (u32 i = 0; i < USUARIO_PILHA_PAG; i++) {
        u32 fisico = pmm_alocar_pagina();
        if (!fisico) return;
        memset((void *)fisico, 0, TAMANHO_PAGINA);
        vmm_mapear_usuario(fisico, USUARIO_PILHA_BASE + i * TAMANHO_PAGINA, VMM_ESCRITA);
    }

    /* 3. pilha de nucleo para o retorno ring3->ring0 (TSS esp0) */
    gdt_definir_esp0(0x00090000u);

    /* 4. entra em ring 3 no _start do shell; nunca retorna */
    u32 esp_usuario = USUARIO_PILHA_BASE + USUARIO_PILHA_PAG * TAMANHO_PAGINA;
    entrar_usuario(USUARIO_CODIGO_BASE, esp_usuario,
                   SELETOR_CODIGO_USUARIO | 3u, SELETOR_DADOS_USUARIO | 3u);

    for (;;) { }
}
