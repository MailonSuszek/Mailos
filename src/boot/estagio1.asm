; ============================================================================
; Mailos Beta v0.1 - Bootloader estagio 1 (512 bytes, El Torito SEM emulacao)
; Arquivo de boot no-emulation: o BIOS carrega apenas este setor em 0x7C00.
; Le o estagio 2 (arquivo separado /INICIO/ISO/INICIO.ISO) direto do CD-ROM
; (ISO9660, int 0x13 AH=0x42) para 0x00001000 e salta.
;
; Setores do dispositivo: 2048 (CD/DVD) ou 512 (ISO mapeada como disco USB,
; ex.: Ventoy). O tamanho e detectado pelo descritor primario ("CD001") e
; guardado em 0x7B04 como setores de 512 por setor da ISO (1 ou 4); o
; estagio 2 le esse valor.
;
; Falha: mostra um digito na tela e para (1=CD, 2=arquivo do estagio 2,
; 5=leitura do estagio 2).
; ============================================================================
[BITS 16]
[ORG 0x7C00]

CD_BUF     equ 0x9000
CD_BUF_SEG equ 0x0900
CD_SETOR   equ 2048
UNIDADE    equ 0x7B00
ESCALA     equ 0x7B04

inicio:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7000
    sti
    mov [UNIDADE], dl               ; unidade de boot

    ; PVD no setor 16 da ISO: tenta setores de 2048 e depois de 512
    mov dword [ESCALA], 1
    call ler_pvd
    jnc .pvd_ok
    mov dword [ESCALA], 4
    call ler_pvd
    jnc .pvd_ok
    mov al, '1'
    jmp .erro
.pvd_ok:
    mov eax, [CD_BUF + 156 + 2]      ; LBA diretorio raiz
    mov ecx, [CD_BUF + 156 + 10]     ; tamanho diretorio raiz
    mov esi, nome_inicio
    call iso9660_buscar              ; -> /INICIO
    jc .erro_inicio
    mov esi, nome_boot
    call iso9660_buscar              ; -> /INICIO/ISO
    jc .erro_inicio
    mov esi, nome_estagio2
    call iso9660_buscar              ; -> /INICIO/ISO/INICIO.ISO (eax=LBA ecx=len)
    jc .erro_inicio

    ; setores = (ecx+2047)/2048 ; dest 0x8000 (seg 0x0800)
    add ecx, CD_SETOR - 1
    shr ecx, 11
    mov bx, 0x0100
.ler:
    test ecx, ecx
    jz .carregado
    push ecx
    mov si, bx
    xor di, di
    call cd_ler_setor
    pop ecx
    jc .erro_ler
    add bx, CD_SETOR / 16            ; +2048 bytes
    inc eax
    dec ecx
    jmp .ler

.carregado:
    mov dl, [UNIDADE]
    jmp 0x0000:0x1000

.erro_inicio:
    mov al, '2'
    jmp .erro
.erro_ler:
    mov al, '5'
.erro:
    mov ah, 0x0E                    ; mostra o codigo e para
    mov bx, 0x0007
    int 0x10
.halt:
    cli
    hlt
    jmp .halt

; le o PVD (setor 16) e confere "CD001". CF=1 se nao for um PVD valido.
ler_pvd:
    mov eax, 16
    mov si, CD_BUF_SEG
    xor di, di
    call cd_ler_setor
    jc .nao
    cmp dword [CD_BUF + 1], 0x30304443   ; "CD00"
    jne .nao
    cmp byte [CD_BUF + 5], '1'
    jne .nao
    clc
    ret
.nao:
    stc
    ret

; cd_ler_setor: eax=LBA da ISO, si=seg, di=off (int13 AH=42); CF=1 erro.
; Converte para o LBA/contagem do dispositivo e tenta 3 vezes.
cd_ler_setor:
    push eax
    mov ecx, [ESCALA]
    mov [dap_contagem], cx
    mul ecx                         ; edx:eax; o lba alto fica 0
    mov [dap_lba], eax
    pop eax
    mov [dap_buf_seg], si
    mov [dap_buf_off], di
    push bp                         ; bp pode carregar ponteiros do chamador
    push eax                        ; o BIOS pode alterar eax no int13
    mov bp, 3
.tenta:
    mov si, dap
    mov ah, 0x42
    mov dl, [UNIDADE]
    int 0x13
    jnc .ok
    xor ah, ah                      ; reinicia o disco e tenta de novo
    mov dl, [UNIDADE]
    int 0x13
    dec bp
    jnz .tenta
    stc                             ; todas as tentativas falharam
.ok:
    pop eax
    pop bp
    ret

; iso9660_buscar: esi=nome, eax=LBA dir, ecx=tamanho dir
; CF=0 achou eax=LBA ecx=tamanho; CF=1 nao. Preserva ebx,edx,esi,edi,ebp.
iso9660_buscar:
    push ebx
    push edx
    push esi
    push edi
    push ebp
    mov ebp, esi
    add ecx, CD_SETOR - 1
    shr ecx, 11
    mov dword [iso_n], ecx
    mov dword [iso_lba], eax
    xor ebx, ebx                     ; setor atual
.setores:
    cmp ebx, [iso_n]
    jae .nada
    mov eax, [iso_lba]
    add eax, ebx
    push esi
    mov si, CD_BUF_SEG
    xor di, di
    call cd_ler_setor
    pop esi
    jc .nada
    mov edi, CD_BUF
    mov edx, CD_BUF + CD_SETOR
.regs:
    movzx eax, byte [edi]
    test al, al
    jz .prox
    movzx ecx, byte [edi + 32]
    lea esi, [edi + 33]
    push eax
    call nome_igual
    pop eax
    jnc .achou
    add edi, eax
    cmp edi, edx
    jb .regs
.prox:
    inc ebx
    jmp .setores
.achou:
    mov eax, [edi + 2]
    mov ecx, [edi + 10]
    clc
    jmp .sai
.nada:
    stc
.sai:
    pop ebp
    pop edi
    pop esi
    pop edx
    pop ebx
    ret

; nome_igual: esi=iso, procurado=ebp, ecx=len iso; CF=0 match (aceita ';1')
nome_igual:
    push esi
    push ebx
    push edx
    push ecx
    mov ebx, ebp
.laco:
    mov dl, [ebx]
    test dl, dl
    jz .fim_proc
    jcxz .nao
    cmp byte [esi], ';'
    je .nao
    cmp dl, [esi]
    jne .nao
    inc esi
    inc ebx
    dec ecx
    jmp .laco
.fim_proc:
    jcxz .sim
    cmp byte [esi], ';'
    je .sim
.nao:
    stc
    jmp .ret
.sim:
    clc
.ret:
    pop ecx
    pop edx
    pop ebx
    pop esi
    ret

; DAP para int13 AH=42 (lba alto sempre 0 em CD)
dap:
    db 0x10, 0
dap_contagem dw 1
dap_buf_off dw 0
dap_buf_seg dw 0
dap_lba     dd 0
    dd 0

nome_inicio   db "INICIO", 0
nome_boot     db "ISO", 0
nome_estagio2 db "INICIO.ISO", 0

iso_lba  dd 0
iso_n    dd 0

times 512 - ($ - $$) db 0
