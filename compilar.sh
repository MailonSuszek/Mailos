#!/usr/bin/env bash
# ============================================================================
# Mailos Beta v0.1 - Construcao 0.12.2026
# Compila o nucleo, cria a imagem de disquete, gera a ISO com genisoimage e
# executa o QEMU com a ISO.
#
# Uso:
#   ./compilar.sh                    compila e executa com interface grafica
#   ./compilar.sh --somente-compilar compila sem executar
#   ./compilar.sh --teste            executa sem janela, serial no terminal
# ============================================================================
set -euo pipefail

RAIZ="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$RAIZ"

MODO_COMPILAR=0
MODO_TESTE=0
for arg in "$@"; do
    case "$arg" in
        --somente-compilar) MODO_COMPILAR=1 ;;
        --teste) MODO_TESTE=1 ;;
        -h|--ajuda)
            sed -n '2,12p' "$0"
            exit 0
            ;;
        *) echo "Opcao desconhecida: $arg" >&2; exit 1 ;;
    esac
done

for ferramenta in gcc ld nasm objcopy genisoimage qemu-system-i386 tar ar; do
    if ! command -v "$ferramenta" >/dev/null 2>&1; then
        echo "ERRO: ferramenta '$ferramenta' nao encontrada." >&2
        echo "Instale com: sudo apt install build-essential nasm genisoimage qemu-system-x86" >&2
        exit 1
    fi
done

echo "=============================================================="
echo " Mailos Beta v0.1 - Construcao 0.12.2026"
echo "=============================================================="

rm -rf build/obj build/iso build/pacote_tmp
mkdir -p build/obj build/iso/inicio/iso build/iso/inicio/disco build/iso/nucleo build/iso/usr build/iso/docs

# --- pacote de atualizacao: a letra do sufixo avanca a cada compilacao ---
# 0_12_2026_a.auto, 0_12_2026_a.auto, ..., 0_12_2026_a.auto, 0_12_2026_a.auto...
# O contador fica em atualização/contador.txt (pasta do projeto); cada
# compilacao gera um pacote novo la e, via o comando "instalar" dentro do
# Mailos, tambem no disco Ultra. A iso carrega o pacote apenas como
# distribuicao: o comando "atualizar" so funciona no sistema do disco.
# Quando a construcao muda (CONSTRUCAO_PACOTE), a letra volta para _a:
# o ultimo valor usado fica em atualização/construcao.txt e, se for outro,
# o contador e zerado automaticamente.
mkdir -p "atualização"
CONSTRUCAO_PACOTE="0_12_2026"
CONTADOR_ARQ="atualização/contador.txt"
CONSTRUCAO_ARQ="atualização/construcao.txt"
CONTADOR=0
if [ "$(cat "$CONSTRUCAO_ARQ" 2>/dev/null || true)" = "$CONSTRUCAO_PACOTE" ] && [ -f "$CONTADOR_ARQ" ]; then
    LIDO=$(cat "$CONTADOR_ARQ" 2>/dev/null || true)
    case "$LIDO" in
        (*[!0-9]*|'') CONTADOR=0 ;;
        (*) CONTADOR=$LIDO ;;
    esac
fi
printf '%s\n' "$CONSTRUCAO_PACOTE" > "$CONSTRUCAO_ARQ"
LETRAS="abcdefghijklmnopqrstuvwxyz"
SUFIXO=""
_n=$CONTADOR
while :; do
    SUFIXO="${LETRAS:$((_n % 26)):1}${SUFIXO}"
    if [ "$_n" -lt 26 ]; then break; fi
    _n=$(( _n / 26 - 1 ))
done
printf '%s\n' "$((CONTADOR + 1))" > "$CONTADOR_ARQ"
PACOTE="${CONSTRUCAO_PACOTE}_${SUFIXO}.auto"
echo "      pacote de atualizacao: atualização/$PACOTE"
mkdir -p build build/pacote_tmp
printf %s "$PACOTE" > build/pacote_nome.txt
cat > build/pacote_manifesto.txt <<EOF
MAILOS BETA v0.1 - PACOTE DE ATUALIZACAO
pacote: $PACOTE
versao: 0.12.2026
data da compilacao: $(date +%Y-%m-%d)
conteudo:
  manifesto.txt
  nucleo/mailos.krn
  usr/shell.usr
  usr/mailos-12x24.fnt
  usr/gfx.gfx
  usr/libgfx.gfx
  usr/fer.fer
  usr/libfer.fer
  docs/LEIAME.TXT
  atualização/gere.atua
  inicio/disco/inimin.disk
  inicio/disco/inicio.disk
