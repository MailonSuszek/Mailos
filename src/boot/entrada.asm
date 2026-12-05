; ============================================================================
; Mailos Beta v0.1 - Ponto de entrada de 32 bits do nucleo
; ============================================================================
[BITS 32]

global _start
extern kmain
extern __bss_start
extern __bss_end

section .text.entrada
_start:
    cli
    cld
    mov al, 'K'
    out 0xE9, al
    mov esp, 0x00090000
    mov ebp, esp

    ; zera a area .bss (o binario cru nao a inclui)
    mov edi, __bss_start
    mov ecx, __bss_end
    sub ecx, edi
    xor eax, eax
    rep stosb

    call kmain

.halt:
    cli
    hlt
    jmp .halt

section .note.GNU-stack noalloc noexec nowrite progbits
