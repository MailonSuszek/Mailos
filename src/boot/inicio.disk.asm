; ============================================================================
; Mailos Beta v0.1 - Bootloader estagio 2 de DISCO (inicio.disk)
; Carregado em 0x00008000 pelo inimin.disk (setor 0 do disco) a partir dos
; blocos 275..282. Le o cabecalho de boot (bloco 274, magia "MBOT"), carrega
; o nucleo para 0x00010000 e o shell para 0x00080000 direto dos blocos
; reservados do UltraFS, obtem o mapa E820, configura VBE 1024x768x32 e
; entra em modo protegido. Layout (ver src/include/ultra.h):
;   bloco 274 cabecalho MBOT | 275 estagio 2 | 283 nucleo | 1179 shell
; ============================================================================
[BITS 16]
[ORG 0x8000]

KERNEL_LOAD_SEG   equ 0x1000       ; 0x10000 fisico
KERNEL_INFO       equ 0x4FF4       ; legado: tamanho do nucleo carregado
MEM_MAP           equ 0x5000       ; magia + quantidade + entradas E820
SHELL_INFO        equ 0x4FF8       ; legado: tamanho do shell carregado
ORIGEM_BOOT       equ 0x4FEC       ; legado: 1=ISO, 2=disco
SHELL_LOAD_SEG    equ 0x8000       ; 0x00080000 fisico (fora do nucleo)
VIDEO_INFO        equ 0x6000       ; informacoes VBE
BOOT_INFO         equ 0x4F00       ; manifesto bootloader -> nucleo (bootinfo.h)
INFO_BOOT_MAGIA   equ 0x544F4F42   ; "BOOT" (manifesto bootinfo.h)
BOOT_VERSAO       equ 3           ; 3 = manifesto com imagem e campos da ISO
BOOT_STACK        equ 0x7000

BUF               equ 0x9000       ; buffer de 1 setor (cabecalho de boot)
BUF_SEG           equ 0x0900
SETOR             equ 512

BOOT_CABECALHO    equ 274          ; bloco do cabecalho "MBOT"
BOOT_NUCLEO       equ 283          ; primeiro bloco do nucleo
BOOT_SHELL        equ 1179         ; primeiro bloco do shell
BOOT_MAGIA        equ 0x544F424D   ; "MBOT" (little-endian)
NUCLEO_MAX        equ 896          ; setores maximos do nucleo (448 KB)
SHELL_MAX         equ 128          ; setores maximos do shell (64 KB)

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

    call habilitar_a20
    call obter_mapa_memoria
    call carregar_nucleo
    call carregar_shell
    call configurar_video
    call publicar_info_boot
    call entrar_protegido

.halt:
    cli
    hlt
    jmp .halt

falha_boot:
    cli
    hlt
    jmp falha_boot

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
; DISCO: le um setor de 512 bytes (LBA em eax) para segmento si / offset di
; usando int 0x13 AH=0x42 (EDD) na unidade de boot. CF=1 em erro.
; ---------------------------------------------------------------------------
disco_ler_setor:
    mov [dap_lba_lo], eax
    mov dword [dap_lba_hi], 0
    mov [dap_buf_seg], si
    mov [dap_buf_off], di
    mov si, dap
    mov ah, 0x42
    mov dl, [unidade_boot]
    int 0x13
    ret

; Cabecalho de boot (bloco 274) -> BUF: +0 magia "MBOT", +4 nucleo_setores,
; +8 nucleo_tamanho, +12 shell_setores, +16 shell_tamanho, +20 estagio2_setores
; ---------------------------------------------------------------------------
carregar_nucleo:
    mov dword [KERNEL_INFO], 0
    mov dword [ORIGEM_BOOT], 2      ; iniciado pelo disco
    mov eax, BOOT_CABECALHO
    mov si, BUF_SEG
    xor di, di
    call disco_ler_setor
    jc falha_boot
    cmp dword [BUF], BOOT_MAGIA
    jne falha_boot
    mov eax, [BUF + 4]             ; nucleo_setores
    test eax, eax
    jz falha_boot
    cmp eax, NUCLEO_MAX
    ja falha_boot
    mov eax, [BUF + 8]             ; nucleo_tamanho
    mov [KERNEL_INFO], eax
    mov eax, [BUF + 4]             ; nucleo_setores outra vez
    mov dword [k_restantes], eax
    mov dword [k_nucleo_lba], BOOT_NUCLEO
    mov word [k_dest_seg], KERNEL_LOAD_SEG
