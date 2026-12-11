# Mailos Beta v0.1

<p align="center">
  <strong>Sistema operacional independente para arquitetura x86 de 32 bits.</strong><br>
  Bootloader próprio, kernel monolítico, sistema de arquivos UltraFS, rede TCP/IP, interface gráfica e shell interativo.
</p>

<p align="center">
  <img src="https://img.shields.io/badge/vers%C3%A3o-Beta%20v0.1-blue" alt="Versão">
  <img src="https://img.shields.io/badge/arquitetura-x86%2032--bit-informational" alt="Arquitetura">
  <img src="https://img.shields.io/badge/status-em%20desenvolvimento-orange" alt="Status">
  <img src="https://img.shields.io/badge/plataforma-x86%20PC-lightgrey" alt="Plataforma">
</p>

<p align="center">
  Sistema em construção, testado em máquinas virtuais e no Limbo.
</p>

---

## Sobre o Mailos

O Mailos é um sistema operacional desenvolvido do zero para computadores com arquitetura x86 de 32 bits. O projeto possui bootloader próprio, kernel monolítico, sistema de arquivos próprio (UltraFS), pilha de rede TCP/IP e ambiente gráfico com aplicativos executados em espaço de usuário.

O objetivo é desenvolver um sistema operacional independente, com componentes próprios e uma arquitetura organizada entre kernel, serviços e aplicativos.

## Capturas de tela

> Algumas imagens do Mailos em execução. As capturas mostram o ambiente gráfico e os aplicativos disponíveis no sistema.

### Ambiente do sistema

![alt text](image.png)

### Gerenciador de Arquivos

![alt text](image-1.png)

### Configurações

![alt text](image-2.png)

### Gerenciador de discos Ultra

![alt text](image-3.png)

### Docs

![alt text](image-4.png)

### Visualizador de imagens

![alt text](image-5.png)

---

## Arquitetura do sistema

O Mailos utiliza uma arquitetura organizada em três camadas principais:

**Bootloader → Kernel → Espaço do usuário**

- **Bootloader:** inicialização do sistema em dois estágios, com suporte a CD e disco.
- **Kernel:** gerenciamento de memória, tarefas, dispositivos, interrupções, arquivos e chamadas de sistema.
- **Espaço do usuário:** shell, servidor gráfico, bibliotecas e aplicativos independentes do kernel.

## O que o sistema tem

### Inicialização e kernel

- Boot próprio em dois estágios para CD (El Torito sem emulação) e disco.
- Kernel monolítico com paginação, heap do kernel e heap de usuário.
- Tarefas preemptivas (round-robin), filas de espera e IPC por mensagens.
- Chamadas de sistema por `int 0x80`.

### Sistema de arquivos

- **UltraFS:** sistema de arquivos próprio, com inodes e diretórios.
- VFS com dispositivos em `/dev`.
- Pasta `/tpra` na raiz (fora de `/usuario`) reservada para arquivos temporários do sistema.
- Na ISO, `/iso/tpra` existe no CD e o que for gravado nela fica na RAM (some ao reiniciar).

### Armazenamento

- ATA PIO.
- SATA AHCI.
- NVMe.

### Rede

- Intel e1000.
- ARP, IPv4, ICMP, UDP e TCP.
- DHCP e DNS.
- TLS 1.3.

### USB

- UHCI, OHCI, EHCI e xHCI.

### Vídeo e entrada

- Framebuffer VBE.
- Fonte bitmap própria.
- Teclado e mouse PS/2.
- Comunicação serial.

### Energia

- ACPI com fallback para portas legadas.

### Ambiente gráfico e execução

- Shell em espaço de usuário (ring 3).
- Servidor gráfico executado como processo separado.
- Aplicativos de sistema com execução em passos cooperativos.
- Shell continua funcionando enquanto existem janelas abertas.
- Suporte a até duas janelas do Gerenciador de Arquivos.

---

## Aplicativos do sistema

Os aplicativos do Mailos são executados em espaço de usuário e possuem funções próprias.

### Gerenciador de Arquivos — `arquivos.sapp`

- Navegação entre pastas e diretórios.
- Ícones de acordo com o tipo de arquivo.
- Barra de status.
- Criação de arquivos `.txt` e pastas.
- Exclusão de arquivos e pastas com confirmação.
- Movimentação e renomeação de arquivos.
- Integração com Docs e visualizador de imagens.
- Duplo clique (ou Enter) num `.sapp` ou `.app` abre o aplicativo; imagem e texto continuam abrindo no Imagem e no Docs.
- Suporte ao UltraFS instalado e ao ambiente da ISO.

