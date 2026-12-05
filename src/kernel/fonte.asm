; Mailos - fonte bitmap embutida a partir de arquivo .fnt
; O arquivo src/fonts/mailos-12x24.fnt contem 256 glifos de 12x24 (48 bytes cada = 12288 bytes).
BITS 32
SECTION .rodata
GLOBAL fonte_mailos_12x24
GLOBAL fonte_mailos_12x24_fim
fonte_mailos_12x24:
    incbin "src/fonts/mailos-12x24.fnt"
fonte_mailos_12x24_fim:
