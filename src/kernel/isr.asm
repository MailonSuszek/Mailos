; ============================================================================
; Mailos Beta v0.1 - stubs de excecoes, IRQs e chamada de sistema
; ============================================================================
[BITS 32]

extern tratar_interrupcao
global isr_tabela
global isr_chamada_sistema

section .text

%macro STUB_SEM_ERRO 1
global isr%1
isr%1:
    cli
    push dword 0
    push dword %1
    jmp isr_comum
%endmacro

%macro STUB_COM_ERRO 1
global isr%1
isr%1:
    cli
    push dword %1
    jmp isr_comum
%endmacro

STUB_SEM_ERRO 0
STUB_SEM_ERRO 1
STUB_SEM_ERRO 2
STUB_SEM_ERRO 3
STUB_SEM_ERRO 4
STUB_SEM_ERRO 5
STUB_SEM_ERRO 6
STUB_SEM_ERRO 7
STUB_COM_ERRO 8
STUB_SEM_ERRO 9
STUB_COM_ERRO 10
STUB_COM_ERRO 11
STUB_COM_ERRO 12
STUB_COM_ERRO 13
STUB_COM_ERRO 14
STUB_SEM_ERRO 15
STUB_SEM_ERRO 16
STUB_COM_ERRO 17
STUB_SEM_ERRO 18
STUB_SEM_ERRO 19
STUB_SEM_ERRO 20
STUB_COM_ERRO 21
STUB_SEM_ERRO 22
STUB_SEM_ERRO 23
STUB_SEM_ERRO 24
STUB_SEM_ERRO 25
STUB_SEM_ERRO 26
STUB_SEM_ERRO 27
STUB_SEM_ERRO 28
STUB_SEM_ERRO 29
STUB_SEM_ERRO 30
STUB_SEM_ERRO 31

STUB_SEM_ERRO 32
STUB_SEM_ERRO 33
STUB_SEM_ERRO 34
STUB_SEM_ERRO 35
STUB_SEM_ERRO 36
STUB_SEM_ERRO 37
STUB_SEM_ERRO 38
STUB_SEM_ERRO 39
STUB_SEM_ERRO 40
STUB_SEM_ERRO 41
STUB_SEM_ERRO 42
STUB_SEM_ERRO 43
STUB_SEM_ERRO 44
STUB_SEM_ERRO 45
STUB_SEM_ERRO 46
STUB_SEM_ERRO 47

isr_chamada_sistema:
    cli
    push dword 0
    push dword 0x80
    jmp isr_comum

isr_comum:
    ; pusha intacto (layout registros_t); segmentos salvos a parte e restaurados
    pusha
    push ds
    push es
    push fs
    push gs
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    lea eax, [esp + 16]        ; r = bloco pusha
    push eax
    call tratar_interrupcao
    add esp, 4
    pop gs
    pop fs
    pop es
    pop ds
    popa
    add esp, 8
    iretd

section .rodata
align 4
isr_tabela:
    dd isr0,  isr1,  isr2,  isr3,  isr4,  isr5,  isr6,  isr7
    dd isr8,  isr9,  isr10, isr11, isr12, isr13, isr14, isr15
    dd isr16, isr17, isr18, isr19, isr20, isr21, isr22, isr23
    dd isr24, isr25, isr26, isr27, isr28, isr29, isr30, isr31
    dd isr32, isr33, isr34, isr35, isr36, isr37, isr38, isr39
    dd isr40, isr41, isr42, isr43, isr44, isr45, isr46, isr47

section .note.GNU-stack noalloc noexec nowrite progbits
