/* Imagem de usuario (ring 3): binario plano separado com o shell e o
 * servidor grafico; o cabecalho .inicio (mailos_abi.h) aponta a entrada
 * de cada programa e leva magia/versao da ABI.
 *
 * Os aplicativos de sistema (.sapp) ficam em secoes SEPARADAS, cada uma em
 * um endereco fixo dentro da reserva da imagem: o compilar.sh extrai cada
 * secao como um executavel proprio (/sapp/arquivos.sapp, /sapp/ultra.sapp,
 * /sapp/configuracoes.sapp e /sapp/fotos.sapp na ISO) e o shell carrega cada
 * arquivo no seu endereco antes de chamar a entrada correspondente. O
 * shell.usr NAO inclui nenhuma das secoes .app_*.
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
    ASSERT(. <= 0x40F40000, "arquivos passou da reserva da imagem")

    .app_ultra 0x40F40000 : {
        build/userspace/ult_ultra.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/ult_interface.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/ult_discos.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
    }
    ASSERT(. <= 0x40F80000, "ultra passou da reserva da imagem")

    .app_config 0x40F80000 : {
        build/userspace/cfg_configuracoes.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/cfg_interface.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/cfg_atualizar.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/cfg_rede.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/cfg_sobre.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
    }
    ASSERT(. <= 0x40FC0000, "configuracoes passou da reserva da imagem")

    .app_fotos 0x40FC0000 : {
        build/userspace/fot_fotos.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/fot_interface.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
    }
    ASSERT(. <= 0x41000000, "fotos passou da reserva da imagem")

    . = 0x40000000;
    .text : { *(.inicio) *(.text._start) *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    .bss : { *(.bss*) *(COMMON) }
    ASSERT(. <= 0x40F00000, "bss passou da area reservada para os aplicativos")

    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
