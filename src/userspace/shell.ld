/* Imagem de usuario (ring 3): binario plano separado com o shell e o
 * servidor grafico; o cabecalho .inicio (mailos_abi.h) aponta a entrada
 * de cada programa e leva magia/versao da ABI.
 *
 * Os aplicativos de sistema (.sapp) ficam em secoes SEPARADAS, cada uma em
 * um endereco fixo dentro da reserva da imagem: o compilar.sh extrai cada
 * secao como um executavel proprio (/sapp/arquivos.sapp, /sapp/ultra.sapp,
 * /sapp/configuracoes.sapp, /sapp/imagem.sapp, /sapp/docs.sapp,
 * /sapp/pacote.sapp, /sapp/tarefas.sapp e /sapp/teclado.sapp na ISO) e o
 * shell carrega cada arquivo no seu endereco antes de chamar a entrada
 * correspondente. O shell.usr NAO inclui nenhuma das secoes .app_*.
 *
 * As secoes .app_* vem primeiro para os objetos dos apps nao serem
 * capturados pelas regras genericas *(.text*) etc. de .text/.rodata/.data/.bss. */
OUTPUT_FORMAT(elf32-i386)
ENTRY(_start)
SECTIONS
{
    .app_arquivos 0x40F00000 : {
        build/userspace/arq_arquivos.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/arq_navegacao.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/arq_interface.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/arq_icones.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
    }
    ASSERT(. <= 0x40F20000, "arquivos passou da reserva da imagem")

    .app_ultra 0x40F20000 : {
        build/userspace/ult_ultra.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/ult_interface.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/ult_discos.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
    }
    ASSERT(. <= 0x40F40000, "ultra passou da reserva da imagem")

    .app_config 0x40F40000 : {
        build/userspace/cfg_configuracoes.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/cfg_interface.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/cfg_atualizar.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/cfg_rede.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/cfg_sobre.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
    }
    ASSERT(. <= 0x40F60000, "configuracoes passou da reserva da imagem")

    .app_imagem 0x40F60000 : {
        build/userspace/img_imagem.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/img_interface.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
    }
    ASSERT(. <= 0x40F80000, "imagem passou da reserva da imagem")

    .app_docs 0x40F80000 : {
        build/userspace/doc_docs.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/doc_interface.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
    }
    ASSERT(. <= 0x40FA0000, "docs passou da reserva da imagem")

    .app_pacote 0x40FA0000 : {
        build/userspace/pac_pacote.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/pac_interface.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
    }
    ASSERT(. <= 0x40FC0000, "pacote passou da reserva da imagem")

    .app_tarefas 0x40FC0000 : {
        build/userspace/tar_tarefas.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/tar_interface.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
    }
    ASSERT(. <= 0x40FE0000, "tarefas passou da reserva da imagem")

    .app_teclado 0x40FE0000 : {
        build/userspace/tec_teclado.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/tec_interface.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
    }
    ASSERT(. <= 0x41000000, "teclado passou da reserva da imagem")

    . = 0x40000000;
    .text : { *(.inicio) *(.text._start) *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    .bss : { *(.bss*) *(COMMON) }
    ASSERT(. <= 0x40F00000, "bss passou da area reservada para os aplicativos")

    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