.ler_setor:
    cmp dword [k_restantes], 0
    je .ok
    mov eax, [k_nucleo_lba]
    mov si, [k_dest_seg]
    xor di, di
    call disco_ler_setor
    jnc .proximo
    jmp falha_boot
.proximo:
    add word [k_dest_seg], SETOR / 16    ; +512 bytes
    inc dword [k_nucleo_lba]
    dec dword [k_restantes]
    jmp .ler_setor
.ok:
    ret

; ---------------------------------------------------------------------------
; Le o shell de usuario dos blocos reservados (BOOT_SHELL) para 0x00080000.
; Cabecalho ainda esta em BUF. Nao falha o boot se invalido (tamanho 0).
; ---------------------------------------------------------------------------
carregar_shell:
    mov dword [SHELL_INFO], 0
    cmp dword [BUF], BOOT_MAGIA
    jne .fim
    mov eax, [BUF + 12]            ; shell_setores
    test eax, eax
    jz .fim
    cmp eax, SHELL_MAX
    ja .fim
    mov eax, [BUF + 16]            ; shell_tamanho
    test eax, eax
    jz .fim
    mov [SHELL_INFO], eax
    mov eax, [BUF + 12]
    mov dword [k_restantes], eax
    mov dword [k_nucleo_lba], BOOT_SHELL
    mov word [k_dest_seg], SHELL_LOAD_SEG
.ler_setor:
    cmp dword [k_restantes], 0
    je .ok
    mov eax, [k_nucleo_lba]
    mov si, [k_dest_seg]
    xor di, di
    call disco_ler_setor
    jnc .proximo
    mov dword [SHELL_INFO], 0
    jmp .fim
.proximo:
    add word [k_dest_seg], SETOR / 16    ; +512 bytes
    inc dword [k_nucleo_lba]
    dec dword [k_restantes]
    jmp .ler_setor
.ok:
.fim:
    ret

; ---------------------------------------------------------------------------
; Manifesto em 0x4F00 consumido por bootinfo.c (offsets fixos):
;   +0 magia +4 versao +8 origem +12 nucleo_endereco +16 nucleo_tamanho
;   +20 shell_endereco +24 shell_tamanho +28 mapa_memoria +32 video
;   +36 imagem_endereco +40 imagem_tamanho (versao 2; 0 = sem logo)
; Os valores legados em 0x4FEC/0x4FF4/0x4FF8 continuam sendo gravados para
; um nucleo antigo conseguir iniciar por este mesmo bootloader.
; ---------------------------------------------------------------------------
publicar_info_boot:
    mov dword [BOOT_INFO + 0], INFO_BOOT_MAGIA
    mov dword [BOOT_INFO + 4], BOOT_VERSAO
    mov dword [BOOT_INFO + 8], 2              ; iniciado pelo disco
    mov dword [BOOT_INFO + 12], 0x00010000
    mov eax, [KERNEL_INFO]
    mov [BOOT_INFO + 16], eax
    mov dword [BOOT_INFO + 20], 0x00080000
    mov eax, [SHELL_INFO]
    mov [BOOT_INFO + 24], eax
    mov dword [BOOT_INFO + 28], MEM_MAP
    mov dword [BOOT_INFO + 32], VIDEO_INFO
    mov dword [BOOT_INFO + 36], 0     ; boot por disco nao carrega a logo
    mov dword [BOOT_INFO + 40], 0
    mov dword [BOOT_INFO + 44], 0     ; nem carrega a ISO (o disco e o proprio VFS)
    mov dword [BOOT_INFO + 48], 0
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

; descritor de enderecamento de pacote (DAP) para int 0x13 AH=0x42
dap:
    db 0x10, 0                 ; tamanho, reservado
dap_contagem  dw 1             ; numero de setores
dap_buf_off   dw 0             ; offset do buffer
dap_buf_seg   dw 0             ; segmento do buffer
dap_lba_lo    dd 0             ; LBA (32 bits baixo)
dap_lba_hi    dd 0             ; LBA (32 bits alto)

unidade_boot   db 0
k_dest_seg     dw 0
k_nucleo_lba   dd 0
k_restantes    dd 0



; modos Bochs VBE (QEMU) e modos VBE padrao, todos 32 bpp
modos_video    dw 0x0144, 0x0143, 0x0142, 0x0118, 0x0112, 0
