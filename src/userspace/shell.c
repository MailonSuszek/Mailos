/* Mailos Beta v0.1 - shell de usuario em espaco de usuario (ring 3)
 * Programa SEPARADO do nucleo (arquivo proprio /usr/shell.usr).
 * Fala com o kernel SOMENTE por int 0x80. Sem libc de kernel, sem hardware.
 *
 * Comandos:
 *   ultra                   abre o Ultra (janela grafica de discos): na ISO
 *                           lista, formata e instala; instalado no disco,
 *                           apenas lista os discos (somente leitura)
 *   arquivos                abre o Gerenciador de Arquivos (janela grafica;
 *                           navega pelas pastas com o mouse ou as setas)
 *   config                  abre as Configuracoes (janela grafica: atualizar,
 *                           rede, sistema e sobre; atualizar so no sistema
 *                           do disco)
 *   tarefas                 abre o Gerenciador de Tarefas (janela grafica:
 *                           tarefas do sistema, memoria e tempo ligado)
 *   desligar                desliga o computador (ACPI/fallback legado)
 *   reiniciar               reinicia o computador
 *   ajuda                   mostra estes comandos
 */

#include "mailos_abi.h"
#include "mailos_syscall.h"
#include "grafico_protocolo.h"
#include "api_apps.h"
#include "pedido_apps.h"
#include "entrada.h"
#include "versao_util.h"

typedef unsigned int u32;
typedef unsigned char u8;

/* tabela da API entregue aos .app externos (src/userspace/api_apps.c) */
extern const api_apps_t api_apps_shell;

/* Tabela de entrada dos programas da imagem (secao .inicio, no comeco do
 * binario): magia + versao da ABI + um ponto de entrada por processo. */
extern void servidor_iniciar(void);
__attribute__((noreturn)) void _start(void);

__attribute__((section(".inicio"), used))
const cabecalho_imagem_usuario_t entradas_programas = {
    MAILOS_IMAGEM_MAGIA,
    MAILOS_ABI_VERSAO,
    (unsigned int)_start,
    (unsigned int)servidor_iniciar,
};

/* numeros SYS_*, info_*_t e mensagem_ipc_t vem de mailos_abi.h; o protocolo
 * da fila "grafico" vem de grafico_protocolo.h. */

/* Aplicativos de sistema carregados de /sapp/*.sapp (area reservada da
 * imagem). Rodam em passos cooperativos: o shell continua funcionando. */
extern int  arquivos_iniciar(void);
extern void arquivos_bombear(void);
extern int  arquivos_abertos(void);
extern int  ultra_iniciar(void);
extern void ultra_bombear(void);
extern int  ultra_abertos(void);
extern int  cfg_iniciar(void);
extern void cfg_bombear(void);
extern int  cfg_abertos(void);
extern int  imagem_iniciar(const char *caminho);
extern void imagem_bombear(void);
extern int  imagem_abertos(void);
extern int  docs_iniciar(const char *caminho);
extern void docs_bombear(void);
extern int  docs_abertos(void);
extern int  pac_iniciar(void);
extern void pac_bombear(void);
extern int  pac_abertos(void);
extern int  tar_iniciar(void);
extern void tar_bombear(void);
extern int  tar_abertos(void);
extern int  teclado_iniciar(void);
extern void teclado_bombear(void);
extern int  teclado_abertos(void);
static int app_arquivos_carregado;
static int app_ultra_carregado;
static int app_config_carregado;
static int app_imagem_carregado;
static int app_docs_carregado;
static int app_pacote_carregado;
static int app_tarefas_carregado;
static int app_teclado_carregado;

/* Aplicativos de sistema: cada um e um .sapp SEPARADO, carregado na sua
 * propria area reservada da imagem (ver src/userspace/shell.ld). O shell
 * carrega o binario do meio de boot na primeira abertura daquele app e chama
 * a entrada pedida. Os apps rodam em passos cooperativos (bombear) enquanto
 * o shell continua funcionando. O shell.usr nao leva as secoes .app_*.
 * Os executaveis (/sapp/arquivos.sapp, /sapp/ultra.sapp,
 * /sapp/configuracoes.sapp, /sapp/imagem.sapp, /sapp/docs.sapp,
 * /sapp/pacote.sapp, /sapp/tarefas.sapp e /sapp/teclado.sapp) sao
 * extraidos das secoes .app_arquivos, .app_ultra, .app_config, .app_imagem,
 * .app_docs, .app_pacote, .app_tarefas e .app_teclado: cada arquivo tem so
 * o seu aplicativo. */
