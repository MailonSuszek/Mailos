#!/usr/bin/env bash
# ============================================================================
# Mailos Beta v0.1 - compila o nucleo, a ISO e o pacote de atualizacao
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

# --- versao do sistema: UM lugar so (fonte unica da verdade) --------------
# A construcao vem SEMPRE de src/include/versao.h; todo o resto deste script
# (rotulo da ISO, manifesto do pacote, LEIAME) usa estes valores. Trocar a
# construcao la muda tudo aqui de uma vez - nenhum app tem numero proprio.
VERSAO_TEXTO=$(sed -n 's/^#define MAILOS_CONSTRUCAO "\(.*\)"$/\1/p' src/include/versao.h)
CONSTRUCAO_PACOTE="${VERSAO_TEXTO//./_}"
if [ -z "$VERSAO_TEXTO" ]; then
    echo "ERRO: nao consegui ler MAILOS_CONSTRUCAO de src/include/versao.h." >&2
    exit 1
fi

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

# Inicia o sistema no QEMU com a ISO e o disco atuais (usado tanto depois de
# compilar quanto na execucao sem alteracoes).
iniciar_sistema() {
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
    local encaminhamento="hostfwd=tcp::5555-:5555,hostfwd=udp::5556-:5556"
    if command -v ss >/dev/null 2>&1 && ss -ltnu 2>/dev/null | grep -qE ':(5555|5556)([^0-9]|$)'; then
        echo "AVISO: portas 5555/5556 em uso (outro QEMU aberto?); iniciando sem o encaminhamento." >&2
        encaminhamento=""
    fi

    local qemu=(
        qemu-system-i386
        -m 256M
        -boot d
        -cdrom build/mailos.iso
        -drive file=disco.img,format=raw,if=ide
        -device ich9-ahci,id=ahci
        -device qemu-xhci
        -netdev user,id=net0${encaminhamento:+,$encaminhamento}
        -device e1000,netdev=net0
        -serial stdio
        -monitor none
        -vga std
        -rtc base=localtime
    )
    # Sem -no-reboot no modo interativo: o comando "reiniciar" reinicia mesmo o
    # convidado. No modo de teste (sem tela) o QEMU encerra quando o sistema
    # reinicia, para uma execucao automatizada nao ficar presa.

    echo "Iniciando QEMU..."
    if [ "$MODO_TESTE" -eq 1 ]; then
        exec "${qemu[@]}" -no-reboot -display none
    else
        exec "${qemu[@]}"
    fi
}

echo "=============================================================="
echo " Mailos Beta v0.1 - Construcao $VERSAO_TEXTO"
echo "=============================================================="

# --- compilacao incremental ------------------------------------------------
# A impressao digital cobre tudo que entra nos binarios: fontes, cabecalhos,
# bibliotecas, apps, ferramentas, logo, calculadora e este script. Se nada
# mudou desde a ultima compilacao que terminou bem (e os artefatos existem),
# nao recompila: a ISO e o pacote atuais ficam como estao (o contador do
# pacote NAO avanca) e o sistema e iniciado direto.
ARQ_ESTADO=build/.ultima_compilacao
IMPRESSAO=$(
    {
        find src aplicativos bibliotecas grafico ferramentas imagem \
             pacotes/calculadora -type f \
             ! -name 'calculadora.app' ! -name 'calculadora.app.comp' \
             -print0 2>/dev/null | sort -z | xargs -0 sha256sum
        sha256sum compilar.sh "atualização/gerenciador.c"
    } | sha256sum | cut -d' ' -f1
)
SEM_ALTERACOES=0
if [ -f "$ARQ_ESTADO" ] && [ "$(cat "$ARQ_ESTADO" 2>/dev/null)" = "$IMPRESSAO" ] \
   && [ -f build/mailos.iso ] && [ -f mailos.iso ] && [ -f disco.img ]; then
    SEM_ALTERACOES=1
fi

if [ "$SEM_ALTERACOES" -eq 1 ]; then
    echo "Sem alteracoes desde a ultima compilacao - nada a recompilar."
    if [ "$MODO_COMPILAR" -eq 1 ]; then
        echo "ISO pronta em: build/mailos.iso"
        exit 0
    fi
    iniciar_sistema
fi

# vai recompilar: invalida o estado antes de apagar os artefatos - uma
# compilacao interrompida no meio nunca deixa a marca de "tudo certo"
rm -f "$ARQ_ESTADO"

