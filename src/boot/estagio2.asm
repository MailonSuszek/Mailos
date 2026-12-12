; ============================================================================
; Mailos Beta v0.1 - Bootloader estagio 2 (El Torito sem emulacao, CD-ROM)
; Carregado em 0x00001000 pelo estagio 1 (lido do CD-ROM, arquivo separado).
; Obtem mapa E820, le o nucleo direto do CD-ROM (ISO9660: /NUCLEO/MAILOS.KRN)
; para 0x00010000, configura VBE 1024x768x32 e entra em modo protegido.
; ============================================================================
[BITS 16]
[ORG 0x1000]

KERNEL_LOAD_SEG   equ 0x1000       ; 0x10000 fisico
KERNEL_INFO       equ 0x4FF4       ; legado: tamanho do nucleo carregado
MEM_MAP           equ 0x5000       ; magia + quantidade + entradas E820
SHELL_INFO        equ 0x4FF8       ; legado: tamanho do shell carregado
SHELL_LOAD_SEG    equ 0x8000       ; 0x00080000 fisico (fora do nucleo)
ORIGEM_BOOT       equ 0x4FEC       ; legado: 1=ISO, 2=disco
VIDEO_INFO        equ 0x6000       ; informacoes VBE
BOOT_INFO         equ 0x4F00       ; manifesto bootloader -> nucleo (bootinfo.h)
INFO_BOOT_MAGIA   equ 0x544F4F42   ; "BOOT" (manifesto bootinfo.h)
BOOT_VERSAO       equ 3           ; 3 = manifesto com imagem e ISO na memoria
BOOT_STACK        equ 0x7000

NUCLEO_MAX_BYTES  equ 448 * 1024   ; 448 KiB, igual a reserva do boot de disco
SHELL_MAX_BYTES   equ 64 * 1024    ; 64 KiB (0x80000..0x90000)
; Logo opcional: carregado entre o shell e a EBDA (regiao reservada pelo PMM).
LOGO_LOAD         equ 0x00090000
LOGO_LOAD_SEG     equ 0x9000
LOGO_MAX_BYTES    equ 56 * 1024    ; 0xE000 (0x90000..0x9E000, abaixo da EBDA)
LOGO_INFO         equ 0x4FFC       ; legado/reservado: tamanho do logo

CD_BUF            equ 0x9000       ; buffer de 2048 bytes para setores do CD
CD_BUF_SEG        equ 0x0900
CD_SETOR          equ 2048

; ISO inteira na memoria (Gerenciador de Arquivos lista o conteudo do CD).
; O BIOS so escreve abaixo de 1 MB, entao le em lotes para 0x90000 e copia
; para 0x200000 com enderecos de 32 bits no modo "unreal".
ISO_LOAD          equ 0x00200000
ISO_STAGING       equ 0x00090000   ; area de lote (logo e carregada depois)
ISO_STAGING_SEG   equ 0x9000
; 8 setores = 16 KiB por lote: a leitura fica em 0x90000..0x94000. Lotes
; maiores chegavam a 0x98000, faixa que alguns BIOS (Ventoy/2012) usam.
ISO_LOTE_SETORES  equ 8
ISO_MAX_SETORES   equ 8192        ; 16 MiB, igual a BOOT_ISO_MAX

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
    mov dword [ORIGEM_BOOT], 1       ; iniciado pela ISO: atualizacao so no disco
    ; setores do dispositivo por setor da ISO (1 = CD 2048, 4 = disco USB
    ; de 512 bytes), detectado pelo estagio 1
    mov eax, [0x7B04]
    cmp eax, 4
    je .escala_ok
    mov eax, 1
.escala_ok:
    mov [iso_escala], eax

    call habilitar_a20
    mov si, m_a20
    call mensagem
    call obter_mapa_memoria
    mov si, m_mem
    call mensagem
    call carregar_nucleo
    mov si, m_krn
    call mensagem
    call carregar_shell
    mov si, m_shell
    call mensagem
    call carregar_iso
    mov si, m_iso
    call mensagem
    call carregar_logo
    mov si, m_logo
    call mensagem
    call configurar_video
    mov si, m_video
    call mensagem
    call copiar_logo_pm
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

; mensagem: ds:si = texto zero-terminado (int10 teletype, modo texto)
mensagem:
    mov ah, 0x0E
    mov bx, 0x0007
