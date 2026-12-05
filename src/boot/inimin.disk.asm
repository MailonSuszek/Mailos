; ============================================================================
; Mailos Beta v0.1 - Bootloader de DISCO, estagio 1 (setor 0, 512 bytes)
; O BIOS carrega este setor em 0x7C00 ao iniciar por um disco rigido.
; Le o estagio 2 de disco (inicio.disk, blocos 275..282 do UltraFS) para
; 0x00008000 usando int 0x13 AH=0x42 (EDD) e salta para ele.
; Gravado no bloco 0 pelo comando "instalar" (junto da assinatura AA55).
; ============================================================================
[BITS 16]
[ORG 0x7C00]

ESTAGIO2_BLOCO   equ 275            ; primeiro bloco do inicio.disk
ESTAGIO2_SETORES equ 8              ; 8 * 512 = 4096 bytes reservados

inicio:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7000
    sti
    mov [0x7B00], dl                 ; unidade de boot (disco rigido)

    ; le o estagio 2: LBA 275, 8 setores -> 0x0800:0000 (fisico 0x8000)
    mov si, dap
    mov ah, 0x42
    mov dl, [0x7B00]
    int 0x13
    jc .erro

    mov dl, [0x7B00]
    jmp 0x0000:0x8000

.erro:
    cli
    hlt
    jmp $

; DAP para int13 AH=42
dap:
    db 0x10, 0
    dw ESTAGIO2_SETORES              ; contagem de setores
    dw 0                             ; offset do buffer
    dw 0x0800                        ; segmento do buffer (0x8000 fisico)
    dd ESTAGIO2_BLOCO                ; LBA baixo
    dd 0                             ; LBA alto

times 510 - ($ - $$) db 0
dw 0xAA55
