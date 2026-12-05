# Mailos Beta v0.1 — Construção 0.1.2026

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
| Boot | Bootloader próprio em dois estágios, sem GRUB |
| Imagem | Disquete El Torito de 1,44 MB dentro de uma ISO criada com `genisoimage` |
| Kernel | Monolítico, ligado em `0x10000` |
| Memória | Paginação, identity map de 1 GB, heap virtual em `0xC0000000` |
| Processos | Tarefas de kernel preemptivas, escalonador round-robin |
| Sincronização | Mutexes e semáforos com filas de espera |
| IPC | Filas de mensagens nomeadas |
| Syscalls | `int 0x80` com convenção `eax`/`ebx`/`ecx`/`edx` |
| Arquivos | VFS + UltraFS com inodes, diretórios e dispositivos em `/dev` |
| Discos | ATA PIO, SATA AHCI e NVMe por polling/DMA |
| Rede | Intel e1000, ARP, IPv4, ICMP, UDP e TCP |
| Entrada | Teclado e mouse PS/2, serial e framebuffer VBE |
| USB | Detecção e inicialização de UHCI, OHCI, EHCI e xHCI |
| Energia | ACPI com fallback para os métodos do QEMU |

---

## Requisitos

Em Debian/Ubuntu:

```bash
sudo apt install build-essential nasm genisoimage qemu-system-x86 python3
```

Ferramentas usadas no desenvolvimento:

- GCC 14 ou superior com suporte a `-m32`
- NASM
- `genisoimage`
- QEMU (`qemu-system-i386`)
- Python 3 (apenas para os testes de rede)

---

## Como compilar e executar

### Pelo VS Code

Pressione **Ctrl+Shift+B**. A tarefa padrão de `tasks.json` executa
`./compilar.sh`, que compila o kernel, monta o disquete de boot, gera a ISO e
abre o QEMU já com a ISO.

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

O arquivo `disco.img` (16 MB) é criado somente se ainda não existir. O UltraFS
formata o disco automaticamente na primeira inicialização quando o superbloco
não é reconhecido. Depois disso, os arquivos do usuário são preservados.

### Atalhos do QEMU

- **Ctrl+Alt+G** libera o mouse da janela.
- **Ctrl+Alt+F** alterna a tela cheia.
- **Ctrl+C** no terminal serial encerra o QEMU.

---

## Fluxo de inicialização

1. O BIOS carrega o setor 0 do disquete em `0x7C00`.
2. `estagio1.asm` carrega `estagio2.asm` para `0x8000` e salta para ele.
3. O estágio 2:
   - obtém o mapa de memória E820 (ou E801/88h como fallback);
   - tenta configurar o vídeo VBE em 1024×768×32;
   - carrega o kernel cru a partir do LBA 17 para `0x10000`;
   - entra no modo protegido e chama `kmain`.
4. O kernel inicializa, nesta ordem:
   - serial, console e registro;
   - memória física, paginação, heap e vídeo;
   - GDT/TSS, IDT, PIC, timer, teclado e mouse;
   - PCI, USB, relógio, energia e rede;
   - camada de bloco, cache, ATA, AHCI, NVMe e UltraFS;
   - IPC, escalonador, daemons e shell.

O mapa E820 fica em `0x5000`, no formato `"PMEM"`, e as informações de vídeo e
boot ficam em `0x6000`.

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
- Mutexes e semáforos usam filas de espera e acordam tarefas quando o recurso
  é liberado.
- O IPC oferece filas nomeadas com mensagens de até 256 bytes; operações de
  envio e recebimento podem bloquear ou usar tempo limite zero.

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
| 14 | `SYS_ALOCAR` | aloca memória no heap |
| 15 | `SYS_LIBERAR` | libera memória do heap |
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

O comando `syscall` do shell testa abertura, leitura, escrita, remoção,
alocação de heap e o retorno de tempo/PID através de `int 0x80`.

---

## Armazenamento e UltraFS

### Camada de bloco

`disco.c` mantém o registro de dispositivos de bloco e um cache de 64 buffers
com sincronização e invalidação. Todos os discos expõem `ler`, `escrever`,
nome, modelo, quantidade de setores e tamanho do setor.

Drivers registrados:

- `ata0m`, `ata0s`, `ata1m`, `ata1s` — ATA PIO LBA28;
- `sataN` — SATA AHCI com command list, FIS, PRDT, IDENTIFY e READ/WRITE DMA
  EXT;
- `nvme0` — NVMe com fila administrativa e uma fila de E/S.

### Layout do UltraFS

| Região | Blocos |
|---|---|
| Superbloco | 0 |
| Bitmap de blocos | 1–16 |
| Tabela de inodes | 17–272 |
| Dados | 273 em diante |

- Blocos de 512 bytes.
- Magia `ULTR`, versão 1.
- 1024 inodes de 128 bytes.
- Até 55 caracteres por nome de arquivo.
- Alocação contígua de blocos.
- O superbloco guarda total de blocos, blocos livres, início das regiões,
  raiz e datas.
