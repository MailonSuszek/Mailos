; Mailos - dados da atualizacao embutidos no nucleo.
; O compilar.sh gera antes da ligacao: build/pacote_nome.txt (ex.:
; "0_11_2026_a.auto"), build/pacote_manifesto.txt e build/gere.atua.
; O comando "instalar" usa estes bytes para gravar /atualizacao no disco
; Ultra (gere.atua e o pacote .auto regenerado em tar).
BITS 32
SECTION .rodata
GLOBAL pacote_nome
GLOBAL pacote_nome_fim
GLOBAL pacote_manifesto
GLOBAL pacote_manifesto_fim
GLOBAL gere_atua
GLOBAL gere_atua_fim
pacote_nome:
    incbin "build/pacote_nome.txt"
pacote_nome_fim:
pacote_manifesto:
    incbin "build/pacote_manifesto.txt"
pacote_manifesto_fim:
gere_atua:
    incbin "build/gere.atua"
gere_atua_fim:
