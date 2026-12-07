/* Programa de usuario avulso (ring 3), como o gerenciador de atualizacoes:
 * binario plano carregado em 0x40000000, sem a secao .app do shell. */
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
