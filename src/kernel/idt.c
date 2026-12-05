/* Mailos Beta v0.1 - tabela de descritores de interrupcao
 * PIC 8259 remapeado para 0x20..0x2F, excecoes da CPU 0..31,
 * chamada de sistema em 0x80.
 */
#include "idt.h"
#include "pic.h"
#include "gdt.h"
#include "io.h"
#include "console.h"
#include "printf.h"
#include "timer.h"
#include "teclado.h"
#include "mouse.h"
#include "serial.h"
#include "entrada.h"
#include "scheduler.h"

#define PIC1_COMANDO 0x20
#define PIC1_DADOS   0x21
#define PIC2_COMANDO 0xA0
#define PIC2_DADOS   0xA1

typedef struct {
    u16 deslocamento_baixo;
    u16 seletor;
    u8  zero;
    u8  tipo;
    u16 deslocamento_alto;
} __attribute__((packed)) porta_idt_t;

typedef struct {
    u16 limite;
    u32 base;
} __attribute__((packed)) registro_idt_t;

static porta_idt_t idt[256];
static registro_idt_t registro;

extern u32 isr_tabela[48];
extern void isr_chamada_sistema(void);

static const char *nomes_excecoes[32] = {
    "Divisao por zero", "Depuracao", "NMI", "Ponto de parada",
    "Estouro de overflow", "Limite (BOUND)", "Opcode invalido",
    "Dispositivo nao disponivel", "Falha dupla", "Coprocessador",
    "TSS invalido", "Segmento ausente", "Falha de pilha",
    "Falha de protecao geral", "Falha de pagina", "Reservado",
    "Erro de ponto flutuante", "Falha de alinhamento", "Verificacao de maquina",
    "Falha SIMD", "Falha de virtualizacao", "Falha de controle",
    "Reservado", "Reservado", "Reservado", "Reservado", "Reservado",
    "Reservado", "Reservado", "Reservado", "Reservado", "Reservado"
};

const char *excecao_nome(u32 vetor)
{
    return vetor < 32 ? nomes_excecoes[vetor] : "Interrupcao";
}

void idt_definir_porta(u8 vetor, u32 funcao, u16 seletor, u8 tipo)
{
    idt[vetor].deslocamento_baixo = (u16)(funcao & 0xFFFF);
    idt[vetor].seletor = seletor;
    idt[vetor].zero = 0;
    idt[vetor].tipo = tipo;
    idt[vetor].deslocamento_alto = (u16)((funcao >> 16) & 0xFFFF);
}

void idt_iniciar(void)
{
    for (int i = 0; i < 256; i++) {
        idt[i].deslocamento_baixo = 0;
        idt[i].seletor = 0;
        idt[i].zero = 0;
        idt[i].tipo = 0;
        idt[i].deslocamento_alto = 0;
    }
    for (u32 i = 0; i < 48; i++) {
        idt_definir_porta((u8)i, isr_tabela[i], SELETOR_CODIGO_NUCLEO, 0x8E);
    }
    idt_definir_porta(0x80, (u32)isr_chamada_sistema,
                      SELETOR_CODIGO_NUCLEO, 0xEE);
    registro.limite = sizeof(idt) - 1;
    registro.base = (u32)&idt;
    __asm__ volatile("lidt %0" : : "m"(registro));
}

static void pic_remapaer(void)
{
    u8 mascara1 = porta_ler_b(PIC1_DADOS);
    u8 mascara2 = porta_ler_b(PIC2_DADOS);

    porta_escrever_b(PIC1_COMANDO, 0x11);
    esperar_io();
    porta_escrever_b(PIC2_COMANDO, 0x11);
    esperar_io();
    porta_escrever_b(PIC1_DADOS, 0x20);
    esperar_io();
    porta_escrever_b(PIC2_DADOS, 0x28);
    esperar_io();
    porta_escrever_b(PIC1_DADOS, 0x04);
    esperar_io();
    porta_escrever_b(PIC2_DADOS, 0x02);
    esperar_io();
    porta_escrever_b(PIC1_DADOS, 0x01);
    esperar_io();
    porta_escrever_b(PIC2_DADOS, 0x01);
    esperar_io();

    VAZIO(mascara1);
    VAZIO(mascara2);
    /* habilita timer, teclado, cascata e serial */
    porta_escrever_b(PIC1_DADOS, 0xE8); /* 1110 1000: IRQ0,1,4 */
    porta_escrever_b(PIC2_DADOS, 0xFF);
}

void pic_mascarar(u8 irq)
{
    u16 porta = irq < 8 ? PIC1_DADOS : PIC2_DADOS;
    u8 bit = (u8)(irq < 8 ? irq : irq - 8);
    u8 valor = porta_ler_b(porta);
    porta_escrever_b(porta, (u8)(valor | (1u << bit)));
}

void pic_desmascarar(u8 irq)
{
    u16 porta = irq < 8 ? PIC1_DADOS : PIC2_DADOS;
    u8 bit = (u8)(irq < 8 ? irq : irq - 8);
    u8 valor = porta_ler_b(porta);
    porta_escrever_b(porta, (u8)(valor & ~(1u << bit)));
}

static void enviar_eoi(u32 irq)
{
    if (irq >= 8) porta_escrever_b(PIC2_COMANDO, 0x20);
    porta_escrever_b(PIC1_COMANDO, 0x20);
}

static void tratar_irq(u32 irq, registros_t *r)
{
    switch (irq) {
        case 0:
            timer_interrupcao();
            enviar_eoi(0);
            scheduler_preemptir();
            break;
        case 1:
            teclado_interrupcao();
            enviar_eoi(1);
            break;
        case 3:
            serial_interrupcao();
            enviar_eoi(3);
            break;
        case 4:
            serial_interrupcao();
            enviar_eoi(4);
            break;
        case 7:
            enviar_eoi(7);
            break;
        case 12:
            mouse_interrupcao();
            enviar_eoi(12);
            break;
        case 15:
            enviar_eoi(15);
            break;
        default:
            enviar_eoi(irq);
            break;
    }
    VAZIO(r);
}

static void pausar_com_erro(registros_t *r, const char *mensagem)
{
    interrupcoes_desabilitar();
    console_cor(COR_ERRO);
    console_printf("\n*** %s ***\n", mensagem);
    console_printf("vetor=%u erro=%p eip=%p cs=%p eflags=%p\n",
                   r->vetor, r->erro, r->eip, r->cs, r->eflags);
    console_printf("eax=%p ebx=%p ecx=%p edx=%p\n", r->eax, r->ebx, r->ecx, r->edx);
    console_printf("esi=%p edi=%p ebp=%p esp=%p\n", r->esi, r->edi, r->ebp, r->esp_ignorado);
    if (r->vetor == 14) console_printf("Endereco da falha (CR2)=%p\n", ler_cr2());
    console_cor(COR_PADRAO);
    parar_cpu();
    for (;;) { }
}

void tratar_interrupcao(registros_t *r)
{
    if (r->vetor < 32) {
        if (r->vetor == 14) {
            u32 cr2 = ler_cr2();
            console_printf("\n[excecao] Falha de pagina em %p (eip=%p)\n",
                           cr2, r->eip);
            pausar_com_erro(r, "Falha de pagina nao tratada");
        }
        pausar_com_erro(r, excecao_nome(r->vetor));
    } else if (r->vetor >= 32 && r->vetor < 48) {
        tratar_irq(r->vetor - 32, r);
    } else if (r->vetor == 0x80) {
        extern void syscall_despachar(registros_t *r);
        syscall_despachar(r);
    } else {
        console_printf("Interrupcao inesperada %u\n", r->vetor);
    }
}

void interrupcoes_iniciar(void)
{
    pic_remapaer();
    serial_habilitar_interrupcao();
    timer_iniciar();
    teclado_iniciar();
    mouse_iniciar();
    interrupcoes_habilitar();
}
