/* Mailos Beta v0.1 - espaco de usuario (ring 3) com dois processos
 *
 * Responsabilidades deste modulo:
 *   - mapear a imagem shell.usr (shell + servidor grafico) e as pilhas;
 *   - validar a fronteira de memoria usada pelas chamadas de sistema;
 *   - manter o heap de usuario em uma faixa virtual propria;
 *   - alternar os dois processos de usuario de forma cooperativa.
 *
 * A imagem leva um cabecalho .inicio com magia e versao da ABI; o nucleo
 * recusa uma imagem incompativel em vez de executar codigo arbitrario.
 */
#include "tipos.h"
#include "gdt.h"
#include "vmm.h"
#include "pmm.h"
#include "string.h"
#include "console.h"
#include "bootinfo.h"
#include "mailos_abi.h"
#include "usuario.h"

#define USUARIO_MAX_PROCESSOS 2
#define USUARIO_HEAP_MAX_BLOCOS 64

/* contexto ring 3 salvo: registradores gerais + quadro de iret */
typedef struct {
    u32 edi, esi, ebp, ebx, edx, ecx, eax;
    u32 eip, cs, eflags, esp, ss;
} contexto_usuario_t;

typedef struct {
    u32 base;
    u32 paginas;
    int usado;
} bloco_heap_t;

static contexto_usuario_t contextos[USUARIO_MAX_PROCESSOS];
static int total_processos;
static int processo_atual;
/* ticks de CPU de cada processo de usuario (100 Hz, contados no timer) */
static u32 ticks_processo[USUARIO_MAX_PROCESSOS];

static u32 codigo_mapeado;
static int pilhas_mapeadas;

static bloco_heap_t heap_blocos[USUARIO_HEAP_MAX_BLOCOS];
static u32 heap_proximo;
static int heap_iniciado;

extern void entrar_usuario(u32 eip, u32 esp, u32 cs, u32 ss);

static void falha_usuario(const char *mensagem)
{
    console_cor(COR_ERRO);
    console_printf("ERRO no espaco de usuario: %s\n", mensagem);
    console_cor(COR_PADRAO);
    for (;;) {
        __asm__ volatile("cli; hlt");
    }
}

/* [endereco, endereco+bytes) esta inteiramente dentro de [base, base+tamanho) */
static int faixa_contem(u32 base, u32 tamanho, u32 endereco, u32 bytes)
{
    if (!bytes) return 1;
    if (endereco > 0xFFFFFFFFu - (bytes - 1u)) return 0;
    if (endereco < base) return 0;
    u32 deslocamento = endereco - base;
    return deslocamento <= tamanho && bytes <= tamanho - deslocamento;
}

int usuario_memoria_valida(u32 endereco, u32 tamanho)
{
    if (!tamanho) return 1;
    if (codigo_mapeado &&
        faixa_contem(USUARIO_CODIGO_BASE, codigo_mapeado, endereco, tamanho))
        return 1;

    for (int p = 0; p < pilhas_mapeadas; p++) {
        u32 base = USUARIO_PILHA_BASE + (u32)p * USUARIO_PILHA_PASSO;
        u32 bytes = USUARIO_PILHA_PAGINAS * TAMANHO_PAGINA;
        if (faixa_contem(base, bytes, endereco, tamanho)) return 1;
    }

    for (int i = 0; i < USUARIO_HEAP_MAX_BLOCOS; i++) {
        bloco_heap_t *b = &heap_blocos[i];
        if (b->paginas && b->usado &&
            faixa_contem(b->base, b->paginas * TAMANHO_PAGINA, endereco, tamanho))
            return 1;
    }
    return 0;
}

int usuario_copiar_texto(char *destino, u32 origem, u32 capacidade)
{
    if (!destino || !capacidade) return -1;
    u32 i = 0;
    while (i + 1u < capacidade) {
        if (!usuario_memoria_valida(origem + i, 1)) return -1;
        char c = *(const char *)(origem + i);
        destino[i] = c;
        if (!c) return (int)i;
        i++;
    }
    destino[i] = 0;
    return (int)i;
}

static void heap_iniciar(void)
{
    memset(heap_blocos, 0, sizeof(heap_blocos));
    heap_proximo = USUARIO_HEAP_BASE;
    heap_iniciado = 1;
}

static int heap_mapear_bloco(bloco_heap_t *b)
{
    for (u32 i = 0; i < b->paginas; i++) {
        u32 fisico = pmm_alocar_pagina();
        if (!fisico) return 0;
        if (!vmm_mapear_usuario(fisico, b->base + i * TAMANHO_PAGINA,
                                VMM_ESCRITA)) {
            pmm_liberar_pagina(fisico);
            return 0;
        }
    }
    return 1;
}

static void heap_desmapear_bloco(bloco_heap_t *b)
{
    for (u32 i = 0; i < b->paginas; i++) {
        u32 fisico = vmm_desmapear(b->base + i * TAMANHO_PAGINA);
        if (fisico) pmm_liberar_pagina(fisico);
    }
}

static void heap_juntar_livres(void)
{
    int mudou = 1;
    while (mudou) {
        mudou = 0;
        for (int i = 0; i < USUARIO_HEAP_MAX_BLOCOS; i++) {
            bloco_heap_t *a = &heap_blocos[i];
            if (!a->paginas || a->usado) continue;
            for (int j = 0; j < USUARIO_HEAP_MAX_BLOCOS; j++) {
                bloco_heap_t *b = &heap_blocos[j];
                if (i == j || !b->paginas || b->usado) continue;
                if (a->base < b->base &&
                    a->base + a->paginas * TAMANHO_PAGINA == b->base) {
                    a->paginas += b->paginas;
                    memset(b, 0, sizeof(*b));
                    mudou = 1;
                    break;
                }
            }
            if (mudou) break;
        }
    }
}

void *usuario_heap_alocar(u32 bytes)
{
    if (!bytes) return 0;
    if (!heap_iniciado) heap_iniciar();
    if (bytes > USUARIO_HEAP_LIMITE - USUARIO_HEAP_BASE) return 0;
    u32 paginas = (bytes + TAMANHO_PAGINA - 1u) / TAMANHO_PAGINA;

    /* primeiro encaixe em um bloco livre; senao, avanca o topo do heap */
    bloco_heap_t *b = 0;
    for (int i = 0; i < USUARIO_HEAP_MAX_BLOCOS; i++) {
        if (heap_blocos[i].paginas && !heap_blocos[i].usado &&
            heap_blocos[i].paginas >= paginas) {
            b = &heap_blocos[i];
            break;
        }
    }
    if (!b) {
        for (int i = 0; i < USUARIO_HEAP_MAX_BLOCOS; i++) {
            if (!heap_blocos[i].paginas) {
                u32 base = heap_proximo;
                u32 tamanho = paginas * TAMANHO_PAGINA;
                if (base > USUARIO_HEAP_LIMITE ||
                    tamanho > USUARIO_HEAP_LIMITE - base)
                    return 0;
                b = &heap_blocos[i];
                b->base = base;
                b->paginas = paginas;
                heap_proximo += tamanho;
                break;
            }
        }
    }
    if (!b) return 0;

    /* divide um bloco livre maior para nao desperdicar memoria virtual */
    if (b->paginas > paginas) {
        for (int i = 0; i < USUARIO_HEAP_MAX_BLOCOS; i++) {
            if (!heap_blocos[i].paginas) {
                heap_blocos[i].base = b->base + paginas * TAMANHO_PAGINA;
                heap_blocos[i].paginas = b->paginas - paginas;
                b->paginas = paginas;
                break;
            }
        }
    }

    b->usado = 1;
    if (!heap_mapear_bloco(b)) {
        heap_desmapear_bloco(b);
        b->usado = 0;
        return 0;
    }
    return (void *)b->base;
}

