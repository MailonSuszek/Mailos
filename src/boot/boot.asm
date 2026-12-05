; ============================================================================
; Mailos Beta v0.1 - Construcao 0.3.2026
; Bootloader de primeiro estagio (16 bits reais)
; Carregado pelo El Torito em emulacao de disquete de 1.44 MB.
; Carrega o nucleo cru a partir do setor 1 para 0x00010000.
; ============================================================================
[BITS 16]
[ORG 0x7C00]

%ifndef KERNEL_SECTORS
%define KERNEL_SECTORS 512
%endif

KERNEL_LOAD_SEG   equ 0x1000       ; 0x10000 fisico
MEM_MAP           equ 0x5000       ; magia + quantidade + entradas E820
VIDEO_INFO        equ 0x6000       ; informacoes VBE para o nucleo
BOOT_STACK        equ 0x7000

inicio:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, BOOT_STACK
    sti
    mov [unidade_boot], dl

    mov si, msg_inicio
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

; ---------------------------------------------------------------------------
; Impressao de mensagens durante o boot (BIOS int 10h)
; ---------------------------------------------------------------------------
imprimir:
    lodsb
    test al, al
    jz .fim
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

; ---------------------------------------------------------------------------
; A20
; ---------------------------------------------------------------------------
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
; Mapa de memoria E820 -> 0x5000
; Layout: "PMEM" (4), quantidade (4), entradas de 24 bytes
; ---------------------------------------------------------------------------
obter_mapa_memoria:
    mov dword [MEM_MAP], 0x504D454D
    mov dword [MEM_MAP + 4], 0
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
    cmp dword [di + 16], 0        ; entrada invalida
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
    ret

; ---------------------------------------------------------------------------
; Carrega o nucleo setor a setor (LBA 1..)
; Geometria de disquete 1.44 MB: 18 setores, 2 cabecas, 80 cilindros.
; ---------------------------------------------------------------------------
carregar_nucleo:
    mov ax, KERNEL_LOAD_SEG
    mov es, ax
    mov dword [lba], 1
    mov word [restantes], KERNEL_SECTORS
    mov byte [tentativas], 0

.ler_setor:
    cmp word [restantes], 0
    je .ok
    mov eax, [lba]
    xor edx, edx
    mov ecx, 18
    div ecx                       ; eax = lba / 18, edx = lba % 18
    mov cl, dl
    inc cl                        ; setor CHS (1..18)
    xor edx, edx
    mov ebx, 2
    div ebx                       ; eax = cilindro, edx = cabeca
    mov dh, dl
    mov ch, al
    ; cilindro maximo 79, portanto bits altos de CL sao zero
    mov dl, [unidade_boot]
    mov ax, 0x0201
    mov bx, 0
    int 0x13
    jnc .proximo
    ; tenta reinicializar o disco e repetir
    inc byte [tentativas]
    cmp byte [tentativas], 3
    jae imprimir_erro
    xor ah, ah
    mov dl, [unidade_boot]
    int 0x13
    jmp .ler_setor

.proximo:
    mov byte [tentativas], 0
    mov ax, es
    add ax, 0x20                  ; 512 bytes = 32 paragrafos
    mov es, ax
    inc dword [lba]
    dec word [restantes]
    mov si, msg_ponto
    call imprimir
    jmp .ler_setor
.ok:
    mov si, msg_ok
    call imprimir
    ret

; ---------------------------------------------------------------------------
; Video VBE (modo de video) - sempre inicia em modo grafico, sem fallback texto.
; Tenta modos 32bpp com framebuffer linear (melhor para pior).
; Estrutura em 0x6000:
;   +0  "VID1"
;   +4  endereco linear do framebuffer
;   +8  largura (u16)
;   +10 altura (u16)
;   +12 pitch em bytes (u16)
;   +14 bpp (u8)
;   +15 ativo (u8)
; ---------------------------------------------------------------------------
configurar_video:
    mov dword [VIDEO_INFO], 0x44495631
    mov byte [VIDEO_INFO + 15], 0

    ; tenta modos VBE 32bpp (video) - nunca cai para modo texto
    mov si, modos_video
.tentar:
    lodsw
    test ax, ax
    jz .fim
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
    test ax, 0x0080               ; framebuffer linear disponivel
    jz .tentar
    ; define o modo com linear framebuffer
    mov bx, cx
    or bx, 0x4000
    mov ax, 0x4F02
    int 0x10
    cmp ax, 0x004F
    jne .tentar
    ; consulta novamente as informacoes
    mov ax, 0x4F01
    mov di, 0x5700
    int 0x10
    cmp ax, 0x004F
    jne .tentar
    mov eax, [0x5700 + 40]
    test eax, eax
    jz .tentar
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
.fim:
    ret

; ---------------------------------------------------------------------------
; GDT e entrada em modo protegido
; ---------------------------------------------------------------------------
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
    jmp 0x00010000

gdt_inicio:
    dq 0
    dq 0x00CF9A000000FFFF         ; codigo de nucleo 0x08
    dq 0x00CF92000000FFFF         ; dados de nucleo  0x10
gdt_fim:
gdt_desc:
    dw gdt_fim - gdt_inicio - 1
    dd gdt_inicio

; ---------------------------------------------------------------------------
; Dados
; ---------------------------------------------------------------------------
unidade_boot db 0
tentativas   db 0
lba          dd 0
restantes    dw 0
; modos VBE 32bpp (ordem de preferencia): 1280x1024, 1024x768, 800x600, 640x480
modos_video  dw 0x011B, 0x0118, 0x0115, 0x0112, 0
msg_inicio   db 13, 10, "Mailos Beta v0.1 - Construcao 0.3.2026", 13, 10, "Carregando nucleo...", 0
msg_ponto    db ".", 0
msg_ok       db " OK", 13, 10, 0
msg_erro     db 13, 10, "Falha ao carregar o nucleo do disco.", 13, 10, 0

times 510 - ($ - $$) db 0
dw 0xAA55
