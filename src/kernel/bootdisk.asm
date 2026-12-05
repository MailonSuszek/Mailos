; Mailos - bootloaders de disco (inimin.disk/inicio.disk) embutidos no nucleo.
; Montados pelo compilar.sh a partir de src/boot/*.disk.asm ANTES deste arquivo;
; o comando "instalar" usa estes bytes na area de boot e na pasta disco/ do
; disco Ultra. Os bootloaders do CD ficam so na ISO (pasta iso/), nao no disco.
BITS 32
SECTION .rodata
GLOBAL disco_inimin
GLOBAL disco_inimin_fim
GLOBAL disco_inicio
GLOBAL disco_inicio_fim
disco_inimin:
    incbin "build/inimin.disk"
disco_inimin_fim:
disco_inicio:
    incbin "build/inicio.disk"
disco_inicio_fim:
