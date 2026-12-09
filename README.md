# Mailos Beta v0.1

Sistema operacional escrito do zero para **x86 de 32 bits**:
bootloader próprio, kernel monolítico, sistema de arquivos **UltraFS**, pilha
TCP/IP, interface gráfica e shell interativo.

> Sistema em construção, testado no QEMU, Limbo e VirtualBox.

---

## O que o sistema tem

- **Boot próprio** em dois estágios para CD (El Torito sem emulação) e para
  disco.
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
  (`/iso`); pelo disco mostra o UltraFS. No disco, permite excluir pacotes de
  atualização (`.auto`) de `/atualização`, com confirmação (tecla `Del` ou
  botão `Excluir`). Duplo clique (ou Enter) num arquivo `.img` abre o
  visualizador de imagens; num `.txt`, o app Docs.
- **Imagem** (`imagem.sapp`): visualizador de imagens MIMG (`.img`) em janela,
  somente leitura, com a imagem escalada para caber; aceita até duas janelas
  abertas ao mesmo tempo.
- **Docs** (`docs.sapp`): leitor de texto (`.txt`) em janela, somente leitura,
  com rolagem por setas, Home/End, Page Up/Down e roda do mouse; aceita até
  duas janelas abertas ao mesmo tempo.
- **Ultra** (`ultra.sapp`): gerenciador de discos em janela, com confirmação
  antes das operações - lista os discos, formata o selecionado e instala o
  Mailos. Pela ISO oferece as três funções; no sistema instalado no disco,
  apenas a lista (somente leitura).
- **Bibliotecas de usuário**, cada uma em seu próprio arquivo:
  - `libgfx` (`.gfx`) — desenho em buffer de memória
  - `libfer` (`.fer`) — resolução, pixels, buffers e atualização da tela
  - `libimagem` (`.img`) — decodifica imagens MIMG
  - `libtexto` (`.str`) — texto, números e memória
  - `libconsole` (`.con`) — escrita, teclado e leitura de linha
  - `libmemoria` (`.mem`) — alocação via syscalls
  - `libeventos` (`.evt`) — eventos de teclado e mouse
  - `libjanela` (`.jan`) — janelas como superfície de conteúdo
- **Atualização pela internet** (app Configurações): baixa os pacotes `.auto`
  dos Releases do GitHub e aplica no sistema instalado no disco.

---

## Comandos do shell

O shell inicia sozinho, com o prompt fixo `Mailos:/>`. Digite `ajuda`:

| Comando | Efeito |
|---|---|
| `ultra` | abre o Ultra, o gerenciador de discos em janela gráfica: lista os discos, formata o selecionado e instala o sistema (formatar/instalar só pela ISO; no sistema instalado é só leitura) |
| `arquivos` | abre uma janela do Gerenciador de Arquivos (o shell continua funcionando; dá para abrir duas janelas; a roda do mouse rola a lista) |
| `config` | abre a janela de Configurações: atualizar o sistema (só no sistema do disco), ver a rede e ver as informações do sistema |
| `ajuda` | mostra os comandos |

---

## Como compilar e executar

Requisitos (Debian):

```bash
sudo apt install build-essential nasm genisoimage qemu-system-x86
```

```bash
./compilar.sh                     # compila, gera a ISO e abre o QEMU
./compilar.sh --somente-compilar  # apenas compila
```

A ISO fica em `build/mailos.iso` (e uma copia em `mailos.iso` na raiz do
projeto - a compilacao sempre atualiza as duas):

---

## Atualização

Cada compilação gera um pacote `<versão>_<construção>_<ano>_<letra>.auto` em `atualização/

- O pacote leva tudo o que a ISO tem, exceto `inicio/iso/` (bootloader do CD,
  que não serve no disco), mais o manifesto e o gerenciador.
- O pacote **nunca** é gravado no disco pela instalação do Ultra: ele é baixado
  **exclusivamente da internet** pelo app Configurações.
- Aplicar um pacote substitui os arquivos e a área de boot no disco, de modo
  que o que mudou na ISO muda igual no disco - inclusive arquivos novos em
  caminhos novos.
- A atualização só funciona no sistema iniciado pelo disco; a ISO nunca é
  atualizada.

Os 3 realeses `.auto` mais recente estão sempre publicado no GitHub para que o app Configurações o encontre.