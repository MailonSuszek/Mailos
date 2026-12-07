# Mailos Beta v0.1 — Construção 0.17.2026

Sistema operacional experimental escrito do zero para **x86 de 32 bits**, com
bootloader próprio, kernel monolítico, sistema de arquivos **UltraFS**, pilha
TCP/IP, drivers de armazenamento e shell interativo. Todo o código, os nomes de
arquivos, as mensagens e a interface estão em português.

> Este é um sistema em construção. Ele foi feito para estudar e experimentar
> conceitos de sistemas operacionais e roda principalmente no QEMU.

---

## Visão geral

| Item | Implementação |
|---|---|
| Arquitetura | x86, 32 bits, modo protegido |
| Boot | Bootloader próprio em dois estágios (CD e disco), sem GRUB |
| Imagem | ISO El Torito sem emulação (arquivos separados, sem imagem de disquete dentro), gerada com `genisoimage` |
| Kernel | Monolítico, ligado em `0x10000` |
| Memória | Paginação, identity map de 1 GB, heap do kernel em `0xC0000000` e heap de usuário em `0x60000000`–`0x70000000` |
| Processos | Tarefas de kernel preemptivas (round-robin) + shell de usuário em ring 3 via `int 0x80` |
| Sincronização | Filas de espera do escalonador (dormir/ceder/acordar) |
| IPC | Filas de mensagens nomeadas |
| Syscalls | `int 0x80` com convenção `eax`/`ebx`/`ecx`/`edx` |
| Arquivos | VFS + UltraFS com inodes, diretórios e dispositivos em `/dev` |
| Discos | ATA PIO, SATA AHCI e NVMe por polling/DMA |
| Rede | Intel e1000, ARP, IPv4, ICMP, UDP e TCP |
| Atualização | Pacote `0_17_2026_<letra>.auto` a cada compilação; `atualizar` baixa dos Releases do GitHub e aplica só no sistema do disco (a ISO leva a pasta `atualização/` vazia) |
| Entrada | Teclado e mouse PS/2, serial e framebuffer VBE |
| Gráficos | Framebuffer VBE no kernel + `libgfx` (`.gfx`, desenha em buffer de memória), `libfer` (`.fer`, gerencia resolução, pixels, buffers e atualização da tela via syscalls) e `libimagem` (`.img`, decodifica imagens MIMG) |
| Bibliotecas de usuário | `libtexto` (`.str`, texto/números/memória), `libconsole` (`.con`, escrita, teclado e leitura de linha), `libmemoria` (`.mem`, alocação via syscalls), `libeventos` (`.evt`, eventos de teclado e mouse) e `libjanela` (`.jan`, área interna das janelas como superfície de conteúdo dos aplicativos) |
| Aplicativos | `arquivos.sapp` — Gerenciador de Arquivos (app de sistema). Fontes em `aplicativos/arquivos/`; o binário é um executável separado em `/sapp/arquivos.sapp`, carregado pelo shell em `0x40F00000` (seção `.app` da imagem). Convenção: `.sapp` = aplicativo de sistema; `.app` = programa externo (não nativo) |
| USB | Detecção e inicialização de UHCI, OHCI, EHCI e xHCI |
| Energia | ACPI com fallback para os métodos do QEMU |

---

## Requisitos

Em Debian/Ubuntu:

```bash
sudo apt install build-essential nasm genisoimage qemu-system-x86 python3
```

Ferramentas usadas no desenvolvimento:

- GCC com suporte a `-m32`
- NASM
- `genisoimage`
- QEMU (`qemu-system-i386`)
- Python 3 (opcional, apenas para testes pelo hospedeiro)

---

## Como compilar e executar

### Pelo VS Code

Pressione **Ctrl+Shift+B**. A tarefa padrão de `.vscode/tasks.json` executa
`./compilar.sh`, que compila o kernel, monta os bootloaders (CD e disco), gera
a ISO e abre o QEMU já com a ISO.

Outras tarefas disponíveis:

- **Mailos: somente compilar** — gera a ISO sem abrir o QEMU.
- **Mailos: testar sem janela (serial)** — executa o QEMU sem interface gráfica,
  com a saída serial no terminal.

### Pela linha de comando

```bash
./compilar.sh                     # compila, gera a ISO e abre o QEMU
./compilar.sh --somente-compilar  # apenas compila
./compilar.sh --teste             # compila e executa sem janela
```

A ISO fica em `build/mailos.iso` e também pode ser inicializada manualmente:

```bash
qemu-system-i386 -m 256M -boot d -cdrom build/mailos.iso \
    -drive file=disco.img,format=raw,if=ide -serial stdio
```

O `./compilar.sh` executa o QEMU com AHCI, xHCI e e1000 (portas 5555/5556
redirecionadas para o hospedeiro); o exemplo manual acima é o mínimo para
boot, discos e shell.

O arquivo `disco.img` (16 MB) é criado **vazio** (zeros, sem UltraFS) somente
se ainda não existir; um disco existente nunca é apagado pelo build. Na
inicialização a partir da ISO o sistema apenas procura discos e monta o
UltraFS se ele já existir — nenhum disco é formatado automaticamente.
Formatar é uma ação explícita no shell de usuário: `formatar disco <nome>`.

### Atalhos do QEMU

- **Ctrl+Alt+G** libera o mouse da janela.
- **Ctrl+Alt+F** alterna a tela cheia.
- **Ctrl+C** no terminal serial encerra o QEMU.

---

## Fluxo de inicialização

1. Pela ISO (El Torito sem emulação), o BIOS carrega o `inimin.iso` em `0x7C00`.
2. `estagio1.asm` lê o `inicio.iso` do CD-ROM (ISO9660: `/INICIO/ISO/INICIO.ISO`)
   para `0x8000` e salta para ele.
3. O estágio 2 (`estagio2.asm`):
   - obtém o mapa de memória E820 (ou E801/88h como fallback);
   - lê `/NUCLEO/MAILOS.KRN` do CD-ROM para `0x10000` e `/USR/SHELL.USR`
     para `0x80000`, carrega a logo opcional `/IMAGEM/LOGO.IMG` em `0x90000`
     e publica o manifesto de boot em `0x4F00` (magia `BOOT`, versão, origem,
     endereços/tamanhos, logo e ponteiros para o mapa E820 e o vídeo); os
     tamanhos legados em `0x4FF4`/`0x4FF8` continuam gravados;
   - carrega a **ISO inteira** para `0x200000` (lotes de até 48 KiB lidos pelo
     BIOS em `0x90000` e copiados em modo protegido, já que o BIOS não escreve
     acima de 1 MB) e guarda endereço/tamanho no manifesto (versão 3): é o que
     permite o Gerenciador de Arquivos listar o CD em `/iso`;
   - tenta configurar o vídeo VBE em 1024×768×32;
   - entra no modo protegido e salta para o kernel em `0x10000`.
Boot pelo disco (sem ISO): o BIOS carrega o setor 0 (`inimin.disk`) em
`0x7C00`, que lê o `inicio.disk` dos blocos reservados do UltraFS para
`0x8000`; o estágio 2 de disco lê núcleo e shell dos mesmos blocos
reservados e o restante do fluxo é idêntico.

4. O kernel inicializa, nesta ordem:
   - serial, console e registro;
   - memória física, paginação, heap e vídeo;
   - GDT/TSS, IDT, PIC, timer, teclado e mouse;
   - PCI, USB, relógio, energia e rede;
   - camada de bloco, cache, ATA, AHCI, NVMe e UltraFS (montado somente se já
     existir; disco vazio/sem Ultra não é formatado no boot);
   - IPC, escalonador e daemons;
   - a logo do boot (se carregada) é desenhada por 3 segundos, a tela é
     limpa e o núcleo reimprime o título do sistema;
   - shell de usuário em ring 3.

O mapa E820 fica em `0x5000`, no formato `"PMEM"`, e as informações de vídeo
ficam em `0x6000`; ambos são apontados pelo manifesto de boot em `0x4F00`.
O kernel valida o manifesto antes de usar qualquer campo e, quando ele não
existe (disco instalado por uma versão antiga), cai nos endereços legados.

---

## Arquitetura

### Memória

- **PMM**: bitmap de páginas de 4 KB para toda a memória física até 1 GB.
- **VMM**: diretório de páginas com identity map de 1 GB, o que permite usar
  endereços físicos como ponteiros durante a inicialização.
- O framebuffer também é mapeado em `0xF0000000`.
- As seções de texto e dados somente leitura do kernel são marcadas como
  somente leitura.
