/* Mailos Beta v0.1 - mapa do nucleo */
ENTRY(_start)

SECTIONS
{
    . = 0x00010000;

    __texto_inicio = .;
    .text : ALIGN(4096)
    {
        *(.text.entrada)
        *(.text*)
    }
    __texto_fim = .;

    __rodata_inicio = .;
    .rodata : ALIGN(4096)
    {
        *(.rodata*)
    }
    __rodata_fim = .;

    __dados_inicio = .;
    .data : ALIGN(4096)
    {
        *(.data*)
    }
    __dados_fim = .;

    __bss_start = .;
    .bss (NOLOAD) : ALIGN(4096)
    {
        *(COMMON)
        *(.bss*)
    }
    __bss_end = .;
    _fim = .;

    ASSERT(_fim <= 0x00080000, "Nucleo muito grande: ultrapassou 0x80000")

    /DISCARD/ :
    {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
        *(.rel*)
    }
}