int usuario_heap_liberar(void *ponteiro)
{
    if (!ponteiro || !heap_iniciado) return -1;
    u32 endereco = (u32)ponteiro;
    for (int i = 0; i < USUARIO_HEAP_MAX_BLOCOS; i++) {
        bloco_heap_t *b = &heap_blocos[i];
        if (!b->paginas || !b->usado || b->base != endereco) continue;
        heap_desmapear_bloco(b);
        b->usado = 0;
        heap_juntar_livres();
        return 0;
    }
    return -1;
}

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
    u32 endereco_imagem = bootinfo_shell_endereco();
    u32 tamanho = bootinfo_shell_tamanho();
    if (!endereco_imagem) endereco_imagem = BOOT_SHELL_ENDERECO;
    if (!tamanho || tamanho > BOOT_SHELL_MAX)
        falha_usuario("imagem shell.usr ausente ou grande demais");

    const u8 *origem = (const u8 *)endereco_imagem;

    /* 1. mapeia a imagem (shell + servidor grafico) em paginas U/S.
     * O binario plano nao inclui o .bss: mapeia a reserva inteira,
     * copiando o arquivo e zerando o resto. */
    u32 paginas = (tamanho + TAMANHO_PAGINA - 1) / TAMANHO_PAGINA;
    u32 total_paginas = USUARIO_CODIGO_RESERVA / TAMANHO_PAGINA;
    for (u32 i = 0; i < total_paginas; i++) {
        u32 fisico = pmm_alocar_pagina();
        if (!fisico) falha_usuario("sem memoria para a imagem");
        memset((void *)fisico, 0, TAMANHO_PAGINA);
        if (i < paginas) {
            u32 restante = tamanho - i * TAMANHO_PAGINA;
            u32 pedaco = restante > TAMANHO_PAGINA ? TAMANHO_PAGINA : restante;
            memcpy((void *)fisico, origem + i * TAMANHO_PAGINA, pedaco);
        }
        if (!vmm_mapear_usuario(fisico, USUARIO_CODIGO_BASE + i * TAMANHO_PAGINA,
                                VMM_ESCRITA))
            falha_usuario("falha ao mapear a imagem");
    }
    codigo_mapeado = USUARIO_CODIGO_RESERVA;

    /* 2. mapeia uma pilha de usuario por processo */
    for (int p = 0; p < USUARIO_MAX_PROCESSOS; p++) {
        for (u32 i = 0; i < USUARIO_PILHA_PAGINAS; i++) {
            u32 fisico = pmm_alocar_pagina();
            if (!fisico) falha_usuario("sem memoria para a pilha");
            memset((void *)fisico, 0, TAMANHO_PAGINA);
            if (!vmm_mapear_usuario(fisico,
                                    USUARIO_PILHA_BASE +
                                    (u32)p * USUARIO_PILHA_PASSO +
                                    i * TAMANHO_PAGINA, VMM_ESCRITA))
                falha_usuario("falha ao mapear a pilha");
        }
    }
    pilhas_mapeadas = USUARIO_MAX_PROCESSOS;

    heap_iniciar();

    /* 3. cabecalho .inicio: magia, versao da ABI e pontos de entrada.
     * Imagens antigas (sem magia) continuam aceitas pela tabela de 2 u32. */
    const cabecalho_imagem_usuario_t *cabecalho =
        (const cabecalho_imagem_usuario_t *)USUARIO_CODIGO_BASE;
    u32 eip_shell;
    u32 eip_servidor;
    if (cabecalho->magia == MAILOS_IMAGEM_MAGIA) {
        if (cabecalho->versao != MAILOS_ABI_VERSAO)
            falha_usuario("imagem de usuario com ABI incompativel");
        eip_shell = cabecalho->entrada_shell;
        eip_servidor = cabecalho->entrada_servidor;
    } else {
        const u32 *entradas = (const u32 *)USUARIO_CODIGO_BASE;
        eip_shell = entradas[0];
        eip_servidor = entradas[1];
    }

    u32 limite = USUARIO_CODIGO_BASE + USUARIO_CODIGO_RESERVA;
    if (eip_shell < USUARIO_CODIGO_BASE || eip_shell >= limite)
        eip_shell = USUARIO_CODIGO_BASE;
    if (eip_servidor < USUARIO_CODIGO_BASE || eip_servidor >= limite)
        eip_servidor = eip_shell;             /* imagem antiga: so o shell */

    total_processos = eip_servidor != eip_shell ? 2 : 1;
    for (int i = 0; i < USUARIO_MAX_PROCESSOS; i++) ticks_processo[i] = 0;
    contexto_iniciar(&contextos[0], eip_shell,
                     USUARIO_PILHA_BASE + USUARIO_PILHA_PAGINAS * TAMANHO_PAGINA);
    if (total_processos > 1)
        contexto_iniciar(&contextos[1], eip_servidor,
                         USUARIO_PILHA_BASE + USUARIO_PILHA_PASSO +
                         USUARIO_PILHA_PAGINAS * TAMANHO_PAGINA);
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

/* O timer do nucleo acorda aqui a 100 Hz: o processo de usuario que esta em
 * execucao (o interrompido pela IRQ) ganha um tick de CPU. */
void usuario_tick(void)
{
    if (total_processos > 0 && processo_atual >= 0 &&
        processo_atual < total_processos)
        ticks_processo[processo_atual]++;
}

/* Visao dos processos de usuario para o Gerenciador de Tarefas. Cada
 * processo tem nome fixo; o que esta em execucao aparece EXECUTANDO e o
 * outro PRONTA (os dois se alternam de forma cooperativa). */
int usuario_listar_processos(info_tarefa_t *saida, int maximo)
{
    static const char *const nomes[USUARIO_MAX_PROCESSOS] = {
        "shell", "servidor-grafico"
    };
    int total = 0;

    if (!saida || maximo <= 0) return 0;
    for (int i = 0; i < total_processos && total < maximo; i++) {
        info_tarefa_t *info = &saida[total++];
        info->pid = MAILOS_PID_USUARIO_BASE + (u32)i;
        strncpy(info->nome, nomes[i], MAILOS_TAREFA_NOME_MAX - 1);
        info->nome[MAILOS_TAREFA_NOME_MAX - 1] = 0;
        info->estado = (unsigned int)(i == processo_atual
                                          ? MAILOS_TAREFA_EXECUTANDO
                                          : MAILOS_TAREFA_PRONTA);
        info->ticks = ticks_processo[i];
        info->prioridade = 1;
        info->ocioso = 0;
    }
    return total;
}