- **Heap**: região virtual `0xC0000000`–`0xC4000000`, com páginas físicas
  mapeadas sob demanda. Fornece `kmalloc`, `kzalloc`, `krealloc` e `kfree`.
- **Heap de usuário**: faixa virtual `0x60000000`–`0x70000000`, mapeada em
  páginas U/S sob demanda por `SYS_ALOCAR`; `SYS_LIBERAR` desmapeia e devolve
  as páginas ao PMM. A validação de ponteiros usa exatamente os blocos
  alocados por esse heap.

### Camadas e responsabilidades

Cada camada só fala com a seguinte por um contrato explícito:

| Camada | Responsabilidade | Não faz |
|---|---|---|
| **Bootloader** (`src/boot`) | BIOS, disco/CD, mapa E820, VBE, modo protegido; carrega núcleo e shell e publica o manifesto `BOOT` em `0x4F00` | não monta sistemas de arquivos, não cria processos nem toca em hardware depois de entregar o controle |
| **Kernel** (`src/kernel`) | memória (PMM/VMM/heaps), interrupções, drivers, VFS/UltraFS, rede, IPC, escalonador, validação da fronteira e despacho de `int 0x80` | não desenha a interface do shell nem executa lógica de aplicativo |
| **Espaço de usuário** (`src/userspace`, `grafico`, `bibliotecas`) | shell, servidor gráfico e bibliotecas; toda a interação com hardware passa por `int 0x80` | não acessa portas, interrupções ou memória do kernel diretamente |

O fluxo de comunicação é sempre em mão única entre camadas vizinhas:
`bootloader → kernel` pelo manifesto de boot; `usuário → kernel` por
`mailos_syscall()`; `kernel → usuário` apenas pelos valores de retorno e
buffers validados das syscalls. Shell, servidor gráfico e aplicativos falam
entre si por IPC e memória compartilhada da própria imagem, sem envolver o
kernel no conteúdo.

### ABI e camadas

Os contratos que cruzam as camadas ficam em `src/include` e são compartilhados
sem duplicação de estruturas ou constantes:

- `bootinfo.h` — manifesto que o bootloader publica em `0x4F00` para o kernel
  (magia, versão, origem, núcleo, shell, mapa de memória e vídeo), com
  validação e fallback para os endereços legados;
- `mailos_abi.h` — números `SYS_*`, limites e estruturas binárias passadas
  entre kernel e ring 3; a versão da ABI acompanha a imagem de usuário;
- `mailos_syscall.h` — única função `mailos_syscall()` que executa `int 0x80`;
  bibliotecas e programas não repetem a convenção de registradores;
- `grafico_protocolo.h` — contrato ring 3 ↔ ring 3 entre shell, servidor
  gráfico e `libjanela` (mensagens IPC e tabela de superfícies).

O início de `shell.usr` é um `cabecalho_imagem_usuario_t` de 16 bytes com
magia `MUSR`, versão da ABI e os dois pontos de entrada. O kernel recusa uma
imagem com versão incompatível, mas ainda aceita a tabela antiga de 8 bytes
para não quebrar instalações anteriores. Os ponteiros recebidos em `int 0x80`
são validados contra a imagem, as pilhas e os blocos do heap de usuário;
textos são copiados com limite para buffers do kernel.

### Interrupções e proteção

- GDT com segmentos de kernel, TSS e pilha de interrupção.
- IDT com 48 vetores de interrupção, exceções e a porta `0x80` em nível 3.
- PIC remapeado para os vetores 32–47.
- Timer PIT a 100 Hz, teclado PS/2, mouse PS/2 e serial IRQ.
- Exceções de CPU são exibidas no console e no registro; falhas de página
  mostram o endereço de `CR2`.

### Tarefas, sincronização e IPC

- O escalonador é preemptivo e round-robin, com prioridade única, tarefa ociosa
  e fila de tarefas prontas.
- A troca de contexto fica em `tarefa.asm`.
- `scheduler_dormir` usa ticks do timer; `scheduler_ceder` devolve a CPU.
- As filas de espera do escalonador (`fila_*`) são o mecanismo de sincronização
  usado pelo IPC e pelas tarefas bloqueadas.
- O IPC oferece filas nomeadas com mensagens de até 64 bytes de dados;
  operações de envio e recebimento podem bloquear ou usar tempo limite zero.

### Chamadas de sistema

A convenção é:

```c
eax = número da chamada
ebx, ecx, edx = argumentos
retorno em eax
```

Chamadas implementadas em `syscall.c`:

| Número | Nome | Descrição |
|---:|---|---|
| 0 | `SYS_SAIR` | encerra a tarefa atual |
| 1 | `SYS_ESCREVER` | escreve texto no console |
| 2 | `SYS_LER` | lê uma tecla |
| 3 | `SYS_CEDER` | cede a CPU |
| 4 | `SYS_OBTER_PID` | retorna o PID atual |
| 5 | `SYS_DORMIR` | dorme por N ticks |
| 6 | `SYS_ABRIR` | abre um arquivo |
| 7 | `SYS_FECHAR` | fecha um descritor |
| 8 | `SYS_LER_ARQUIVO` | lê de um arquivo |
| 9 | `SYS_ESCREVER_ARQUIVO` | escreve em um arquivo |
| 10 | `SYS_OBTER_TEMPO` | segundos desde o boot |
| 11 | `SYS_MEMORIA` | memória física livre |
| 12 | `SYS_TAREFA_ATUAL` | PID da tarefa atual |
| 13 | `SYS_LER_TECLA` | alias de `SYS_LER` |
| 14 | `SYS_ALOCAR` | aloca páginas no heap do processo (mapeadas em `0x60000000`) |
| 15 | `SYS_LIBERAR` | libera um bloco do heap do processo |
| 16 | `SYS_CRIAR_ARQUIVO` | cria arquivo ou diretório |
| 17 | `SYS_REMOVER_ARQUIVO` | remove arquivo |
| 18 | `SYS_DESLIGAR` | desliga via ACPI/fallback |
| 19 | `SYS_REINICIAR` | reinicia o computador |
| 20 | `SYS_ESTAT` | informações de um arquivo |
| 21 | `SYS_MUDAR_DIRETORIO` | muda o diretório atual |
| 22 | `SYS_IPC_CRIAR` | cria uma fila IPC |
| 23 | `SYS_IPC_ENVIAR` | envia texto para uma fila |
| 24 | `SYS_IPC_RECEBER` | recebe uma mensagem |
| 25 | `SYS_HORA_TEXTO` | data/hora formatada |
| 26 | `SYS_LIMPAR` | limpa o console |
| 27 | `SYS_LISTAR_DISCOS` | lista discos em `info_disco_t[]` (retorna a quantidade) |
| 28 | `SYS_FORMATAR_DISCO` | formata um disco em Ultra vazio, pelo nome ou índice |
| 29 | `SYS_INSTALAR_SISTEMA` | instala o sistema no disco Ultra montado |
| 30 | `SYS_DISCO_ULTRA_MONTADO` | nome do disco Ultra montado (1) ou nenhum (0) |
| 31 | `SYS_REDE_INFO` | preenche `info_rede_t` (MAC, IP, gateway e contadores) |
| 32 | `SYS_LISTAR_ATUALIZACOES` | lista os pacotes `.auto` de `/atualização` no disco |
| 33 | `SYS_APLICAR_ATUALIZACAO` | aplica um pacote pelo nome (substitui arquivos + área de boot) |
| 34 | `SYS_SOBRE` | preenche `info_sistema_t` (versão, construção, última atualização e origem do boot) |
| 35 | `SYS_GITHUB_BAIXAR_ATUALIZACAO` | baixa um pacote `.auto` dos Releases do GitHub para `/atualização` |
| 36 | `SYS_GITHUB_LISTAR_ATUALIZACOES` | lista os pacotes `.auto` dos Releases do GitHub |
| 37 | `SYS_VIDEO_INFO` | preenche `info_video_modo_t` (resolução, pitch, bpp e ativo) |
| 38 | `SYS_VIDEO_ATUALIZAR` | copia um quadro de pixels do usuário para o framebuffer (`video_quadro_t`) |
| 39 | `SYS_LER_EVENTO` | copia eventos de entrada (`evento_entrada_t[]`) |
| 40 | `SYS_VIDEO_CAPTURAR` | copia uma área da tela para o usuário (`video_captura_t`) |
| 41 | `SYS_IPC_ENVIAR_MENSAGEM` | envia uma `mensagem_ipc_t` (tipo/tamanho/dados) |

O shell de usuário usa estas chamadas para escrever, ler teclas e executar
`discos` (27), `formatar disco <nome>` (28), `instalar` (29/30), `rede` (31),
`atualizar` (36 lista, 35 baixa e 33 aplica) e `sobre` (34).