# TUDO que o nucleo embute (incbin) e regenerado nesta compilacao: apaga os
# artefatos antigos primeiro. Assim nunca entra um arquivo de uma compilacao
# anterior no kernel nem no "instalar" - se algo deixar de ser gerado, a
# ligacao falha na hora em vez de usar bytes velhos em silencio.
rm -rf build/obj build/iso build/pacote_tmp build/userspace
rm -f build/*.gfx build/*.fer build/*.jan build/*.img build/*.str build/*.con \
      build/*.mem build/*.evt build/*.disk build/*.iso build/*.usr build/*.sapp \
      build/*.krn build/*.elf build/gere.atua build/leiame.txt build/pacote_*.txt \
      mailos.iso
mkdir -p build/obj build/iso/inicio/iso build/iso/inicio/disco build/iso/nucleo build/iso/usr build/iso/docs

# --- pacote de atualizacao: a letra do sufixo avanca a cada compilacao ---
# 0_18_2026_a.auto, 0_18_2026_b.auto, ..., 0_18_2026_z.auto, 0_18_2026_aa.auto...
# O contador fica em atualização/contador.txt (pasta do projeto); cada
# compilacao gera um pacote novo la e, via o comando "instalar" dentro do
# Mailos, tambem no disco Ultra. A iso carrega o pacote apenas como
# distribuicao: o comando "atualizar" so funciona no sistema do disco.
# A construcao vem SEMPRE de src/include/versao.h (fonte unica da verdade):
# a versao "x.y.z" vira "x_y_z". Quando a construcao muda, a letra volta para
# _a: o ultimo valor usado fica em atualização/construcao.txt e, se for
# outro, o contador e zerado automaticamente.
mkdir -p "atualização"
echo "      construcao (de versao.h): $CONSTRUCAO_PACOTE"

# Arquivos de usuario: vao para usr/ na ISO e no pacote de atualizacao.
# Formato origem:destino. Uma biblioteca nova entra apenas aqui e ja passa a
# ser copiada para a ISO, listada no manifesto e incluida no pacote .auto.
ARQUIVOS_USR=(
    "build/shell.usr:shell.usr"
    "src/fonts/mailos-12x24.fnt:mailos-12x24.fnt"
    "grafico/gfx.gfx:gfx.gfx"
    "build/libgfx.gfx:libgfx.gfx"
    "grafico/fer.fer:fer.fer"
    "build/libfer.fer:libfer.fer"
    "grafico/janela.jan:janela.jan"
    "build/libjanela.jan:libjanela.jan"
    "grafico/imagem.img:imagem.img"
    "build/libimagem.img:libimagem.img"
    "bibliotecas/texto.str:texto.str"
    "build/libtexto.str:libtexto.str"
    "bibliotecas/console.con:console.con"
    "build/libconsole.con:libconsole.con"
    "bibliotecas/memoria.mem:memoria.mem"
    "build/libmemoria.mem:libmemoria.mem"
    "bibliotecas/eventos.evt:eventos.evt"
    "build/libeventos.evt:libeventos.evt"
)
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
{
    echo "MAILOS BETA v0.1 - PACOTE DE ATUALIZACAO"
    echo "pacote: $PACOTE"
    echo "versao: $VERSAO_TEXTO"
    echo "data da compilacao: $(date +%Y-%m-%d)"
    echo "conteudo:"
    echo "  manifesto.txt"
    echo "  nucleo/mailos.krn"
    for par in "${ARQUIVOS_USR[@]}"; do
        echo "  usr/${par##*:}"
    done
    echo "  imagem/logo.img"
    echo "  sapp/arquivos.sapp"
    echo "  sapp/ultra.sapp"
    echo "  sapp/configuracoes.sapp"
    echo "  sapp/imagem.sapp"
    echo "  sapp/docs.sapp"
    echo "  sapp/pacote.sapp"
    echo "  sapp/tarefas.sapp"
    echo "  sapp/teclado.sapp"
    echo "  docs/LEIAME.TXT"
    echo "  atualização/gere.atua"
    echo "  inicio/disco/inimin.disk"
    echo "  inicio/disco/inicio.disk"
    echo "Use o comando atualizar no Mailos para instalar este pacote."
} > build/pacote_manifesto.txt

# LEIAME: gerado UMA vez aqui e usado em todos os lugares (ISO, disco e
# pacote .auto). O nucleo embute este mesmo arquivo (src/kernel/atualiza.asm),
# entao o "instalar" grava no disco exatamente o texto da ISO - nunca um
# texto antigo ou diferente.
{
echo "MAILOS BETA v0.1 - CONSTRUCAO $VERSAO_TEXTO"
cat <<'EOF'
Sistema operacional independente para arquitetura x86 (32 bits).
ISO inicializavel (El Torito sem emulacao) lendo arquivos do CD-ROM.
Layout (cada arquivo separado, sem imagem de disquete dentro):
  inicio/iso/inimin.iso    estagio 1 (arquivo de boot El Torito no-emulation)
  inicio/iso/inicio.iso    estagio 2 (lido do CD-ROM pelo estagio 1)
  inicio/disco/inimin.disk estagio 1 de boot por disco (setor 0 do disco.img)
  inicio/disco/inicio.disk estagio 2 de boot por disco (bloco 275 do disco.img)
  nucleo/mailos.krn        nucleo do sistema (lido do CD-ROM pelo estagio 2)
  usr/shell.usr            shell + servidor grafico ring 3 (dois processos; lido pelo estagio 2)
  usr/mailos-12x24.fnt     fonte bitmap 12x24 usada no modo de video
  usr/gfx.gfx              cabecalho da biblioteca grafica (espaco de usuario)
  usr/libgfx.gfx           biblioteca grafica compilada (desenha em buffer de memoria)
  usr/fer.fer              cabecalho da biblioteca de framebuffer (espaco de usuario)
  usr/libfer.fer           biblioteca de framebuffer compilada (resolucao/pixels/buffers/tela)
  usr/janela.jan           cabecalho da biblioteca de janelas (conteudo do aplicativo)
  usr/libjanela.jan        biblioteca de janelas compilada (superficie interna, atualizar)
  usr/texto.str            cabecalho da biblioteca de texto (espaco de usuario)
  usr/libtexto.str         biblioteca de texto compilada (texto, numeros, memoria)
  usr/console.con          cabecalho da biblioteca de console (espaco de usuario)
  usr/libconsole.con       biblioteca de console compilada (escrever, teclas, ler linha)
  usr/memoria.mem          cabecalho da biblioteca de memoria (espaco de usuario)
  usr/libmemoria.mem       biblioteca de memoria compilada (alocar/liberar)
  usr/eventos.evt          cabecalho da biblioteca de eventos (espaco de usuario)
  usr/libeventos.evt       biblioteca de eventos compilada (teclado e mouse)
  sapp/arquivos.sapp       Gerenciador de Arquivos (app de sistema, executavel)
  sapp/ultra.sapp          Ultra (gerenciador de discos: listar/formatar/instalar)
  sapp/configuracoes.sapp  Configuracoes (atualizar, rede, sistema e sobre em janela)
  sapp/imagem.sapp         Imagem (visualizador de imagens MIMG, somente leitura)
  sapp/docs.sapp           Docs (leitor/editor de texto .txt; salva na pasta do usuario)
  sapp/pacote.sapp         Pacotes (lista e instala os .app externos do GitHub)
  sapp/tarefas.sapp        Tarefas (gerenciador de tarefas: PID, estado, CPU e memoria)
  sapp/teclado.sapp        Teclado virtual (TAB no shell abre; clique nas teclas)
  usr/imagem.img           cabecalho do decodificador de imagens MIMG
  usr/libimagem.img        decodificador de imagens MIMG compilado
  imagem/logo.img          logo do boot (exibida 3 s antes do shell)
  usuario/                 pasta do usuario (o Gerenciador de Arquivos abre nela)
  usuario/docs/            pasta de documentos do usuario
  atualização/             pasta vazia: destino dos pacotes baixados do GitHub
  docs/LEIAME.TXT          este arquivo
No Gerenciador de Arquivos, abra usuario/docs e use "Novo doc" para criar
um texto; o Docs abre para editar; "Salvar" (ou Ctrl+S) grava no mesmo
arquivo e fecha a janela. Dentro de usuario, "Nova pasta" cria pastas,
"Mover" leva o item selecionado para outra pasta escolhida e "Renomear"
troca o nome de um arquivo ou pasta (a extensao do arquivo e mantida),
sempre dentro de usuario; a raiz principal e somente leitura e nao recebe
arquivos. Dentro de usuario, "Excluir" (tecla Del ou botao) apaga os
arquivos e pastas criados pelo usuario; a pasta docs do usuario e
protegida: nao pode ser movida, renomeada nem excluida (o conteudo dela
pode). No disco documentos e
pastas do usuario ficam gravados; pela ISO ficam na RAM e somem ao
reiniciar (o CD e somente leitura; nada e gravado no disco).
No shell, os comandos "desligar" e "reiniciar" desligam ou reiniciam o
computador.
Atualizacoes: a pasta atualização/ vai vazia para o disco; no sistema
instalado, o comando "atualizar" baixa os pacotes dos Releases do GitHub
para essa pasta e instala o escolhido.
O bootloader Mailos carrega os arquivos diretamente do CD-ROM (ISO9660).
A interface inicia sempre em modo de video (framebuffer VBE), sem modo texto,
e exibe os textos com a fonte bitmap .fnt.
EOF
} > build/leiame.txt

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

# espaco de usuario (ring 3): shell e servidor grafico compilados como
# binario SEPARADO do nucleo (a imagem shell.usr leva os dois programas,
# cada um em um processo com pilha propria; a ligacao vem depois das libs)
echo "      gcc src/userspace/shell.c (espaco de usuario ring 3)"
mkdir -p build/userspace
gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
    -fno-builtin -mno-sse -mno-mmx -mno-80387 -msoft-float -nostdlib \
    -Isrc/include -I bibliotecas -I grafico \
    -c src/userspace/shell.c -o build/userspace/shell.o
echo "      gcc src/userspace/servidor_grafico.c (servidor grafico ring 3)"
gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
    -fno-builtin -mno-sse -mno-mmx -mno-80387 -msoft-float -nostdlib \
    -Isrc/include -I bibliotecas -I grafico \
    -c src/userspace/servidor_grafico.c -o build/userspace/servidor_grafico.o
echo "      gcc src/userspace/api_apps.c (API dos apps externos .app)"
gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
    -fno-builtin -mno-sse -mno-mmx -mno-80387 -msoft-float -nostdlib \
    -Isrc/include -I bibliotecas -I grafico \
    -c src/userspace/api_apps.c -o build/userspace/api_apps.o
# shell de usuario como ARQUIVO SEPARADO na ISO (/usr), NAO embutido no nucleo

# aplicativo de sistema (.sapp): Gerenciador de Arquivos. Os fontes ficam em
# aplicativos/arquivos/ e sao ligados na secao .app_arquivos da imagem; depois
# o compilar.sh extrai essa secao como executavel SEPARADO
# (/sapp/arquivos.sapp), so com o codigo deste app.
# -fno-zero-initialized-in-bss: todo dado inicializado (mesmo zeros) vai para
# o arquivo do app, que nao carrega uma secao .bss propria.
echo "      gcc aplicativos/arquivos/*.sapp (Gerenciador de Arquivos, app de sistema)"
for fonte in aplicativos/arquivos/*.sapp; do
    nome="$(basename "$fonte" .sapp)"
    gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
        -fno-builtin -fno-zero-initialized-in-bss -mno-sse -mno-mmx -mno-80387 \
        -msoft-float -nostdlib \
        -Isrc/include -Iaplicativos/arquivos -I bibliotecas -I grafico \
        -x c -c "$fonte" -o "build/userspace/arq_${nome}.o"
done

echo "      gcc aplicativos/ultra/*.sapp (Ultra - Gerenciador de Discos)"
for fonte in aplicativos/ultra/*.sapp; do
    nome="$(basename "$fonte" .sapp)"
    gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
        -fno-builtin -fno-zero-initialized-in-bss -mno-sse -mno-mmx -mno-80387 \
        -msoft-float -nostdlib \
        -Isrc/include -Iaplicativos/ultra -I bibliotecas -I grafico \
        -x c -c "$fonte" -o "build/userspace/ult_${nome}.o"
done

echo "      gcc aplicativos/configuracoes/*.sapp (Configuracoes - app de sistema)"
for fonte in aplicativos/configuracoes/*.sapp; do
    nome="$(basename "$fonte" .sapp)"
    gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
        -fno-builtin -fno-zero-initialized-in-bss -mno-sse -mno-mmx -mno-80387 \
        -msoft-float -nostdlib \
        -Isrc/include -Iaplicativos/configuracoes -I bibliotecas -I grafico \
        -x c -c "$fonte" -o "build/userspace/cfg_${nome}.o"
done

echo "      gcc aplicativos/imagem/*.sapp (Imagem - visualizador de imagens)"
for fonte in aplicativos/imagem/*.sapp; do
    nome="$(basename "$fonte" .sapp)"
    gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
        -fno-builtin -fno-zero-initialized-in-bss -mno-sse -mno-mmx -mno-80387 \
        -msoft-float -nostdlib \
        -Isrc/include -Iaplicativos/imagem -I bibliotecas -I grafico \
        -x c -c "$fonte" -o "build/userspace/img_${nome}.o"
done

echo "      gcc aplicativos/docs/*.sapp (Docs - leitor/editor de texto)"
for fonte in aplicativos/docs/*.sapp; do
    nome="$(basename "$fonte" .sapp)"
    gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
        -fno-builtin -fno-zero-initialized-in-bss -mno-sse -mno-mmx -mno-80387 \
        -msoft-float -nostdlib \
        -Isrc/include -Iaplicativos/docs -I bibliotecas -I grafico \
        -x c -c "$fonte" -o "build/userspace/doc_${nome}.o"
done

echo "      gcc aplicativos/pacote/*.sapp (Pacotes - apps externos do GitHub)"
for fonte in aplicativos/pacote/*.sapp; do
    nome="$(basename "$fonte" .sapp)"
    gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
        -fno-builtin -fno-zero-initialized-in-bss -mno-sse -mno-mmx -mno-80387 \
        -msoft-float -nostdlib \
        -Isrc/include -Iaplicativos/pacote -I bibliotecas -I grafico \
        -x c -c "$fonte" -o "build/userspace/pac_${nome}.o"
done

echo "      gcc aplicativos/tarefas/*.sapp (Tarefas - Gerenciador de Tarefas)"
for fonte in aplicativos/tarefas/*.sapp; do
    nome="$(basename "$fonte" .sapp)"
    gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
        -fno-builtin -fno-zero-initialized-in-bss -mno-sse -mno-mmx -mno-80387 \
        -msoft-float -nostdlib \
        -Isrc/include -Iaplicativos/tarefas -I bibliotecas -I grafico \
        -x c -c "$fonte" -o "build/userspace/tar_${nome}.o"
done

echo "      gcc aplicativos/teclado/*.sapp (Teclado virtual)"
for fonte in aplicativos/teclado/*.sapp; do
    nome="$(basename "$fonte" .sapp)"
    gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
        -fno-builtin -fno-zero-initialized-in-bss -mno-sse -mno-mmx -mno-80387 \
        -msoft-float -nostdlib \
        -Isrc/include -Iaplicativos/teclado -I bibliotecas -I grafico \
        -x c -c "$fonte" -o "build/userspace/tec_${nome}.o"
done

echo "      gcc atualização/gerenciador.c (espaco de usuario ring 3)"
gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
    -fno-builtin -mno-sse -mno-mmx -mno-80387 -msoft-float -nostdlib \
    -Isrc/include -I bibliotecas -I grafico \
    -c "atualização/gerenciador.c" -o build/userspace/gerenciador.o
ld -m elf_i386 -T src/userspace/programa.ld -o build/userspace/gerenciador.elf build/userspace/gerenciador.o
objcopy -O binary build/userspace/gerenciador.elf build/gere.atua
# gerenciador de atualizacoes: binario separado, vai para a pasta
# atualização/ da ISO e do disco (a aplicacao e pelo comando atualizar)

# biblioteca grafica de espaco de usuario (independente do nucleo):
# fontes em grafico/*.gfx; o cabecalho e a biblioteca compilada vao para
# usr/ na ISO, com a extensao .gfx (como shell.usr, mailos.krn, ...)
echo "      gcc grafico/libgfx.gfx (biblioteca grafica, espaco de usuario)"
gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
    -fno-builtin -mno-sse -mno-mmx -mno-80387 -msoft-float -nostdlib \
    -Isrc/include -I bibliotecas -I grafico \
    -x c -c grafico/libgfx.gfx -o build/userspace/libgfx.o
ar rcs build/libgfx.gfx build/userspace/libgfx.o

# biblioteca de framebuffer de espaco de usuario (extensao .fer):
# fer.fer e a API; libfer.fer e a implementacao compilada em usr/libfer.fer
echo "      gcc grafico/libfer.fer (biblioteca de framebuffer, espaco de usuario)"
gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
    -fno-builtin -mno-sse -mno-mmx -mno-80387 -msoft-float -nostdlib \
    -Isrc/include -I bibliotecas -I grafico \
    -x c -c grafico/libfer.fer -o build/userspace/libfer.o
ar rcs build/libfer.fer build/userspace/libfer.o

# biblioteca de janelas de espaco de usuario (extensao .jan):
# janela.jan e a API; libjanela.jan e a implementacao compilada em usr/libjanela.jan
echo "      gcc grafico/libjanela.jan (biblioteca de janelas, espaco de usuario)"
gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
    -fno-builtin -mno-sse -mno-mmx -mno-80387 -msoft-float -nostdlib \
    -Isrc/include -I bibliotecas -I grafico \
    -x c -c grafico/libjanela.jan -o build/userspace/libjanela.o
ar rcs build/libjanela.jan build/userspace/libjanela.o

# decodificador de imagens MIMG (.img): le cabecalho/pixels de um buffer
echo "      gcc grafico/libimagem.img (decodificador de imagens, espaco de usuario)"
gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
    -fno-builtin -mno-sse -mno-mmx -mno-80387 -msoft-float -nostdlib \
    -Isrc/include -I bibliotecas -I grafico \
    -x c -c grafico/libimagem.img -o build/userspace/libimagem.o
ar rcs build/libimagem.img build/userspace/libimagem.o

# bibliotecas de usuario de texto, console e memoria (independentes do nucleo):
# fontes em bibliotecas/*.str, *.con e *.mem; o cabecalho e a biblioteca
# compilada vao para usr/ na ISO com as mesmas extensoes
echo "      gcc bibliotecas/libtexto.str (biblioteca de texto, espaco de usuario)"
gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
    -fno-builtin -mno-sse -mno-mmx -mno-80387 -msoft-float -nostdlib \
    -Isrc/include -I bibliotecas -I grafico \
    -x c -c bibliotecas/libtexto.str -o build/userspace/libtexto.o
ar rcs build/libtexto.str build/userspace/libtexto.o

echo "      gcc bibliotecas/libconsole.con (biblioteca de console, espaco de usuario)"
gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
    -fno-builtin -mno-sse -mno-mmx -mno-80387 -msoft-float -nostdlib \
    -Isrc/include -I bibliotecas -I grafico \
    -x c -c bibliotecas/libconsole.con -o build/userspace/libconsole.o
ar rcs build/libconsole.con build/userspace/libconsole.o

echo "      gcc bibliotecas/libmemoria.mem (biblioteca de memoria, espaco de usuario)"
gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
    -fno-builtin -mno-sse -mno-mmx -mno-80387 -msoft-float -nostdlib \
    -Isrc/include -I bibliotecas -I grafico \
    -x c -c bibliotecas/libmemoria.mem -o build/userspace/libmemoria.o
ar rcs build/libmemoria.mem build/userspace/libmemoria.o

echo "      gcc bibliotecas/libeventos.evt (biblioteca de eventos, espaco de usuario)"
gcc -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
    -fno-builtin -mno-sse -mno-mmx -mno-80387 -msoft-float -nostdlib \
    -Isrc/include -I bibliotecas -I grafico \
    -x c -c bibliotecas/libeventos.evt -o build/userspace/libeventos.o
ar rcs build/libeventos.evt build/userspace/libeventos.o

# imagem de usuario: shell + servidor grafico + bibliotecas que eles usam.
# O cabecalho .inicio (16 bytes: magia, versao e duas entradas) inicia o
# binario; o nucleo valida a magia/versao antes de criar os processos.
ld -m elf_i386 -T src/userspace/shell.ld -o build/userspace/shell.elf \
    build/userspace/shell.o build/userspace/servidor_grafico.o \
    build/userspace/api_apps.o \
    build/userspace/arq_arquivos.o build/userspace/arq_navegacao.o \
    build/userspace/arq_interface.o build/userspace/arq_icones.o \
    build/userspace/ult_ultra.o build/userspace/ult_interface.o \
    build/userspace/ult_discos.o \
    build/userspace/cfg_configuracoes.o build/userspace/cfg_interface.o \
    build/userspace/cfg_atualizar.o build/userspace/cfg_rede.o \
    build/userspace/cfg_sistema.o build/userspace/cfg_aplicativos.o \
    build/userspace/cfg_sobre.o \
    build/userspace/img_imagem.o build/userspace/img_interface.o \
    build/userspace/doc_docs.o build/userspace/doc_interface.o \
    build/userspace/pac_pacote.o build/userspace/pac_interface.o \
    build/userspace/tar_tarefas.o build/userspace/tar_interface.o \
    build/userspace/tec_teclado.o build/userspace/tec_interface.o \
    build/libimagem.img build/libeventos.evt build/libfer.fer \
    build/libjanela.jan build/libtexto.str
# shell.usr sem as secoes .app_*: cada app vira um executavel SEPARADO, so
# com o seu proprio codigo (secoes e enderecos definidos em shell.ld)
objcopy -R .app_arquivos -R .app_ultra -R .app_config -R .app_imagem -R .app_docs -R .app_pacote -R .app_tarefas -R .app_teclado -O binary \
    build/userspace/shell.elf build/shell.usr
objcopy --only-section=.app_arquivos -O binary build/userspace/shell.elf build/arquivos.sapp
objcopy --only-section=.app_ultra -O binary build/userspace/shell.elf build/ultra.sapp
objcopy --only-section=.app_config -O binary build/userspace/shell.elf build/configuracoes.sapp
objcopy --only-section=.app_imagem -O binary build/userspace/shell.elf build/imagem.sapp
objcopy --only-section=.app_docs -O binary build/userspace/shell.elf build/docs.sapp
objcopy --only-section=.app_pacote -O binary build/userspace/shell.elf build/pacote.sapp
objcopy --only-section=.app_tarefas -O binary build/userspace/shell.elf build/tarefas.sapp
objcopy --only-section=.app_teclado -O binary build/userspace/shell.elf build/teclado.sapp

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
# bibliotecas e programas de usuario: lista unica em ARQUIVOS_USR
for par in "${ARQUIVOS_USR[@]}"; do
    cp "${par%%:*}" "build/iso/usr/${par##*:}"
done
# logo do boot: fica so na ISO (/IMAGEM/LOGO.IMG); o estagio 2 de CD a carrega
# em 0x90000 e o nucleo a exibe por 3 segundos antes do shell
mkdir -p build/iso/imagem
cp imagem/logo.img build/iso/imagem/logo.img
# aplicativo de sistema: executavel separado em /sapp/arquivos.sapp
mkdir -p build/iso/sapp
cp build/arquivos.sapp build/iso/sapp/arquivos.sapp
cp build/ultra.sapp build/iso/sapp/ultra.sapp
cp build/configuracoes.sapp build/iso/sapp/configuracoes.sapp
cp build/imagem.sapp build/iso/sapp/imagem.sapp
cp build/docs.sapp build/iso/sapp/docs.sapp
cp build/pacote.sapp build/iso/sapp/pacote.sapp
cp build/tarefas.sapp build/iso/sapp/tarefas.sapp
cp build/teclado.sapp build/iso/sapp/teclado.sapp
# na ISO: apenas a pasta atualização/ vazia, para passar ao disco - e ali que
# o comando "atualizar" baixa do GitHub e instala os pacotes .auto
mkdir -p build/iso/atualização
# pasta do usuario: o Gerenciador de Arquivos abre direto nela; "voltar"
# mostra a raiz do meio de boot (arquivos de sistema). Dentro dela vai a
# pasta docs/ do usuario.
mkdir -p build/iso/usuario/docs
# pasta de arquivos temporarios do sistema (na ISO ela e somente leitura:
# o que for gravado dentro fica na RAM e some ao reiniciar)
mkdir -p build/iso/tpra
# pasta dos aplicativos externos (.app): na ISO tambem e RAM - instalar
# pela ISO funciona, mas some ao reiniciar; no disco fica gravado
mkdir -p build/iso/aplicativos
cp build/leiame.txt build/iso/docs/LEIAME.TXT
genisoimage -quiet -R -J -V "MAILOS_BETA_${CONSTRUCAO_PACOTE}" \
    -b inicio/iso/inimin.iso -no-emul-boot -boot-load-size 1 \
    -o build/mailos.iso build/iso
echo "      ISO: build/mailos.iso ($(stat -c %s build/mailos.iso) bytes)"
# copia da ISO final na raiz do projeto, sempre (a ISO pronta para usar/distribuir)
cp build/mailos.iso mailos.iso
echo "      copia: mailos.iso"

# REGRA: o que muda na ISO muda no disco pela atualizacao. O pacote (.auto) e
# um tar ustar com TUDO que a ISO tem, EXCETO inicio/iso/ (bootloader do CD:
# nao serve no disco). A lista vem de build/iso (arvore recem-gerada), entao
# arquivos novos entram automaticamente. Acrescenta o manifesto e o
# gerenciador (que nao ficam na ISO). Gerado em atualização/ para publicar.
# NUNCA e gravado no disco: o sistema instalado o baixa exclusivamente da
# internet pelo comando "atualizar".
rm -rf build/pacote_tmp
mkdir -p build/pacote_tmp
cp -a build/iso/. build/pacote_tmp/
cp build/pacote_manifesto.txt build/pacote_tmp/manifesto.txt
mkdir -p "build/pacote_tmp/atualização"
cp build/gere.atua "build/pacote_tmp/atualização/gere.atua"
# inicio/iso/ fica de fora: o bootloader do CD nao serve no disco e nao
# precisa ir no pacote de atualizacao (a ISO continua com ele).
(cd build/pacote_tmp && find . -type f | sed 's#^\./##' | grep -v '^inicio/iso/' | sort) > build/pacote_arquivos.txt
tar --format=ustar --owner=0 --group=0 --numeric-owner --mode='0644' --mtime='1970-01-01 00:00:00' \
    -cf "atualização/$PACOTE" -C build/pacote_tmp -T build/pacote_arquivos.txt
echo "      pacote: atualização/$PACOTE ($(stat -c %s "atualização/$PACOTE") bytes, tar)"

if [ ! -f disco.img ]; then
    # disco vazio (zeros, sem UltraFS): formatar so pelo comando
    # "formatar disco <nome>" dentro do Mailos; um disco existente nao e apagado
    echo "      criando disco.img vazio (16 MB, zeros, sem UltraFS)"
    dd if=/dev/zero of=disco.img bs=1M count=16 status=none
fi

echo "[6/6] Compilacao concluida."
echo "=============================================================="

# --- pacotes: calculadora (.app externo) + repositorio Mailos-pacotes ------
# A pasta pacotes/ é um repositorio git SEPARADO (MailonSuszek/Mailos-pacotes),
# ignorado por este repositorio. A cada compilacao o .app da calculadora é
# regenerado e, se algo mudou, é commitado, enviado e publicado no Releases.
# Nada disso entra na ISO nem no pacote de atualizacao - o sistema so conhece
# o app depois de instalado.
#
# Publica a calculadora no Releases do Mailos-pacotes com a tag fixa
# "calculadora.app". O GitHub NAO aceita asset com a extensao .app (nem pela
# API: "name has a file extension that is not allowed"), entao o asset é
# calculadora.app.comp: um arquivo compactado do sistema (.comp, ver
# src/include/comp.h) com o .app dentro - o Mailos descompacta e instala o
# .app (SYS_INSTALAR_APP aceita .comp).
# A release é criada uma unica vez; quando o arquivo muda, só o asset é
# substituido (edicao) - nunca outra release/tag. Usa gh quando instalado;
# senao a API com GITHUB_TOKEN.
publicar_release_pacotes() {
    local mudou="$1"
    local repo="MailonSuszek/Mailos-pacotes"
    local tag="calculadora.app"
    local asset="calculadora.app.comp"
    local comp="pacotes/calculadora/calculadora.app.comp"
    local api="https://api.github.com/repos/$repo"
    local notas="Calculadora do Mailos - aplicativo externo (.app)."

    if command -v gh >/dev/null 2>&1 || [ -n "${GITHUB_TOKEN:-}" ]; then
        [ -f "$comp" ] || return 1
    fi

    if command -v gh >/dev/null 2>&1; then
        # rascunho nao aparece em "release view": compara pela lista
        local existe=0
        if gh release list --repo "$repo" --limit 100 2>/dev/null |
           awk '{print $1}' | grep -qxF -- "$tag"; then
            existe=1
        fi
        if [ "$existe" -eq 0 ]; then
            gh release create "$tag" --repo "$repo" --title "$tag" \
                --notes "$notas" --latest || return 1
            mudou=1
        fi
        if [ "$mudou" -eq 1 ]; then
            gh release upload "$tag" "$comp" --repo "$repo" --clobber || return 1
        fi
        # garante publicada (sai de rascunho/pre-release)
        gh release edit "$tag" --repo "$repo" --draft=false \
            --prerelease=false --title "$tag" >/dev/null || return 1
        return 0
    fi

    if [ -n "${GITHUB_TOKEN:-}" ]; then
        local auth=(-H "Authorization: Bearer $GITHUB_TOKEN"
                    -H "Accept: application/vnd.github+json")
        local id
        local asset_id
        id=$(curl -fsSL "${auth[@]}" "$api/releases/tags/$tag" 2>/dev/null |
             awk '/"id":/ { if (match($0, /[0-9]+/)) { print substr($0, RSTART, RLENGTH); exit } }') || true
        if [ -z "$id" ]; then
            curl -fsSL -X POST "${auth[@]}" "$api/releases" \
                -d "{\"tag_name\":\"$tag\",\"name\":\"$tag\",\"body\":\"$notas\",\"make_latest\":\"true\"}" \
                >/dev/null || return 1
            id=$(curl -fsSL "${auth[@]}" "$api/releases/tags/$tag" 2>/dev/null |
                 awk '/"id":/ { if (match($0, /[0-9]+/)) { print substr($0, RSTART, RLENGTH); exit } }') || true
            mudou=1
        fi
        [ -n "$id" ] || return 1
        if [ "$mudou" -eq 1 ]; then
            asset_id=$(curl -fsSL "${auth[@]}" "$api/releases/$id/assets" 2>/dev/null |
                    awk '/"id":/ { if (match($0, /[0-9]+/)) id = substr($0, RSTART, RLENGTH) }
                         /"name": "calculadora.app.comp"/ { print id; exit }') || true
            if [ -n "$asset_id" ]; then
                curl -fsSL -X DELETE "${auth[@]}" \
                    "$api/releases/assets/$asset_id" >/dev/null || return 1
            fi
            curl -fsSL -X POST "${auth[@]}" \
                -H "Content-Type: application/octet-stream" \
                --data-binary @"$comp" \
                "https://uploads.github.com/repos/$repo/releases/$id/assets?name=$asset" \
                >/dev/null || return 1
        fi
        return 0
    fi

    echo "AVISO: gh nao instalado e GITHUB_TOKEN vazio: Releases nao publicado." >&2
    return 0
}

if [ -x pacotes/calculadora/compilar.sh ]; then
    if ./pacotes/calculadora/compilar.sh; then
        MUDOU_PACOTES=0
        if [ -d pacotes/.git ]; then
            if [ -n "$(git -C pacotes status --porcelain)" ]; then
                if git -C pacotes add -A &&
                   git -C pacotes commit -m "pacotes: calculadora .app (construcao $VERSAO_TEXTO)"; then
                    MUDOU_PACOTES=1
                    echo "      pacotes: commit feito"
                    if git -C pacotes push origin HEAD; then
                        echo "      pacotes: enviado para o GitHub"
                    else
                        echo "AVISO: commit feito, mas o push da pasta pacotes falhou." >&2
                    fi
                else
                    echo "AVISO: nao consegui commitar a pasta pacotes." >&2
                fi
            else
                echo "      pacotes: nada novo para commitar"
            fi
            if publicar_release_pacotes "$MUDOU_PACOTES"; then
                echo "      pacotes: Releases calculadora.app atualizado"
            else
                echo "AVISO: falha ao publicar a release calculadora.app." >&2
            fi
        fi
    else
        echo "AVISO: falha ao compilar a calculadora; pacotes nao foi alterado." >&2
    fi
fi

# compilacao concluida com sucesso: guarda a impressao digital para a
# proxima execucao poder pular tudo se nada mudar
printf '%s\n' "$IMPRESSAO" > "$ARQ_ESTADO"

if [ "$MODO_COMPILAR" -eq 1 ]; then
    echo "ISO pronta em: build/mailos.iso"
    exit 0
fi

iniciar_sistema
