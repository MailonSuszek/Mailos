/* Mailos Beta v0.1 - inicializacao do nucleo */
#include "tipos.h"
#include "serial.h"
#include "console.h"
#include "printf.h"
#include "io.h"
#include "bootinfo.h"
#include "pmm.h"
#include "vmm.h"
#include "heap.h"
#include "video.h"
#include "gdt.h"
#include "idt.h"
#include "entrada.h"
#include "timer.h"
#include "scheduler.h"
#include "pci.h"
#include "vfs.h"
#include "relogio.h"
#include "disco.h"
#include "ultra.h"
#include "ipc.h"
#include "registro.h"
#include "daemons.h"
#include "energia.h"
#include "rede.h"
#include "usb.h"
#include "usuario.h"

void kmain(void)
{
    porta_escrever_b(0xE9, 'M');
    serial_iniciar();
    bootinfo_iniciar();
    console_iniciar();
    registro_iniciar();

    console_cor(COR_TITULO);
    console_printf("Mailos Beta v0.1 - Construcao 0.3.2026\n");
    console_cor(COR_PADRAO);
    console_printf("Nucleo de 32 bits carregado pelo bootloader Mailos.\n");

    pmm_iniciar();
    /* reserva a regiao onde o bootloader carregou o shell separado */
    pmm_reservar_faixa(0x00080000u, 0x00010000u);
    vmm_iniciar();
    heap_iniciar();

    u32 paginas_total, paginas_livres, paginas_usadas;
    pmm_estatisticas(&paginas_total, &paginas_livres, &paginas_usadas);
    const info_memoria_t *mapa = bootinfo_memoria();
    u64 memoria_total = 0;
    for (u32 i = 0; i < mapa->quantidade; i++) {
        if (mapa->entradas[i].tipo == 1) memoria_total += mapa->entradas[i].tamanho;
    }
    console_printf("Memoria fisica: %u MB, %u MB livres\n",
                   (u32)(memoria_total >> 20), paginas_livres * 4 / 1024);
    if (video_ativo()) {
        console_printf("Video: modo de video framebuffer VBE %ux%u, 32 bpp\n",
                       video_largura(), video_altura());
    } else {
        console_printf("Video: modo de video framebuffer VBE (aguardando inicializacao)\n");
    }

    gdt_iniciar();
    entrada_iniciar();
    idt_iniciar();
    interrupcoes_iniciar();

    registro_escrever(LOG_INFO, "GDT, IDT, excecoes, timer e teclado prontos");

    pci_iniciar();
    usb_iniciar();
    relogio_iniciar();
    energia_iniciar();
    if (rede_iniciar()) {
        registro_escrever(LOG_INFO, "pilha de rede inicializada");
    } else {
        registro_escrever(LOG_AVISO, "rede indisponivel");
    }

    if (vfs_iniciar()) {
        registro_escrever(LOG_INFO, "UltraFS montado com sucesso");
    } else {
        registro_escrever(LOG_ERRO, "falha ao montar o UltraFS");
        console_cor(COR_ERRO);
        console_printf("Aviso: sem armazenamento, os comandos de arquivo ficarao indisponiveis.\n");
        console_cor(COR_PADRAO);
    }

    ipc_iniciar();
    scheduler_inicializar();
    daemons_iniciar();
    /* shell passa para o espaco de usuario (ring 3); nao roda mais em nucleo */

    console_cor(COR_SUCESSO);
    console_printf("Servicos iniciados. Entrando no shell de usuario (ring 3)...\n");
    console_cor(COR_PADRAO);

    /* entra em ring 3 com um shell separado; nunca retorna */
    usuario_shell_iniciar();

    for (;;) {
        __asm__ volatile("cli; hlt");
    }
}
