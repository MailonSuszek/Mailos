/* Imagem de usuario (ring 3): binario plano separado com o shell e o
 * servidor grafico; o cabecalho .inicio (mailos_abi.h) aponta a entrada
 * de cada programa e leva magia/versao da ABI. */
OUTPUT_FORMAT(elf32-i386)
ENTRY(_start)
SECTIONS
{
    . = 0x40000000;
    .text : { *(.inicio) *(.text._start) *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    .bss : { *(.bss*) *(COMMON) }
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
