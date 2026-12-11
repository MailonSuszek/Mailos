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
#include "teclado.h"

/* Identificacao do nucleo. Com logo, ela e mostrada depois da splash (a
 * splash limpa a tela); sem logo, no inicio, como sempre. */
static void mostrar_titulo(void)
{
    /* identificacao no padrao <nome>-<construcao>, sempre derivada de
     * versao.h: "0.29.2026" vira "0_29_2026" (nucleo-0_29_2026) */
    char construcao[16];
    int n = 0;
    for (int i = 0; MAILOS_CONSTRUCAO[i] && n < (int)sizeof(construcao) - 1; i++) {
        char c = MAILOS_CONSTRUCAO[i];
        construcao[n++] = (c == '.') ? '_' : c;
    }
    construcao[n] = 0;
    console_cor(COR_TITULO);
    console_printf(MAILOS_NOME " - nucleo-%s\n", construcao);
    console_cor(COR_PADRAO);
}

void kmain(void)
{
    serial_iniciar();
    bootinfo_iniciar();
    console_iniciar();
    registro_iniciar();

    /* Titulo no inicio so quando nao ha logo. Pelo CD o estagio 2 ja carregou
     * a logo (imagem_tamanho preenchido). Pelo DISCO a logo e lida do UltraFS
     * mais abaixo, entao o titulo fica adiado ate la - senao ele apareceria
     * antes da splash (a splash limpa a tela e mostra o titulo de novo). */
    int titulo_adiado = 0;
    if (!bootinfo_imagem_tamanho()) {
        if (bootinfo_origem_iso()) mostrar_titulo();
        else titulo_adiado = 1;
    }

    pmm_iniciar();
    /* reserva a regiao onde o bootloader carregou o shell separado */
    pmm_reservar_faixa(bootinfo_shell_endereco(), BOOT_SHELL_MAX);
    /* e a ISO inteira (leitura do CD pelo Gerenciador de Arquivos em /iso) */
    if (bootinfo_iso_tamanho())
        pmm_reservar_faixa(bootinfo_iso_endereco(),
                           (bootinfo_iso_tamanho() + 0xFFFu) & ~0xFFFu);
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
            "nenhum disco com UltraFS; use o aplicativo 'ultra' no shell");
    }

    ipc_iniciar();
    scheduler_inicializar();
    daemons_iniciar();

    /* logo de boot opcional:
     *   - boot por CD: o estagio 2 carrega /IMAGEM/LOGO.IMG da ISO;
     *   - boot por disco: le /imagem/logo.img do UltraFS (instalado junto).
     * Tela limpa, logo por 3 segundos, tela limpa e o titulo de novo antes
     * do shell. As mensagens de boot continuam no serial e no registro. */
    u32 imagem_endereco = bootinfo_imagem_endereco();
    u32 imagem_tamanho = bootinfo_imagem_tamanho();
    u8 *imagem_disco = 0;
    if (!imagem_tamanho && vfs_existe("/imagem/logo.img")) {
        vfs_info_t info;
        if (vfs_estat("/imagem/logo.img", &info) && info.tamanho &&
            info.tamanho <= BOOT_IMAGEM_MAX) {
            int fd = vfs_abrir("/imagem/logo.img", VFS_LER);
            if (fd >= 0) {
                imagem_disco = (u8 *)kmalloc(info.tamanho);
                if (imagem_disco &&
                    vfs_ler(fd, imagem_disco, info.tamanho) == (int)info.tamanho) {
                    imagem_endereco = (u32)imagem_disco;
                    imagem_tamanho = info.tamanho;
                }
                vfs_fechar(fd);
            }
        }
    }
    if (imagem_tamanho) {
        console_limpar();
        if (imagem_exibir(imagem_endereco, imagem_tamanho) > 0)
            timer_esperar_ticks(3 * TIMER_FREQUENCIA);
        console_limpar();
        mostrar_titulo();
        titulo_adiado = 0;
    }
    if (titulo_adiado) mostrar_titulo();
    if (imagem_disco) kfree(imagem_disco);

    /* shell passa para o espaco de usuario (ring 3); nao roda mais em nucleo */

    /* so agora o teclado passa a valer: a logo ja saiu e o shell vai aparecer */
    teclado_habilitar();

    /* entra em ring 3 com o shell e o servidor grafico como processos
     * separados; nunca retorna */
    usuario_iniciar();

    for (;;) {
        __asm__ volatile("cli; hlt");
    }
}