- Se a magia for inválida, o disco é formatado automaticamente.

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

Comandos de arquivo do shell: `listar`, `entrar`, `onde`, `mostrar`, `criar`,
`escrever`, `anexar`, `pasta`, `apagar`, `espaco` e `info`.

---

## Rede

O driver `e1000` usa DMA por MMIO e processa as filas por polling. A pilha
implementa:

- ARP com cache de vizinhos;
- IPv4 com IP fixo `10.0.2.15/24` e gateway `10.0.2.2`;
- ICMP de eco (`ping`);
- UDP com servidor de eco na porta **5556**;
- TCP com servidor de eco na porta **5555**.

O `compilar.sh` já cria os redirecionamentos de porta:

```text
tcp::5555 -> 10.0.2.15:5555
udp::5556 -> 10.0.2.15:5556
```

Teste dentro do shell:

```text
ping 10.0.2.2
arp
tcp
udp 10.0.2.2 5556 ola
```

Teste a partir do hospedeiro, com o QEMU em execução:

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

O daemon de rede executa `rede_processar()` a cada 20 ms, então o shell pode
ficar ocioso enquanto os pacotes são atendidos.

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

Use o comando `usb` no shell para ver tipo, endereço PCI, número de portas e
dispositivos conectados.

---

## Vídeo, entrada e energia

- Console gráfico VBE 1024×768×32, com fonte 8×16 contendo acentos do
  português; fallback para texto VGA 80×25.
- Todo o console também é espelhado na serial (`ttyS0`, 115200 baud).
- Teclado PS/2 com layout ABNT2 simplificado, setas, Backspace, Delete, Enter,
  F1–F12 e histórico com setas.
- Mouse PS/2 com posição e botões consultáveis pelo comando `mouse`.
- RTC CMOS para data e hora.
- ACPI: localiza RSDP/RSDT/FADT e usa PM1a para desligar; se não encontrar,
  tenta os métodos de fallback do QEMU (porta `0x604` e teclado).

---

## Daemons e biblioteca C

Daemons de kernel:

- **registro** — grava o log em `/registro.log` a cada 2 segundos;
- **relógio** — mantém a hora atual e registra a sincronização;
- **dispositivos** — acompanha discos e estado do sistema;
- **rede** — processa pacotes a cada 20 ms.

A `libc` do kernel oferece `malloc`, `calloc`, `realloc`, `free`, `atoi`,
`atol`, `abs`, `min`, `max`, `rand`, `qsort`, funções de `ctype` e utilitários
de string. Ela é separada da biblioteca padrão do hospedeiro e usa o heap do
kernel.

---

## Interface interativa

O shell é iniciado automaticamente. Digite `ajuda` para listar os comandos.

| Grupo | Comandos |
|---|---|
| Arquivos | `listar`, `entrar`, `onde`, `mostrar`, `criar`, `escrever`, `anexar`, `pasta`, `apagar`, `espaco`, `info` |
| Sistema | `tarefas`, `daemons`, `memoria`, `dispositivos`, `pci`, `energia`, `versao`, `sobre` |
| Tempo | `data`, `hora`, `relogio` |
| Registro | `registro [limpar]` |
| IPC | `ipc [criar|enviar|receber|fechar|teste]` |
| Rede | `rede`, `ping`, `arp`, `tcp`, `udp` |
| Armazenamento | `sata`, `nvme`, `bloco [dispositivo] [lba]` |
| USB | `usb` |
| Testes | `teste`, `syscall` |
| Controle | `limpar`, `historico`, `desligar`, `reiniciar` |

O prompt mostra o diretório atual, por exemplo `mailos:/>`.

---

## Testes rápidos

### Testes internos

```text
mailos:/> teste
Executando testes internos...
  mutex: ok
  semaforo: ok
  dormir: ok (20 ticks)
  ipc: ok
  ultra/vfs: ok
  libc: ok
  syscalls: ok
Testes concluidos.
```

### Chamadas de sistema

```text
mailos:/> syscall
Chamadas de sistema via int 0x80:
  pid atual: 6
  tempo ligado: 4 s
  memoria livre: 259620 KB
  hora formatada: 05/12/2026 12:42:15
  arquivos e heap: ok
  escrita via chamada de sistema: ok
```

### SATA com um disco extra

```bash
truncate -s 16M /tmp/sata.img
printf 'MAILOS-SATA-TESTE' | dd of=/tmp/sata.img bs=1 seek=0 conv=notrunc

qemu-system-i386 -m 256M -boot d -cdrom build/mailos.iso \
    -drive file=disco.img,format=raw,if=ide \
    -drive file=/tmp/sata.img,format=raw,if=none,id=sata0 \
    -device ich9-ahci,id=ahci \
    -device ide-hd,drive=sata0,bus=ahci.0 \
    -serial stdio -display none
```