A pasta `usuario/docs` possui proteção estrutural, enquanto seu conteúdo pode ser editado e removido. Na ISO, os arquivos criados ficam na RAM e desaparecem ao reiniciar.

### Docs — `docs.sapp`

Leitor e editor de documentos `.txt`.

- Edição e salvamento de documentos.
- Atalho `Ctrl+S`.
- Rolagem por teclado e mouse.
- Integração com o Gerenciador de Arquivos.
- Suporte a até duas janelas simultâneas.

Documentos fora da área de arquivos do usuário são somente leitura.

### Imagem — `imagem.sapp`

Visualizador de imagens no formato próprio MIMG (`.img`).

- Exibição em janela.
- Redimensionamento para caber na área disponível.
- Somente leitura.
- Até duas janelas simultâneas.

### Ultra — `ultra.sapp`

Gerenciador gráfico de discos.

- Listagem de discos disponíveis.
- Nenhum disco vem selecionado: escolha um na lista.
- Ações liberadas em ordem: selecionar o disco → formatar → instalar.
- Formatação do disco selecionado.
- Instalação do Mailos.
- Confirmação antes das operações.
- Após instalar, diálogo para retirar o CD-ROM do dispositivo e reiniciar o sistema.

Na ISO, disponibiliza as três funções. No sistema instalado, funciona somente para visualização.

### Configurações — `configuracoes.sapp`

Central de gerenciamento do sistema.

- Atualização pela internet (com barra de progresso no download e na instalação).
- Informações da rede.
- Relógio do sistema.
- Memória livre.
- Informações de vídeo e disco.
- Aplicativos do sistema (`.sapp` nativos) e instalados (`.app` externos).
- Informações sobre o Mailos.

Desligamento e reinicialização permanecem disponíveis pelo shell.

### Pacotes — `pacote.sapp`

Gerenciador dos aplicativos externos (`.app`) publicados nos Releases do repositório Mailos-pacotes no GitHub.

- Consulta pela internet a lista de pacotes disponíveis (só ao clicar em Verificar).
- Lista os pacotes com nome e tamanho.
- Baixa e instala o pacote escolhido em `/aplicativos`.
- Verifica se o pacote já está instalado: o botão vira Abrir (com Desinstalar ao lado); se houver pacote novo com o mesmo nome, vira Atualizar; se não estiver instalado, Instalar.
- Barra de progresso durante o download e a instalação.
- Não precisa reiniciar: o aplicativo instalado já aparece em Configurações → Aplicativos.
- Até duas janelas simultâneas.

### Tarefas — `tarefas.sapp`

Gerenciador de tarefas do sistema, em janela.

- Lista as tarefas (processos) do escalonador: PID, nome, estado, ticks de CPU e uso de CPU.
- Inclui os processos de usuário (shell e servidor gráfico).
- Uso de CPU calculado pela variação dos ticks a cada segundo.
- Memória física total, usada e livre, com barra de uso.
- Tempo ligado desde o boot.
- Atualização automática a cada segundo e botão Atualizar.
- Rolagem da lista pela roda do mouse.
- Somente leitura: não encerra nem altera tarefas.
- Até duas janelas simultâneas.

A consulta e o download dependem da rede configurada no Mailos.

### Aplicativos externos

Além dos aplicativos de sistema (`.sapp`), o Mailos instala aplicativos externos (`.app`) na pasta `/aplicativos` da raiz:

- No disco ficam gravados; pela ISO ficam na RAM e somem ao reiniciar.
- A instalação aceita o `.app` direto ou um `.comp` (arquivo compactado do sistema), que é descompactado antes de instalar.
- Cada `.app` leva no próprio binário um cabeçalho com o comando que registra no shell (ex.: a calculadora registra `calc`).
- Com o app instalado, o comando já fica disponível (aparece em `ajuda` e roda no shell) - sem reiniciar.
- Os aplicativos instalados aparecem em Configurações → Aplicativos.

O formato `.comp` é próprio do Mailos: um cabeçalho com nome, tamanho e checksum seguido de um fluxo LZSS (implementado em `src/kernel/comp.c`). No host, `ferramentas/comp.py` compacta e extrai esses arquivos.

---

## Bibliotecas de usuário

Cada biblioteca possui seu próprio arquivo e disponibiliza funcionalidades para os aplicativos.

| Biblioteca | Extensão | Função                                           |
| ---------- | -------- | ------------------------------------------------ |
| libgfx     | `.gfx`   | Desenho em buffer de memória                     |
| libfer     | `.fer`   | Resolução, pixels, buffers e atualização da tela |
| libimagem  | `.img`   | Decodificação de imagens MIMG                    |
| libtexto   | `.str`   | Texto, números e memória                         |
| libconsole | `.con`   | Escrita, teclado e leitura de linha              |
| libmemoria | `.mem`   | Alocação via syscalls                            |
| libeventos | `.evt`   | Eventos de teclado e mouse                       |
| libjanela  | `.jan`   | Janelas como superfície de conteúdo              |

---

## Comandos do shell

O shell é iniciado automaticamente com o prompt fixo `Mailos:/>`.

Digite `ajuda` para visualizar os comandos disponíveis.

| Comando     | Função                         |
| ----------- | ------------------------------ |
| `ultra`     | Abre o gerenciador de discos   |
| `arquivos`  | Abre o Gerenciador de Arquivos |
| `config`    | Abre as Configurações          |
| `pac`       | Abre o gerenciador de pacotes  |
| `limpar`    | Limpa a tela                   |
| `desligar`  | Desliga o computador           |
| `reiniciar` | Reinicia o computador          |
| `ajuda`     | Mostra os comandos disponíveis |

Além dos comandos nativos, cada `.app` instalado registra o seu próprio comando (ex.: `calc`); eles aparecem em `ajuda` automaticamente.

---

## Como compilar e executar

### Requisitos

Ambiente Debian:

```bash
sudo apt install build-essential nasm genisoimage qemu-system-x86
```

### Compilação

Para compilar, gerar a ISO e abrir o QEMU:

```bash
./compilar.sh
```

Para apenas compilar:

```bash
./compilar.sh --somente-compilar
```

A compilação é incremental: se nada mudou desde a última compilação bem-sucedida (fontes, bibliotecas, aplicativos, ferramentas, logo ou o próprio `compilar.sh`), ela não recompila e não gera um pacote novo - a ISO atual é mantida e o QEMU inicia direto.

A ISO gerada fica disponível em:

```text
build/mailos.iso
```

Uma cópia também é criada na raiz do projeto:

```text
mailos.iso
```

A compilação atualiza automaticamente as duas cópias.

---

## Sistema de atualização

O Mailos possui um mecanismo próprio de atualização pela internet, integrado ao aplicativo Configurações.

Cada compilação gera um pacote no formato:

```text
0_30_2026_a.auto
```

A construção (`0.30.2026`) vira `0_30_2026` (pontos trocados por `_`) e a letra avança a cada compilação (`_a`, `_b`, ..., `_z`, `_aa`...). Quando a construção muda, a letra recomeça em `_a`.

Os pacotes são publicados nos Releases do GitHub. Os três Releases mais recentes com pacotes `.auto` ficam disponíveis para consulta pelo sistema.

### Funcionamento

- Cada pacote contém os arquivos da ISO, exceto `inicio/iso/`, além do manifesto e do gerenciador.
- Os pacotes não são instalados pelo Ultra nem gravados no disco durante a instalação.
- O download é realizado exclusivamente pela internet, através do aplicativo Configurações.
- A aplicação substitui arquivos e a área de boot do disco, incluindo novos arquivos em novos caminhos.
- A pasta `usuario/` nunca é modificada pela atualização.
- Entradas de pacote direcionadas a `usuario/` são ignoradas.
- Caminhos com `..` são recusados como pacotes inválidos.
- A atualização funciona somente no sistema iniciado pelo disco. A ISO não é atualizada.

Os documentos e arquivos pessoais permanecem preservados durante as atualizações.

---

## Estado do desenvolvimento

O Mailos está em desenvolvimento ativo. Sua estrutura inclui inicialização própria, kernel, sistema de arquivos, rede, gerenciamento de dispositivos, interface gráfica e aplicativos em espaço de usuário.

**Versão atual:** Beta v0.1

**Construção:** 0.30.2026

---

## Documentação

A documentação complementar do projeto está disponível na Wiki:

[**Acessar a Wiki do Mailos**](https://github.com/MailonSuszek/Mailos/wiki)

## Repositório

O código-fonte e o desenvolvimento do Mailos estão disponíveis publicamente no GitHub:

[**MailonSuszek/Mailos**](https://github.com/MailonSuszek/Mailos)

---

<p align="center">
  <strong>Mailos — Sistema operacional independente.</strong><br>
  Projeto em desenvolvimento.
</p>
