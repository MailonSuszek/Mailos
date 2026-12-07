; Mailos - dados da atualizacao embutidos no nucleo.
; O compilar.sh gera antes da ligacao: build/pacote_nome.txt (ex.:
; "0_12_2026_a.auto"), build/pacote_manifesto.txt e build/gere.atua.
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
GLOBAL gfx_gfx
GLOBAL gfx_gfx_fim
GLOBAL libgfx_gfx
GLOBAL libgfx_gfx_fim
GLOBAL fer_fer
GLOBAL fer_fer_fim
GLOBAL libfer_fer
GLOBAL libfer_fer_fim
GLOBAL janela_jan
GLOBAL janela_jan_fim
GLOBAL libjanela_jan
GLOBAL libjanela_jan_fim
GLOBAL imagem_img
GLOBAL imagem_img_fim
GLOBAL libimagem_img
GLOBAL libimagem_img_fim
GLOBAL texto_str
GLOBAL texto_str_fim
GLOBAL libtexto_str
GLOBAL libtexto_str_fim
GLOBAL console_con
GLOBAL console_con_fim
GLOBAL libconsole_con
GLOBAL libconsole_con_fim
GLOBAL memoria_mem
GLOBAL memoria_mem_fim
GLOBAL libmemoria_mem
GLOBAL libmemoria_mem_fim
GLOBAL eventos_evt
GLOBAL eventos_evt_fim
GLOBAL libeventos_evt
GLOBAL libeventos_evt_fim
GLOBAL logo_img
GLOBAL logo_img_fim
GLOBAL inimin_iso
GLOBAL inimin_iso_fim
GLOBAL inicio_iso
GLOBAL inicio_iso_fim
GLOBAL arquivos_sapp
GLOBAL arquivos_sapp_fim
pacote_nome:
    incbin "build/pacote_nome.txt"
pacote_nome_fim:
pacote_manifesto:
    incbin "build/pacote_manifesto.txt"
pacote_manifesto_fim:
gere_atua:
    incbin "build/gere.atua"
gere_atua_fim:
gfx_gfx:
    incbin "grafico/gfx.gfx"
gfx_gfx_fim:
libgfx_gfx:
    incbin "build/libgfx.gfx"
libgfx_gfx_fim:
fer_fer:
    incbin "grafico/fer.fer"
fer_fer_fim:
libfer_fer:
    incbin "build/libfer.fer"
libfer_fer_fim:
janela_jan:
    incbin "grafico/janela.jan"
janela_jan_fim:
libjanela_jan:
    incbin "build/libjanela.jan"
libjanela_jan_fim:
imagem_img:
    incbin "grafico/imagem.img"
imagem_img_fim:
libimagem_img:
    incbin "build/libimagem.img"
libimagem_img_fim:
texto_str:
    incbin "bibliotecas/texto.str"
texto_str_fim:
libtexto_str:
    incbin "build/libtexto.str"
libtexto_str_fim:
console_con:
    incbin "bibliotecas/console.con"
console_con_fim:
libconsole_con:
    incbin "build/libconsole.con"
libconsole_con_fim:
memoria_mem:
    incbin "bibliotecas/memoria.mem"
memoria_mem_fim:
libmemoria_mem:
    incbin "build/libmemoria.mem"
libmemoria_mem_fim:
eventos_evt:
    incbin "bibliotecas/eventos.evt"
eventos_evt_fim:
libeventos_evt:
    incbin "build/libeventos.evt"
libeventos_evt_fim:
; arquivos que a ISO tambem tem (o pacote espelha a ISO inteira)
logo_img:
    incbin "imagem/logo.img"
logo_img_fim:
inimin_iso:
    incbin "build/inimin.iso"
inimin_iso_fim:
inicio_iso:
    incbin "build/inicio.iso"
inicio_iso_fim:
arquivos_sapp:
    incbin "build/arquivos.sapp"
arquivos_sapp_fim:
