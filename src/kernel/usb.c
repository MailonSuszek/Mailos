/* Mailos Beta v0.1 - controladoras USB
 * Detecta e inicializa controladoras UHCI (USB 1.1), OHCI (USB 1.1),
 * EHCI (USB 2.0) e xHCI (USB 3.x), listando as portas conectadas.
 * O teclado e o mouse PS/2 continuam sendo a entrada principal desta versao;
 * a enumeracao de dispositivos USB fica preparada para a proxima construcao.
 */
#include "usb.h"
#include "pci.h"
#include "pmm.h"
#include "vmm.h"
#include "io.h"
#include "string.h"
#include "console.h"
#include "printf.h"
#include "timer.h"
#include "registro.h"

#define USB_MAX_CONTROLADORAS 4

typedef struct {
    u8 barramento;
    u8 slot;
    u8 funcao;
    u8 tipo;            /* 0=UHCI, 1=OHCI, 2=EHCI, 3=xHCI */
    u16 fornecedor;
    u16 dispositivo;
    u32 io_base;
    volatile u8 *mmio;
    u32 portas;
    u32 conectados;
    u32 revisao;
    u8 *memoria_auxiliar;
} controladora_usb_t;

static controladora_usb_t controladoras[USB_MAX_CONTROLADORAS];
static u32 total_controladoras;
static u32 total_conectados;

static const char *nome_tipo(u8 tipo)
{
    switch (tipo) {
        case 0: return "UHCI (USB 1.1)";
        case 1: return "OHCI (USB 1.1)";
        case 2: return "EHCI (USB 2.0)";
        case 3: return "xHCI (USB 3.x)";
        default: return "desconhecida";
    }
}

static void esperar_milissegundos(u32 ms)
{
    u32 alvo = timer_ticks() + (ms / 10) + 1;
    while (timer_ticks() < alvo) {
        __asm__ volatile("pause");
    }
}

static u32 mmio_ler(volatile u8 *base, u32 deslocamento)
{
    return *(volatile u32 *)(base + deslocamento);
}

static void mmio_escrever(volatile u8 *base, u32 deslocamento, u32 valor)
{
    *(volatile u32 *)(base + deslocamento) = valor;
}

/* ------------------------------------------------------------------ */
/* UHCI                                                               */
/* ------------------------------------------------------------------ */

static void uhci_iniciar(controladora_usb_t *c)
{
    u16 base = (u16)c->io_base;
    /* reinicia a controladora */
    porta_escrever_w(base + 0x00, 0x0002);
    for (u32 i = 0; i < 100000; i++) {
        if (!(porta_ler_w(base + 0x00) & 0x0002)) break;
    }
    porta_escrever_w(base + 0x04, 0x0000); /* desabilita interrupcoes */

    u8 *lista = (u8 *)pmm_alocar_pagina();
    if (lista) {
        memset(lista, 0, TAMANHO_PAGINA);
        for (u32 i = 0; i < 1024; i++) *(u32 *)(lista + i * 4) = 1; /* termina */
        porta_escrever_l(base + 0x08, (u32)lista);
        c->memoria_auxiliar = lista;
    }
    porta_escrever_w(base + 0x0C, 0x0040); /* SOFMOD */
    porta_escrever_w(base + 0x00, 0x0001); /* Run/Stop */
    porta_escrever_w(base + 0x06, 0x0000); /* FRNUM */

    c->portas = 2;
    c->conectados = 0;
    for (u32 p = 0; p < 2; p++) {
        u16 reg = (u16)(0x10 + p * 2);
        u16 estado = porta_ler_w(base + reg);
        if (!(estado & 0x0001)) continue; /* sem dispositivo */
        /* limpa bits de mudanca */
        porta_escrever_w(base + reg, (u16)(estado & 0x000E));
        esperar_milissegundos(20);
        estado = porta_ler_w(base + reg);
        if (!(estado & 0x0004)) {
            /* reinicia a porta e tenta habilitar */
            porta_escrever_w(base + reg, (u16)(estado | 0x0200));
            esperar_milissegundos(60);
            porta_escrever_w(base + reg, (u16)(estado & ~0x0200));
            esperar_milissegundos(20);
            porta_escrever_w(base + reg, 0x0004);
            esperar_milissegundos(30);
            estado = porta_ler_w(base + reg);
        }
        if (estado & 0x0004) c->conectados++;
        else if (estado & 0x0001) c->conectados++; /* presente, ainda nao habilitado */
    }
}

/* ------------------------------------------------------------------ */
/* OHCI                                                               */
/* ------------------------------------------------------------------ */

static void ohci_iniciar(controladora_usb_t *c)
{
    volatile u8 *b = c->mmio;
    u32 revisao = mmio_ler(b, 0x00);
    c->revisao = revisao & 0xFF;

    u8 *hcca = (u8 *)pmm_alocar_pagina();
    if (hcca) {
        memset(hcca, 0, TAMANHO_PAGINA);
        c->memoria_auxiliar = hcca;
        mmio_escrever(b, 0x18, (u32)hcca);
    }
    mmio_escrever(b, 0x0C, 0xFFFFFFFFu); /* limpa status */
    mmio_escrever(b, 0x10, 0x00000000u); /* desabilita interrupcoes */
    mmio_escrever(b, 0x34, 0x2EDFu);     /* HcFmInterval */
    mmio_escrever(b, 0x40, 0x2A2Fu);     /* HcPeriodicStart */
    u32 controle = mmio_ler(b, 0x04);
    controle &= ~0x000000C0u;             /* HCFS */
    controle |= 0x00000080u;              /* operational */
    controle &= ~0x00000004u;             /* periodic list disable */
    mmio_escrever(b, 0x04, controle);

    u32 descritor_a = mmio_ler(b, 0x48);
    c->portas = descritor_a & 0x7F;
    if (c->portas > 15) c->portas = 15;
    c->conectados = 0;
    for (u32 p = 0; p < c->portas; p++) {
        u32 estado = mmio_ler(b, 0x54 + p * 4);
        if (estado & 0x00000001u) c->conectados++;
    }
}

/* ------------------------------------------------------------------ */
/* EHCI                                                               */
/* ------------------------------------------------------------------ */

static void ehci_iniciar(controladora_usb_t *c)
{
    volatile u8 *b = c->mmio;
    u8 caplength = b[0];
    volatile u8 *op = b + caplength;
    u32 hcsparams = mmio_ler(b, 0x04);
    c->portas = hcsparams & 0x0F;
    if (c->portas > 15) c->portas = 15;

    /* para a controladora */
    u32 cmd = mmio_ler(op, 0x00);
    mmio_escrever(op, 0x00, cmd & ~0x00000001u);
    for (u32 i = 0; i < 100000; i++) {
        if (mmio_ler(op, 0x04) & 0x00001000u) break;
    }
    /* reinicia */
    mmio_escrever(op, 0x00, 0x00000002u);
    for (u32 i = 0; i < 100000; i++) {
        if (!(mmio_ler(op, 0x00) & 0x00000002u)) break;
    }
    u8 *lista = (u8 *)pmm_alocar_pagina();
    if (lista) {
        memset(lista, 0, TAMANHO_PAGINA);
        c->memoria_auxiliar = lista;
        mmio_escrever(op, 0x18, (u32)lista); /* ASYNCLISTADDR */
    }
    mmio_escrever(op, 0x08, 0x00000000u); /* interrupcoes desligadas */
    mmio_escrever(op, 0x40, 0x00000001u); /* CONFIGFLAG: todas as portas no EHCI */
    mmio_escrever(op, 0x00, 0x00000001u); /* Run */

    c->conectados = 0;
    for (u32 p = 0; p < c->portas; p++) {
        u32 estado = mmio_ler(op, 0x44 + p * 4);
        if (estado & 0x00000001u) c->conectados++;
    }
}

/* ------------------------------------------------------------------ */
/* xHCI                                                               */
/* ------------------------------------------------------------------ */

