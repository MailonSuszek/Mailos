/* Mailos Beta v0.1 - espaco de usuario (ring 3) com dois processos
 *
 * A imagem de shell.usr carrega dois programas: o shell e o servidor
 * grafico. A secao .inicio no comeco da imagem guarda os pontos de entrada;
 * o nucleo cria um processo (contexto ring 3 + pilha propria) para cada um e
 * alterna entre eles quando o processo chama SYS_CEDER (cooperativo).
 * Os dois compartilham a mesma imagem mapeada, mas tem pilhas separadas.
 */
#include "tipos.h"
#include "gdt.h"
#include "vmm.h"
#include "pmm.h"
#include "string.h"
#include "usuario.h"

#define USUARIO_CODIGO_BASE   0x40000000u
#define USUARIO_PILHA_BASE    0x50000000u
#define USUARIO_PILHA_PASSO   0x00100000u      /* uma pilha por processo */
#define USUARIO_PILHA_PAG     8u              /* 32 KB por pilha */
#define USUARIO_MAX_PROCESSOS 2

/* bootloader (estagio 2) carregou o arquivo separado do shell aqui */
#define USUARIO_SHELL_FISICO 0x00080000u
/* Reserva virtual da imagem de usuario (codigo + dados + .bss). O arquivo
 * continua carregado em 0x80000 (64 KB fisicos no kmain); o .bss cresce
 * aqui: as janelas do servidor grafico guardam o fundo salvo e o conteudo
 * do aplicativo (2 janelas de ate 1024x768 pixels = ~3 MB por buffer, dois
 * buffers por janela). */
#define USUARIO_SHELL_RESERVA 0x01000000u      /* 16 MB reservados */
#define USUARIO_SHELL_TAM    0x0004FF8u        /* tamanho gravado pelo bootloader */

/* contexto ring 3 salvo: registradores gerais + quadro de iret */
typedef struct {
    u32 edi, esi, ebp, ebx, edx, ecx, eax;
    u32 eip, cs, eflags, esp, ss;
} contexto_usuario_t;

static contexto_usuario_t contextos[USUARIO_MAX_PROCESSOS];
static int total_processos;
static int processo_atual;

extern void entrar_usuario(u32 eip, u32 esp, u32 cs, u32 ss);

static void contexto_iniciar(contexto_usuario_t *c, u32 eip, u32 pilha_topo)
{
    memset(c, 0, sizeof(*c));
    c->eip = eip;
    c->esp = pilha_topo;
    c->eflags = 0x202;                       /* IF=1 */
    c->cs = SELETOR_CODIGO_USUARIO | 3u;
    c->ss = SELETOR_DADOS_USUARIO | 3u;
}

void usuario_iniciar(void)
{
    const u8 *origem = (const u8 *)USUARIO_SHELL_FISICO;
    u32 tamanho = *(const u32 *)USUARIO_SHELL_TAM;
    if (tamanho == 0 || tamanho > USUARIO_SHELL_RESERVA) {
        /* shell separado nao foi encontrado na ISO; nada a fazer no minimo */
        for (;;) { }
    }

    /* 1. mapeia a imagem (shell + servidor grafico) em paginas U/S.
     * O binario plano nao inclui o .bss: mapeia a reserva inteira (64 KB),
     * copiando o arquivo e zerando o resto. */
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

    /* 2. mapeia uma pilha de usuario por processo */
    for (int p = 0; p < USUARIO_MAX_PROCESSOS; p++) {
        for (u32 i = 0; i < USUARIO_PILHA_PAG; i++) {
            u32 fisico = pmm_alocar_pagina();
            if (!fisico) return;
            memset((void *)fisico, 0, TAMANHO_PAGINA);
            vmm_mapear_usuario(fisico,
                               USUARIO_PILHA_BASE + (u32)p * USUARIO_PILHA_PASSO +
                               i * TAMANHO_PAGINA, VMM_ESCRITA);
        }
    }

    /* 3. pontos de entrada: tabela .inicio no comeco da imagem */
    const u32 *entradas = (const u32 *)USUARIO_CODIGO_BASE;
    u32 limite = USUARIO_CODIGO_BASE + USUARIO_SHELL_RESERVA;
    u32 eip_shell = entradas[0];
    u32 eip_servidor = entradas[1];
    if (eip_shell < USUARIO_CODIGO_BASE || eip_shell >= limite)
        eip_shell = USUARIO_CODIGO_BASE;
    if (eip_servidor < USUARIO_CODIGO_BASE || eip_servidor >= limite)
        eip_servidor = eip_shell;             /* imagem antiga: so o shell */

    total_processos = eip_servidor != eip_shell ? 2 : 1;
    contexto_iniciar(&contextos[0], eip_shell,
                     USUARIO_PILHA_BASE + USUARIO_PILHA_PAG * TAMANHO_PAGINA);
    if (total_processos > 1)
        contexto_iniciar(&contextos[1], eip_servidor,
                         USUARIO_PILHA_BASE + USUARIO_PILHA_PASSO +
                         USUARIO_PILHA_PAG * TAMANHO_PAGINA);
    processo_atual = 0;

    /* 4. pilha de nucleo para o retorno ring3->ring0 (TSS esp0) */
    gdt_definir_esp0(0x00090000u);

    /* 5. entra em ring 3 no primeiro processo; nunca retorna */
    entrar_usuario(contextos[0].eip, contextos[0].esp,
                   contextos[0].cs, contextos[0].ss);

    for (;;) { }
}

int usuario_trocar_processo(registros_t *r)
{
    contexto_usuario_t *atual;
    contexto_usuario_t *proximo;

    if (!r || total_processos < 2) return 0;

    atual = &contextos[processo_atual];
    atual->edi = r->edi;
    atual->esi = r->esi;
    atual->ebp = r->ebp;
    atual->ebx = r->ebx;
    atual->edx = r->edx;
    atual->ecx = r->ecx;
    atual->eax = r->eax;
    atual->eip = r->eip;
    atual->cs = r->cs;
    atual->eflags = r->eflags;
    atual->esp = r->esp_usuario;
    atual->ss = r->ss_usuario;

    processo_atual = (processo_atual + 1) % total_processos;
    proximo = &contextos[processo_atual];
    r->edi = proximo->edi;
    r->esi = proximo->esi;
    r->ebp = proximo->ebp;
    r->ebx = proximo->ebx;
    r->edx = proximo->edx;
    r->ecx = proximo->ecx;
    r->eax = proximo->eax;
    r->eip = proximo->eip;
    r->cs = proximo->cs;
    r->eflags = proximo->eflags;
    r->esp_usuario = proximo->esp;
    r->ss_usuario = proximo->ss;
    return 1;
}