Use o comando atualizar no Mailos para instalar este pacote.
EOF

# bootloaders (disco e CD): montados ANTES do nucleo; os de disco sao embutidos
# no nucleo (src/kernel/bootdisk.asm) para o "instalar" gravar a area de boot.
# Os do CD ficam so na ISO (pasta iso/), nao vao para o disco.
echo "      nasm bootloaders .disk/.iso"
nasm -f bin src/boot/inimin.disk.asm -o build/inimin.disk
nasm -f bin src/boot/inicio.disk.asm -o build/inicio.disk
nasm -f bin src/boot/estagio1.asm -o build/inimin.iso
nasm -f bin src/boot/estagio2.asm -o build/inicio.iso
if [ "$(stat -c %s build/inimin.disk)" -ne 512 ]; then
    echo "ERRO: inimin.disk nao possui 512 bytes." >&2
    exit 1
fi
if [ "$(stat -c %s build/inicio.disk)" -gt 4096 ]; then
    echo "ERRO: inicio.disk passou de 4096 bytes (8 setores reservados)." >&2
    exit 1
fi
if [ "$(stat -c %s build/inimin.iso)" -ne 512 ]; then
    echo "ERRO: estagio 1 (inimin.iso) nao possui 512 bytes." >&2
    exit 1
fi

CFLAGS=(
    -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic
    -fno-stack-protector -fno-builtin -fno-omit-frame-pointer
    -mno-sse -mno-mmx -mno-80387 -msoft-float
    -Wall -Wextra -Wno-unused-parameter -Wno-address-of-packed-member
    -Isrc/include
)

echo "[1/6] Compilando fontes C..."
for fonte in $(find src/kernel -name '*.c' | sort); do
    nome="$(echo "$fonte" | sed 's#^src/kernel/##; s#/#_#g; s#\.c$##')"
    echo "      gcc $fonte"
    gcc "${CFLAGS[@]}" -c "$fonte" -o "build/obj/${nome}.o"
done

# espaco de usuario (ring 3): shell compilado como binario SEPARADO do nucleo
echo "      gcc src/userspace/shell.c (espaco de usuario ring 3)"
mkdir -p build/userspace
gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
    -fno-builtin -mno-sse -mno-mmx -mno-80387 -msoft-float -nostdlib \
    -c src/userspace/shell.c -o build/userspace/shell.o
ld -m elf_i386 -T src/userspace/shell.ld -o build/userspace/shell.elf build/userspace/shell.o
objcopy -O binary build/userspace/shell.elf build/shell.usr
# shell de usuario como ARQUIVO SEPARADO na ISO (/usr), NAO embutido no nucleo

echo "      gcc atualização/gerenciador.c (espaco de usuario ring 3)"
gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
    -fno-builtin -mno-sse -mno-mmx -mno-80387 -msoft-float -nostdlib \
    -c "atualização/gerenciador.c" -o build/userspace/gerenciador.o
ld -m elf_i386 -T src/userspace/shell.ld -o build/userspace/gerenciador.elf build/userspace/gerenciador.o
objcopy -O binary build/userspace/gerenciador.elf build/gere.atua
# gerenciador de atualizacoes: binario separado, vai para a pasta
# atualização/ da ISO e do disco (a aplicacao e pelo comando atualizar)

# biblioteca grafica de espaco de usuario (independente do nucleo):
# fontes em grafico/*.gfx; o cabecalho e a biblioteca compilada vao para
# usr/ na ISO, com a extensao .gfx (como shell.usr, mailos.krn, ...)
echo "      gcc grafico/libgfx.gfx (biblioteca grafica, espaco de usuario)"
gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
    -fno-builtin -mno-sse -mno-mmx -mno-80387 -msoft-float -nostdlib \
    -x c -c grafico/libgfx.gfx -o build/userspace/libgfx.o
ar rcs build/libgfx.gfx build/userspace/libgfx.o

# biblioteca de framebuffer de espaco de usuario (extensao .fer):
# fer.fer e a API; libfer.fer e a implementacao compilada em usr/libfer.fer
echo "      gcc grafico/libfer.fer (biblioteca de framebuffer, espaco de usuario)"
gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
    -fno-builtin -mno-sse -mno-mmx -mno-80387 -msoft-float -nostdlib \
    -x c -c grafico/libfer.fer -o build/userspace/libfer.o
