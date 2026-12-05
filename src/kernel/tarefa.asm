; Mailos Beta v0.1 - troca de contexto entre tarefas de nucleo
[BITS 32]

global trocar_contexto
global tarefa_trampolim
extern tarefa_executar_inicial

section .text

; void trocar_contexto(u32 *salvar_esp, u32 novo_esp)
; Salva os registradores preservados pela ABI e troca de pilha.
trocar_contexto:
    push ebp
    push ebx
    push esi
    push edi
    mov eax, [esp + 20]
    mov [eax], esp
    mov esp, [esp + 24]
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret

; Primeira entrada de uma tarefa nova. A pilha preparada aponta para ca.
tarefa_trampolim:
    sti
    cld
    call tarefa_executar_inicial
.halt:
    cli
    hlt
    jmp .halt

section .note.GNU-stack noalloc noexec nowrite progbits
