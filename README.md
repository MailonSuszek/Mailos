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
  pastas, ícones por tipo de arquivo e barra de status. Abre direto na pasta
  `usuario` do meio de boot (com a pasta `docs` dentro); `Voltar` (ou
  `Subir`) mostra a raiz com os arquivos de sistema. Pela ISO mostra o CD
  (`/iso`); pelo disco mostra o UltraFS. No disco, permite excluir pacotes de
  atualização (`.auto`) de `/atualização`, com confirmação (tecla `Del` ou
  botão `Excluir`). Dentro de `usuario` também permite excluir os arquivos e
  pastas criados pelo usuário, com a mesma confirmação; a pasta `docs` do
  usuário é protegida e não pode ser movida, renomeada nem excluída (o
  conteúdo dela pode). Dentro de `usuario/docs`, o botão `Novo doc` cria um
  `.txt` e abre o Docs para editar. Ainda dentro de `usuario`, `Nova pasta`
  cria uma pasta (no disco fica gravada; pela ISO, na RAM), `Mover` abre a
  escolha de uma pasta de destino e `Renomear` troca o nome de um arquivo ou
  pasta (a extensão do arquivo, como `.txt`, é mantida) — tudo sempre dentro
  de `usuario`; a raiz principal é somente
  leitura/visualização e não recebe arquivos. Pela ISO, como o CD é somente
  leitura, documentos e pastas do usuário ficam na RAM e somem ao reiniciar,
  sem gravar nada no disco. Um clique seleciona o item; duplo clique (ou
  Enter) entra numa pasta, abre um `.img` no visualizador de imagens ou um
  `.txt` no Docs.
- **Imagem** (`imagem.sapp`): visualizador de imagens MIMG (`.img`) em janela,
  somente leitura, com a imagem escalada para caber; aceita até duas janelas
  abertas ao mesmo tempo.
- **Docs** (`docs.sapp`): leitor/editor de texto (`.txt`) em janela, com
  rolagem por setas, Home/End, Page Up/Down e roda do mouse. Documentos
  dentro de `usuario` (também os movidos para outras pastas) podem ser
  editados e salvos no mesmo arquivo pelo botão `Salvar` ou por `Ctrl+S`,
  que fecham a janela; pela ISO, os documentos criados em
  `/iso/usuario` ficam na RAM e somem ao reiniciar. Os demais são somente
  leitura. Aceita até duas janelas abertas ao mesmo tempo.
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
- **Configurações** (app `configuracoes.sapp`): reúne a atualização pela
  internet (baixa os pacotes `.auto` dos Releases do GitHub e aplica no
  sistema instalado no disco), as informações da rede, do sistema (relógio,
  memória livre, vídeo e disco montado) e o "Sobre" do Mailos. Desligar e
  reiniciar ficam no shell (`desligar` / `reiniciar`).

---

## Comandos do shell

O shell inicia sozinho, com o prompt fixo `Mailos:/>`. Digite `ajuda`:

| Comando | Efeito |
|---|---|
| `ultra` | abre o Ultra, o gerenciador de discos em janela gráfica: lista os discos, formata o selecionado e instala o sistema (formatar/instalar só pela ISO; no sistema instalado é só leitura) |
| `arquivos` | abre uma janela do Gerenciador de Arquivos (o shell continua funcionando; dá para abrir duas janelas; a roda do mouse rola a lista) |
| `config` | abre a janela de Configurações: atualizar o sistema (só no sistema do disco), ver a rede, ver relógio/memória/vídeo/disco e ver as informações do sistema |
| `desligar` | desliga o computador (ACPI, com fallback do QEMU) |
| `reiniciar` | reinicia o computador |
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
- A pasta `usuario/` **nunca** é tocada pela atualização: arquivos e pastas
  criados pelo usuário permanecem. Entradas de pacote com caminho para
  `usuario/` são ignoradas, e nomes com `..` (que escapariam da árvore) são
  recusados como pacote inválido.
- A atualização só funciona no sistema iniciado pelo disco; a ISO nunca é
  atualizada.

Os 3 realeses `.auto` mais recente estão sempre publicado no GitHub para que o app Configurações o encontre.