static void xhci_iniciar(controladora_usb_t *c)
{
    volatile u8 *b = c->mmio;
    u8 caplength = b[0];
    volatile u8 *op = b + caplength;
    u32 hcsparams1 = mmio_ler(b, 0x04);
    c->portas = (hcsparams1 >> 24) & 0xFF;
    if (c->portas > 15) c->portas = 15;

    /* para e reinicia */
    u32 cmd = mmio_ler(op, 0x00);
    mmio_escrever(op, 0x00, cmd & ~0x00000001u);
    esperar_milissegundos(20);
    mmio_escrever(op, 0x00, cmd | 0x00000002u);
    for (u32 i = 0; i < 100000; i++) {
        if (!(mmio_ler(op, 0x00) & 0x00000002u)) break;
    }
    esperar_milissegundos(20);

    /* DCBAA e anel de comandos precisam estar validos antes de RUN */
    u8 *dcbaa = (u8 *)pmm_alocar_pagina();
    if (dcbaa) {
        memset(dcbaa, 0, TAMANHO_PAGINA);
        c->memoria_auxiliar = dcbaa;
        mmio_escrever(op, 0x30, (u32)dcbaa);
        mmio_escrever(op, 0x34, 0);
    }
    u8 *anel = (u8 *)pmm_alocar_pagina();
    if (anel) {
        memset(anel, 0, TAMANHO_PAGINA);
        *(u32 *)anel = 1; /* Link TRB com ciclo inicial */
        mmio_escrever(op, 0x18, (u32)anel | 1u);
        mmio_escrever(op, 0x1C, 0);
    }

    for (u32 i = 0; i < 100000; i++) {
        if (!(mmio_ler(op, 0x04) & 0x00000800u)) break; /* CNR */
    }

    u32 max_slots = hcsparams1 & 0xFF;
    if (max_slots == 0) max_slots = 1;
    mmio_escrever(op, 0x38, max_slots); /* CONFIG */
    mmio_escrever(op, 0x00, cmd | 0x00000001u); /* Run */
    esperar_milissegundos(20);

    c->conectados = 0;
    for (u32 p = 1; p <= c->portas; p++) {
        u32 estado = mmio_ler(op, 0x400 + (p - 1) * 0x10);
        if (estado & 0x00000001u) c->conectados++;
    }
}

void usb_iniciar(void)
{
    total_controladoras = 0;
    total_conectados = 0;
    memset(controladoras, 0, sizeof(controladoras));

    for (u32 i = 0; i < pci_total() && total_controladoras < USB_MAX_CONTROLADORAS; i++) {
        const dispositivo_pci_t *pci = pci_obter(i);
        if (!pci || pci->classe != 0x0C || pci->subclasse != 0x03) continue;
        controladora_usb_t *c = &controladoras[total_controladoras];
        c->barramento = pci->barramento;
        c->slot = pci->slot;
        c->funcao = pci->funcao;
        c->fornecedor = pci->fornecedor;
        c->dispositivo = pci->dispositivo;
        switch (pci->interface) {
            case 0x30: c->tipo = 3; break; /* xHCI */
            case 0x20: c->tipo = 2; break; /* EHCI */
            case 0x10: c->tipo = 1; break; /* OHCI */
            default:   c->tipo = 0; break; /* UHCI */
        }

        pci_habilitar_barramento(pci->barramento, pci->slot, pci->funcao);
        if (c->tipo == 0) {
            c->io_base = pci->bar[4] & 0xFFFFFFE0u;
            if (!c->io_base) continue;
            uhci_iniciar(c);
        } else {
            u32 bar = pci->bar[0] & 0xFFFFFFF0u;
            if (!bar) continue;
            vmm_mapear_faixa(bar, bar, 0x10000, VMM_PRESENTE | VMM_ESCRITA | VMM_PCD);
            c->mmio = (volatile u8 *)bar;
            if (c->tipo == 1) ohci_iniciar(c);
            else if (c->tipo == 2) ehci_iniciar(c);
            else xhci_iniciar(c);
        }
        total_conectados += c->conectados;
        total_controladoras++;
    }

    if (total_controladoras) {
        registro_escrever(LOG_INFO, "USB: %u controladora(s), %u porta(s) com dispositivo",
                          total_controladoras, total_conectados);
    }
}

int usb_presente(void) { return total_controladoras > 0; }
u32 usb_controladoras(void) { return total_controladoras; }
u32 usb_dispositivos(void) { return total_conectados; }

void usb_listar(void)
{
    if (!total_controladoras) {
        console_printf("USB: nenhuma controladora encontrada\n");
        return;
    }
    console_printf("USB: %u controladora(s), %u dispositivo(s) conectado(s)\n",
                   total_controladoras, total_conectados);
    for (u32 i = 0; i < total_controladoras; i++) {
        controladora_usb_t *c = &controladoras[i];
        console_printf("  %s  PCI %02x:%02x.%u  %04x:%04x  portas=%u conectados=%u\n",
                       nome_tipo(c->tipo), c->barramento, c->slot, c->funcao,
                       c->fornecedor, c->dispositivo, c->portas, c->conectados);
        if (c->tipo == 1 && c->revisao)
            console_printf("         revisao OHCI %u.%u\n", c->revisao >> 4, c->revisao & 0xF);
    }
}
