; Mailos Beta v0.1 - carga da GDT e do TSS
[BITS 32]

global gdt_carregar
global tss_carregar

gdt_carregar:
    mov eax, [esp + 4]
    lgdt [eax]
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    jmp 0x08:.recarregar
.recarregar:
    ret

tss_carregar:
    mov ax, [esp + 4]
    ltr ax
    ret

section .note.GNU-stack noalloc noexec nowrite progbits