.laco:
    lodsb
    test al, al
    jz .fim
    int 0x10
    jmp .laco
.fim:
    ret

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
; CD-ROM: le um setor de 2048 bytes (LBA em eax) para segmento si / offset di
; usando int 0x13 AH=0x42 (EDD). CF=1 em erro.
; ---------------------------------------------------------------------------
cd_ler_setor:
    push eax
    push edx
    mov ecx, [iso_escala]
    mul ecx                          ; eax = LBA no dispositivo, edx = 0
    mov [dap_lba_lo], eax
    mov [dap_lba_hi], edx
    mov eax, [ler_setores]
    mul ecx
    mov [dap_contagem], ax
    pop edx
    pop eax
    mov [dap_buf_seg], si
    mov [dap_buf_off], di
    mov si, dap
    mov ah, 0x42
    mov dl, [unidade_boot]
    int 0x13
    ret

; ---------------------------------------------------------------------------
; ISO9660: procura 'nome' (zero-terminado, esi) no diretorio em eax (LBA),
; tamanho ecx bytes. Saida CF=0 achou, eax=LBA arquivo, ecx=tamanho; CF=1 nao.
; ---------------------------------------------------------------------------
iso9660_buscar:
    push ebx
    push edx
    push esi
    push edi
    push ebp
    mov ebp, esi                     ; nome procurado
    add ecx, CD_SETOR - 1
    shr ecx, 11                      ; setores de 2048
    mov dword [iso_setores], ecx
    mov dword [iso_lba], eax
    mov dword [iso_atual], 0
.setores:
    mov eax, [iso_atual]
    cmp eax, [iso_setores]
    jae .nada
    mov eax, [iso_lba]
    add eax, [iso_atual]
    push esi
    mov si, CD_BUF_SEG
    xor di, di
    call cd_ler_setor
    pop esi
    jc .nada
    mov edi, CD_BUF
    mov edx, CD_BUF + CD_SETOR
.registros:
    movzx eax, byte [edi]            ; tamanho do registro
    test al, al
    jz .proximo_setor
    movzx ecx, byte [edi + 32]       ; tamanho do nome
    lea esi, [edi + 33]              ; nome ISO9660
    mov ebx, ebp
    call nome_igual
    jnc .achou
    add edi, eax
    cmp edi, edx
    jb .registros
.proximo_setor:
    inc dword [iso_atual]
    jmp .setores
.achou:
    mov eax, [edi + 2]               ; LBA (little-endian)
    mov ecx, [edi + 10]              ; tamanho em bytes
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

; nome_igual: esi=nome ISO9660, ebx=nome procurado, ecx=tamanho nome ISO9660
; saida CF=0 se igual (aceita sufixo ';1'); preserva eax,ebx,ecx,edx,esi.
nome_igual:
    push esi
    push ebx
    push edx
    push ecx
.laco:
    mov dl, [ebx]                    ; caractere procurado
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

; ---------------------------------------------------------------------------
; Le o nucleo direto do CD-ROM: ISO9660 /NUCLEO/MAILOS.KRN para 0x00010000
; ---------------------------------------------------------------------------
carregar_nucleo:
    mov dword [KERNEL_INFO], 0
    ; descritor de volume primario no setor 16 -> CD_BUF
    mov eax, 16
    mov si, CD_BUF_SEG
    xor di, di
    call cd_ler_setor
    jc falha_boot
    ; registro do diretorio raiz no PVD+156
    mov eax, [CD_BUF + 156 + 2]      ; LBA do diretorio raiz
    mov ecx, [CD_BUF + 156 + 10]     ; tamanho do diretorio raiz
    mov esi, nome_boot
    call iso9660_buscar
    jc falha_boot
    ; eax=LBA de /NUCLEO, ecx=tamanho -> procura MAILOS.KRN dentro
    mov esi, nome_kernel
    call iso9660_buscar
    jc falha_boot
    ; eax=LBA do nucleo, ecx=tamanho em bytes -> setores de 2048
    test ecx, ecx
    jz falha_boot
    cmp ecx, NUCLEO_MAX_BYTES
    ja falha_boot                    ; nao deixa o nucleo invadir o shell
    mov [KERNEL_INFO], ecx           ; tamanho real do arquivo MAILOS.KRN
    add ecx, CD_SETOR - 1
    shr ecx, 11
    mov dword [k_restantes], ecx
    mov dword [k_nucleo_lba], eax
    mov word [k_dest_seg], KERNEL_LOAD_SEG
.ler_setor:
    cmp dword [k_restantes], 0
    je .ok
    mov eax, [k_nucleo_lba]
    mov si, [k_dest_seg]
    xor di, di
    call cd_ler_setor
    jnc .proximo
    jmp falha_boot
.proximo:
    add word [k_dest_seg], CD_SETOR / 16     ; +2048 bytes
    inc dword [k_nucleo_lba]
    dec dword [k_restantes]
    jmp .ler_setor
.ok:
    ret

; ---------------------------------------------------------------------------
; Le o shell de usuario (arquivo SEPARADO /USR/SHELL.USR do CD-ROM)
; para 0x00080000 (fora do nucleo). Guarda tamanho em SHELL_INFO.
; Nao falha o boot se ausente (so deixa tamanho 0).
; ---------------------------------------------------------------------------
carregar_shell:
    mov dword [SHELL_INFO], 0
    mov eax, 16
    mov si, CD_BUF_SEG
    xor di, di
    call cd_ler_setor
    jc .fim
    mov eax, [CD_BUF + 156 + 2]
    mov ecx, [CD_BUF + 156 + 10]
    mov esi, nome_bin
    call iso9660_buscar              ; -> /USR
    jc .fim
    mov esi, nome_shell
    call iso9660_buscar              ; -> /USR/SHELL.USR
    jc .fim
    test ecx, ecx
    jz .fim
    cmp ecx, SHELL_MAX_BYTES
    ja .fim                          ; shell grande demais: deixa ausente
    mov [SHELL_INFO], ecx            ; tamanho em bytes
    mov dword [k_nucleo_lba], eax    ; reusa k_*
    add ecx, CD_SETOR - 1
    shr ecx, 11
    mov dword [k_restantes], ecx
    mov word [k_dest_seg], SHELL_LOAD_SEG
.ler_setor:
    cmp dword [k_restantes], 0
    je .ok
    mov eax, [k_nucleo_lba]
    mov si, [k_dest_seg]
    xor di, di
    call cd_ler_setor
    jnc .proximo
    mov dword [SHELL_INFO], 0
    jmp .fim
.proximo:
    add word [k_dest_seg], CD_SETOR / 16
    inc dword [k_nucleo_lba]
    dec dword [k_restantes]
    jmp .ler_setor
.ok:
.fim:
    ret

; ---------------------------------------------------------------------------
; Carrega a ISO inteira do CD-ROM para 0x00200000. O tamanho do volume vem do
; descritor primario (setor 16, offset 80). Le em lotes para 0x90000 e copia
; cada lote com a32 rep movsd (modo unreal). Guarda endereco/tamanho para o
; manifesto (bootinfo.h).
; ---------------------------------------------------------------------------
carregar_iso:
    mov dword [iso_endereco], 0
    mov dword [iso_tamanho], 0
    mov eax, 16
    mov si, CD_BUF_SEG
    xor di, di
    call cd_ler_setor
    jc .fim
    mov eax, [CD_BUF + 80]           ; tamanho do volume em setores de 2048
    test eax, eax
    jz .fim
    cmp eax, ISO_MAX_SETORES
    ja .fim
    mov [iso_setores], eax
    ; setores 0..15 = area de sistema da ISO (zeros): o leitor ISO9660 nunca
    ; os le, e alguns BIOS travam ao ler o setor 0 do disco virtual
    mov dword [iso_lba], 16
    mov dword [iso_destino], ISO_LOAD + 16 * CD_SETOR
.lote:
    mov eax, [iso_lba]
    cmp eax, [iso_setores]
    jae .pronto
    mov ecx, [iso_setores]
    sub ecx, eax
    cmp ecx, ISO_LOTE_SETORES
    jbe .tamanho_ok
    mov ecx, ISO_LOTE_SETORES
.tamanho_ok:
    ; le o lote UM setor por vez (BIOS reais costumam limitar leituras
    ; grandes) e depois copia o lote inteiro para acima de 1 MB
    mov [iso_lote], ecx
    mov dword [iso_lido], 0
    mov word [staging_seg], ISO_STAGING_SEG
