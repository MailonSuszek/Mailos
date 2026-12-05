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
    serial_iniciar();
    bootinfo_iniciar();
    console_iniciar();
    registro_iniciar();

    console_cor(COR_TITULO);
    console_printf("Mailos Beta v0.1 Construção 0.6.2026\n");
    console_cor(COR_PADRAO);

    pmm_iniciar();
    /* reserva a regiao onde o bootloader carregou o shell separado */
    pmm_reservar_faixa(0x00080000u, 0x00010000u);
    /* reserva onde o bootloader da ISO carrega o pacote .auto: logo apos
     * o BSS do nucleo (0x48000, conferido no build) ate o shell (0x80000);
     * no boot pelo disco o tamanho fica 0 e nada e lido daqui */
    pmm_reservar_faixa(0x00048000u, 0x00038000u);
    vmm_iniciar();
    heap_iniciar();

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
        registro_escrever(LOG_AVISO,
            "nenhum disco com UltraFS; use 'discos' e 'formatar disco <nome>' no shell");
    }

    ipc_iniciar();
    scheduler_inicializar();
    daemons_iniciar();
    /* shell passa para o espaco de usuario (ring 3); nao roda mais em nucleo */

    /* entra em ring 3 com um shell separado; nunca retorna */
    usuario_shell_iniciar();

    for (;;) {
        __asm__ volatile("cli; hlt");
    }
}
