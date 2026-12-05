#!/usr/bin/env bash
# ============================================================================
# Mailos Beta v0.1 - Construcao 0.1.2026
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

for ferramenta in gcc ld nasm objcopy genisoimage qemu-system-i386; do
    if ! command -v "$ferramenta" >/dev/null 2>&1; then
        echo "ERRO: ferramenta '$ferramenta' nao encontrada." >&2
        echo "Instale com: sudo apt install build-essential nasm genisoimage qemu-system-x86" >&2
        exit 1
    fi
done

echo "=============================================================="
echo " Mailos Beta v0.1 - Construcao 0.1.2026"
echo "=============================================================="

rm -rf build/obj build/iso
mkdir -p build/obj build/iso/boot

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

echo "[2/6] Montando assembly..."
for asm in src/boot/entrada.asm src/kernel/*.asm; do
    nome="$(basename "$asm" .asm)"
    nasm -f elf32 "$asm" -o "build/obj/asm_${nome}.o"
done

echo "[3/6] Ligando o nucleo..."
ld -m elf_i386 -T src/kernel/linker.ld -o build/mailos.elf build/obj/*.o
objcopy -O binary build/mailos.elf build/mailos.bin

TAMANHO_NUCLEO=$(stat -c %s build/mailos.bin)
SETORES_NUCLEO=$(( (TAMANHO_NUCLEO + 511) / 512 ))
if [ "$SETORES_NUCLEO" -gt 2700 ]; then
    echo "ERRO: nucleo muito grande para a imagem de boot ($TAMANHO_NUCLEO bytes)." >&2
    exit 1
fi
echo "      nucleo: $TAMANHO_NUCLEO bytes, $SETORES_NUCLEO setores"

echo "[4/6] Criando bootloader e disquete de inicializacao..."
nasm -f bin src/boot/estagio1.asm -o build/estagio1.bin
# o estagio 2 recebe a quantidade de setores do nucleo
nasm -f bin src/boot/estagio2.asm -DKERNEL_SECTORS=$SETORES_NUCLEO -o build/estagio2.bin
TAMANHO_ESTAGIO2=$(stat -c %s build/estagio2.bin)
if [ "$TAMANHO_ESTAGIO2" -gt 8192 ]; then
    echo "ERRO: estagio 2 maior que 8 KB ($TAMANHO_ESTAGIO2 bytes)." >&2
    exit 1
fi
for arquivo in build/estagio1.bin build/estagio2.bin; do
    if [ "$(stat -c %s "$arquivo")" -gt 512 ] && [ "$arquivo" = build/estagio1.bin ]; then
        echo "ERRO: estagio 1 nao possui 512 bytes." >&2
        exit 1
    fi
done

IMAGEM_BOOT=build/iso/boot/mailos.img
dd if=/dev/zero of="$IMAGEM_BOOT" bs=512 count=2880 status=none
dd if=build/estagio1.bin of="$IMAGEM_BOOT" bs=512 seek=0 conv=notrunc status=none
dd if=build/estagio2.bin of="$IMAGEM_BOOT" bs=512 seek=1 conv=notrunc status=none
dd if=build/mailos.bin of="$IMAGEM_BOOT" bs=512 seek=17 conv=notrunc status=none

echo "[5/6] Gerando ISO com genisoimage..."
cat > build/iso/LEIAME.TXT <<'EOF'
MAILOS BETA v0.1 - CONSTRUCAO 0.1.2026
Sistema operacional independente para arquitetura x86 (32 bits).
Esta ISO utiliza El Torito em emulacao de disquete de 1.44 MB.
O bootloader Mailos (estagios 1 e 2) carrega o nucleo diretamente.
EOF
genisoimage -quiet -R -J -V "MAILOS_BETA_0_1" \
    -b boot/mailos.img \
    -o build/mailos.iso build/iso
echo "      ISO: build/mailos.iso ($(stat -c %s build/mailos.iso) bytes)"

if [ ! -f disco.img ]; then
    echo "      criando disco.img (16 MB) para testes de armazenamento"
    dd if=/dev/zero of=disco.img bs=1M count=16 status=none
fi

echo "[6/6] Compilacao concluida."
echo "=============================================================="

if [ "$MODO_COMPILAR" -eq 1 ]; then
    echo "ISO pronta em: build/mailos.iso"
    exit 0
fi

QEMU=(
    qemu-system-i386
    -m 256M
    -boot d
    -cdrom build/mailos.iso
    -drive file=disco.img,format=raw,if=ide
    -device ich9-ahci,id=ahci
    -device qemu-xhci
    -device usb-kbd
    -netdev user,id=net0,hostfwd=tcp::5555-:5555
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