ar rcs build/libfer.fer build/userspace/libfer.o

echo "[2/6] Montando assembly..."
for asm in src/boot/entrada.asm src/kernel/*.asm; do
    nome="$(basename "$asm" .asm)"
    nasm -f elf32 "$asm" -o "build/obj/asm_${nome}.o"
done

echo "[3/6] Ligando o nucleo..."
ld -m elf_i386 -T src/kernel/linker.ld -o build/mailos.elf build/obj/*.o
objcopy -O binary build/mailos.elf build/mailos.krn

TAMANHO_NUCLEO=$(stat -c %s build/mailos.krn)
echo "      nucleo: $TAMANHO_NUCLEO bytes"

echo "[4/6] Bootloader do CD (El Torito sem emulacao) ja montado na etapa inicial..."

echo "[5/6] Gerando ISO com genisoimage (cada arquivo separado, sem imagem dentro)..."
# cada arquivo separado em sua pasta; nenhuma .img dentro da ISO
cp build/inimin.iso build/iso/inicio/iso/inimin.iso
cp build/inicio.iso build/iso/inicio/iso/inicio.iso
cp build/inimin.disk build/iso/inicio/disco/inimin.disk
cp build/inicio.disk build/iso/inicio/disco/inicio.disk
cp build/mailos.krn build/iso/nucleo/mailos.krn
cp build/shell.usr build/iso/usr/shell.usr
cp grafico/gfx.gfx build/iso/usr/gfx.gfx
cp build/libgfx.gfx build/iso/usr/libgfx.gfx
cp grafico/fer.fer build/iso/usr/fer.fer
cp build/libfer.fer build/iso/usr/libfer.fer
cp src/fonts/mailos-12x24.fnt build/iso/usr/mailos-12x24.fnt
# na ISO: apenas a pasta atualização/ vazia, para passar ao disco - e ali que
# o comando "atualizar" baixa do GitHub e instala os pacotes .auto
mkdir -p build/iso/atualização
cat > build/iso/docs/LEIAME.TXT <<'EOF'
MAILOS BETA v0.1 - CONSTRUCAO 0.12.2026
Sistema operacional independente para arquitetura x86 (32 bits).
ISO inicializavel (El Torito sem emulacao) lendo arquivos do CD-ROM.
Layout (cada arquivo separado, sem imagens .img):
  inicio/iso/inimin.iso    estagio 1 (arquivo de boot El Torito no-emulation)
  inicio/iso/inicio.iso    estagio 2 (lido do CD-ROM pelo estagio 1)
  inicio/disco/inimin.disk estagio 1 de boot por disco (setor 0 do disco.img)
  inicio/disco/inicio.disk estagio 2 de boot por disco (bloco 275 do disco.img)
  nucleo/mailos.krn        nucleo do sistema (lido do CD-ROM pelo estagio 2)
  usr/shell.usr            shell de usuario ring 3 (lido pelo estagio 2; separado do nucleo)
  usr/mailos-12x24.fnt     fonte bitmap 12x24 usada no modo de video
  usr/gfx.gfx              cabecalho da biblioteca grafica (espaco de usuario)
  usr/libgfx.gfx           biblioteca grafica compilada (desenha em buffer de memoria)
  usr/fer.fer              cabecalho da biblioteca de framebuffer (espaco de usuario)
  usr/libfer.fer           biblioteca de framebuffer compilada (resolucao/pixels/buffers/tela)
  atualização/             pasta vazia: destino dos pacotes baixados do GitHub
  docs/LEIAME.TXT          este arquivo
Atualizacoes: a pasta atualização/ vai vazia para o disco; no sistema
instalado, o comando "atualizar" baixa os pacotes dos Releases do GitHub
para essa pasta e instala o escolhido.
O bootloader Mailos carrega os arquivos diretamente do CD-ROM (ISO9660).
A interface inicia sempre em modo de video (framebuffer VBE), sem modo texto,
e exibe os textos com a fonte bitmap .fnt.
EOF
genisoimage -quiet -R -J -V "MAILOS_BETA_0_12_2026" \
    -b inicio/iso/inimin.iso -no-emul-boot -boot-load-size 1 \
    -o build/mailos.iso build/iso
echo "      ISO: build/mailos.iso ($(stat -c %s build/mailos.iso) bytes)"

# pacote de atualizacao (.auto): tar ustar com TUDO que o sistema tem
# (nucleo, shell, gerenciador, fonte, bibliotecas graficas, boot e docs).
# Gerado na pasta do projeto (atualização/) para publicar no GitHub Releases.
mkdir -p build/pacote_tmp/nucleo build/pacote_tmp/usr build/pacote_tmp/inicio/disco \
         "build/pacote_tmp/atualização" build/pacote_tmp/docs
cp build/pacote_manifesto.txt build/pacote_tmp/manifesto.txt
cp build/mailos.krn build/pacote_tmp/nucleo/mailos.krn
cp build/shell.usr build/pacote_tmp/usr/shell.usr
cp build/gere.atua "build/pacote_tmp/atualização/gere.atua"
cp src/fonts/mailos-12x24.fnt build/pacote_tmp/usr/mailos-12x24.fnt
cp grafico/gfx.gfx build/pacote_tmp/usr/gfx.gfx
cp build/libgfx.gfx build/pacote_tmp/usr/libgfx.gfx
cp grafico/fer.fer build/pacote_tmp/usr/fer.fer
cp build/libfer.fer build/pacote_tmp/usr/libfer.fer
cp build/iso/docs/LEIAME.TXT build/pacote_tmp/docs/LEIAME.TXT
cp build/inimin.disk build/pacote_tmp/inicio/disco/inimin.disk
cp build/inicio.disk build/pacote_tmp/inicio/disco/inicio.disk
tar --format=ustar --owner=0 --group=0 --numeric-owner --mode='0644' --mtime='1970-01-01 00:00:00' \
    -cf "atualização/$PACOTE" -C build/pacote_tmp \
    manifesto.txt nucleo/mailos.krn usr/shell.usr usr/mailos-12x24.fnt \
    usr/gfx.gfx usr/libgfx.gfx usr/fer.fer usr/libfer.fer docs/LEIAME.TXT \
    "atualização/gere.atua" inicio/disco/inimin.disk inicio/disco/inicio.disk
echo "      pacote: atualização/$PACOTE ($(stat -c %s "atualização/$PACOTE") bytes, tar)"

if [ ! -f disco.img ]; then
    # disco vazio (zeros, sem UltraFS): formatar so pelo comando
    # "formatar disco <nome>" dentro do Mailos; um disco existente nao e apagado
    echo "      criando disco.img vazio (16 MB, zeros, sem UltraFS)"
    dd if=/dev/zero of=disco.img bs=1M count=16 status=none
fi

echo "[6/6] Compilacao concluida."
echo "=============================================================="

if [ "$MODO_COMPILAR" -eq 1 ]; then
    echo "ISO pronta em: build/mailos.iso"
    exit 0
fi

# Aviso de rede: o QEMU usa a rede do usuario (slirp); o DNS do Mailos
# consulta o proxy do QEMU, que depende da internet/DNS do host. Sem ela,
# nomes nao resolvem (o ping por IP e o DHCP continuam funcionando).
if command -v getent >/dev/null 2>&1 && ! getent hosts github.com >/dev/null 2>&1; then
    echo "AVISO: o host nao esta resolvendo nomes agora (sem internet/DNS?)." >&2
    echo "       O Mailos nao vai conseguir resolver nomes nem atualizar pelo GitHub." >&2
fi

# Encaminhamento host -> convidado (portas de teste 5555/TCP e 5556/UDP).
# Se outro QEMU ja estiver aberto segurando as portas, o QEMU nem inicia:
# nesse caso segue sem o encaminhamento (a rede do convidado continua igual).
ENCAMINHAMENTO="hostfwd=tcp::5555-:5555,hostfwd=udp::5556-:5556"
if command -v ss >/dev/null 2>&1 && ss -ltnu 2>/dev/null | grep -qE ':(5555|5556)([^0-9]|$)'; then
    echo "AVISO: portas 5555/5556 em uso (outro QEMU aberto?); iniciando sem o encaminhamento." >&2
    ENCAMINHAMENTO=""
fi

QEMU=(
    qemu-system-i386
    -m 256M
    -boot d
    -cdrom build/mailos.iso
    -drive file=disco.img,format=raw,if=ide
    -device ich9-ahci,id=ahci
    -device qemu-xhci
    -netdev user,id=net0${ENCAMINHAMENTO:+,$ENCAMINHAMENTO}
    -device e1000,netdev=net0
    -serial stdio
    -monitor none
    -vga std
    -rtc base=localtime
    -no-reboot
)

echo "Iniciando QEMU..."
if [ "$MODO_TESTE" -eq 1 ]; then
    exec "${QEMU[@]}" -display none
else
    exec "${QEMU[@]}"
fi
