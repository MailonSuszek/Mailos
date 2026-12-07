# Mailos Beta v0.1 — Construção 0.18.2026

Sistema operacional experimental escrito do zero para **x86 de 32 bits**:
bootloader próprio, kernel monolítico, sistema de arquivos **UltraFS**, pilha
TCP/IP, interface gráfica e shell interativo. Todo o código, os nomes de
arquivos, as mensagens e a interface estão em português.

> Sistema em construção, feito para estudar e experimentar conceitos de
> sistemas operacionais. Roda principalmente no QEMU.

---

## O que o sistema tem

- **Boot próprio** em dois estágios para CD (El Torito sem emulação) e para
  disco, sem GRUB.
- **Kernel monolítico** com paginação, heap do kernel e heap de usuário,
  tarefas preemptivas (round-robin), filas de espera, IPC por mensagens e
  chamadas de sistema por `int 0x80`.
- **UltraFS** (sistema de arquivos próprio, com inodes e diretórios) e VFS
  com dispositivos em `/dev`.
- **Discos**: ATA PIO, SATA AHCI e NVMe.
- **Rede**: Intel e1000 com ARP, IPv4, ICMP, UDP, TCP, DHCP, DNS e TLS 1.3.
- **USB**: UHCI, OHCI, EHCI e xHCI.
- **Vídeo**: framebuffer VBE, com fonte bitmap própria.
- **Entrada**: teclado e mouse PS/2, serial.
- **Energia**: ACPI com fallback para o QEMU.
- **Shell em espaço de usuário** (ring 3) e servidor gráfico como processos
  separados; os apps de sistema rodam em passos cooperativos, então o shell
  continua funcionando com janelas abertas (até duas do Gerenciador).
- **Gerenciador de Arquivos** (`arquivos.sapp`): janela com navegação por
  pastas, ícones por tipo de arquivo e barra de status. Pela ISO mostra o CD
  (`/iso`); pelo disco mostra o UltraFS.
- **Bibliotecas de usuário**, cada uma em seu próprio arquivo:
  - `libgfx` (`.gfx`) — desenho em buffer de memória
  - `libfer` (`.fer`) — resolução, pixels, buffers e atualização da tela
  - `libimagem` (`.img`) — decodifica imagens MIMG
  - `libtexto` (`.str`) — texto, números e memória
  - `libconsole` (`.con`) — escrita, teclado e leitura de linha
  - `libmemoria` (`.mem`) — alocação via syscalls
  - `libeventos` (`.evt`) — eventos de teclado e mouse
  - `libjanela` (`.jan`) — janelas como superfície de conteúdo
- **Atualização pela internet** (`atualizar`): baixa os pacotes `.auto` dos
  Releases do GitHub e aplica no sistema instalado no disco.

---

## Comandos do shell

O shell inicia sozinho, com o prompt fixo `Mailos:/>`. Digite `ajuda`:

| Comando | Efeito |
|---|---|
| `discos` | lista os discos com nome, modelo, tamanho e estado |
| `formatar disco <nome>` | formata o disco em Ultra (vazio) |
| `instalar` | instala o sistema no disco Ultra montado (pede `s` + Enter) |
| `rede` | mostra MAC, IP, máscara, gateway, DNS e contadores da rede |
| `arquivos` | abre uma janela do Gerenciador de Arquivos (o shell continua funcionando; dá para abrir duas janelas; a roda do mouse rola a lista) |
| `atualizar` | lista os pacotes `.auto` do GitHub e instala o escolhido |
| `sobre` | mostra o sistema, a versão, a construção e a última atualização |
| `ajuda` | mostra os comandos |

`discos`, `formatar disco` e `instalar` só existem quando o sistema foi
iniciado pela ISO; `atualizar` só existe quando foi iniciado pelo disco.

---

## Como compilar e executar

Requisitos (Debian/Ubuntu):

```bash
sudo apt install build-essential nasm genisoimage qemu-system-x86
```

```bash
./compilar.sh                     # compila, gera a ISO e abre o QEMU
./compilar.sh --somente-compilar  # apenas compila
./compilar.sh --teste             # compila e executa sem janela
```

A ISO fica em `build/mailos.iso`:

```bash
qemu-system-i386 -m 256M -boot d -cdrom build/mailos.iso \
    -drive file=disco.img,format=raw,if=ide -serial stdio
```

No VS Code, **Ctrl+Shift+B** executa o build.

O `disco.img` (16 MB) é criado vazio apenas se não existir; nada é formatado
automaticamente. Formatar é ato explícito: `formatar disco <nome>`.

Depois de `instalar`, o disco inicia sozinho:

```bash
qemu-system-i386 -m 256M -boot c \
    -drive file=disco.img,format=raw,if=ide -serial stdio
```

---

## Atualização

Cada compilação gera um pacote `<versão>_<construção>_<ano>_<letra>.auto` em `atualização/`
(a letra avança: `_a`, `_b`, ..., `_z`, `_aa`...). **Vale a última letra**:
os pacotes antigos são histórico e podem ser ignorados.

- O pacote leva tudo o que a ISO tem, exceto `inicio/iso/` (bootloader do CD,
  que não serve no disco), mais o manifesto e o gerenciador.
- O pacote **nunca** é gravado no disco pelo `instalar`: ele é baixado
  **exclusivamente da internet** pelo comando `atualizar`.
- Aplicar um pacote substitui os arquivos e a área de boot no disco, de modo
  que o que mudou na ISO muda igual no disco - inclusive arquivos novos em
  caminhos novos.
- A atualização só funciona no sistema iniciado pelo disco; a ISO nunca é
  atualizada.

Publique o `.auto` mais recente nos Releases do GitHub
(`MailonSuszek/Mailos`) para que `atualizar` o encontre.