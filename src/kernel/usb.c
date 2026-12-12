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
#include "eventos.h"
#include "mouse.h"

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
    u8 teste;          /* resultado das tentativas de enumeracao (diagnostico) */
    u32 legsup;        /* USBLEGSUP depois do handshake (diagnostico) */
    u8 *memoria_auxiliar;
} controladora_usb_t;

static controladora_usb_t controladoras[USB_MAX_CONTROLADORAS];
static u32 total_controladoras;
static u32 total_conectados;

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

/* Transfer Descriptor e Queue Head do UHCI (16 e 8 bytes). */
typedef struct {
    volatile u32 link;
    volatile u32 cs;
    volatile u32 token;
    volatile u32 buffer;
} uhci_td_t;

typedef struct {
    volatile u32 head;
    volatile u32 element;
} uhci_qh_t;

#define UHCI_TD_TERMINATE (1u << 0)
#define UHCI_QH_PTR       (1u << 1)
#define UHCI_TD_DEPTH     (1u << 2)

#define UHCI_CS_ACTLEN    0x000007FFu
#define UHCI_CS_BITSTUFF  (1u << 17)
#define UHCI_CS_CRC       (1u << 18)
#define UHCI_CS_NAK       (1u << 19)
#define UHCI_CS_BABBLE    (1u << 20)
#define UHCI_CS_DATABUF   (1u << 21)
#define UHCI_CS_STALLED   (1u << 22)
#define UHCI_CS_ACTIVE    (1u << 23)
#define UHCI_CS_LOW_SPEED (1u << 26)

#define UHCI_PID_IN       0x69
#define UHCI_PID_OUT      0xE1
#define UHCI_PID_SETUP    0x2D

#define UHCI_TD_CONTROLE  16     /* TDs 0..15: transferencias de controle */
#define UHCI_TD_INTR      16     /* TD 16: endpoint de interrupcao do mouse */

/* pedido USB (SETUP, 8 bytes) */
typedef struct {
    u8 tipo;
    u8 pedido;
    u16 valor;
    u16 indice;
    u16 tamanho;
} usb_pedido_t;

static uhci_qh_t *uhci_qh_controle;
static uhci_qh_t *uhci_qh_interrupcao;
static uhci_td_t *uhci_tds;
static u32 uhci_td_proximo;

static int uhci_mouse_ativo;
static int uhci_mouse_baixa;      /* dispositivo low speed */
static u8 uhci_mouse_endereco;
static u8 uhci_mouse_endpoint;
static u8 uhci_mouse_maximo;      /* bytes por relatorio */
static u8 uhci_mouse_toggle;
static u8 uhci_relatorio[8];

/* Monta os QHs e os TDs numa pagina e liga a lista de quadros a eles.
 * QH de controle e de interrupcao ficam numa cadeia unica: a lista aponta
 * para o primeiro e ele para o segundo. */
static void uhci_estruturas_iniciar(u8 *lista)
{
    u8 *pagina = (u8 *)pmm_alocar_pagina();
    if (!pagina) return;
    memset(pagina, 0, TAMANHO_PAGINA);
    uhci_qh_controle = (uhci_qh_t *)pagina;
    uhci_qh_interrupcao = (uhci_qh_t *)(pagina + 16);
    uhci_tds = (uhci_td_t *)(pagina + 32);
    uhci_qh_controle->head = (u32)uhci_qh_interrupcao | UHCI_QH_PTR;
    uhci_qh_interrupcao->head = UHCI_TD_TERMINATE;
    uhci_qh_controle->element = UHCI_TD_TERMINATE;
    uhci_qh_interrupcao->element = UHCI_TD_TERMINATE;
    for (u32 i = 0; i < 1024; i++)
        *(u32 *)(lista + i * 4) = (u32)uhci_qh_controle | UHCI_QH_PTR;
}

static uhci_td_t *uhci_td_novo(void)
{
    if (uhci_td_proximo >= UHCI_TD_CONTROLE) uhci_td_proximo = 0;
    return &uhci_tds[uhci_td_proximo++];
}

/* Preenche um TD e o encadeia no anterior. tamanho = bytes (max 0x800). */
static void uhci_td_iniciar(uhci_td_t *td, uhci_td_t *anterior, int baixa,
                            u8 endereco, u8 endpoint, u8 toggle, u8 pid,
                            u16 tamanho, const void *dados)
{
    u16 maximo = (u16)(((u32)tamanho - 1) & 0x7FF);
    if (anterior) anterior->link = (u32)td | UHCI_TD_DEPTH;
    td->link = UHCI_TD_TERMINATE;
    td->cs = (3u << 27) | UHCI_CS_ACTIVE;
    if (baixa) td->cs |= UHCI_CS_LOW_SPEED;
    td->token = ((u32)maximo << 21) | ((u32)toggle << 19) |
                ((u32)(endpoint & 0xF) << 15) |
                ((u32)(endereco & 0x7F) << 8) | pid;
    td->buffer = (u32)dados;
}

/* Transferencia de controle sincrona: SETUP + dados + STATUS.
 * Retorno: 1 ok, 0 erro. */
static int uhci_controle(controladora_usb_t *c, u8 endereco, u8 maximo,
                         int baixa, usb_pedido_t *pedido, void *dados)
{
    uhci_td_t *primeiro;
    uhci_td_t *anterior;
    uhci_td_t *td;
    uhci_td_t *status;
    u8 pid_dado = (pedido->tipo & 0x80) ? UHCI_PID_IN : UHCI_PID_OUT;
    u8 toggle = 1;
    u32 restante = pedido->tamanho;
    u8 *destino = (u8 *)dados;
    u32 espera;

    (void)c;
    if (!uhci_tds || !uhci_qh_controle) return 0;
    if (maximo < 8) maximo = 8;
    uhci_td_proximo = 0;
    primeiro = uhci_td_novo();
    uhci_td_iniciar(primeiro, 0, baixa, endereco, 0, 0, UHCI_PID_SETUP,
                    (u16)sizeof(*pedido), pedido);
    anterior = primeiro;
    while (restante) {
        u16 parte = (u16)(restante > maximo ? maximo : restante);
        td = uhci_td_novo();
        uhci_td_iniciar(td, anterior, baixa, endereco, 0, toggle, pid_dado,
                        parte, destino);
        toggle ^= 1;
        destino += parte;
        restante -= parte;
        anterior = td;
    }
    status = uhci_td_novo();
    uhci_td_iniciar(status, anterior, baixa, endereco, 0, 1,
                    (pedido->tipo & 0x80) ? UHCI_PID_OUT : UHCI_PID_IN, 0, 0);

    uhci_qh_controle->element = (u32)primeiro;
    espera = timer_ticks() + TIMER_FREQUENCIA;   /* ate 1 segundo */
    while ((s32)(timer_ticks() - espera) < 0) {
        if (!(status->cs & UHCI_CS_ACTIVE)) break;
        __asm__ volatile("pause");
    }
    uhci_qh_controle->element = UHCI_TD_TERMINATE;
    return !(status->cs & UHCI_CS_ACTIVE) &&
           !(status->cs & (UHCI_CS_STALLED | UHCI_CS_CRC | UHCI_CS_DATABUF |
                           UHCI_CS_BABBLE | UHCI_CS_BITSTUFF));
}

/* Re-arma o TD do endpoint de interrupcao (o controlador o executa no
 * proximo quadro em que a fila for processada). */
static void uhci_mouse_armar(void)
{
    uhci_td_t *td = &uhci_tds[UHCI_TD_INTR];
    uhci_td_iniciar(td, 0, uhci_mouse_baixa, uhci_mouse_endereco,
                    uhci_mouse_endpoint, uhci_mouse_toggle, UHCI_PID_IN,
                    uhci_mouse_maximo, uhci_relatorio);
    uhci_qh_interrupcao->element = (u32)td;
}

/* Procura na configuracao a interface HID boot mouse e o endpoint IN.
 * Retorno: 1 achou (interface/endpoint/maximo preenchidos). */
static int usb_hid_mouse_achar(const u8 *cfg, u16 total, u8 *interface,
                               u8 *endpoint, u8 *maximo)
{
    int achou_interface = 0;
    for (u16 pos = 0; pos + 2 <= total; ) {
        u8 tamanho = cfg[pos];
        u8 tipo = cfg[pos + 1];
        if (!tamanho) break;
        if (tipo == 4 && tamanho >= 9 && pos + 9 <= total) {
            achou_interface = cfg[pos + 5] == 3 &&   /* HID */
                              cfg[pos + 6] == 1 &&   /* boot */
                              cfg[pos + 7] == 2;     /* mouse */
            if (achou_interface) *interface = cfg[pos + 2];
        } else if (tipo == 5 && tamanho >= 7 && pos + 7 <= total &&
                   achou_interface && (cfg[pos + 2] & 0x80) &&
                   (cfg[pos + 3] & 0x03) == 3) {
            *endpoint = cfg[pos + 2] & 0x0F;
            *maximo = cfg[pos + 4];
            if (*maximo > 8) *maximo = 8;
            return 1;
        }
        pos += tamanho;
    }
    return 0;
}

/* Configura a interface HID do mouse (boot protocol) achada na
 * configuracao do dispositivo. Retorno: 1 ok. */
static int uhci_mouse_configurar(controladora_usb_t *c, int baixa, u8 max0)
{
    usb_pedido_t pedido;
    u8 cfg[64];
    u16 total;
    u8 valor_config;
    u8 interface_mouse = 0;
    u8 endpoint = 0;
    u8 maximo = 3;

    pedido.tipo = 0x80;
    pedido.pedido = 6;               /* GET_DESCRIPTOR */
    pedido.valor = 0x0200;           /* configuracao */
    pedido.indice = 0;
    pedido.tamanho = 9;
    if (!uhci_controle(c, 1, max0, baixa, &pedido, cfg)) return 0;
    total = (u16)(cfg[2] | ((u16)cfg[3] << 8));
    if (total > sizeof(cfg)) total = sizeof(cfg);
    if (total < 9) return 0;
    pedido.tamanho = total;
    if (!uhci_controle(c, 1, max0, baixa, &pedido, cfg)) return 0;
    valor_config = cfg[5];

    if (!usb_hid_mouse_achar(cfg, total, &interface_mouse, &endpoint, &maximo))
        return 0;

    /* SET_CONFIGURATION */
    pedido.tipo = 0;
    pedido.pedido = 9;
    pedido.valor = valor_config;
    pedido.indice = 0;
    pedido.tamanho = 0;
    if (!uhci_controle(c, 1, max0, baixa, &pedido, 0)) return 0;

    /* HID SET_PROTOCOL (boot) e SET_IDLE */
    pedido.tipo = 0x21;
    pedido.pedido = 0x0B;
    pedido.valor = 0;
    pedido.indice = interface_mouse;
    pedido.tamanho = 0;
    uhci_controle(c, 1, max0, baixa, &pedido, 0);
    pedido.pedido = 0x0A;
    uhci_controle(c, 1, max0, baixa, &pedido, 0);

    uhci_mouse_endereco = 1;
    uhci_mouse_endpoint = endpoint;
    uhci_mouse_maximo = maximo;
    uhci_mouse_baixa = baixa;
    uhci_mouse_toggle = 0;
    uhci_mouse_ativo = 1;
    uhci_mouse_armar();
    return 1;
}

/* Reinicia cada porta UHCI e tenta enumerar um mouse HID. */
static void uhci_procurar_mouse(controladora_usb_t *c)
{
    u16 base = (u16)c->io_base;
    for (u32 p = 0; p < 2 && !uhci_mouse_ativo; p++) {
        u16 reg = (u16)(0x10 + p * 2);
        u16 estado = porta_ler_w(base + reg);
        u8 descritor[18];
        usb_pedido_t pedido;
        u8 max0 = 8;
        int baixa;

        if (!(estado & 0x0001)) continue;   /* sem dispositivo */
        porta_escrever_w(base + reg, (u16)((estado & 0x000E) | 0x0200));
        esperar_milissegundos(50);
        porta_escrever_w(base + reg, 0x000E);
        esperar_milissegundos(20);
        estado = porta_ler_w(base + reg);
        if (!(estado & 0x0004)) {
            porta_escrever_w(base + reg, (u16)(estado | 0x0004));
            esperar_milissegundos(30);
            estado = porta_ler_w(base + reg);
            if (!(estado & 0x0004)) continue;
        }
        baixa = (estado & 0x0100) != 0;

        memset(descritor, 0, sizeof(descritor));
        pedido.tipo = 0x80;
        pedido.pedido = 6;             /* GET_DESCRIPTOR (dispositivo) */
        pedido.valor = 0x0100;
        pedido.indice = 0;
        pedido.tamanho = 8;
        if (!uhci_controle(c, 0, 8, baixa, &pedido, descritor)) continue;
        if (descritor[7] >= 8) max0 = descritor[7];
        pedido.tamanho = 18;
        if (!uhci_controle(c, 0, max0, baixa, &pedido, descritor)) continue;

        /* SET_ADDRESS(1) */
        pedido.tipo = 0;
        pedido.pedido = 5;
        pedido.valor = 1;
        pedido.indice = 0;
        pedido.tamanho = 0;
        if (!uhci_controle(c, 0, max0, baixa, &pedido, 0)) continue;
        esperar_milissegundos(10);

        if (uhci_mouse_configurar(c, baixa, max0)) {
            registro_escrever(LOG_INFO,
                              "USB: mouse HID na UHCI (porta %u)", p + 1);
        }
    }
}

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
        uhci_estruturas_iniciar(lista);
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

/* qTD (32 bytes) e Queue Head (48 bytes) do EHCI. */
/* O EHCI de 64 bits le os campos ALTOS dos ponteiros de buffer depois dos
 * baixos (a ordem das estruturas e fixa pela especificacao, mesmo quando o
 * software usa enderecos de 32 bits): eles precisam existir e valer 0. */
typedef struct {
    volatile u32 link;
    volatile u32 alt;
    volatile u32 token;
    volatile u32 buffer[5];
    volatile u32 buffer_alto[5];   /* sempre 0: enderecos de 32 bits */
    volatile u32 reservado[3];     /* 64 bytes no total: alinhamento 32 */
} ehci_td_t;

typedef struct {
    volatile u32 qhlp;      /* horizontal: proximo QH */
    volatile u32 ch;        /* caracteristicas do endpoint */
    volatile u32 caps;      /* capacidades do endpoint */
    volatile u32 cur;       /* qTD atual */
    volatile u32 next;      /* overlay: proximo qTD */
    volatile u32 alt;
    volatile u32 token;
    volatile u32 buffer[5];
    volatile u32 buffer_alto[5];
} ehci_qh_t;

#define EHCI_PTR_TERMINATE (1u << 0)
#define EHCI_PTR_QH        (1u << 1)

#define EHCI_TOK_MMF       (1u << 2)
#define EHCI_TOK_XACT      (1u << 3)
#define EHCI_TOK_BABBLE    (1u << 4)
#define EHCI_TOK_DATABUF   (1u << 5)
#define EHCI_TOK_HALTED    (1u << 6)
#define EHCI_TOK_ACTIVE    (1u << 7)

#define EHCI_CMD_RS        (1u << 0)
#define EHCI_CMD_PSE       (1u << 4)
#define EHCI_CMD_ASE       (1u << 5)
#define EHCI_CMD_ITC       (8u << 16)

#define EHCI_PORT_CONNECTION        (1u << 0)
#define EHCI_PORT_CONNECTION_CHANGE (1u << 1)
#define EHCI_PORT_ENABLE            (1u << 2)
#define EHCI_PORT_ENABLE_CHANGE     (1u << 3)
#define EHCI_PORT_OVER_CURRENT_CHG  (1u << 5)
#define EHCI_PORT_RESET             (1u << 8)
#define EHCI_PORT_POWER             (1u << 12)
#define EHCI_PORT_OWNER             (1u << 13)
#define EHCI_PORT_RWC  (EHCI_PORT_CONNECTION_CHANGE | EHCI_PORT_ENABLE_CHANGE | \
                        EHCI_PORT_OVER_CURRENT_CHG)

#define EHCI_TD_CONTROLE 16
#define EHCI_TD_INTR     16

static volatile u32 *ehci_op;
static ehci_qh_t *ehci_qh_async;
static ehci_qh_t *ehci_qh_periodico;
static ehci_qh_t *ehci_qh_controle;
static ehci_qh_t *ehci_qh_mouse;
static ehci_td_t *ehci_tds;
static u32 ehci_td_proximo;
static int ehci_mouse_ativo;
static u8 ehci_mouse_endpoint;
static u8 ehci_mouse_maximo;
static u8 ehci_mouse_toggle;
static u8 ehci_relatorio[8];

