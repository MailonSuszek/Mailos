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
 *                           rede e sobre; atualizar so no sistema do disco)
 *   ajuda                   mostra estes comandos
 */

#include "mailos_abi.h"
#include "mailos_syscall.h"
#include "grafico_protocolo.h"
#include "pedido_apps.h"

typedef unsigned int u32;
typedef unsigned char u8;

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
extern int  fotos_iniciar(const char *caminho);
extern void fotos_bombear(void);
extern int  fotos_abertos(void);
static int app_arquivos_carregado;
static int app_ultra_carregado;
static int app_config_carregado;
static int app_fotos_carregado;

/* Aplicativos de sistema: cada um e um .sapp SEPARADO, carregado na sua
 * propria area reservada da imagem (ver src/userspace/shell.ld). O shell
 * carrega o binario do meio de boot na primeira abertura daquele app e chama
 * a entrada pedida. Os apps rodam em passos cooperativos (bombear) enquanto
 * o shell continua funcionando. O shell.usr nao leva as secoes .app_*.
 * Os executaveis (/sapp/arquivos.sapp, /sapp/ultra.sapp,
 * /sapp/configuracoes.sapp e /sapp/fotos.sapp) sao extraidos das secoes
 * .app_arquivos, .app_ultra, .app_config e .app_fotos: cada arquivo tem so o
 * seu aplicativo. */
#define APP_ARQUIVOS_ENDERECO 0x40F00000u
#define APP_ULTRA_ENDERECO    0x40F40000u
#define APP_CONFIG_ENDERECO   0x40F80000u
#define APP_FOTOS_ENDERECO    0x40FC0000u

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

static int ler_linha(char *buf, int max, const char *prompt)
{
    int n = 0;
    if (prompt) print(prompt);
    for (;;) {
        int c = syscall(SYS_LER_TECLA, 0, 0, 0);
        if (c < 0) {                        /* nada na fila: cede a CPU */
            /* pedido de outro app (ex.: duplo clique numa foto): carrega o
             * .sapp necessario e abre */
            if (pedido_apps.abrir_foto) {
                pedido_apps.abrir_foto = 0;
                if (garantir_app(shell_origem_iso, "fotos.sapp",
                                 APP_FOTOS_ENDERECO, &app_fotos_carregado))
                    fotos_iniciar(pedido_apps.caminho);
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
            if (app_fotos_carregado) {
                fotos_bombear();
                if (!fotos_abertos()) app_fotos_carregado = 0;
            }
            syscall(SYS_CEDER, 0, 0, 0);
            continue;
        }
        if (c == '\n' || c == '\r') { buf[n] = 0; print("\n"); return n; }
        if (c == '\b' || c == 127) {         /* backspace */
            if (n > 0) { n--; print("\b \b"); }
            continue;
        }
        if (c < 32 || c > 126) continue;     /* ignora teclas especiais */
        if (n < max - 1) {
            buf[n++] = (char)c;
            char s[2];
            s[0] = (char)c;
            s[1] = 0;
            print(s);
        }
    }
}

#define APP_TAMANHO_MAXIMO    0x00040000u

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

static void comando_ajuda(int origem_iso)
{
    print("Comandos disponiveis:\n");
    if (origem_iso)
        print("  ultra                   abre o Ultra: discos, formatar e instalar (janela grafica)\n");
    else
        print("  ultra                   abre o Ultra: discos (somente leitura; janela grafica)\n");
    print("  arquivos                abre o Gerenciador de Arquivos (janela grafica)\n");
    print("  config                  abre as Configuracoes (atualizar, rede e sobre)\n");
    print("  ajuda                   mostra esta lista\n");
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
        } else if (texto_igual(palavra1, "ajuda")) {
            comando_ajuda(origem_iso);
        } else {
            print("Comando desconhecido: ");
            print(palavra1);
            print("\nDigite 'ajuda' para ver os comandos.\n");
        }
    }
}