#define APP_ARQUIVOS_ENDERECO 0x40F00000u
#define APP_ULTRA_ENDERECO    0x40F20000u
#define APP_CONFIG_ENDERECO   0x40F40000u
#define APP_IMAGEM_ENDERECO    0x40F60000u
#define APP_DOCS_ENDERECO   0x40F80000u
#define APP_PACOTE_ENDERECO 0x40FA0000u
#define APP_TAREFAS_ENDERECO 0x40FC0000u
#define APP_TECLADO_ENDERECO 0x40FE0000u

/* origem do boot (1 = ISO), guardada para os pedidos atendidos na ociosidade */
static int shell_origem_iso;

/* definida mais abaixo (carrega um .sapp na sua area quando preciso) */
static int garantir_app(int origem_iso, const char *nome, u32 endereco,
                        int *carregado);

/* Pedidos de outros apps (ex.: Gerenciador de Arquivos abrindo uma foto).
 * Fica na area do shell, sempre residente. */
pedido_apps_t pedido_apps;

/* Estado compartilhado com o servidor grafico: os dois processos rodam na
 * mesma imagem mapeada. O shell pede (grafico_pedido) para esconder ou
 * mostrar as janelas antes de escrever no console e espera o servidor
 * atender (grafico_atendido), cedendo a CPU enquanto isso. */
extern volatile unsigned int grafico_pedido;
extern volatile unsigned int grafico_atendido;
extern volatile int grafico_janelas_ativas;
extern volatile int grafico_foco_shell;   /* 1 = teclado vai para o shell */

/* porta unica para o nucleo (src/include/mailos_syscall.h) */
#define syscall(num, a1, a2, a3) mailos_syscall((num), (a1), (a2), (a3))

static void console_escrever(const char *s) { syscall(SYS_ESCREVER, (u32)s, 0, 0); }

static int grafico_fila(void)
{
    return syscall(SYS_IPC_CRIAR, (u32)"grafico", 0, 0);
}

/* Envia um pedido ao servidor grafico e espera ele atender (cedendo a CPU).
 * Usado para esconder/mostrar as janelas em volta das escritas no console. */
static void grafico_sincronizar(u32 tipo)
{
    mensagem_ipc_t mensagem;
    int fila = grafico_fila();
    unsigned int alvo;
    if (fila < 0) return;
    for (u32 i = 0; i < sizeof(mensagem); i++) ((u8 *)&mensagem)[i] = 0;
    alvo = grafico_pedido + 1;
    mensagem.tipo = tipo;
    mensagem.tamanho = 4;
    mensagem.dados[0] = (u8)(alvo & 0xFF);
    mensagem.dados[1] = (u8)((alvo >> 8) & 0xFF);
    mensagem.dados[2] = (u8)((alvo >> 16) & 0xFF);
    mensagem.dados[3] = (u8)((alvo >> 24) & 0xFF);
    if (syscall(SYS_IPC_ENVIAR_MENSAGEM, (u32)fila, (u32)&mensagem, 0) != 0)
        return;
    grafico_pedido = alvo;
    while (grafico_atendido != alvo) syscall(SYS_CEDER, 0, 0, 0);
}

/* Escreve no console: com janelas na tela, esconde antes e mostra depois,
 * para o texto nao ficar por baixo de pixels desatualizados. */
static void print(const char *s)
{
    if (grafico_janelas_ativas > 0) {
        grafico_sincronizar(GRAF_PAUSAR);
        console_escrever(s);
        grafico_sincronizar(GRAF_RETOMAR);
    } else {
        console_escrever(s);
    }
}

static int texto_igual(const char *a, const char *b)
{
    while (*a && *b) {
        if (*a != *b) return 0;
        a++;
        b++;
    }
    return *a == *b;
}

/* copia a palavra de numero `indice` (0 = primeira) da linha para saida */
static void extrair_palavra(const char *linha, int indice, char *saida, int maximo)
{
    int atual = 0;
    int pos = 0;
    saida[0] = 0;
    while (*linha == ' ' || *linha == '\t') linha++;
    while (*linha) {
        if (atual == indice) {
            while (*linha && *linha != ' ' && *linha != '\t') {
                if (pos < maximo - 1) saida[pos++] = *linha;
                linha++;
            }
            saida[pos] = 0;
            return;
        }
        while (*linha && *linha != ' ' && *linha != '\t') linha++;
        while (*linha == ' ' || *linha == '\t') linha++;
        atual++;
    }
}

/* ---------------------------------------------------------------------------
 * Linha de comando: historico (setas cima/baixo) e edicao (esquerda/direita,
 * Home/End, Delete e backspace).
 *
 * O console do Mailos nao tem cursor enderecavel: '\b' apaga a celula e recua
 * uma posicao. Por isso, nas teclas especiais a linha e redesenhada inteira:
 * apaga o que esta na tela e reimprime o buffer, com '|' marcando o cursor
 * quando ele esta no meio da linha.
 * ------------------------------------------------------------------------- */
#define HISTORICO_MAXIMO 16

static char historico[HISTORICO_MAXIMO][256];
static int historico_total;               /* comandos guardados */
static int historico_pos;                 /* posicao exibida (== total: linha nova) */
static char historico_rascunho[256];      /* linha digitada antes de navegar */
static int tela_n;                        /* caracteres visiveis da linha atual */

static int tamanho_texto(const char *s)
{
    int n = 0;
    while (s[n]) n++;
    return n;
}

static void copiar_texto(char *destino, const char *origem)
{
    int i = 0;
    while (origem[i]) { destino[i] = origem[i]; i++; }
    destino[i] = 0;
}

static void historico_guardar(const char *linha)
{
    if (!linha[0]) return;                /* comando vazio nao entra */
    if (historico_total > 0 &&
        texto_igual(historico[historico_total - 1], linha)) return;
    if (historico_total == HISTORICO_MAXIMO) {   /* o mais antigo sai */
        for (int i = 1; i < HISTORICO_MAXIMO; i++)
            copiar_texto(historico[i - 1], historico[i]);
        historico_total--;
    }
    copiar_texto(historico[historico_total], linha);
    historico_total++;
}

/* apaga a linha visivel: cada '\b' do console apaga a celula e recua */
static void tela_apagar(void)
{
    while (tela_n > 0) { print("\b"); tela_n--; }
}

/* redesenha o buffer; mostra '|' na posicao do cursor se ela nao for o fim */
static void tela_desenhar(const char *buf, int n, int pos)
{
    char s[2];
    tela_apagar();
    for (int i = 0; i < n; i++) {
        if (i == pos && pos < n) { s[0] = '|'; s[1] = 0; print(s); tela_n++; }
        s[0] = buf[i]; s[1] = 0;
        print(s);
        tela_n++;
    }
}

/* Atende pedidos de outros apps e mantem as janelas vivas (os apps rodam em
 * passos cooperativos) enquanto o shell espera tecla. */
static void comando_arquivos(int origem_iso);
static void comando_ultra(int origem_iso);
static void comando_configuracoes(int origem_iso);
static void comando_pac(int origem_iso);
static void comando_tarefas(int origem_iso);
static int shell_abrir_executavel(const char *caminho);

/* Desligar/reiniciar pedido por um app (ou pelo shell): a mensagem vai para
 * o console com as janelas escondidas e redesenhadas por cima, entao ela
 * fica atras de qualquer janela aberta. */
static void executar_energia_pendente(void)
{
    int acao = syscall(SYS_ENERGIA_PENDENTE, 0, 0, 0);
    if (acao == MAILOS_ENERGIA_DESLIGAR) {
        print("\nDesligando o Mailos...\n");
        syscall(SYS_ENERGIA_EXECUTAR, MAILOS_ENERGIA_DESLIGAR, 0, 0);
        print("Nao foi possivel desligar.\n");
    } else if (acao == MAILOS_ENERGIA_REINICIAR) {
        print("\nReiniciando o Mailos...\n");
        syscall(SYS_ENERGIA_EXECUTAR, MAILOS_ENERGIA_REINICIAR, 0, 0);
        print("Nao foi possivel reiniciar.\n");
    }
}