/* diagnostico mostrado no resumo: o que foi achado em cada dispositivo
 * enumerado (hub? mouse HID?) e o fabricante/produto */
typedef struct {
    u8 endereco;
    u8 classe_hub;
    u8 classe_mouse;
    u16 vendor;
    u16 produto;
} ehci_diag_t;

static ehci_diag_t ehci_diag[4];
static u32 ehci_diag_total;
static u8 ehci_hub_etapa;      /* ate onde o gerenciamento do hub chegou */
static u32 ehci_ultimo_token;   /* token do QH na ultima falha de controle */
static u32 ehci_ultimo_sts;     /* USBSTS no fim da ultima falha */
static u32 ehci_ultimo_setup;   /* token do TD de SETUP na ultima falha */

static void ehci_port_set(volatile u32 *reg, u32 bits)
{
    u32 valor = *reg;
    valor |= bits;
    valor &= ~EHCI_PORT_RWC;
    *reg = valor;
}

static void ehci_port_limpar(volatile u32 *reg, u32 bits)
{
    u32 valor = *reg;
    valor &= ~EHCI_PORT_RWC;
    valor &= ~bits;
    valor |= EHCI_PORT_RWC & bits;
    *reg = valor;
}

static void ehci_estruturas_iniciar(u32 *lista)
{
    u8 *pagina = (u8 *)pmm_alocar_pagina();
    if (!pagina) return;
    memset(pagina, 0, TAMANHO_PAGINA);
    ehci_qh_async = (ehci_qh_t *)pagina;
    ehci_qh_periodico = (ehci_qh_t *)(pagina + 128);
    ehci_qh_controle = (ehci_qh_t *)(pagina + 256);
    ehci_qh_mouse = (ehci_qh_t *)(pagina + 384);
    ehci_tds = (ehci_td_t *)(pagina + 512);

    /* assincrona: lista circular com o proprio sentinela (cabeca) */
    ehci_qh_async->qhlp = (u32)ehci_qh_async | EHCI_PTR_QH;
    ehci_qh_async->ch = 1u << 15;
    ehci_qh_async->next = EHCI_PTR_TERMINATE;
    ehci_qh_async->alt = EHCI_PTR_TERMINATE;

    /* periodica: sentinela e o QH do mouse logo antes */
    ehci_qh_periodico->qhlp = (u32)ehci_qh_mouse | EHCI_PTR_QH;
    ehci_qh_periodico->next = EHCI_PTR_TERMINATE;
    ehci_qh_periodico->alt = EHCI_PTR_TERMINATE;
    ehci_qh_mouse->qhlp = EHCI_PTR_TERMINATE;
    ehci_qh_mouse->next = EHCI_PTR_TERMINATE;
    ehci_qh_mouse->alt = EHCI_PTR_TERMINATE;
    for (u32 i = 0; i < 1024; i++)
        lista[i] = (u32)ehci_qh_periodico | EHCI_PTR_QH;
}

static ehci_td_t *ehci_td_novo(void)
{
    if (ehci_td_proximo >= EHCI_TD_CONTROLE) ehci_td_proximo = 0;
    return &ehci_tds[ehci_td_proximo++];
}

/* Preenche um qTD e o encadeia no anterior. pid: 0=OUT, 1=IN, 2=SETUP. */
static void ehci_td_iniciar(ehci_td_t *td, ehci_td_t *anterior, u8 toggle,
                            u8 pid, u16 tamanho, const void *dados)
{
    u32 p = (u32)dados;
    u32 pagina;
    if (anterior) anterior->link = (u32)td;
    td->link = EHCI_PTR_TERMINATE;
    td->alt = EHCI_PTR_TERMINATE;
    td->token = ((u32)toggle << 31) | ((u32)tamanho << 16) |
                (3u << 10) | ((u32)pid << 8) | EHCI_TOK_ACTIVE;
    td->buffer[0] = p;
    pagina = p & ~0xFFFu;
    for (int i = 1; i < 5; i++) {
        pagina += 0x1000;
        td->buffer[i] = pagina;
    }
    for (int i = 0; i < 5; i++) td->buffer_alto[i] = 0;
}

/* Alvo de uma transferencia EHCI: endereco, max packet do endpoint 0,
 * velocidade (0=high, 1=full, 2=low) e, atras de um hub, o endereco dele e
 * a porta (necessario para as transacoes split). */
typedef struct {
    u8 endereco;
    u8 maximo;
    u8 velocidade; /* EPS do EHCI: 0=full, 1=low, 2=high */
    u8 hub;
    u8 porta;
    u8 split;      /* 1 = usar campos de split mesmo com hub na porta raiz */
} ehci_alvo_t;