---

## Armazenamento e UltraFS

### Camada de bloco

`disco.c` mantém o registro de dispositivos de bloco e um cache de 64 buffers
com sincronização e invalidação. Todos os discos expõem `ler`, `escrever`,
nome, modelo, quantidade de setores e tamanho do setor.

Drivers registrados:

- `ata0m`, `ata0e`, `ata1m`, `ata1e` — ATA PIO LBA28 (mestre/escravo);
- `sataN` — SATA AHCI com command list, FIS, PRDT, IDENTIFY e READ/WRITE DMA
  EXT;
- `nvme0` — NVMe com fila administrativa e uma fila de E/S.

### Layout do UltraFS

| Região | Blocos |
|---|---|
| Setor de boot (`inimin.disk`) | 0 |
| Superbloco | 1 |
| Bitmap de blocos | 2–17 |
| Tabela de inodes | 18–273 |
| Reserva de boot (cabeçalho `MBOT`, `inicio.disk`, núcleo, shell) | 274–2321 |
| Dados | 2322 em diante |

- Blocos de 512 bytes.
- Magia `ULTR`, versão 2. Discos no formato antigo (versão 1) precisam ser
  formatados de novo com `formatar disco <nome>`.
- 1024 inodes de 128 bytes.
- Até 55 caracteres por nome de arquivo.
- Alocação contígua de blocos.
- O superbloco guarda total de blocos, blocos livres, início das regiões,
  raiz e datas.
- Se a magia for inválida, o disco fica sem montagem (vazio/sem Ultra) até o
  usuário executar `formatar disco <nome>` no shell; a formatação cria apenas
  superbloco, bitmap, inodes e a raiz — nenhum arquivo.
- O comando `instalar` grava no disco a estrutura de pastas do sistema
  instalado (`nucleo/`, `usr/`, `fontes/`, `disco/`, `docs/` e `atualização/`
  — a pasta de boot do CD, `inicio/iso/`, fica só na ISO, não vai para o
  disco) e a área de boot (setor 0 com assinatura `AA55`,
  cabeçalho `MBOT` e imagens nos blocos reservados) — depois disso o disco
  inicia sozinho, sem a ISO. Um disco apenas formatado não tem `AA55` e não
  inicia: é preciso executar `instalar`. As imagens de núcleo/shell usadas
  são as que estão em memória (em `0x10000`/`0x80000`; tamanhos em
  `0x4FF4`/`0x4FF8`).

### VFS

O VFS normaliza caminhos, resolve diretórios, controla descritores abertos e
expõe dispositivos sintéticos em `/dev`:

| Dispositivo | Função |
|---|---|
| `/dev/console` | console do kernel |
| `/dev/serial` | porta serial |
| `/dev/nulo` | descarta escritas |
| `/dev/zero` | fornece zeros |
| `/dev/relogio` | data e hora |
| `/dev/aleatorio` | números pseudoaleatórios |
| `/dev/tempo` | tempo ligado ao sistema |
| `/dev/memoria` | estatísticas de memória |

O shell de usuário atual não expõe comandos de arquivo para abrir/ler/
escrever/criar/remover: essas operações existem como syscalls e são usadas
pelo kernel (ex.: daemons que gravam no UltraFS) e pelo Gerenciador de
Arquivos, que só lista e navega pelos diretórios (`SYS_LISTAR_DIRETORIO`).
A interface interativa é `discos`, `formatar disco <nome>`, `instalar`,
`rede`, `arquivos`, `atualizar`, `sobre` e `ajuda` (ver Interface).

---

## Rede

O driver `e1000` usa DMA por MMIO e processa as filas por polling. A pilha
implementa:

- ARP com cache de vizinhos;
- IPv4 com IP fixo inicial `10.0.2.15/24` e gateway `10.0.2.2`, substituídos
  pelo cliente DHCP no boot quando há servidor; destinos fora da sub-rede
  são roteados pelo gateway (o ARP é resolvido para o gateway);
- ICMP de eco (responde a ping);
- UDP com servidor de eco na porta **5556**;
- TCP com servidor de eco na porta **5555**.

Logo no boot, depois que o driver sobe, o cliente DHCP roda (DISCOVER →
OFFER → REQUEST → ACK, com retransmissões por até 3 s) e configura IP,
máscara, gateway, DNS e tempo de concessão — sem linhas de rede no
console (o estado fica no registro interno do kernel). Sem resposta de
servidor DHCP, a interface mantém o IP fixo padrão. O DNS
aprendido fica no kernel (`rede_servidor_dns()`) e é usado pelo cliente DNS
interno (`rede_resolver`), que o cliente HTTP usa para resolver o host.
A função `rede_dhcp_configurar(timeout_ms)` pode ser chamada de novo pelo
kernel a qualquer momento.

O `compilar.sh` já cria os redirecionamentos de porta:

```text
tcp::5555 -> 10.0.2.15:5555
udp::5556 -> 10.0.2.15:5556
```

Dentro do Mailos, o shell tem um comando de rede: `rede` mostra MAC, IP,
gateway, DNS e contadores (RX/TX, falhas e ARP/ICMP/UDP/TCP). O cliente
HTTP/1.1 (`http_obter`) é uma API do kernel usada pelo cliente de
atualizações (`github.c`), chamado pelo comando `atualizar` do shell para
listar e baixar os pacotes dos Releases.

O outro teste é feito pelo hospedeiro, com o QEMU em execução (a pilha de
rede processa os pacotes e responde nos servidores de eco):

```python
import socket

tcp = socket.create_connection(("127.0.0.1", 5555), timeout=3)
tcp.sendall(b"ola mailos tcp")
print(tcp.recv(64))
tcp.close()

udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
udp.settimeout(3)
udp.sendto(b"ola mailos udp", ("127.0.0.1", 5556))
print(udp.recvfrom(64))
```

Os pacotes são processados pela IRQ do timer a cada 20 ms — esta construção
não ativa o escalonador preemptivo (o shell de ring 3 é a tarefa principal),
então o polling na IRQ garante o atendimento mesmo com o shell ocioso.

**Cliente TCP do kernel (sem comando de shell):** tarefas e daemons do
kernel podem abrir conexões TCP de saída com `rede_tcp_conectar(destino,
porta_destino, porta_local, timeout_ms)` (porta local 0 = efêmera 40000+;
retorno é a porta local ou -1), enviar com `rede_tcp_enviar(porta_local,
dados, tamanho)` e receber com `rede_tcp_receber(porta_local, buffer,
capacidade, timeout_ms)` (retorna bytes lidos, 0 em timeout ou -1 se o par
fechou), além de `rede_tcp_fechar(porta_local)` (FIN e libera o slot). As
chamadas são bloqueantes com limite de tempo
e dividem os 4 slots de conexão com o servidor de eco. Cada conexão do
cliente tem uma fila de recepção circular de 2048 bytes. Não há comando no
shell para isso — é uma API do kernel.

```c
int porta = rede_tcp_conectar(ip_destino, 80, 0, 3000);
if (porta > 0) {
    rede_tcp_enviar((u16)porta, pedido, strlen(pedido));
    int n = rede_tcp_receber((u16)porta, buffer, sizeof(buffer), 3000);
    rede_tcp_fechar((u16)porta);
}
```

---

## USB

O driver `usb.c` localiza controladoras USB pelo PCI (classe `0x0C`,
subclasse `0x03`) e inicializa:

- **UHCI** (USB 1.1) — I/O ports, frame list, portas;
- **OHCI** (USB 1.1) — HCCA, controle operacional, portas;
- **EHCI** (USB 2.0) — CAPLENGTH, reset, lista assíncrona, portas;
- **xHCI** (USB 3.x) — DCBAA, anel de comandos, CONFIG e portas.

A enumeração completa de dispositivos USB (descritores, endpoints e
transferências) ainda não está implementada; nesta construção o driver
identifica as controladoras e os dispositivos conectados às portas. O teclado
e o mouse PS/2 continuam sendo a entrada principal do shell.

Para testar as quatro controladoras:

```bash
# UHCI
-device piix3-usb-uhci -device usb-kbd

# OHCI
-device pci-ohci -device usb-kbd

# EHCI
-device usb-ehci -device usb-kbd

# xHCI
-device qemu-xhci -device usb-kbd
```

Não há comando de shell para USB nesta construção: a identificação das
controladoras e das portas fica no registro interno do kernel.

---

## Vídeo, entrada e energia