No shell:

```text
sata
bloco sata0 0
```

### NVMe

```bash
truncate -s 16M /tmp/nvme.img
printf 'MAILOS-NVME-TESTE' | dd of=/tmp/nvme.img bs=1 seek=0 conv=notrunc

qemu-system-i386 -m 256M -boot d -cdrom build/mailos.iso \
    -drive file=disco.img,format=raw,if=ide \
    -drive file=/tmp/nvme.img,format=raw,if=none,id=nvme0 \
    -device nvme,serial=deadbeef,drive=nvme0 \
    -serial stdio -display none
```

No shell:

```text
nvme
bloco nvme0 0
```

### USB

```bash
qemu-system-i386 -m 256M -boot d -cdrom build/mailos.iso \
    -drive file=disco.img,format=raw,if=ide \
    -device qemu-xhci -device usb-kbd \
    -serial stdio -display none
```

No shell, `usb` deve mostrar uma controladora xHCI e uma porta conectada.

---

## Estrutura do projeto

```text
Mailos/Desenvolvimento/
├── compilar.sh              # build, ISO, disco e QEMU
├── tasks.json               # tarefas do VS Code (Ctrl+Shift+B)
├── disco.img                # disco UltraFS de 16 MB (criado no primeiro build)
├── src/
│   ├── boot/
│   │   ├── estagio1.asm     # setor de boot (512 bytes)
│   │   ├── estagio2.asm     # carrega o kernel e configura VBE/E820
│   │   └── entrada.asm      # entrada em modo protegido
│   ├── include/             # cabeçalhos do kernel
│   └── kernel/
│       ├── kmain.c          # inicialização geral
│       ├── gdt.c/.asm       # GDT e TSS
│       ├── idt.c, isr.asm   # IDT, exceções e interrupções
│       ├── pmm.c, vmm.c     # memória física e paginação
│       ├── heap.c           # heap do kernel
│       ├── scheduler.c      # escalonador e tarefas
│       ├── tarefa.asm       # troca de contexto
│       ├── sincronizacao.c  # mutexes e semáforos
│       ├── ipc.c            # filas de mensagens
│       ├── syscall.c        # dispatcher int 0x80
│       ├── vfs.c, ultra.c   # VFS e sistema de arquivos Ultra
│       ├── disco.c, ata.c   # camada de bloco e ATA PIO
│       ├── ahci.c, nvme.c   # drivers SATA e NVMe
│       ├── usb.c            # UHCI/OHCI/EHCI/xHCI
│       ├── rede.c           # e1000 e pilha TCP/IP
│       ├── console.c        # console gráfico/serial
│       ├── video.c          # VBE e framebuffer
│       ├── teclado.c        # teclado PS/2
│       ├── mouse.c          # mouse PS/2
│       ├── serial.c         # porta serial
│       ├── timer.c          # PIT
│       ├── relogio.c        # RTC CMOS
│       ├── energia.c        # ACPI e desligamento
│       ├── registro.c       # log do kernel
│       ├── daemons.c        # daemons do sistema
│       ├── libc.c           # biblioteca C do kernel
│       └── shell.c          # shell interativo
└── build/                   # artefatos gerados
```

---

## Limitações conhecidas

- Apenas 32 bits, um núcleo de CPU e tarefas de kernel; não há processos de
  usuário completos em ring 3, `fork` ou `exec`.
- Sem paginação sob demanda, swap ou isolamento de memória entre tarefas.
- UltraFS usa alocação contígua, não tem journaling, permissões, links ou
  carimbos de data completos.
- O TCP implementa o servidor de eco e o básico de handshake/ACK, sem
  retransmissão, controle de janela completo ou múltiplas conexões simultâneas.
- A rede usa IP fixo; não há DHCP.
- O driver USB inicializa as controladoras e conta portas/dispositivos, mas
  ainda não enumera descritores nem faz transferências; teclado e mouse são
  PS/2.
- O NVMe usa um namespace, setores de 512 bytes e filas de profundidade 8.
- O AHCI usa polling e atende um comando por vez.
- A imagem de boot é um disquete El Torito de 1,44 MB; o kernel precisa caber
  em aproximadamente 1,35 MB (limite de 2700 setores).
- O sistema foi validado no QEMU; em hardware real podem ser necessários ajustes
  de drivers e firmware.

---

## Próximos passos sugeridos

1. Enumeração USB completa (descritores, HID e teclado USB).
2. Processos de usuário em ring 3 com espaços de endereço separados.
3. Mais syscalls e uma biblioteca de usuário.
4. DHCP, DNS e um cliente TCP mais completo.
5. Journaling e permissões no UltraFS.
6. Suporte a múltiplos núcleos (SMP) e APIC.

---

**Mailos Beta v0.1 — Construção 0.1.2026**

Sistema operacional independente para x86 de 32 bits.