/* Transferencia de controle sincrona pelo EHCI. */
static int ehci_controle(controladora_usb_t *c, const ehci_alvo_t *alvo,
                         usb_pedido_t *pedido, void *dados)
{
    ehci_td_t *primeiro;
    ehci_td_t *anterior;
    ehci_td_t *td;
    ehci_td_t *status;
    ehci_qh_t *qh = ehci_qh_controle;
    u8 pid_dado = (pedido->tipo & 0x80) ? 1 : 0;
    u8 toggle = 1;
    u32 restante = pedido->tamanho;
    u8 *destino = (u8 *)dados;
    u32 espera;
    u8 maximo = alvo->maximo < 8 ? 8 : alvo->maximo;
    u8 retorno_naK = alvo->hub ? 0 : 4;   /* TT usa 0; high speed usa 4 */

    (void)c;
    if (alvo->velocidade == 2 && maximo < 64) maximo = 64; /* HS: 64 fixo */
    if (!qh || !ehci_qh_async) return 0;
    ehci_td_proximo = 0;
    primeiro = ehci_td_novo();
    ehci_td_iniciar(primeiro, 0, 0, 2, (u16)sizeof(*pedido), pedido);
    anterior = primeiro;
    while (restante) {
        u16 parte = (u16)(restante > maximo ? maximo : restante);
        td = ehci_td_novo();
        ehci_td_iniciar(td, anterior, toggle, pid_dado, parte, destino);
        toggle ^= 1;
        destino += parte;
        restante -= parte;
        anterior = td;
    }
    status = ehci_td_novo();
    ehci_td_iniciar(status, anterior, 1,
                    (pedido->tipo & 0x80) ? 0 : 1, 0, 0);

    qh->ch = ((u32)maximo << 16) |
             ((u32)alvo->velocidade << 12) |
             ((u32)retorno_naK << 28) |
             (u32)(alvo->endereco & 0x7F);
    /* DTC: o toggle vem do qTD; C: endpoint de controle */
    qh->ch |= 0x4000u | 0x08000000u;
    qh->caps = (1u << 30);               /* multiplicador 1 */
    if (alvo->hub || alvo->split) {
        qh->caps |= ((u32)alvo->hub << 16) | ((u32)alvo->porta << 23);
    }
    qh->cur = 0;
    qh->next = (u32)primeiro;
    qh->alt = EHCI_PTR_TERMINATE;
    qh->token = 0;
    for (int i = 0; i < 5; i++) qh->buffer[i] = 0;
    /* entra na lista assincrona: o QH aponta de volta para o sentinela */
    qh->qhlp = (u32)ehci_qh_async | EHCI_PTR_QH;
    ehci_qh_async->qhlp = (u32)qh | EHCI_PTR_QH;

    espera = timer_ticks() + TIMER_FREQUENCIA;   /* ate 1 segundo */
    while ((s32)(timer_ticks() - espera) < 0) {
        if (qh->token & EHCI_TOK_HALTED) break;
        if ((qh->next & EHCI_PTR_TERMINATE) && !(qh->token & EHCI_TOK_ACTIVE))
            break;
        __asm__ volatile("pause");
    }
    ehci_qh_async->qhlp = (u32)ehci_qh_async | EHCI_PTR_QH;
    if (qh->token & EHCI_TOK_HALTED) {
        ehci_ultimo_token = qh->token;
        ehci_ultimo_setup = primeiro->token;
        ehci_ultimo_sts = mmio_ler((volatile u8 *)ehci_op, 0x04);
    }
    return !(qh->token & EHCI_TOK_HALTED);
}

static void ehci_mouse_armar(void)
{
    ehci_td_t *td = &ehci_tds[EHCI_TD_INTR];
    ehci_qh_t *qh = ehci_qh_mouse;
    ehci_td_iniciar(td, 0, ehci_mouse_toggle, 1, ehci_mouse_maximo,
                    ehci_relatorio);
    qh->next = (u32)td;
    qh->alt = EHCI_PTR_TERMINATE;
    qh->token = 0;
}

/* Habilita o mouse HID ja enumerado: protocolo boot, idle e o QH periodico
 * (com split quando ele esta atras de um hub). */
static int ehci_mouse_configurar(controladora_usb_t *c,
                                  const ehci_alvo_t *alvo,
                                  u8 interface, u8 endpoint, u8 maximo)
{
    usb_pedido_t pedido;
    ehci_qh_t *qh = ehci_qh_mouse;

    pedido.tipo = 0x21;
    pedido.pedido = 0x0B;            /* HID SET_PROTOCOL (boot) */
    pedido.valor = 0;
    pedido.indice = interface;
    pedido.tamanho = 0;
    ehci_controle(c, alvo, &pedido, 0);
    pedido.pedido = 0x0A;            /* SET_IDLE */
    ehci_controle(c, alvo, &pedido, 0);

    qh->ch = ((u32)maximo << 16) | 0x4000u |
             ((u32)alvo->velocidade << 12) |
             ((u32)endpoint << 8) | (u32)alvo->endereco;
    qh->caps = 0x00000001u | (1u << 30);  /* agenda: microquadro 0; mult 1 */
    if (alvo->hub) {
        /* complete-split nos microquadros 2..4 */
        qh->caps |= (0x1Cu << 8) | ((u32)alvo->hub << 16) |
                    ((u32)alvo->porta << 23);
    }
    ehci_mouse_endpoint = endpoint;
    ehci_mouse_maximo = maximo;
    ehci_mouse_toggle = 0;
    ehci_mouse_ativo = 1;
    ehci_mouse_armar();
    return 1;
}

/* Enumera o dispositivo no endereco 0 (alvo) e o coloca em
 * novo_endereco. Retorno: 1 ok (alvo->endereco atualizado). */
static int ehci_enumerar(controladora_usb_t *c, ehci_alvo_t *alvo,
                          u8 novo_endereco)
{
    u8 descritor[18];
    usb_pedido_t pedido;

    memset(descritor, 0, sizeof(descritor));
    pedido.tipo = 0x80;
    pedido.pedido = 6;              /* GET_DESCRIPTOR (dispositivo) */
    pedido.valor = 0x0100;
    pedido.indice = 0;
    pedido.tamanho = 8;
    if (!ehci_controle(c, alvo, &pedido, descritor)) return 0;
    if (descritor[7] >= 8) alvo->maximo = descritor[7];
    pedido.tamanho = 18;
    if (!ehci_controle(c, alvo, &pedido, descritor)) return 0;
    if (ehci_diag_total < 4) {
        ehci_diag_t *d = &ehci_diag[ehci_diag_total++];
        d->endereco = alvo->endereco;
        d->classe_hub = 0;
        d->classe_mouse = 0;
        d->vendor = (u16)(descritor[8] | (descritor[9] << 8));
        d->produto = (u16)(descritor[10] | (descritor[11] << 8));
    }

    pedido.tipo = 0;
    pedido.pedido = 5;              /* SET_ADDRESS */
    pedido.valor = novo_endereco;
    pedido.indice = 0;
    pedido.tamanho = 0;
    if (!ehci_controle(c, alvo, &pedido, 0)) return 0;
    alvo->endereco = novo_endereco;
    esperar_milissegundos(10);
    return 1;
}

static void ehci_configurar(controladora_usb_t *c, ehci_alvo_t *alvo,
                             u8 proximo_endereco);

/* Reinicia as portas de um hub e enumera o que estiver conectado. */
static void ehci_hub_procurar(controladora_usb_t *c, ehci_alvo_t *hub,
                               u8 proximo_endereco)
{
    u8 desc[9];
    usb_pedido_t pedido;
    u32 portas;
    u32 porta;

    pedido.tipo = 0xA0;             /* descritor de hub */
    pedido.pedido = 6;
    pedido.valor = 0x2900;
    pedido.indice = 0;
    pedido.tamanho = 9;
    if (!ehci_controle(c, hub, &pedido, desc)) return;
    ehci_hub_etapa = 1;             /* descritor de hub lido */
    if (desc[1] != 0x29) return;
    portas = desc[2];
    if (portas > 8) portas = 8;

    for (porta = 1; porta <= portas; porta++) {
        pedido.tipo = 0x23;         /* SET_PORT_FEATURE: energia */
        pedido.pedido = 3;
        pedido.valor = 8;
        pedido.indice = (u16)porta;
        pedido.tamanho = 0;
        ehci_controle(c, hub, &pedido, 0);
    }
    ehci_hub_etapa = 2;             /* portas energizadas */
    esperar_milissegundos(100);

    for (porta = 1; porta <= portas && !ehci_mouse_ativo; porta++) {
        u32 estado = 0;
        u32 i;
        ehci_alvo_t filho;

        pedido.tipo = 0xA3;         /* GET_PORT_STATUS */
        pedido.pedido = 0;
        pedido.valor = 0;
        pedido.indice = (u16)porta;
        pedido.tamanho = 4;
        if (!ehci_controle(c, hub, &pedido, &estado)) continue;
        ehci_hub_etapa = (u8)(2 + porta);       /* status da porta lido */
        if (!(estado & 0x0001u)) continue;       /* sem dispositivo */

        pedido.tipo = 0x23;         /* SET_PORT_FEATURE: reset */
        pedido.pedido = 3;
        pedido.valor = 4;
        pedido.indice = (u16)porta;
        pedido.tamanho = 0;
        if (!ehci_controle(c, hub, &pedido, 0)) continue;
        ehci_hub_etapa = (u8)(0x10 + porta);    /* reset pedido */
        for (i = 0; i < 20; i++) {
            esperar_milissegundos(10);
            pedido.tipo = 0xA3;
            pedido.pedido = 0;
            pedido.tamanho = 4;
            if (!ehci_controle(c, hub, &pedido, &estado)) break;
            if (!(estado & 0x0010u)) break;      /* reset terminou */
        }
        /* limpa as mudancas da porta (reset/conexao/habilitacao) */
        pedido.tipo = 0x23;         /* CLEAR_PORT_FEATURE */
        pedido.pedido = 1;
        pedido.tamanho = 0;
        {
            static const u16 mudancas[] = { 20, 16, 17 };
            for (u32 k = 0; k < 3; k++) {
                if (!(estado & (1u << mudancas[k]))) continue;
                pedido.valor = mudancas[k];
                ehci_controle(c, hub, &pedido, 0);
            }
        }
        if (!(estado & 0x0002u)) continue;       /* porta nao habilitada */
        ehci_hub_etapa = (u8)(0x20 + porta);    /* porta reiniciada */
        esperar_milissegundos(20);              /* dispositivo pronto */

        filho.endereco = 0;
        filho.maximo = 8;
        filho.hub = hub->endereco;
        filho.porta = (u8)porta;
        {
            u32 velocidade = (estado >> 9) & 3u;
            /* a porta do hub usa o mesmo codigo do EPS: 0=full, 1=low,
             * 2=high (3 = invalido; trata como full) */
            filho.velocidade = velocidade == 2 ? 2 :
                               velocidade == 1 ? 1 : 0;
        }
        if (!ehci_enumerar(c, &filho, proximo_endereco)) continue;
        ehci_hub_etapa = (u8)(0x30 + porta);    /* dispositivo filho enumerado */
        ehci_configurar(c, &filho, (u8)(proximo_endereco + 1));
    }
}

/* Le a configuracao do dispositivo enumerado e decide: mouse HID, hub ou
 * nada. */
static void ehci_configurar(controladora_usb_t *c, ehci_alvo_t *alvo,
                             u8 proximo_endereco)
{
    usb_pedido_t pedido;
    u8 cfg[64];
    u16 total;
    u8 valor_config;
    int tem_hub = 0;
    int tem_hid;
    u8 interface_hid = 0;
    u8 endpoint = 0;
    u8 maximo = 3;
    u16 pos;

    pedido.tipo = 0x80;
    pedido.pedido = 6;             /* GET_DESCRIPTOR (configuracao) */
    pedido.valor = 0x0200;
    pedido.indice = 0;
    pedido.tamanho = 9;
    if (!ehci_controle(c, alvo, &pedido, cfg)) return;
    total = (u16)(cfg[2] | ((u16)cfg[3] << 8));
    if (total > sizeof(cfg)) total = sizeof(cfg);
    if (total < 9) return;
    pedido.tamanho = total;
    if (!ehci_controle(c, alvo, &pedido, cfg)) return;
    valor_config = cfg[5];
    for (pos = 0; pos + 2 <= total; ) {
        u8 tamanho = cfg[pos];
        u8 tipo = cfg[pos + 1];
        if (!tamanho) break;
        if (tipo == 4 && tamanho >= 9 && pos + 9 <= total &&
            cfg[pos + 5] == 9)                 /* classe hub */
            tem_hub = 1;
        pos += tamanho;
    }
    tem_hid = usb_hid_mouse_achar(cfg, total, &interface_hid, &endpoint,
                                 &maximo);

    pedido.tipo = 0;
    pedido.pedido = 9;             /* SET_CONFIGURATION */
    pedido.valor = valor_config;
    pedido.indice = 0;
    pedido.tamanho = 0;
    if (!ehci_controle(c, alvo, &pedido, 0)) return;

    if (ehci_diag_total) {
        ehci_diag_t *d = &ehci_diag[ehci_diag_total - 1];
        d->classe_hub = (u8)tem_hub;
        d->classe_mouse = (u8)tem_hid;
    }
    if (tem_hid) {
        ehci_mouse_configurar(c, alvo, interface_hid, endpoint, maximo);
    } else if (tem_hub) {
        ehci_hub_procurar(c, alvo, proximo_endereco);
    }
}

static void ehci_procurar_mouse(controladora_usb_t *c)
{
    volatile u8 *op8 = c->mmio + c->mmio[0];
    volatile u32 *op = (volatile u32 *)op8;
    ehci_op = op;
    /* as estruturas (QHs) sao compartilhadas entre as controladoras: deixa
     * as agendas ligadas SO nesta, e espera elas ficarem ativas de fato */
    for (u32 i = 0; i < total_controladoras; i++) {
        controladora_usb_t *outra = &controladoras[i];
        volatile u8 *o;
        u32 cmd;
        if (outra->tipo != 2) continue;
        o = outra->mmio + outra->mmio[0];
        cmd = mmio_ler(o, 0x00);
        if (outra == c) cmd |= EHCI_CMD_RS | EHCI_CMD_PSE | EHCI_CMD_ASE;
        else cmd &= ~(EHCI_CMD_PSE | EHCI_CMD_ASE);
        mmio_escrever(o, 0x00, cmd);
    }
    for (u32 i = 0; i < 100000; i++) {
        u32 sts = mmio_ler(op8, 0x04);
        if ((sts & 0x00008000u) && (sts & 0x00004000u)) break; /* ASS e PSS */
    }
    for (u32 p = 0; p < c->portas && !ehci_mouse_ativo; p++) {
        volatile u32 *reg = op + (0x44 / 4) + p;
        u32 estado = *reg;
        ehci_alvo_t alvo;

        if (!(estado & EHCI_PORT_POWER)) {       /* liga a porta */
            ehci_port_set(reg, EHCI_PORT_POWER);
            esperar_milissegundos(20);
            estado = *reg;
        }
        if (!(estado & EHCI_PORT_CONNECTION)) continue;
        if (estado & EHCI_PORT_OWNER) continue;  /* no companion */
        /* reinicia a porta: o hardware real limpa o bit de reset sozinho
         * quando termina; alguns emuladores nao, entao limpa depois do prazo */
        ehci_port_set(reg, EHCI_PORT_RESET);
        for (u32 i = 0; i < 10; i++) {
            esperar_milissegundos(10);
            if (!(*reg & EHCI_PORT_RESET)) break;
        }
        if (*reg & EHCI_PORT_RESET)
            ehci_port_limpar(reg, EHCI_PORT_RESET);
        esperar_milissegundos(20);
        estado = *reg;
        /* limpa as mudancas (reset/conexao/habilitacao) preservando o resto */
        ehci_port_limpar(reg, estado & EHCI_PORT_RWC);
        if (!(estado & EHCI_PORT_ENABLE) || (estado & EHCI_PORT_OWNER))
            continue;                   /* nao e high speed */

        alvo.endereco = 0;
        alvo.maximo = 8;
        alvo.velocidade = 2;            /* porta raiz do EHCI: high speed */
        alvo.hub = 0;
        alvo.porta = (u8)(p + 1);
        alvo.split = 0;
        /* varias hipoteses de uma vez (o resultado vai para o resumo):
         * direto HS, split FS, split HS e endereco ja atribuido pelo BIOS */
        if (ehci_enumerar(c, &alvo, 1)) {
            c->teste |= 0x01;
        } else {
            alvo.velocidade = 0;        /* full speed */
            alvo.split = 1;
            if (ehci_enumerar(c, &alvo, 1)) {
                c->teste |= 0x02;
            } else {
                alvo.velocidade = 2;    /* high speed */
                if (ehci_enumerar(c, &alvo, 1)) {
                    c->teste |= 0x04;
                } else {
                    for (u8 a = 1; a <= 4; a++) {
                        u8 dd[8];
                        usb_pedido_t pd;
                        alvo.endereco = a;
                        alvo.velocidade = 2;
                        alvo.split = 0;
                        for (u32 k = 0; k < sizeof(dd); k++) dd[k] = 0;
                        pd.tipo = 0x80;
                        pd.pedido = 6;
                        pd.valor = 0x0100;
                        pd.indice = 0;
                        pd.tamanho = 8;
                        if (ehci_controle(c, &alvo, &pd, dd) && dd[0] == 0x12) {
                            c->teste |= (u8)(0x10 | a);
                            break;
                        }
                    }
                }
            }
        }
        ehci_configurar(c, &alvo, 2);
    }
}