- Modo de vídeo via framebuffer VBE (32 bpp, sempre iniciado em vídeo, sem
  modo texto), com fonte bitmap 12×24 embutida
  (`src/kernel/fonte.asm` + `src/fonts/mailos-12x24.fnt`), com acentos do
  português.
- Todo o console também é espelhado na serial (`ttyS0`, 115200 baud).
- Teclado PS/2 (mapa US): letras/dígitos, Backspace, Enter, setas, Delete e
  F1–F12 são recebidos pela fila de entrada; o shell de usuário trata
  Backspace/Enter e ignora teclas especiais (sem histórico de comandos).
- Mouse PS/2 inicializado pelo kernel (posição/botões internos); o cursor é
  desenhado pelo servidor gráfico e só aparece quando há janela aberta.
- RTC CMOS para data e hora.
- ACPI: localiza RSDP/RSDT/FADT e usa PM1a para desligar; se não encontrar,
  tenta os métodos de fallback do QEMU (portas `0x604`/`0xB004`).

---

## Biblioteca gráfica (libgfx)

Biblioteca gráfica **independente do kernel**, com o código-fonte em
`grafico/` e arquivos na extensão `.gfx`:

- `grafico/gfx.gfx` — a API (tipos e funções);
- `grafico/libgfx.gfx` — a implementação.

Ela desenha somente em um **buffer de memória** fornecido pelo chamador:
pixels de 32 bpp no formato `0x00RRGGBB` (o mesmo do framebuffer VBE), sem
chamadas de sistema, sem alocação e sem depender de nenhum arquivo do
núcleo. Pode ser ligada tanto em programas de usuário (ring 3) quanto no
núcleo.

```c
gfx_buffer_t tela;
unsigned int pixels[640 * 480];
gfx_iniciar(&tela, pixels, 640, 480);
gfx_limpar(&tela, GFX_RGB(0, 0, 0));
gfx_retangulo_preenchido(&tela, 10, 10, 100, 50, GFX_RGB(255, 0, 0));
gfx_circulo(&tela, 320, 240, 80, GFX_RGB(0, 255, 0));
gfx_linha(&tela, 0, 0, 639, 479, GFX_RGB(0, 0, 255));
```

Na ISO a biblioteca vai em `usr/`: `usr/gfx.gfx` (a API) e `usr/libgfx.gfx`
(a biblioteca compilada, um arquivo `ar`). O `compilar.sh` também coloca a
fonte `mailos-12x24.fnt` em `usr/` (a pasta `fontes/` não existe mais na ISO).

### Biblioteca de framebuffer (libfer)

Complementa a libgfx: enquanto a `.gfx` só desenha em memória, a `.fer`
gerencia o **framebuffer de verdade** pelo espaço de usuário:

- `grafico/fer.fer` — a API (tipos e funções);
- `grafico/libfer.fer` — a implementação.

Ela consulta a resolução no núcleo (`SYS_VIDEO_INFO`), desenha pixels e
retângulos em um buffer do chamador (com passo/stride configurável), mantém
dois buffers para double buffering (`fer_alternar`) e atualiza a tela com
`fer_atualizar` / `fer_atualizar_area` (`SYS_VIDEO_ATUALIZAR`, com recorte
feito pelo núcleo). O buffer é do chamador, como na libgfx: a biblioteca não
aloca memória.

```c
fer_modo_t modo;
fer_buffer_t frente, tras;
unsigned int pixels_frente[...], pixels_tras[...];

if (fer_iniciar(&modo)) {
    fer_buffer_iniciar(&frente, pixels_frente, modo.largura, modo.altura);
    fer_buffer_iniciar(&tras, pixels_tras, modo.largura, modo.altura);
    fer_limpar(&tras, FER_RGB(0, 0, 0));
    fer_retangulo(&tras, 10, 10, 100, 50, FER_RGB(255, 0, 0));
    fer_atualizar(&tras, 0, 0);
}
```

Na ISO vão `usr/fer.fer` (a API) e `usr/libfer.fer` (a implementação
compilada, um arquivo `ar`).

### Biblioteca de janelas (libjanela)

A área interna (branca) de cada janela é a **superfície de conteúdo** dos
aplicativos: a barra de título, as bordas, o X vermelho e a pegada continuam
sendo desenhados pelo servidor gráfico, e o aplicativo pinta somente dentro
da área interna.

- `grafico/janela.jan` — a API (tipos e funções);
- `grafico/libjanela.jan` — a implementação.

O buffer de conteúdo fica na imagem compartilhada pelos processos de
usuário (mesmo espaço de endereçamento), então o aplicativo desenha nele
com a libfer/libgfx e avisa o servidor gráfico para recompor a tela. O
servidor recorta qualquer atualização nos limites internos da janela e
mantém o conteúdo independente da moldura: mover, sobrepor ou fechar
janelas não apaga o que o aplicativo desenhou.

```c
janela_superficie_t superficie;
fer_buffer_t buffer;

if (janela_superficie(0, &superficie) == 0) {   /* janela 0 aberta */
    if (janela_buffer(0, &buffer) == 0) {       /* buffer da área interna */
        fer_limpar(&buffer, FER_RGB(255, 255, 255));
        fer_retangulo(&buffer, 10, 10, 80, 40, FER_RGB(200, 40, 40));
        janela_atualizar(0, 0, 0, superficie.largura, superficie.altura);
    }
}
```

Funções da API:

| Função | Efeito |
|---|---|
| `janela_abrir(titulo, x, y, l, a)` | abre uma janela com título e geometria e espera o servidor criar (retorna o índice ou -1) |
| `janela_fechar(janela)` | pede ao servidor para fechar a janela |
| `janela_ativa(janela)` | 1 se a janela continua aberta (o X do servidor a desativa) |
| `janela_evento(&e)` | lê um evento de mouse/teclado entregue pelo servidor à janela |
| `janela_superficie(janela, &s)` | estado da área interna (ativa, largura, altura, passo e pixels) |
| `janela_buffer(janela, &b)` | monta um `fer_buffer_t` sobre o conteúdo interno, pronto para a libfer |
| `janela_atualizar(janela, x, y, l, a)` | pede ao servidor para recompor um retângulo (coordenadas relativas à área interna, recortadas) |
| `janela_limpar(janela, cor)` | pinta a área interna inteira e atualiza |

O servidor é o dono do mouse e do teclado: eventos dentro da área interna
viram `grafico_evento_t` (`GRAF_EVENTO_MOVER`, `GRAF_EVENTO_BOTAO_BAIXO`,
`GRAF_EVENTO_BOTAO_CIMA` e `GRAF_EVENTO_TECLA`) numa fila compartilhada, com
coordenadas relativas à área interna; as teclas vão para a janela do topo.
Assim o aplicativo trata os cliques e o teclado da sua própria janela (o
Gerenciador de Arquivos usa isso para navegar).

O servidor só aplica a atualização direta quando a janela está no topo e
visível; se estiver coberta, o conteúdo fica guardado e aparece no próximo
redesenho (foco, retomada do console). Redimensionar mantém o conteúdo
ancorado no canto superior esquerdo e expõe área nova no branco do corpo.
A mensagem `GRAF_CONTEUDO_ATUALIZAR` (8) carrega `{janela, x, y, largura,
altura}`; `GRAF_JANELA_ABRIR` (7) aceita `{x, y, largura, altura}` seguida do
título (texto sem terminador) e `GRAF_JANELA_FECHAR` (9) leva o índice da
janela a fechar.

Na ISO vão `usr/janela.jan` (a API) e `usr/libjanela.jan` (a implementação
compilada, um arquivo `ar`).

### Bibliotecas de texto, console e memória

Mais três bibliotecas de espaço de usuário, com os fontes em `bibliotecas/`:

- `texto.str` / `libtexto.str` (`.str`) — texto e memória puros: comprimento,
  comparação, prefixo, cópia/concatenação limitada, conversão texto ↔ número
  (decimal e outras bases) e `mem_definir`/`mem_copiar`/`mem_comparar`;
- `console.con` / `libconsole.con` (`.con`) — console via syscalls:
  `con_escrever`, `con_numero`/`con_inteiro`/`con_hex`, `con_tecla` e
  `con_ler_linha` (com eco e backspace);
- `memoria.mem` / `libmemoria.mem` (`.mem`) — alocação de páginas no heap do
  próprio processo por `SYS_ALOCAR`/`SYS_LIBERAR`: `mem_alocar`, `mem_liberar`
  e `mem_alocar_zerada`;
- `eventos.evt` / `libeventos.evt` (`.evt`) — consome os eventos de entrada do
  núcleo via `SYS_LER_EVENTO`: `evento_ler`, `evento_ler_varios`,
  `evento_aguardar` (cede a CPU enquanto a fila está vazia) e os testes
  `evento_e_tecla` / `evento_e_mouse`.