static void bombear_apps(void)
{
    /* pedido de outro app (ex.: duplo clique numa foto): carrega o
     * .sapp necessario e abre */
    if (pedido_apps.abrir_imagem) {
        pedido_apps.abrir_imagem = 0;
        if (garantir_app(shell_origem_iso, "imagem.sapp",
                         APP_IMAGEM_ENDERECO, &app_imagem_carregado))
            imagem_iniciar(pedido_apps.caminho);
    }
    /* pedido de outro app (ex.: duplo clique num .txt): idem para o Docs */
    if (pedido_apps.abrir_docs) {
        pedido_apps.abrir_docs = 0;
        if (garantir_app(shell_origem_iso, "docs.sapp",
                         APP_DOCS_ENDERECO, &app_docs_carregado))
            docs_iniciar(pedido_apps.caminho);
    }
    /* pedido de outro app (ex.: duplo clique num .sapp/.app): executa */
    if (pedido_apps.abrir_executavel) {
        pedido_apps.abrir_executavel = 0;
        shell_abrir_executavel(pedido_apps.caminho);
    }
    /* mantem as janelas dos apps vivas, cada um na sua area */
    if (app_arquivos_carregado) {
        arquivos_bombear();
        if (!arquivos_abertos()) app_arquivos_carregado = 0;
    }
    if (app_ultra_carregado) {
        ultra_bombear();
        if (!ultra_abertos()) app_ultra_carregado = 0;
    }
    if (app_config_carregado) {
        cfg_bombear();
        if (!cfg_abertos()) app_config_carregado = 0;
    }
    if (app_imagem_carregado) {
        imagem_bombear();
        if (!imagem_abertos()) app_imagem_carregado = 0;
    }
    if (app_docs_carregado) {
        docs_bombear();
        if (!docs_abertos()) app_docs_carregado = 0;
    }
    if (app_pacote_carregado) {
        pac_bombear();
        if (!pac_abertos()) app_pacote_carregado = 0;
    }
    if (app_tarefas_carregado) {
        tar_bombear();
        if (!tar_abertos()) app_tarefas_carregado = 0;
    }
    if (app_teclado_carregado) {
        teclado_bombear();
        if (!teclado_abertos()) app_teclado_carregado = 0;
    }
    executar_energia_pendente();
}

static int ler_linha(char *buf, int max, const char *prompt)
{
    int n = 0;
    int pos = 0;
    buf[0] = 0;                 /* linha nova: nao herda o comando anterior */
    if (prompt) print(prompt);
    tela_n = 0;
    historico_pos = historico_total;
    for (;;) {
        int c = syscall(SYS_LER_TECLA, 0, 0, 0);
        if (c < 0) {                        /* nada na fila: cede a CPU */
            bombear_apps();
            syscall(SYS_CEDER, 0, 0, 0);
            continue;
        }
        if (grafico_janelas_ativas > 0 && !grafico_foco_shell) {
            /* o teclado pertence a janela em foco: descarta a tecla (o shell
             * so volta a digitar quando o mouse clicar na area do console) */
            bombear_apps();
            continue;
        }
        if (c == '\t') {
            /* TAB abre o teclado virtual (sem comando): janela que nunca
             * recebe o foco, entao as teclas clicadas continuam vindo para
             * a linha do shell */
            if (!app_teclado_carregado &&
                garantir_app(shell_origem_iso, "teclado.sapp",
                             APP_TECLADO_ENDERECO, &app_teclado_carregado))
                teclado_iniciar();
            continue;
        }
        if (c == '\n' || c == '\r') {
            buf[n] = 0;
            if (pos < n) {
                /* tira o '|' do meio sem apagar o comando: apaga a linha com
                 * o marcador e reimprime o texto puro */
                char s[2];
                tela_apagar();
                for (int i = 0; i < n; i++) {
                    s[0] = buf[i];
                    s[1] = 0;
                    print(s);
                }
                tela_n = n;
            }
            print("\n");
            historico_guardar(buf);
            historico_pos = historico_total;
            return n;
        }
        if (c == TECLA_ACIMA || c == TECLA_ABAIXO) {
            int nova = historico_pos + (c == TECLA_ACIMA ? -1 : 1);
            if (nova < 0 || nova > historico_total) continue;
            buf[n] = 0;                /* a linha visivel termina aqui */
            if (historico_pos == historico_total)
                copiar_texto(historico_rascunho, buf);  /* guarda a linha em edicao */
            historico_pos = nova;
            if (historico_pos == historico_total)
                copiar_texto(buf, historico_rascunho);
            else
                copiar_texto(buf, historico[historico_pos]);
            n = tamanho_texto(buf);
            if (n > max - 1) n = max - 1;
            buf[n] = 0;
            pos = n;
            tela_desenhar(buf, n, pos);
            continue;
        }
        if (c == TECLA_ESQ) {
            if (pos > 0) { pos--; tela_desenhar(buf, n, pos); }
            continue;
        }
        if (c == TECLA_DIR) {
            if (pos < n) { pos++; tela_desenhar(buf, n, pos); }
            continue;
        }
        if (c == TECLA_HOME) {
            if (pos > 0) { pos = 0; tela_desenhar(buf, n, pos); }
            continue;
        }
        if (c == TECLA_FIM) {
            if (pos < n) { pos = n; tela_desenhar(buf, n, pos); }
            continue;
        }
        if (c == '\b') {                    /* backspace */
            if (pos > 0) {
                for (int i = pos - 1; i < n - 1; i++) buf[i] = buf[i + 1];
                n--;
                pos--;
                if (pos == n) { print("\b"); tela_n--; }
                else tela_desenhar(buf, n, pos);
            }
            continue;
        }
        if (c == TECLA_DEL) {               /* delete sob o cursor (0x7F) */
            if (pos < n) {
                for (int i = pos; i < n - 1; i++) buf[i] = buf[i + 1];
                n--;
                tela_desenhar(buf, n, pos);
            }
            continue;
        }
        if (c < 32 || c > 126) continue;     /* ignora teclas especiais */
        if (n < max - 1) {
            for (int i = n; i > pos; i--) buf[i] = buf[i - 1];
            buf[pos++] = (char)c;
            n++;
            if (pos == n) {                 /* digitando no fim: eco direto */
                char s[2];
                s[0] = (char)c;
                s[1] = 0;
                print(s);
                tela_n++;
            } else {
                tela_desenhar(buf, n, pos);
            }
        }
    }
}

#define APP_TAMANHO_MAXIMO    0x00020000u

/* destino = base + parte (sem snprintf no espaco de usuario freestanding) */
static void juntar_texto(char *destino, const char *base, const char *parte,
                         int maximo)
{
    int n = 0;
    while (base[n] && n < maximo - 1) { destino[n] = base[n]; n++; }
    while (*parte && n < maximo - 1) destino[n++] = *parte++;
    destino[n] = 0;
}

static int carregar_app(int origem_iso, const char *nome, u32 endereco)
{
    char caminho_iso[64];
    char caminho_disco[64];
    const char *caminhos[2];

    juntar_texto(caminho_iso, "/iso/sapp/", nome, sizeof(caminho_iso));
    juntar_texto(caminho_disco, "/sapp/", nome, sizeof(caminho_disco));
    if (origem_iso) {
        caminhos[0] = caminho_iso;
        caminhos[1] = caminho_disco;
    } else {
        caminhos[0] = caminho_disco;
        caminhos[1] = caminho_iso;
    }

    for (int i = 0; i < 2; i++) {
        int fd = syscall(SYS_ABRIR, (u32)caminhos[i], 1, 0);
        int total = 0;
        if (fd < 0) continue;
        /* zera so a area deste app antes de carregar (secao .bss dele) */
        for (u32 p = 0; p < APP_TAMANHO_MAXIMO; p += 4)
            *(volatile u32 *)(endereco + p) = 0;
        for (;;) {
            int lido = syscall(SYS_LER_ARQUIVO, (u32)fd,
                               endereco + (u32)total,
                               APP_TAMANHO_MAXIMO - (u32)total);
            if (lido <= 0) break;
            total += lido;
            if ((u32)total >= APP_TAMANHO_MAXIMO) break;
        }
        syscall(SYS_FECHAR, (u32)fd, 0, 0);
        if (total > 0) return 1;
    }
    return 0;
}

/* Carrega o binario de um app uma unica vez (recarregar zeraria a BSS e
 * apagaria o estado das janelas ja abertas daquele app). Cada app tem a sua
 * area reservada: carregar um nao mexe no outro. */
static int garantir_app(int origem_iso, const char *nome, u32 endereco,
                        int *carregado)
{
    if (*carregado) return 1;
    if (!carregar_app(origem_iso, nome, endereco)) return 0;
    *carregado = 1;
    return 1;
}

/* ---------------------------------------------------------------------------
 * Aplicativos externos (.app): o proprio arquivo declara, no inicio
 * (cabecalho_app_t de mailos_abi.h), o comando que registra no shell. O shell
 * le esse cabecalho na hora: instalar/remover um .app muda a lista de
 * comandos disponiveis automaticamente, sem reiniciar.
 *
 * O .app e carregado na area reservada da imagem (0x40FC0000) e executado no
 * processo do shell; quando termina (ex.: "sair"), o shell continua.
 * ------------------------------------------------------------------------- */
#define APP_EXTERNO_ENDERECO    0x40FC0000u
#define APP_EXTERNO_TAMANHO_MAX 0x00020000u

static const char *pasta_apps_externos(int origem_iso)
{
    return origem_iso ? "/iso/aplicativos/" : "/aplicativos/";
}

/* Le o cabecalho de um .app instalado. Retorno: 1 = valido. */
static int app_externo_cabecalho(const char *caminho, cabecalho_app_t *saida)
{
    int fd = syscall(SYS_ABRIR, (u32)caminho, 1, 0);
    int lido;
    if (fd < 0) return 0;
    lido = syscall(SYS_LER_ARQUIVO, (u32)fd, (u32)saida, sizeof(*saida));
    syscall(SYS_FECHAR, (u32)fd, 0, 0);
    if (lido != (int)sizeof(*saida)) return 0;
    if (saida->magia != MAILOS_APP_MAGIA ||
        saida->versao != MAILOS_APP_VERSAO) return 0;
    saida->comando[sizeof(saida->comando) - 1] = 0;
    saida->descricao[sizeof(saida->descricao) - 1] = 0;
    return saida->comando[0] != 0;
}

/* Procura um .app instalado que registre o comando pedido.
 * Retorno: 1 = achou (nome do arquivo em 'arquivo'). */
static int app_externo_procurar(int origem_iso, const char *comando,
                                char *arquivo)
{
    info_app_t apps[MAILOS_APPS_MAXIMO];
    int total = syscall(SYS_LISTAR_APPS, (u32)apps, MAILOS_APPS_MAXIMO, 0);
    char caminho[96];
    if (total < 0) total = 0;
    if (total > MAILOS_APPS_MAXIMO) total = MAILOS_APPS_MAXIMO;
    for (int i = 0; i < total; i++) {
        cabecalho_app_t cabecalho;
        if (apps[i].nativo) continue;
        juntar_texto(caminho, pasta_apps_externos(origem_iso), apps[i].nome,
                     sizeof(caminho));
        if (!app_externo_cabecalho(caminho, &cabecalho)) continue;
        if (texto_igual(cabecalho.comando, comando)) {
            copiar_texto(arquivo, apps[i].nome);
            return 1;
        }
    }
    return 0;
}

/* Carrega e executa o .app. Retorno: 1 = executou, 0 = nao. */
static int app_externo_executar(int origem_iso, const char *nome)
{
    char caminho[96];
    cabecalho_app_t *cabecalho;
    void (*entrada)(const api_apps_t *);
    int fd;
    int total = 0;

    juntar_texto(caminho, pasta_apps_externos(origem_iso), nome,
                 sizeof(caminho));
    fd = syscall(SYS_ABRIR, (u32)caminho, 1, 0);
    if (fd < 0) return 0;

    /* zera a area reservada antes de carregar (o .app pode ter .bss) */
    for (u32 p = 0; p < APP_EXTERNO_TAMANHO_MAX; p += 4)
        *(volatile u32 *)(APP_EXTERNO_ENDERECO + p) = 0;
    for (;;) {
        int lido = syscall(SYS_LER_ARQUIVO, (u32)fd,
                           APP_EXTERNO_ENDERECO + (u32)total,
                           APP_EXTERNO_TAMANHO_MAX - (u32)total);
        if (lido <= 0) break;
        total += lido;
        if ((u32)total >= APP_EXTERNO_TAMANHO_MAX) break;
    }
    syscall(SYS_FECHAR, (u32)fd, 0, 0);
    if (total <= 0) return 0;

    cabecalho = (cabecalho_app_t *)APP_EXTERNO_ENDERECO;
    if (cabecalho->magia != MAILOS_APP_MAGIA ||
        cabecalho->versao != MAILOS_APP_VERSAO ||
        cabecalho->entrada < APP_EXTERNO_ENDERECO ||
        cabecalho->entrada >= APP_EXTERNO_ENDERECO + APP_EXTERNO_TAMANHO_MAX)
        return 0;

    /* a API das bibliotecas graficas do shell vai como argumento: o app
     * externo chama por ela (nao conhece os simbolos do shell) */
    entrada = (void (*)(const api_apps_t *))cabecalho->entrada;
    entrada(&api_apps_shell);
    return 1;
}

/* Comando digitado que nao e nativo: se um .app instalado o registra,
 * executa. Retorno: 1 = tratado. */
static int comando_app_externo(int origem_iso, const char *comando)
{
    char arquivo[MAILOS_APP_NOME_MAX];
    if (!app_externo_procurar(origem_iso, comando, arquivo)) return 0;
    return app_externo_executar(origem_iso, arquivo);
}

/* Executa um .app externo instalado pelo nome do arquivo - usado pelos
 * apps nativos que oferecem "Abrir" (ex.: Pacotes). Retorno: 1 = executou. */
int shell_executar_app_externo(const char *nome)
{
    if (!nome || !nome[0]) return 0;
    return app_externo_executar(shell_origem_iso, nome);
}

/* Nome final de um caminho ("/aplicativos/calc.app" -> "calc.app"). */
static const char *shell_nome_do_caminho(const char *caminho)
{
    const char *nome = caminho;
    for (const char *p = caminho; p && *p; p++)
        if (*p == '/') nome = p + 1;
    return nome;
}

/* Comprimento do texto (sem strlen no espaco de usuario freestanding). */
static int shell_comprimento(const char *texto)
{
    int n = 0;
    while (texto && texto[n]) n++;
    return n;
}

/* Abre um arquivo .sapp/.app pedido por outro app (duplo clique no
 * Gerenciador de Arquivos). .sapp e um app de sistema do shell; .app e um
 * aplicativo externo instalado. Retorno: 1 = executou. */
static int shell_abrir_executavel(const char *caminho)
{
    const char *nome = shell_nome_do_caminho(caminho);
    int n = shell_comprimento(nome);

    if (n < 5) return 0;
    if (texto_igual(nome + n - 5, ".sapp")) {
        if (texto_igual(nome, "arquivos.sapp")) { comando_arquivos(shell_origem_iso); return 1; }
        if (texto_igual(nome, "ultra.sapp")) { comando_ultra(shell_origem_iso); return 1; }
        if (texto_igual(nome, "configuracoes.sapp")) { comando_configuracoes(shell_origem_iso); return 1; }
        if (texto_igual(nome, "pacote.sapp")) { comando_pac(shell_origem_iso); return 1; }
        if (texto_igual(nome, "tarefas.sapp")) { comando_tarefas(shell_origem_iso); return 1; }
        /* docs.sapp e imagem.sapp nao abrem por aqui: precisam de um arquivo
         * (documento/imagem) e sao abertos pelos visualizadores (.txt/.img) */
        return 0;
    }
    if (n > 4 && texto_igual(nome + n - 4, ".app"))
        return app_externo_executar(shell_origem_iso, nome);
    return 0;
}

static void comando_arquivos(int origem_iso)
{
    if (!garantir_app(origem_iso, "arquivos.sapp", APP_ARQUIVOS_ENDERECO,
                      &app_arquivos_carregado)) {
        print("Aplicativo nao encontrado: /sapp/arquivos.sapp\n");
        return;
    }
    if (arquivos_iniciar() < 0)
        print("Nao foi possivel abrir outra janela do Gerenciador de Arquivos.\n");
}

static void comando_ultra(int origem_iso)
{
    if (!garantir_app(origem_iso, "ultra.sapp", APP_ULTRA_ENDERECO,
                      &app_ultra_carregado)) {
        print("Aplicativo nao encontrado: /sapp/ultra.sapp\n");
        return;
    }
    if (ultra_iniciar() < 0)
        print("Nao foi possivel abrir a janela do Ultra.\n");
}

static void comando_configuracoes(int origem_iso)
{
    if (!garantir_app(origem_iso, "configuracoes.sapp", APP_CONFIG_ENDERECO,
                      &app_config_carregado)) {
        print("Aplicativo nao encontrado: /sapp/configuracoes.sapp\n");
        return;
    }
    if (cfg_iniciar() < 0)
        print("Nao foi possivel abrir outra janela das Configuracoes.\n");
}

static void comando_pac(int origem_iso)
{
    if (!garantir_app(origem_iso, "pacote.sapp", APP_PACOTE_ENDERECO,
                      &app_pacote_carregado)) {
        print("Aplicativo nao encontrado: /sapp/pacote.sapp\n");
        return;
    }
    if (pac_iniciar() < 0)
        print("Nao foi possivel abrir outra janela de Pacotes.\n");
}

static void comando_tarefas(int origem_iso)
{
    if (!garantir_app(origem_iso, "tarefas.sapp", APP_TAREFAS_ENDERECO,
                      &app_tarefas_carregado)) {
        print("Aplicativo nao encontrado: /sapp/tarefas.sapp\n");
        return;
    }
    if (tar_iniciar() < 0)
        print("Nao foi possivel abrir outra janela do Gerenciador de Tarefas.\n");
}

static void comando_desligar(void)
{
    syscall(SYS_DESLIGAR, 0, 0, 0);
    executar_energia_pendente();
}

/* Identificacao no topo do console: mesmo texto do titulo do nucleo
 * (kmain), montado a partir de SYS_SOBRE - sem guardar numero fixo. */
static void shell_titulo(void)
{
    info_sistema_t sistema;
    char nome[32];
    sistema.versao[0] = 0;
    sistema.origem = 0;
    syscall(SYS_SOBRE, (u32)&sistema, 0, 0);
    sistema.versao[sizeof(sistema.versao) - 1] = 0;
    versao_nome(nome, sizeof(nome), "nucleo");
    console_escrever("Mailos Beta v");
    console_escrever(sistema.versao);
    console_escrever(" - ");
    console_escrever(nome);
    console_escrever("\n");
}

/* Limpa a tela do console, mantendo a identificacao do sistema no topo.
 * Com janelas abertas, esconde antes e mostra depois (mesmo motivo do
 * print): o servidor grafico redesenha as janelas por cima. */
static void comando_limpar(void)
{
    if (grafico_janelas_ativas > 0) {
        grafico_sincronizar(GRAF_PAUSAR);
        syscall(SYS_LIMPAR, 0, 0, 0);
        shell_titulo();
        grafico_sincronizar(GRAF_RETOMAR);
    } else {
        syscall(SYS_LIMPAR, 0, 0, 0);
        shell_titulo();
    }
}

static void comando_reiniciar(void)
{
    syscall(SYS_REINICIAR, 0, 0, 0);
    executar_energia_pendente();
}

static void comando_ajuda(int origem_iso)
{
    print("Comandos disponíveis:\n");
    if (origem_iso)
        print("  ultra                   abre o Instalador ultra\n");
    else
        print("  ultra                   abre o Ultra: discos\n");
    print("  tarefas                 abre o Gerenciador de Tarefas\n");
    print("  arquivos                abre o Gerenciador de Arquivos\n");
    print("  config                  abre as Configurações\n");
    print("  pac                     abre o Gerenciador de Pacotes\n");
    print("  limpar                  limpa a tela\n");
    print("  desligar                desliga o computador\n");
    print("  reiniciar               reinicia o computador\n");
    print("  ajuda                   mostra esta lista\n");
    /* comandos dos .app instalados: lidos na hora, entao a lista se atualiza
     * sozinha ao instalar/remover um aplicativo */
    {
        info_app_t apps[MAILOS_APPS_MAXIMO];
        int total = syscall(SYS_LISTAR_APPS, (u32)apps, MAILOS_APPS_MAXIMO, 0);
        int mostrou = 0;
        char caminho[96];
        if (total < 0) total = 0;
        if (total > MAILOS_APPS_MAXIMO) total = MAILOS_APPS_MAXIMO;
        for (int i = 0; i < total; i++) {
            cabecalho_app_t cabecalho;
            if (apps[i].nativo) continue;
            juntar_texto(caminho, pasta_apps_externos(origem_iso), apps[i].nome,
                         sizeof(caminho));
            if (!app_externo_cabecalho(caminho, &cabecalho)) continue;
            if (!mostrou) {
                print("\ncomandos externos:\n\n");
                mostrou = 1;
            }
            print("  ");
            print(cabecalho.comando);
            if (cabecalho.descricao[0]) {
                print("   ");
                print(cabecalho.descricao);
            }
            print("\n");
        }
    }
}

__attribute__((noreturn)) __attribute__((section(".text._start")))
void _start(void)
{
    char linha[256];
    char palavra1[32];
    info_sistema_t sistema;
    /* origem do boot: pela ISO nao ha atualizacao do sistema */
    sistema.origem = 0;
    syscall(SYS_SOBRE, (u32)&sistema, 0, 0);
    int origem_iso = sistema.origem == 1;
    shell_origem_iso = origem_iso;
    for (;;) {
        ler_linha(linha, sizeof(linha), "Mailos:/> ");
        extrair_palavra(linha, 0, palavra1, sizeof(palavra1));
        if (!palavra1[0]) continue;

        if (texto_igual(palavra1, "ultra")) {
            comando_ultra(origem_iso);
        } else if (texto_igual(palavra1, "arquivos")) {
            comando_arquivos(origem_iso);
        } else if (texto_igual(palavra1, "config")) {
            comando_configuracoes(origem_iso);
        } else if (texto_igual(palavra1, "pac")) {
            comando_pac(origem_iso);
        } else if (texto_igual(palavra1, "tarefas")) {
            comando_tarefas(origem_iso);
        } else if (texto_igual(palavra1, "limpar")) {
            comando_limpar();
        } else if (texto_igual(palavra1, "desligar")) {
            comando_desligar();
        } else if (texto_igual(palavra1, "reiniciar")) {
            comando_reiniciar();
        } else if (texto_igual(palavra1, "ajuda")) {
            comando_ajuda(origem_iso);
        } else if (comando_app_externo(origem_iso, palavra1)) {
            /* comando registrado por um .app instalado: ja executou */
        } else {
            print("Comando desconhecido: ");
            print(palavra1);
            print("\nDigite 'ajuda' para ver os comandos.\n");
        }
    }
}
