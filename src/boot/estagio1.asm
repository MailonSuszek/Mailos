; ============================================================================
; Mailos Beta v0.1 - Bootloader estagio 1 (512 bytes)
; Carrega o estagio 2 (16 setores) para 0x00008000 e transfere o controle.
; ============================================================================
[BITS 16]
[ORG 0x7C00]

SETORES_ESTAGIO2 equ 16
ESTAGIO2_SEG     equ 0x0800       ; 0x8000 fisico

inicio:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7000
    sti
    mov [0x7B00], dl              ; guarda a unidade de boot

    mov al, '1'
    out 0xE9, al
    mov si, msg
    call imprimir

    mov ax, ESTAGIO2_SEG
    mov es, ax
    mov dword [lba], 1
    mov word [restantes], SETORES_ESTAGIO2

.ler:
    cmp word [restantes], 0
    je .iniciar
    mov eax, [lba]
    xor edx, edx
    mov ecx, 18
    div ecx
    mov cl, dl
    inc cl
    xor edx, edx
    mov ebx, 2
    div ebx
    mov dh, dl
    mov ch, al
    mov dl, [0x7B00]
    mov ax, 0x0201
    mov bx, 0
    int 0x13
    jc .erro
    mov ax, es
    add ax, 0x20
    mov es, ax
    inc dword [lba]
    dec word [restantes]
    jmp .ler

.erro:
    mov si, msg_erro
    call imprimir
    cli
    hlt
    jmp $

.iniciar:
    mov dl, [0x7B00]
    jmp 0x0000:0x8000

imprimir:
    lodsb
    test al, al
    jz .fim
    out 0xE9, al
    mov ah, 0x0E
    mov bx, 0x0007
    int 0x10
    jmp imprimir
.fim:
    ret

lba       dd 0
restantes dw 0
msg       db "Mailos: estagio 1", 13, 10, 0
msg_erro  db "Erro no setor de boot.", 13, 10, 0

times 510 - ($ - $$) db 0
dw 0xAA55
