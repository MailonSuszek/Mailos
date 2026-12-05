; Mailos Beta v0.1 - entrada em modo usuario (ring 3)
[BITS 32]

global entrar_usuario

section .text

; void entrar_usuario(u32 eip, u32 esp_usuario, u32 cs, u32 ss)
; Troca para ring 3 com pilha e segmentos de dados de usuario via iret.
entrar_usuario:
    mov ebx, [esp + 4]      ; eip de usuario
    mov ecx, [esp + 8]      ; esp de usuario
    mov edx, [esp + 12]     ; cs de usuario (0x1B)
    mov eax, [esp + 16]     ; ss/dados de usuario (0x23)
    cli
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    push eax                ; ss
    push ecx                ; esp
    push dword 0x202        ; eflags: IF=1
    push edx                ; cs
    push ebx                ; eip
    iretd

section .note.GNU-stack noalloc noexec nowrite progbits