Na ISO vão os cabeçalhos e as implementações compiladas: `usr/texto.str`,
`usr/libtexto.str`, `usr/console.con`, `usr/libconsole.con`, `usr/memoria.mem`,
`usr/libmemoria.mem`, `usr/eventos.evt` e `usr/libeventos.evt`.

### Decodificador de imagens (libimagem)

- `grafico/imagem.img` — a API: `imagem_abrir` valida o cabeçalho e devolve
  dimensões, passo e um ponteiro para os pixels; `imagem_pixel` lê a cor
  `0x00RRGGBB` de uma coordenada;
- `grafico/libimagem.img` — a implementação, sem syscalls nem dependência do
  núcleo (só interpreta o buffer que o aplicativo já tem).

Na ISO vão `usr/imagem.img` e `usr/libimagem.img`. O núcleo tem um leitor
mínimo próprio (`src/kernel/imagem.c`), que valida o mesmo cabeçalho e
desenha a logo do boot.

---

## Formato de imagem MIMG (.img)

Formato de imagem de 32 bpp definido em `src/include/mailos_abi.h`
(`cabecalho_mimg_t`) e usado pela logo do boot e pelo decodificador de
`/usr`. Sem compressão e sem transparência.

Cabeçalho de 24 bytes (little-endian):

| Offset | Tipo | Campo | Valor |
|---:|---|---|---|
| 0 | u32 | `magia` | `0x474D494D` (`"MIMG"`) |
| 4 | u16 | `versao` | 1 |
| 6 | u16 | `largura` | pixels |
| 8 | u16 | `altura` | pixels |
| 10 | u8 | `profundidade` | bits por pixel (32) |
| 11 | u8 | `formato` | 0 = XRGB8888 |
| 12 | u32 | `passo` | bytes por linha (>= `largura * 4`) |
| 16 | u32 | `tamanho` | bytes de pixels (`passo * altura`) |
| 20 | u32 | `reservado` | 0 |

Depois do cabeçalho vêm `tamanho` bytes de pixels:

- linhas de cima para baixo e pixels da esquerda para a direita;
- cada pixel é um `u32` little-endian `0x00RRGGBB` (na memória: B, G, R, 0);
- `passo` pode ser maior que `largura * 4` (preenchimento no fim da linha);
- o canal alfa do PNG de origem é composto sobre uma cor de fundo na
  conversão, porque o formato não guarda transparência.

### Conversor (ferramenta de desenvolvimento)

`ferramentas/png_para_img.py` converte PNG em `.img` usando apenas a
biblioteca padrão do Python. É uma ferramenta **externa**: não entra na ISO
nem é instalada no sistema operacional.

```bash
python3 ferramentas/png_para_img.py imagem/logo.png imagem/logo.img \
    --aparar --max-pixels 14336
```

`--aparar` recorta as margens transparentes, `--max-pixels` limita o total de
pixels, `--largura-max`/`--altura-max` limitam cada dimensão e `--fundo RRGGBB`
define a cor atrás do alfa (padrão: preto).

### Logo do boot

`imagem/logo.img` vai para a ISO em `/IMAGEM/LOGO.IMG`. O estágio 2 de CD
carrega até 56 KiB em `0x00090000` (região reservada entre o shell, que ocupa
`0x80000`–`0x90000`, e a EBDA) e publica endereço e tamanho nos campos 36/40
do manifesto de boot (versão 2). O núcleo valida o cabeçalho, desenha a imagem
centralizada com escala inteira de até 4×, espera 3 segundos, limpa a tela e
reimprime o título do sistema antes de entrar em ring 3 (o título é sempre
saída do núcleo, nunca do shell). No boot por disco (sem ISO) o núcleo lê
`/imagem/logo.img` do UltraFS, para onde o `instalar` copia a logo, e mostra
a mesma splash.

---

## Eventos de entrada (teclado + mouse)

As interrupções do teclado e do mouse não entregam só bytes ao shell: elas
também transformam a entrada em **eventos** numa fila circular do núcleo
(`src/kernel/eventos.c`, 128 eventos). Cada evento tem o mesmo layout no
núcleo e no espaço de usuário (`evento_entrada_t` = `evento_t`):

| Campo | Conteúdo |
|---|---|
| `tipo` | `EVENTO_TECLA_BAIXO` (1), `EVENTO_TECLA_CIMA` (2), `EVENTO_MOUSE_MOVER` (3) ou `EVENTO_MOUSE_BOTAO` (4) |
| `codigo` | scancode da tecla (estendidas com prefixo `0x100`) ou botões do mouse que mudaram |
| `caractere` | ASCII traduzido (teclado); 0 quando não há |
| `x`, `y` | posição absoluta do mouse na tela |
| `dx`, `dy` | deslocamento do mouse desde o evento anterior (já em coordenadas da tela) |
| `modificadores` | `EVENTO_MOD_SHIFT`, `EVENTO_MOD_CTRL`, `EVENTO_MOD_ALT`, `EVENTO_MOD_CAPS` |
| `botoes` | `EVENTO_BOTAO_ESQ`, `EVENTO_BOTAO_DIR`, `EVENTO_BOTAO_MEIO` |
| `ticks` | instante do evento (timer do núcleo) |

O processo consome pela chamada de sistema **`SYS_LER_EVENTO` (39)**:
`ebx` = buffer, `ecx` = máximo; retorna quantos eventos foram copiados
(0 = fila vazia, -1 = buffer inválido). A leitura não bloqueia: use
`SYS_DORMIR`/`SYS_CEDER` e tente de novo, ou a função `evento_aguardar` da
biblioteca.

```c
#include "eventos.evt"

evento_t e;
if (evento_ler(&e) == 1 && evento_e_tecla(&e) && e.tipo == EVENTO_TECLA_BAIXO) {
    if (e.codigo == EVENTO_CODIGO_ACIMA) { /* seta para cima */ }
    if (e.caractere) con_caractere((char)e.caractere);
}
```

A fila de caracteres antiga (`SYS_LER_TECLA`, usada pelo shell) continua
funcionando em paralelo, sem mudança para os programas existentes.

---

## Servidor gráfico e processos de usuário

A imagem `usr/shell.usr` leva **dois programas** ligados juntos: o shell e o
servidor gráfico. O cabeçalho `.inicio` (16 bytes) guarda magia, versão da ABI
e os dois pontos de entrada; o núcleo (`src/kernel/usuario.c`) mapeia a imagem uma
vez, dá uma **pilha própria a cada processo** e entra em ring 3 no primeiro.
A troca de contexto acontece dentro do `int 0x80` quando o processo chama
`SYS_CEDER` (escalonamento **cooperativo** round-robin): o núcleo salva os
registradores e o quadro de iret do processo atual e restaura o do próximo.
Os dois processos compartilham a imagem (sem isolamento de memória), mas cada
um tem seu fluxo de execução e sua pilha.

**Aplicativos de sistema (`.sapp`)** são executáveis separados, não entram no
`shell.usr`: os fontes ficam em `aplicativos/<nome>/`, o `compilar.sh` os liga
na seção `.app` da imagem (endereço fixo `0x40F00000`, ver
`src/userspace/shell.ld`), extrai a seção para `/sapp/<nome>.sapp` na ISO e
gera o `shell.usr` com `objcopy -R .app`. Ao rodar o comando, o shell lê o
binário do meio de boot (`/sapp` no disco ou `/iso/sapp` pela ISO) para
`0x40F00000` e chama a entrada. Assim o app é um executável à parte,
distribuído pela ISO/pacote como qualquer outro arquivo.

O **servidor gráfico** (`src/userspace/servidor_grafico.c`) é o dono da
camada visual:

- abre (ou cria) a fila IPC **`grafico`** e recebe mensagens dos clientes:
  `GRAF_SUPERFICIE` (3, retângulo `{x, y, largura, altura, cor}`),
  `GRAF_LIMPAR` (4), `GRAF_PAUSAR` (5), `GRAF_RETOMAR` (6),
  `GRAF_JANELA_ABRIR` (7, geometria `{x, y, largura, altura}` seguida do
  título), `GRAF_CONTEUDO_ATUALIZAR` (8, `{janela, x, y, largura, altura}`
  do conteúdo do aplicativo) e `GRAF_JANELA_FECHAR` (9, índice da janela);
- mantém **superfícies**: antes de desenhar, salva o fundo da tela
  (`SYS_VIDEO_CAPTURAR`, 40) e o restaura ao mover/remover, então o texto do
  console por baixo não é apagado;
- consome os eventos do teclado/mouse (`SYS_LER_EVENTO`) e compõe a tela com
  `fer_atualizar_area`.

### Janelas

Os **aplicativos** abrem as janelas (até 2 ao mesmo tempo) pelo comando do
shell ou pela própria interface do app. Cada janela tem barra de título
(com o nome do aplicativo), corpo e borda próprios:

- **foco** — clicar em uma janela a traz para a frente (título azul; as demais
  ficam com o título cinza);
- **movimentação** — arraste a barra de título;
- **redimensionamento** — arraste o canto inferior direito (pegada diagonal),
  de 200×140 até o tamanho da tela (1024×768);
- **fechar** — clique no **X vermelho** da barra de título.

O servidor guarda o fundo coberto por cada janela e redesenha a pilha de baixo
para cima. Ao mover/redimensionar, o redesenho é **incremental**: só as faixas
expostas são restauradas e só as faixas novas são capturadas (o buffer de fundo
é deslocado/reorganizado em memória), sem apagar a janela inteira a cada evento
do mouse — por isso ela não pisca. Console e janelas se coordenam pela memória
compartilhada (`grafico_pedido`/`grafico_atendido`): antes de escrever texto, o
shell pede `GRAF_PAUSAR` (esconde janelas e cursor), escreve e pede
`GRAF_RETOMAR` (mostra de novo) — assim o texto do console nunca fica por baixo
de pixels desatualizados.