.ler_um:
    mov eax, [iso_lido]
    cmp eax, [iso_lote]
    jae .copiar
    add eax, [iso_lba]
    mov si, [staging_seg]
    xor di, di
    mov dword [ler_setores], 1
    call cd_ler_setor
    jc .copiar
    add word [staging_seg], CD_SETOR / 16
    inc dword [iso_lido]
    jmp .ler_um
.copiar:
    mov eax, [iso_lido]
    test eax, eax
    jz .pronto
    mov [iso_lote], eax
    call copiar_lote_pm
    jmp .lote
.pronto:
    mov dword [ler_setores], 1
    mov eax, [iso_lba]
    shl eax, 11
    cmp eax, 16 * CD_SETOR          ; nada copiado alem da area de sistema
    jbe .fim
    mov [iso_tamanho], eax
    mov dword [iso_endereco], ISO_LOAD
.fim:
    ret

; ---------------------------------------------------------------------------
; Copia o lote lido em 0x90000 para 0x200000+ em MODO PROTEGIDO (32 bits), onde
; os segmentos sao planos e o endereco passa de 1 MB. Alterna real -> protegido
; -> real a cada lote: o BIOS nao preserva o cache de segmentos do "unreal
; mode" (push/pop ds em modo real recarrega a base), mas nao interfere enquanto
; estamos em modo protegido. Avanca iso_destino e iso_lba.
; ---------------------------------------------------------------------------
copiar_lote_pm:
    cli
    xor ax, ax
    mov ds, ax                    ; o BIOS pode ter mudado DS; volta para 0
    lgdt [gdt_desc]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp 0x08:.pm
[BITS 32]
.pm:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov esi, ISO_STAGING
    mov edi, [iso_destino]
    mov ecx, [iso_lote]
    shl ecx, 9                    ; setores * 512 = dwords (2048 B)
    cld
    rep movsd
    mov eax, [iso_lote]
    shl eax, 11                   ; bytes do lote
    add [iso_destino], eax
    mov eax, [iso_lote]
    add [iso_lba], eax
    jmp 0x18:.pm16              ; troca para o seletor de codigo de 16 bits
[BITS 16]
.pm16:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov eax, cr0
    and eax, 0xFFFFFFFE
    mov cr0, eax
    jmp 0x0000:.real
[BITS 16]
.real:
    xor ax, ax
    mov ds, ax
    mov es, ax
    sti
    ret

; ---------------------------------------------------------------------------
; Copia a logo da ISO em memoria para 0x00090000 em MODO PROTEGIDO. O destino
; passa de 0x98000, area que alguns BIOS usam durante int13/int10 - por isso a
; copia e feita pela CPU, depois do video e antes de entrar no nucleo.
; ---------------------------------------------------------------------------
copiar_logo_pm:
    cmp dword [LOGO_INFO], 0
    je .fim
    ; so copia se a logo inteira esta dentro da ISO carregada
    mov eax, [logo_origem]
    add eax, [logo_bytes]
    mov edx, ISO_LOAD
    add edx, [iso_tamanho]
    cmp eax, edx
    jbe .copia
    mov dword [LOGO_INFO], 0         ; ISO incompleta: sem logo
    ret
.copia:
    cli
    xor ax, ax
    mov ds, ax
    lgdt [gdt_desc]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp 0x08:.pm
[BITS 32]
.pm:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov esi, [logo_origem]
    mov edi, LOGO_LOAD
    mov ecx, [logo_bytes]
    add ecx, 3
    shr ecx, 2
    cld
    rep movsd
    jmp 0x18:.pm16
[BITS 16]
.pm16:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov eax, cr0
    and eax, 0xFFFFFFFE
    mov cr0, eax
    jmp 0x0000:.real
[BITS 16]
.real:
    xor ax, ax
    mov ds, ax
    mov es, ax
    sti
.fim:
    ret

