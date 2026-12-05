; ============================================================================
; Mailos Beta v0.1 - Bootloader estagio 2
; Carregado em 0x00008000. Obtem mapa E820, carrega o nucleo (LBA 17) em
; 0x00010000, configura VBE 1024x768x32 e entra em modo protegido.
; ============================================================================
[BITS 16]
[ORG 0x8000]

KERNEL_LBA        equ 17
KERNEL_LOAD_SEG   equ 0x1000       ; 0x10000 fisico
MEM_MAP           equ 0x5000       ; magia + quantidade + entradas E820
VIDEO_INFO        equ 0x6000       ; informacoes VBE
BOOT_STACK        equ 0x7000

%ifndef KERNEL_SECTORS
%define KERNEL_SECTORS 512
%endif

inicio:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, BOOT_STACK
    sti
    mov dl, [0x7B00]
    mov [unidade_boot], dl

    mov al, '2'
    out 0xE9, al
    mov si, msg_estagio2
    call imprimir

    call habilitar_a20
    call obter_mapa_memoria
    call carregar_nucleo
    call configurar_video
    call entrar_protegido

.halt:
    cli
    hlt
    jmp .halt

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

imprimir_erro:
    mov si, msg_erro
    call imprimir
    jmp $

habilitar_a20:
    mov ax, 0x2401
    int 0x15
    jc .porta
    mov ax, 0x2402
    int 0x15
    jc .porta
    test ax, ax
    jnz .ok
.porta:
    in al, 0x92
    or al, 0x02
    and al, 0xFE
    out 0x92, al
.ok:
    ret

; ---------------------------------------------------------------------------
; E820 -> 0x5000: "PMEM", quantidade, entradas de 24 bytes
; ---------------------------------------------------------------------------
obter_mapa_memoria:
    mov dword [MEM_MAP], 0x504D454D
    mov dword [MEM_MAP + 4], 0
    xor ax, ax
    mov es, ax
    mov ds, ax
    mov di, MEM_MAP + 8
    xor ebx, ebx
    xor bp, bp
.loop:
    mov eax, 0xE820
    mov edx, 0x534D4150
    mov ecx, 24
    int 0x15
    jc .fim
    cmp eax, 0x534D4150
    jne .fim
    cmp dword [di + 16], 0
    je .proxima
    inc bp
    add di, 24
.proxima:
    cmp bp, 32
    jae .fim
    test ebx, ebx
    jnz .loop
.fim:
    mov [MEM_MAP + 4], bp
    test bp, bp
    jnz .ret
    ; fallback E801/88h caso E820 nao esteja disponivel
    mov ax, 0xE801
    int 0x15
    jc .ret
    test ax, ax
    jnz .e801
    mov ax, cx
    mov bx, dx
.e801:
    movzx eax, ax
    movzx ebx, bx
    add eax, ebx
    shl eax, 10
    mov dword [MEM_MAP + 8], 0x00100000
    mov dword [MEM_MAP + 12], 0
    mov dword [MEM_MAP + 16], eax
    mov dword [MEM_MAP + 20], 0
    mov dword [MEM_MAP + 24], 1
    mov dword [MEM_MAP + 28], 0
    mov dword [MEM_MAP + 4], 1
.ret:
    ret

; ---------------------------------------------------------------------------
; Le o nucleo setor a setor a partir do LBA 17
; ---------------------------------------------------------------------------
carregar_nucleo:
    mov word [segmento_destino], KERNEL_LOAD_SEG
    mov dword [lba], KERNEL_LBA
    mov word [restantes], KERNEL_SECTORS
    mov byte [tentativas], 0

.ler_setor:
    cmp word [restantes], 0
    je .ok
    xor ax, ax
    mov es, ax
    mov ax, [segmento_destino]
    mov es, ax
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
    mov dl, [unidade_boot]
    mov ax, 0x0201
    mov bx, 0
    int 0x13
    jnc .proximo
    inc byte [tentativas]
    cmp byte [tentativas], 3
    jae imprimir_erro
    xor ah, ah
    mov dl, [unidade_boot]
    int 0x13
    jmp .ler_setor
.proximo:
    mov byte [tentativas], 0
    mov ax, [segmento_destino]
    add ax, 0x20
    mov [segmento_destino], ax
    inc dword [lba]
    dec word [restantes]
    mov al, '.'
    out 0xE9, al
    jmp .ler_setor
.ok:
    mov si, msg_ok
    call imprimir
    ret

; ---------------------------------------------------------------------------
; VBE 1024x768x32 (fallback 640x480x32; senao modo texto 80x25)
; Estrutura em 0x6000:
;   +0 "VID1" +4 framebuffer +8 largura +10 altura +12 pitch +14 bpp +15 ativo
; ---------------------------------------------------------------------------
configurar_video:
    mov dword [VIDEO_INFO], 0x44495631
    mov byte [VIDEO_INFO + 15], 0
    mov ax, 0x0003
    int 0x10

    mov si, modos_video
.tentar:
    xor ax, ax
    mov es, ax
    lodsw
    test ax, ax
    jz .texto
    mov cx, ax
    push si
    mov ax, 0x4F01
    mov di, 0x5700
    int 0x10
    pop si
    cmp ax, 0x004F
    jne .tentar
    mov al, [0x5700 + 25]
    cmp al, 32
    jne .tentar
    mov ax, [0x5700]
    test ax, 0x0001
    jz .tentar
    test ax, 0x0080
    jz .tentar
    mov bx, cx
    or bx, 0x4000
    mov ax, 0x4F02
    int 0x10
    cmp ax, 0x004F
    jne .tentar
    xor ax, ax
    mov es, ax
    mov ax, 0x4F01
    mov di, 0x5700
    int 0x10
    cmp ax, 0x004F
    jne .texto
    mov eax, [0x5700 + 40]
    test eax, eax
    jz .texto
    mov [VIDEO_INFO + 4], eax
    mov ax, [0x5700 + 18]
    mov [VIDEO_INFO + 8], ax
    mov ax, [0x5700 + 20]
    mov [VIDEO_INFO + 10], ax
    mov ax, [0x5700 + 16]
    mov [VIDEO_INFO + 12], ax
    mov al, [0x5700 + 25]
    mov [VIDEO_INFO + 14], al
    mov byte [VIDEO_INFO + 15], 1
    ret
.texto:
    mov ax, 0x0003
    int 0x10
    ret

entrar_protegido:
    cli
    lgdt [gdt_desc]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp 0x08:modo_protegido

[BITS 32]
modo_protegido:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x00090000
    jmp 0x08:0x00010000

gdt_inicio:
    dq 0
    dq 0x00CF9A000000FFFF
    dq 0x00CF92000000FFFF
gdt_fim:
gdt_desc:
    dw gdt_fim - gdt_inicio - 1
    dd gdt_inicio

unidade_boot      db 0
tentativas        db 0
segmento_destino  dw 0
lba               dd 0
restantes         dw 0
; modos Bochs VBE (QEMU) e modos VBE padrao, todos 32 bpp
modos_video  dw 0x0144, 0x0143, 0x0142, 0x0118, 0x0112, 0
msg_estagio2 db 13, 10, "Mailos: estagio 2", 13, 10, 0
msg_ponto    db ".", 0
msg_ok       db " OK", 13, 10, 0
msg_erro     db 13, 10, "Falha ao carregar o nucleo.", 13, 10, 0
