/* Imagem de usuario (ring 3): binario plano separado com o shell e o
 * servidor grafico; o cabecalho .inicio (mailos_abi.h) aponta a entrada
 * de cada programa e leva magia/versao da ABI.
 *
 * Os aplicativos de sistema (.sapp) ficam na secao .app, num endereco fixo
 * dentro da reserva da imagem: o compilar.sh extrai essa secao como um
 * executavel separado (/sapp/arquivos.sapp na ISO) e o shell a carrega
 * nesse mesmo endereco antes de chamar a entrada. O shell.usr NAO inclui
 * a .app (objcopy -R .app).
 *
 * A .app vem primeiro para os objetos do app nao serem capturados pelas
 * regras genericas *(.text*) etc. de .text/.rodata/.data/.bss. */
OUTPUT_FORMAT(elf32-i386)
ENTRY(_start)
SECTIONS
{
    .app 0x40F00000 : {
        build/userspace/arq_arquivos.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/arq_navegacao.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/arq_interface.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/arq_icones.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/ult_ultra.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/ult_interface.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/ult_discos.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/cfg_configuracoes.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/cfg_interface.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/cfg_atualizar.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/cfg_rede.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
        build/userspace/cfg_sobre.o(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.*)
    }
    ASSERT(. <= 0x41000000, "aplicativo passou da reserva da imagem")

    . = 0x40000000;
    .text : { *(.inicio) *(.text._start) *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    .bss : { *(.bss*) *(COMMON) }
    ASSERT(. <= 0x40F00000, "bss passou da area reservada para os aplicativos")

    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