; ---------------------------------------------------------------------------
; Localiza a logo opcional /IMAGEM/LOGO.IMG no CD-ROM (o conteudo e copiado
; depois do video por copiar_logo_pm). Guarda o tamanho em LOGO_INFO. Nao
; falha o boot se ausente ou grande demais: nesse caso o kernel apenas pula
; a tela da logo.
; ---------------------------------------------------------------------------
carregar_logo:
    mov dword [LOGO_INFO], 0
    mov eax, 16
    mov si, CD_BUF_SEG
    xor di, di
    call cd_ler_setor
    jc .fim
    mov eax, [CD_BUF + 156 + 2]      ; LBA do diretorio raiz
    mov ecx, [CD_BUF + 156 + 10]     ; tamanho do diretorio raiz
    mov esi, nome_imagem
    call iso9660_buscar              ; -> /IMAGEM
    jc .fim
    mov esi, nome_logo
    call iso9660_buscar              ; -> /IMAGEM/LOGO.IMG
    jc .fim
    test ecx, ecx
    jz .fim
    cmp ecx, LOGO_MAX_BYTES
    ja .fim                          ; nao cabe entre o shell e a EBDA
    mov [LOGO_INFO], ecx
    mov [logo_bytes], ecx
    shl eax, 11                      ; origem na ISO em memoria
    add eax, ISO_LOAD
    mov [logo_origem], eax
.fim:
    ret

; ---------------------------------------------------------------------------
; Nomes 8.3 procurados no ISO9660 primario
; ---------------------------------------------------------------------------
nome_bin      db "USR", 0
nome_shell    db "SHELL.USR", 0
nome_imagem   db "IMAGEM", 0
nome_logo     db "LOGO.IMG", 0

; ---------------------------------------------------------------------------
; Manifesto em 0x4F00 consumido por bootinfo.c (offsets fixos):
;   +0 magia +4 versao +8 origem +12 nucleo_endereco +16 nucleo_tamanho
;   +20 shell_endereco +24 shell_tamanho +28 mapa_memoria +32 video
;   +36 imagem_endereco +40 imagem_tamanho (versao 2)
; Os valores legados em 0x4FEC/0x4FF4/0x4FF8 continuam sendo gravados para
; um nucleo antigo conseguir iniciar por este mesmo bootloader.
; ---------------------------------------------------------------------------
publicar_info_boot:
    mov dword [BOOT_INFO + 0], INFO_BOOT_MAGIA
    mov dword [BOOT_INFO + 4], BOOT_VERSAO
    mov dword [BOOT_INFO + 8], 1              ; iniciado pela ISO
    mov dword [BOOT_INFO + 12], 0x00010000
    mov eax, [KERNEL_INFO]
    mov [BOOT_INFO + 16], eax
    mov dword [BOOT_INFO + 20], 0x00080000
    mov eax, [SHELL_INFO]
    mov [BOOT_INFO + 24], eax
    mov dword [BOOT_INFO + 28], MEM_MAP
    mov dword [BOOT_INFO + 32], VIDEO_INFO
    mov eax, [LOGO_INFO]
    test eax, eax
    jz .sem_logo
    mov dword [BOOT_INFO + 36], LOGO_LOAD
    mov [BOOT_INFO + 40], eax
    jmp .iso
.sem_logo:
    mov dword [BOOT_INFO + 36], 0
    mov dword [BOOT_INFO + 40], 0
.iso:
    mov eax, [iso_endereco]
    mov [BOOT_INFO + 44], eax
    mov eax, [iso_tamanho]
    mov [BOOT_INFO + 48], eax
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
    dq 0x00CF9A000000FFFF      ; 0x08 codigo 32 bits
    dq 0x00CF92000000FFFF      ; 0x10 dados planos
    dq 0x000F9A000000FFFF      ; 0x18 codigo 16 bits (retorno ao modo real)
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

iso_lba        dd 0
iso_setores    dd 0
iso_atual      dd 0
iso_lote       dd 0
iso_destino    dd 0
iso_endereco   dd 0
iso_tamanho    dd 0
iso_escala     dd 1
ler_setores    dd 1
iso_lido       dd 0
staging_seg    dw 0
logo_origem    dd 0
logo_bytes     dd 0

m_a20   db "A20 ", 0
m_mem   db "MEM ", 0
m_krn   db "KRN ", 0
m_shell db "SHL ", 0
m_iso   db "ISO ", 0
m_logo  db "LOG ", 0
m_video db "VID", 0

nome_boot      db "NUCLEO", 0
nome_kernel    db "MAILOS.KRN", 0

; modos Bochs VBE e modos VBE padrao, todos 32 bpp
modos_video    dw 0x0144, 0x0143, 0x0142, 0x0118, 0x0112, 0