/* Assume a posse do EHCI do BIOS (handshake EECP da especificacao). Sem
 * isso o BIOS pode continuar dono das portas (o setup do BIOS usa o mouse)
 * e o dispositivo nunca chega ao sistema operacional. Depois do handshake
 * desliga tambem as SMIs do USB legacy. O valor final fica em c->legsup
 * para o diagnostico. */
static void ehci_tomar_posse(controladora_usb_t *c, u32 hccparams)
{
    u32 eecp = (hccparams >> 8) & 0xFF;
    u32 legsup;
    if (eecp < 0x40) return;
    legsup = pci_ler_config(c->barramento, c->slot, c->funcao, (u8)eecp);
    if (legsup & 0x00010000u) {                   /* BIOS e dono */
        pci_escrever_config(c->barramento, c->slot, c->funcao, (u8)eecp,
                            legsup | 0x01000000u); /* pede posse */
        for (u32 i = 0; i < 100; i++) {
            esperar_milissegundos(10);
            legsup = pci_ler_config(c->barramento, c->slot, c->funcao,
                                    (u8)eecp);
            if (!(legsup & 0x00010000u)) break;
        }
    }
    /* desliga as SMIs do USB legacy (controle/status em EECP+4) */
    pci_escrever_config(c->barramento, c->slot, c->funcao, (u8)(eecp + 4), 0);
    c->legsup = pci_ler_config(c->barramento, c->slot, c->funcao, (u8)eecp);
}

static void ehci_iniciar(controladora_usb_t *c)
{
    volatile u8 *b = c->mmio;
    u8 caplength = b[0];
    volatile u8 *op = b + caplength;
    u32 hcsparams = mmio_ler(b, 0x04);
    c->portas = hcsparams & 0x0F;
    if (c->portas > 15) c->portas = 15;
    ehci_op = (volatile u32 *)op;
    c->revisao = mmio_ler(b, 0x08);   /* HCCPARAMS */
    ehci_tomar_posse(c, mmio_ler(b, 0x08));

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
        if (!ehci_qh_async) {
            ehci_estruturas_iniciar((u32 *)lista);
        } else {
            /* QHs ja existem (compartilhados): so aponta a lista desta */
            for (u32 i = 0; i < 1024; i++)
                *(u32 *)(lista + i * 4) = (u32)ehci_qh_periodico | EHCI_PTR_QH;
        }
        mmio_escrever(op, 0x14, (u32)lista);          /* PERIODICLISTBASE */
        mmio_escrever(op, 0x18, (u32)ehci_qh_async);  /* ASYNCLISTADDR */
    }
    mmio_escrever(op, 0x08, 0x00000000u); /* interrupcoes desligadas */
    mmio_escrever(op, 0x40, 0x00000001u); /* CONFIGFLAG: todas as portas no EHCI */
    mmio_escrever(op, 0x00, EHCI_CMD_RS | EHCI_CMD_ITC); /* Run; agendas na sondagem */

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

    /* com todas as controladoras prontas (e a configuracao das portas
     * definida), procura mouse HID no UHCI e no EHCI */
    for (u32 i = 0; i < total_controladoras; i++) {
        controladora_usb_t *c = &controladoras[i];
        if (c->tipo == 0) uhci_procurar_mouse(c);
        else if (c->tipo == 2) ehci_procurar_mouse(c);
    }

    if (total_controladoras) {
        registro_escrever(LOG_INFO, "USB: %u controladora(s), %u porta(s) com dispositivo",
                          total_controladoras, total_conectados);
    }
}


/* Chamado pelo timer: quando o TD do endpoint de interrupcao do mouse USB
 * termina, processa o relatorio (HID boot: botoes, dx, dy) e re-arma a
 * leitura. Sem mouse USB ativo nao faz nada. */
void usb_processar(void)
{
    uhci_td_t *td;
    if (ehci_mouse_ativo && ehci_qh_mouse) {
        ehci_qh_t *qh = ehci_qh_mouse;
        if (!(qh->token & EHCI_TOK_ACTIVE) &&
            (qh->next & EHCI_PTR_TERMINATE)) {
            if (!(qh->token & EHCI_TOK_HALTED)) {
                u8 *r = ehci_relatorio;
                mouse_relativo((int)(s8)r[1], (int)(s8)r[2],
                               (u32)(r[0] & 0x07));
                ehci_mouse_toggle ^= 1;
            }
            ehci_mouse_armar();
        }
    }
    if (!uhci_mouse_ativo) return;
    td = &uhci_tds[UHCI_TD_INTR];
    if (td->cs & UHCI_CS_ACTIVE) return;
    if (!(td->cs & (UHCI_CS_STALLED | UHCI_CS_CRC | UHCI_CS_DATABUF |
                   UHCI_CS_BABBLE | UHCI_CS_BITSTUFF | UHCI_CS_NAK))) {
        u8 *r = uhci_relatorio;
        int dx = (int)(s8)r[1];
        int dy = (int)(s8)r[2];
        mouse_relativo(dx, dy, (u32)(r[0] & 0x07));
        uhci_mouse_toggle ^= 1;
    }
    uhci_mouse_armar();
}


