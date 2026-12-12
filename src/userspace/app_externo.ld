/* Mailos Beta v0.1 - Aplicativo EXTERNO (.app), carregado pelo shell
 *
 * O .app fica em /aplicativos (disco) ou /iso/aplicativos (ISO) e e
 * carregado pela shell em 0x40FC0000 quando o usuario digita o comando que
 * ele declara. A area reservada da imagem de usuario vai ate 0x41000000
 * (src/include/usuario.h), entao o app cabe nos 128 KiB seguintes a ultima
 * secao .app_pacote do shell.ld.
 *
 * O comeco do binario e o cabecalho_app_t (mailos_abi.h): magia, versao,
 * comando, descricao e entrada. O shell le o cabecalho para saber o que
 * executar e o que mostrar em "ajuda".
 */
OUTPUT_FORMAT(elf32-i386)
ENTRY(_start)
SECTIONS
{
    . = 0x40FC0000;
    .text : { *(.inicio) *(.text._start) *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    .bss : { *(.bss*) *(COMMON) }
    ASSERT(. <= 0x40FE0000, "app externo passou da reserva de 128 KiB")
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
