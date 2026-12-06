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
#include "eventos.h"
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
#include "imagem.h"
#include "versao.h"
#include "crypto.h"

/* Identificacao do nucleo. Com logo, ela e mostrada depois da splash (a
 * splash limpa a tela); sem logo, no inicio, como sempre. */
static void mostrar_titulo(void)
{
    console_cor(COR_TITULO);
    console_printf(MAILOS_NOME " Construção " MAILOS_CONSTRUCAO "\n");
    console_cor(COR_PADRAO);
}

void kmain(void)
{
    serial_iniciar();
    bootinfo_iniciar();
    console_iniciar();
    registro_iniciar();

    if (!bootinfo_imagem_tamanho()) mostrar_titulo();

    pmm_iniciar();
    /* reserva a regiao onde o bootloader carregou o shell separado */
    pmm_reservar_faixa(bootinfo_shell_endereco(), BOOT_SHELL_MAX);
    vmm_iniciar();
    heap_iniciar();

    gdt_iniciar();
    entrada_iniciar();
    eventos_iniciar();
    idt_iniciar();
    interrupcoes_iniciar();

    registro_escrever(LOG_INFO, "GDT, IDT, excecoes, timer e teclado prontos");

    pci_iniciar();
    usb_iniciar();
    relogio_iniciar();
    /* semente do gerador criptografico: mistura data/hora do RTC com os ticks
     * do timer (o TLS usa isso para o ClientHello e a chave X25519) */
    {
        data_hora_t agora;
        u32 semente[2];
        relogio_ler(&agora);
        semente[0] = (u32)agora.segundo ^ ((u32)agora.minuto << 8) ^
                     ((u32)agora.hora << 16) ^ ((u32)agora.dia << 24);
        semente[1] = ((u32)agora.mes << 8) ^ (u32)agora.ano ^ timer_ticks();
        crypto_semear(semente, sizeof(semente));
    }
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

    /* logo de boot opcional (imagem/logo.img carregada pelo estagio 2):
     * tela limpa, logo por 3 segundos, tela limpa e o titulo de novo antes
     * do shell. As mensagens de boot continuam no serial e no registro. */
    if (bootinfo_imagem_tamanho()) {
        console_limpar();
        if (imagem_exibir(bootinfo_imagem_endereco(),
                          bootinfo_imagem_tamanho()) > 0)
            timer_esperar_ticks(3 * TIMER_FREQUENCIA);
        console_limpar();
        mostrar_titulo();
    }

    /* shell passa para o espaco de usuario (ring 3); nao roda mais em nucleo */

    /* entra em ring 3 com o shell e o servidor grafico como processos
     * separados; nunca retorna */
    usuario_iniciar();

    for (;;) {
        __asm__ volatile("cli; hlt");
    }
}
