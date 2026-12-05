; ============================================================================
; Mailos Beta v0.1 - Bootloader estagio 1 (512 bytes, El Torito SEM emulacao)
; Arquivo de boot no-emulation: o BIOS carrega apenas este setor em 0x7C00.
; Le o estagio 2 (arquivo separado /INICIO/INICIO.MAI) direto do CD-ROM
; (ISO9660, int 0x13 AH=0x42, setores de 2048) para 0x00008000 e salta.
; ============================================================================
[BITS 16]
[ORG 0x7C00]

CD_BUF     equ 0x9000
CD_BUF_SEG equ 0x0900
CD_SETOR   equ 2048

inicio:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7000
    sti
    mov [0x7B00], dl                 ; unidade de boot (CD-ROM)

    mov al, '1'
    out 0xE9, al

    ; PVD no setor 16 -> CD_BUF
    mov eax, 16
    mov si, CD_BUF_SEG
    xor di, di
    call cd_ler_setor
    jc .erro
    mov eax, [CD_BUF + 156 + 2]      ; LBA diretorio raiz
    mov ecx, [CD_BUF + 156 + 10]     ; tamanho diretorio raiz
    mov esi, nome_boot
    call iso9660_buscar              ; -> /INICIO
    jc .erro
    mov esi, nome_estagio2
    call iso9660_buscar              ; -> /INICIO/INICIO.MAI (eax=LBA ecx=len)
    jc .erro

    ; setores = (ecx+2047)/2048 ; dest 0x8000 (seg 0x0800)
    add ecx, CD_SETOR - 1
    shr ecx, 11
    mov bx, 0x0800
.ler:
    test ecx, ecx
    jz .carregado
    push ecx
    mov si, bx
    xor di, di
    call cd_ler_setor
    pop ecx
    jc .erro
    add bx, CD_SETOR / 16            ; +2048 bytes
    inc eax
    dec ecx
    jmp .ler

.carregado:
    mov dl, [0x7B00]
    jmp 0x0000:0x8000

.erro:
    mov si, msg_erro
    call imprimir
    cli
    hlt
    jmp $

; cd_ler_setor: eax=LBA, si=seg, di=off (int13 AH=42); CF=1 erro
cd_ler_setor:
    mov [dap_lba], eax
    mov [dap_buf_seg], si
    mov [dap_buf_off], di
    mov si, dap
    mov ah, 0x42
    mov dl, [0x7B00]
    int 0x13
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

; DAP para int13 AH=42 (contagem fixa 1; lba alto sempre 0 em CD)
dap:
    db 0x10, 0
    dw 1                             ; contagem
dap_buf_off dw 0
dap_buf_seg dw 0
dap_lba     dd 0
    dd 0

nome_boot     db "INICIO", 0
nome_estagio2 db "INICIO.MAI", 0
msg_erro      db "Erro no estagio 2.", 13, 10, 0

iso_lba  dd 0
iso_n    dd 0

times 512 - ($ - $$) db 0