A **área interna** de cada janela é a superfície de conteúdo dos aplicativos
(`libjanela`, `.jan`): o servidor mantém um buffer por janela com passo fixo,
a moldura/barra/controles continuam desenhados por ele e o aplicativo pinta
só dentro dos limites internos (o recorte é feito na composição e na
atualização). O conteúdo é independente da estrutura visual e sobrevive a
mover, sobrepor, redimensionar e reexibir a janela; fechar a janela desativa
a superfície para o aplicativo. Detalhes e exemplo de uso na seção
[Biblioteca de janelas (libjanela)](#biblioteca-de-janelas-libjanela).

O **cursor do mouse** (seta branca com contorno preto) só aparece quando há
janela aberta: a primeira janela mostra o cursor e fechar a última o esconde
de novo. Ele se move junto com o mouse e é desenhado sempre por cima. Os
cliques dentro da área interna e as teclas são entregues ao aplicativo dono
da janela (fila de eventos do protocolo gráfico).

---

## Daemons e biblioteca C

Daemons de kernel:

- **registro** — grava o log em `/registro.log` a cada 2 segundos;
- **relógio** — mantém a hora atual e registra a sincronização;
- **dispositivos** — acompanha discos e estado do sistema;
- **rede** — tarefa de rede (a pilha também é processada a cada 20 ms na IRQ do timer; ver Rede).

A `libc` do kernel oferece `qsort` e utilitários de string (`string.c`) e
`printf` (`printf.c`) sobre o heap (`kmalloc`/`kzalloc`/`krealloc`/`kfree`).
Ela é separada da biblioteca padrão do hospedeiro.

---

## Interface interativa

O shell de usuário (ring 3) é iniciado automaticamente, com prompt fixo
`Mailos:/>` (ele não muda com o diretório). Digite `ajuda` para listar os
comandos:

| Comando | Efeito |
|---|---|
| `discos` | lista os discos disponíveis, com nome, modelo, tamanho e estado |
| `formatar disco <nome>` | formata o disco em Ultra, vazio |
| `instalar` | instala o sistema no disco Ultra montado, após confirmação (`s` + Enter) |
| `rede` | mostra MAC, IP, máscara, gateway, DNS e contadores da rede e1000 |
| `arquivos` | abre o Gerenciador de Arquivos numa janela: lista pastas e arquivos com ícone por tipo, entra nas pastas com um clique e navega com os botões ← → ↑ da barra; clicar num arquivo o seleciona, as setas do teclado também navegam e Esc fecha a janela |
| `atualizar` | busca os pacotes `.auto` nos Releases do GitHub (`MailonSuszek/Mailos`), baixa o escolhido para `/atualização` e instala (Enter cancela; depois pergunta se reinicia) — só existe quando o sistema foi iniciado pelo disco |
| `sobre` | mostra informações do sistema e a última atualização aplicada (ou "nunca recebeu atualização") |
| `ajuda` | mostra estes comandos |

`discos`, `formatar disco` e `instalar` só existem quando o sistema foi
iniciado pela ISO; `atualizar` só existe quando foi iniciado pelo disco.
Não há outros comandos interativos nesta construção (USB, energia etc.
existem como serviços de kernel/syscalls, sem comando de shell).

### Comandos do shell de usuário (ring 3)

O shell em espaço do usuário (`src/userspace/shell.c`) reconhece:

```text
Mailos:/> discos
Discos disponiveis:
  ata0m  QEMU HARDDISK  16 MB  vazio (sem Ultra)
Para formatar, use: formatar disco <nome>

Mailos:/> formatar disco ata0m
Disco ata0m formatado em Ultra (vazio, sem nenhum arquivo).

Mailos:/> instalar
Instalar o sistema no disco ata0m (Ultra)?
Digite s e aperte Enter para confirmar, ou Enter para cancelar: s
Sistema instalado no disco ata0m.

Mailos:/> sobre
Mailos Beta - sistema operacional x86 (32 bits)
Sistema de arquivos: Ultra
Versão: 0.1
Construção: 0.17.2026
Última atualização: nunca recebeu atualização
```

```text
Mailos:/> rede
Rede (e1000):
  MAC: 52:54:00:12:34:56
  IP: 10.0.2.15  Mascara: 255.255.255.0
  Gateway: 10.0.2.2
  DNS: 10.0.2.3
  Pacotes RX: 7 (428 bytes)  TX: 5 (322 bytes)
  Falhas de TX: 0
  ARP/ICMP/UDP/TCP: 1/0/1/3
```

Depois do `instalar`, o mesmo disco inicia sem a ISO:

```bash
qemu-system-i386 -m 256M -boot c \
    -drive file=disco.img,format=raw,if=ide -serial stdio
```

- `discos` — lista os discos disponíveis com nome (`ata0m`, `sata0`, `nvme0`...),
  modelo, tamanho e estado (`vazio (sem Ultra)`, `Ultra`, `Ultra (montado)`,
  `Ultra (instalado)` ou `Ultra (instalado, montado)`).
- `formatar disco <nome>` — formata o disco nomeado em Ultra, vazio, sem
  nenhum arquivo, e passa a montá-lo. Aceita também o índice (`formatar disco 0`).
- `instalar` — pega o disco Ultra montado, pede confirmação e **só instala se
  você digitar `s` e apertar Enter** (Enter sozinho cancela). A instalação
  espelha no disco a estrutura de pastas da ISO e grava em `/atualização/`
  o gerenciador (`gere.atua`) e o pacote `.auto` da compilação (regenerado
  no disco), além da área de boot (setor 0 + blocos 274–2321), de modo que
  o disco passa a iniciar o sistema sozinho.
- `arquivos` — abre o **Gerenciador de Arquivos** (`aplicativos/arquivos/`,
  um app de sistema): janela branca com barra de ferramentas (voltar, avançar,
  subir e o caminho atual), lista de pastas e arquivos com ícone por extensão
  (pasta; documento; imagem; biblioteca; programa; pacote; outros) e barra de
  status com a contagem de itens e o tamanho do arquivo selecionado. Clicar
  numa pasta entra nela, clicar num arquivo o seleciona (ainda não abre
  arquivos), a barra de rolagem aparece quando não cabe tudo, e as teclas
  setas/Home/End/Enter também navegam; Esc ou o X vermelho fecham a janela.
  Iniciado pela ISO, o app mostra a raiz do CD (`/iso`, a ISO carregada na
  memória, somente leitura); iniciado pelo disco, mostra a raiz do UltraFS.
  O botão ↑ não sai dessa raiz.
- `atualizar` — busca os pacotes `.auto` nos Releases do GitHub
  (`MailonSuszek/Mailos`), mostra a lista numerada, pede o número (ou Enter
  para cancelar), baixa o escolhido para `/atualização`, substitui os
  arquivos e a área de boot e pergunta se reinicia na hora (`s`) ou depois
  (Enter) — ver "Atualização" abaixo.
- `sobre` — mostra o nome do sistema, o sistema de arquivos, a versão e a
  construção; no sistema do disco mostra também a última atualização aplicada
  (registrada em `/atualização/ULTIMA.TXT`), ou "nunca recebeu atualização"
  se não houver nenhuma. Iniciado pela ISO, a linha da última atualização
  não aparece (a ISO nunca é atualizada).
- `ajuda` — lista estes comandos.

---

## Atualização

A pasta **`atualização/`** aparece no projeto, na ISO e no disco:

- **No projeto** (`Mailos/Desenvolvimento/atualização/`): `gerenciador.c`
  (código-fonte do gerenciador), `contador.txt` (conta as compilações) e os
  pacotes gerados (`0_17_2026_a.auto`, `0_17_2026_b.auto`, ...);
- **Na ISO** (`atualização/`): o pacote da compilação atual, apenas como
  distribuição (o boot pela ISO não aplica atualização);
- **No disco Ultra**, na pasta `/atualização/`: o `gere.atua` e o pacote
  `.auto` da compilação gravados pelo comando `instalar` (regenerado no
  disco a partir dos arquivos em memória/embutidos, nos mesmos moldes de
  tar) e os pacotes baixados dos Releases do GitHub pelo `atualizar`.

A **ISO nunca é atualizada**: iniciado pela ISO, o comando `atualizar` nem
existe no shell (a `ajuda` não o lista e digitá-lo diz "comando
desconhecido"), e o `sobre` mostra sempre
"nunca recebeu atualização". A pasta `atualização/` da ISO vai vazia,
apenas como estrutura para passar ao disco; os pacotes são baixados do
GitHub para a pasta do sistema instalado, e a atualização em si é aplicada
pelo sistema iniciado do disco.

Cada compilação gera um pacote novo `0_17_2026_<letra>.auto` — a letra vem
do contador (`a`, `b`, `c`, ..., `z`, `aa`, ...) e avança sempre dentro da
mesma construção, então nunca sobrescreve o pacote da compilação anterior
no projeto. **Quando a construção muda** (a base do nome em `compilar.sh`),
o contador é zerado automaticamente e a letra **volta para o `_a`**
(arquivo `atualização/construcao.txt` guarda a construção do último
pacote).

Se o download pelo Release falhar (por exemplo, redirect assinado do GitHub
maior que os buffers de uma versão antiga do cliente HTTP), o kernel tenta
um **espelho de recuperação**: baixa o mesmo `.auto` de
`https://raw.githubusercontent.com/<repo>/main/atualização/<nome>` (URL
curta, resposta 200 direta, sem redirect). Basta o pacote estar commitado e
enviado ao repositório; se não estiver, o erro original do Release é
mantido. O caminho que sempre funciona é dar boot pela ISO e rodar
`instalar` no disco.

O pacote é
um **tar ustar** com tudo de que o gerenciador vai precisar para atualizar
o sistema:

```text
manifesto.txt                     nome/versão/data e lista do conteúdo
nucleo/mailos.krn                 núcleo novo
usr/shell.usr                     shell + servidor gráfico novos
usr/mailos-12x24.fnt              fonte do vídeo
usr/gfx.gfx                       cabeçalho da biblioteca gráfica
usr/libgfx.gfx                    biblioteca gráfica compilada
usr/fer.fer                       cabeçalho da biblioteca de framebuffer
usr/libfer.fer                    biblioteca de framebuffer compilada
usr/janela.jan                    cabeçalho da biblioteca de janelas
usr/libjanela.jan                 biblioteca de janelas compilada
usr/texto.str                     cabeçalho da biblioteca de texto
usr/libtexto.str                  biblioteca de texto compilada
usr/console.con                   cabeçalho da biblioteca de console
usr/libconsole.con                biblioteca de console compilada
usr/memoria.mem                   cabeçalho da biblioteca de memória
usr/libmemoria.mem                biblioteca de memória compilada
usr/eventos.evt                   cabeçalho da biblioteca de eventos
usr/libeventos.evt                biblioteca de eventos compilada
usr/imagem.img                    cabeçalho do decodificador de imagens MIMG
usr/libimagem.img                 decodificador de imagens MIMG compilado
sapp/arquivos.sapp                Gerenciador de Arquivos (executável separado)
imagem/logo.img                   logo do boot
inicio/iso/inimin.iso             estágio 1 do boot de CD
inicio/iso/inicio.iso             estágio 2 do boot de CD
docs/LEIAME.TXT                   documentação do sistema
atualização/gere.atua              o próprio gerenciador
inicio/disco/inimin.disk          boot de disco
inicio/disco/inicio.disk          estágio 2 de disco
```

O pacote espelha a árvore da ISO (`usr/`, `imagem/`, `inicio/iso/` e
`inicio/disco/`), mas os destinos no disco continuam os do `instalar`
(`/usr`, `/fontes`, `/imagem`, `/inicio/iso`, `/docs` e `/disco`): aplicar uma
atualização não muda a estrutura do disco. Os nomes antigos (`fontes/...`,
`disco/...`) também são aceitos, para os pacotes já publicados continuarem
instaláveis.

O primeiro comando do gerenciador é o **`atualizar`** no prompt. Como
esta construção ainda não tem `exec` de programas de usuário, o binário
`gere.atua` continua apenas avisando e saindo; quem busca, baixa e aplica
os pacotes é o shell, pelas chamadas do kernel de listagem e download do
GitHub (`github.c`) e de aplicação (`vfs_aplicar_pacote`). O fluxo é:

```text
Mailos:/> atualizar
Buscando atualizacoes no GitHub (MailonSuszek/Mailos)...
Pacotes de atualizacao disponiveis (GitHub Releases):
1 - 0_17_2026_c.auto (143360 bytes)
Qual pacote deseja instalar? (numero + Enter, ou Enter para cancelar): 1
Baixando 0_17_2026_c.auto ...
Instalando 0_17_2026_c.auto ...
Pacote instalado com sucesso.
Reiniciar agora? Digite s e aperte Enter para reiniciar, ou Enter para sair sem reiniciar:
```

- A lista vem dos Releases do GitHub (assets `.auto` das últimas 10
  releases, sem duplicados), numerada a partir de 1; **Enter sozinho
  cancela** (número inválido também). Sem rede/DNS no hospedeiro o shell
  avisa "Nao foi possivel buscar atualizacoes no GitHub" e sugere verificar
  rede, internet do host (QEMU slirp) e releases. O pacote escolhido é
  baixado para `/atualização` do disco antes de ser aplicado. Iniciado pela
  ISO o comando nem existe (atualização é só do sistema instalado no disco).
- Aplicar é **substituição de arquivos**: o kernel valida o tar inteiro
  (checksums e entradas de boot), substitui cada arquivo conhecido pelo
  seu destino (`/nucleo`, `/usr`, `/fontes`, `/disco`, `/atualização`) e
  por último **reescreve a área de boot** (setor 0 + reserva) com kernel,
  shell e estágios 2 do pacote — sem isso o disco continuaria iniciando
  a versão antiga. Entradas fora da lista conhecida e o `manifesto.txt`
  não são copiados.
- Depois vem o **aviso de reiniciar**: `s` + Enter reinicia na hora;
  Enter deixa o sistema atual rodando (a versão nova só entra no próximo
  boot, pois kernel/shell em execução ficam na RAM).
- Detalhe: o `.auto` gravado no disco pelo `instalar` é regenerado pelo
  kernel a partir da memória, então variáveis de estado do núcleo em
  execução (cursor de vídeo, próximo PID) podem diferir em poucos bytes
  do `mailos.krn` original — o mesmo já acontecia com o
  `/nucleo/mailos.krn` instalado.
- Ao aplicar com sucesso, o kernel grava o nome do pacote em
  `/atualização/ULTIMA.TXT` no disco; o comando `sobre` lê esse registro
  para mostrar a última atualização (ou "nunca recebeu atualização" se o
  arquivo não existe). Uma instalação nova (`instalar`) apaga o registro.

---

## Testes rápidos

### Discos: listar, formatar, instalar e iniciar pelo disco

Com um disco vazio anexado (ex.: `disco.img` recém-criado pelo build), no shell:

```text
Mailos:/> discos
Mailos:/> formatar disco ata0m
Mailos:/> instalar
Digite s e aperte Enter para confirmar, ou Enter para cancelar: s
```

Depois desligue a ISO e inicie só pelo disco (`-boot c`, sem `-cdrom`): o
prompt deve aparecer e `discos` mostra o disco como
`Ultra (instalado, montado)`.

### SATA com um disco extra

```bash
# use uma cópia para o disco principal (nunca o disco.img do projeto)
truncate -s 16M /tmp/mailos-disco.img
truncate -s 16M /tmp/sata.img
printf 'MAILOS-SATA-TESTE' | dd of=/tmp/sata.img bs=1 seek=0 conv=notrunc

qemu-system-i386 -m 256M -boot d -cdrom build/mailos.iso \
    -drive file=/tmp/mailos-disco.img,format=raw,if=ide \
    -drive file=/tmp/sata.img,format=raw,if=none,id=sata0 \
    -device ich9-ahci,id=ahci \
    -device ide-hd,drive=sata0,bus=ahci.0 \
    -serial stdio -display none
```

No shell, `discos` deve listar o disco SATA como `sata0` (sem Ultra, até
`formatar disco sata0` ser executado).

### NVMe

```bash
truncate -s 16M /tmp/mailos-disco.img
truncate -s 16M /tmp/nvme.img
printf 'MAILOS-NVME-TESTE' | dd of=/tmp/nvme.img bs=1 seek=0 conv=notrunc

qemu-system-i386 -m 256M -boot d -cdrom build/mailos.iso \
    -drive file=/tmp/mailos-disco.img,format=raw,if=ide \
    -drive file=/tmp/nvme.img,format=raw,if=none,id=nvme0 \
    -device nvme,serial=deadbeef,drive=nvme0 \
    -serial stdio -display none
```

No shell, `discos` deve listar o disco NVMe como `nvme0` (sem Ultra, até
`formatar disco nvme0` ser executado).

### USB

```bash
truncate -s 16M /tmp/mailos-disco.img

qemu-system-i386 -m 256M -boot d -cdrom build/mailos.iso \
    -drive file=/tmp/mailos-disco.img,format=raw,if=ide \
    -device qemu-xhci -device usb-kbd \
    -serial stdio -display none
```

O sistema deve inicializar normalmente com a controladora xHCI presente (a
identificação de portas USB fica no registro interno do kernel; não há
comando de shell para USB).

---

## Estrutura do projeto

```text
Mailos/Desenvolvimento/
├── compilar.sh              # build, ISO, disco e QEMU
├── atualização/             # gerenciador.c, contador.txt, construcao.txt e pacotes 0_17_2026_<letra>.auto
├── ferramentas/             # ferramentas externas de desenvolvimento (png_para_img.py); não vão para a ISO
├── imagem/                  # logo.png e a logo convertida logo.img (vai para a ISO em imagem/logo.img)
├── .vscode/tasks.json       # tarefas do VS Code (Ctrl+Shift+B)
├── disco.img                # disco de 16 MB (criado vazio se não existir; o build nunca o apaga)
├── grafico/                 # libgfx (.gfx), libfer (.fer), libjanela (.jan) e libimagem (.img)
├── bibliotecas/             # libtexto (.str), libconsole (.con), libmemoria (.mem) e libeventos (.evt)
├── aplicativos/             # apps de sistema (.sapp), cada um na sua pasta
│   └── arquivos/            #   arquivos.sapp + fontes (interface, navegacao, icones) do Gerenciador de Arquivos
├── src/
│   ├── boot/
│   │   ├── estagio1.asm     # setor de boot do CD (inimin.iso, 512 bytes)
│   │   ├── estagio2.asm     # estágio 2 do CD: lê núcleo/shell/logo da ISO, VBE/E820
│   │   ├── inimin.disk.asm  # setor 0 do disco (boot por disco rígido)
│   │   ├── inicio.disk.asm  # estágio 2 de disco (blocos reservados do UltraFS)
│   │   └── entrada.asm      # entrada em modo protegido
│   └── fonts/
│       └── mailos-12x24.fnt # fonte bitmap 12x24 embutida no kernel (fonte.asm)
│   ├── include/             # cabeçalhos do kernel e ABI compartilhada (mailos_abi.h, bootinfo.h, grafico_protocolo.h, fonte5x7.h)
│   ├── kernel/
│   │   ├── kmain.c          # inicialização geral
│   │   ├── bootinfo.c       # manifesto de boot, mapa E820 e informações VBE
│   │   ├── imagem.c         # leitor mínimo de imagens MIMG (logo do boot)
│   │   ├── gdt.c/.asm       # GDT e TSS
│   │   ├── idt.c, isr.asm   # IDT, exceções e interrupções
│   │   ├── pmm.c, vmm.c     # memória física e paginação
│   │   ├── heap.c           # heap do kernel
│   │   ├── scheduler.c      # escalonador e tarefas
│   │   ├── tarefa.asm       # troca de contexto
│   │   ├── ipc.c            # filas de mensagens
│   │   ├── syscall.c        # dispatcher int 0x80 (inclui discos/formatar/instalar)
│   │   ├── vfs.c, ultra.c   # VFS e sistema de arquivos Ultra (+ área de boot)
│   │   ├── disco.c, ata.c   # camada de bloco e ATA PIO
│   │   ├── ahci.c, nvme.c   # drivers SATA e NVMe
│   │   ├── usb.c            # UHCI/OHCI/EHCI/xHCI
│   │   ├── rede.c           # e1000 e pilha TCP/IP
│   │   ├── console.c        # console gráfico/serial
│   │   ├── video.c          # VBE/framebuffer + renderização da fonte 12x24
│   │   ├── fonte.asm        # fonte 12x24 embutida (incbin)
│   │   ├── bootdisk.asm     # inimin.disk/inicio.disk embutidos (para "instalar")
│   │   ├── atualiza.asm     # nome/manifesto do pacote .auto e gere.atua embutidos
│   │   ├── teclado.c, entrada.c # teclado PS/2 e fila de entrada
│   │   ├── mouse.c          # mouse PS/2
│   │   ├── serial.c         # porta serial
│   │   ├── timer.c          # PIT
│   │   ├── relogio.c        # RTC CMOS
│   │   ├── energia.c        # ACPI e desligamento
│   │   ├── registro.c       # log interno do kernel
│   │   ├── daemons.c        # daemons do sistema
│   │   ├── usuario.c/.asm   # entrada em ring 3 e troca de contexto dos processos
│   │   ├── string.c, printf.c, libc.c # strings, printf e biblioteca C do kernel
│   │   └── linker.ld        # mapa do núcleo (ligado em 0x10000)
│   └── userspace/
│       ├── shell.c          # shell de usuário ring 3 (/usr/shell.usr na ISO)
│       ├── servidor_grafico.c # servidor gráfico ring 3 (mesma imagem do shell)
│       └── shell.ld         # linker da imagem de usuário (base 0x40000000)
└── build/                   # artefatos gerados (ISO, .krn, .usr, *.disk, *.gfx, objetos)
```

---

## Limitações conhecidas

- Apenas 32 bits e um núcleo de CPU. Dois processos de usuário (shell e
  servidor gráfico em ring 3, via `int 0x80`) alternam de forma cooperativa
  sobre a mesma pilha de núcleo; não há `fork`, `exec`, preempção entre
  processos de usuário nem isolamento de memória entre eles.
- Sem paginação sob demanda, swap ou isolamento de memória entre tarefas.
- UltraFS usa alocação contígua, não tem journaling, permissões, links ou
  carimbos de data completos.
- O TCP implementa o básico de handshake/ACK nos dois sentidos (servidor
  de eco e cliente do kernel), sem retransmissão nem controle de janela
  completo; são no máximo 4 conexões simultâneas.
- O DHCP é cliente só no boot (sem renovação da concessão); o DNS
  aprendido é usado pelo cliente HTTP (consulta A). TCP/UDP do shell são
  servidores de eco, e o cliente TCP é uma API apenas do kernel.
- O `atualizar` depende da rede/DNS do hospedeiro (slirp do QEMU) para
  consultar o GitHub; sem internet a busca falha.
- O TCP (servidor e cliente) não retransmite segmentos perdidos nem faz
  controle de janela completo; a fila de recepção do cliente tem 2048
  bytes por conexão.
- O driver USB inicializa as controladoras e conta portas/dispositivos, mas
  ainda não enumera descritores nem faz transferências; teclado e mouse são
  PS/2.
- O NVMe usa um namespace, setores de 512 bytes e filas de profundidade 8.
- O AHCI usa polling e atende um comando por vez.
- O kernel precisa caber entre `0x10000` e `0x80000` (448 KB; o
  `linker.ld` falha o build se passar disso) e, para boot pelo disco, também
  na reserva de boot (448 KB). A ISO usa El Torito sem emulação, sem o limite
  de 1,44 MB de imagem de disquete.
- O boot pelo disco usa endereços de bloco fixos da reserva de boot
  (274–2321); o shell precisa caber em 64 KB.
- O sistema foi validado no QEMU; em hardware real podem ser necessários ajustes
  de drivers e firmware.

---

**Mailos Beta v0.1 — Construção 0.17.2026**

Sistema operacional independente para x86 de 32 bits.
