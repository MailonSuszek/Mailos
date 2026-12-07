/* Mailos Beta v0.1 - shell de usuario em espaco de usuario (ring 3)
 * Programa SEPARADO do nucleo (arquivo proprio /usr/shell.usr).
 * Fala com o kernel SOMENTE por int 0x80. Sem libc de kernel, sem hardware.
 *
 * Comandos:
 *   discos                  lista os discos disponiveis, com nome
 *   formatar disco <nome>   formata o disco em Ultra, vazio, sem arquivos
 *   instalar                instala o sistema no disco Ultra montado,
 *                           pedindo confirmacao ("s" + Enter)
 *   rede                    mostra MAC, IP, gateway e contadores da rede
 *   arquivos                abre o Gerenciador de Arquivos (janela grafica;
 *                           navega pelas pastas com o mouse ou as setas)
 *   atualizar               lista os pacotes disponiveis e instala o escolhido
 *                           (so existe quando o sistema foi iniciado pelo disco)
 *   sobre                   mostra informacoes do sistema e a ultima atualizacao
 *   ajuda                   mostra estes comandos
 */

#include "mailos_abi.h"
#include "mailos_syscall.h"
#include "grafico_protocolo.h"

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

/* Gerenciador de Arquivos carregado em /sapp/arquivos.sapp (area reservada
 * da imagem). Roda em passos cooperativos: o shell continua funcionando. */
extern int  arquivos_iniciar(void);
extern void arquivos_bombear(void);
extern int  arquivos_abertos(void);
static int app_carregado;
#define DISCOS_MAXIMO MAILOS_MAX_DISCOS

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

static void print_numero(u32 valor)
{
    char texto[16];
    int pos = 0;
    if (!valor) {
        print("0");
        return;
    }
    while (valor && pos < (int)sizeof(texto) - 1) {
        texto[pos++] = (char)('0' + (valor % 10));
        valor /= 10;
    }
    while (pos > 0) {
        char s[2];
        s[0] = texto[--pos];
        s[1] = 0;
        print(s);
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
            if (app_carregado) {            /* mantem as janelas do app vivas */
                arquivos_bombear();
                if (!arquivos_abertos()) app_carregado = 0;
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

static void comando_discos(void)
{
    info_disco_t lista[DISCOS_MAXIMO];
    int total = syscall(SYS_LISTAR_DISCOS, (u32)lista, DISCOS_MAXIMO, 0);
    if (total <= 0) {
        print("Nenhum disco encontrado.\n");
        return;
    }
    print("Discos disponiveis:\n");
    for (int i = 0; i < total; i++) {
        print("  ");
        print(lista[i].nome);
        print("  ");
        if (lista[i].modelo[0]) {
            print(lista[i].modelo);
            print("  ");
        }
        print_numero(lista[i].setores * lista[i].tamanho_setor / (1024 * 1024));
        print(" MB  ");
        if (lista[i].montado && lista[i].instalado) print("Ultra (instalado, montado)");
        else if (lista[i].instalado) print("Ultra (instalado)");
        else if (lista[i].montado) print("Ultra (montado)");
        else if (lista[i].ultra) print("Ultra");
        else print("vazio (sem Ultra)");
        print("\n");
    }
    print("Para formatar, use: formatar disco <nome>\n");
}

static void comando_formatar(const char *nome)
{
    if (!nome[0]) {
        print("Uso: formatar disco <nome>  (veja a lista com 'discos')\n");
        return;
    }
    int r = syscall(SYS_FORMATAR_DISCO, (u32)nome, 0, 0);
    if (r == 0) {
        char montado[16];
        montado[0] = 0;
        syscall(SYS_DISCO_ULTRA_MONTADO, (u32)montado, 0, 0);
        print("Disco ");
        print(montado[0] ? montado : nome);
        print(" formatado em Ultra (vazio, sem nenhum arquivo).\n");
    } else if (r == -1) {
        print("Disco nao encontrado: ");
        print(nome);
        print("\nUse 'discos' para ver os nomes disponiveis.\n");
    } else {
        print("Erro ao formatar o disco ");
        print(nome);
        print(".\n");
    }
}

static void comando_instalar(void)
{
    char nome[16];
    nome[0] = 0;
    if (syscall(SYS_DISCO_ULTRA_MONTADO, (u32)nome, 0, 0) != 1) {
        print("Nenhum disco formatado em Ultra.\n");
        print("Use 'discos' e depois 'formatar disco <nome>' antes de instalar.\n");
        return;
    }

    print("Instalar o sistema no disco ");
    print(nome);
    print(" (Ultra)?\n");
    print("Digite s e aperte Enter para confirmar, ou Enter para cancelar: ");

    char resposta[16];
    ler_linha(resposta, sizeof(resposta), 0);
    if (!texto_igual(resposta, "s") && !texto_igual(resposta, "S")) {
        print("Instalacao cancelada.\n");
        return;
    }

    int r = syscall(SYS_INSTALAR_SISTEMA, (u32)nome, 0, 0);
    if (r == 0) {
        print("Sistema instalado no disco ");
        print(nome);
        print(".\n");
    } else if (r == -1) {
        print("O disco ");
        print(nome);
        print(" nao esta formatado em Ultra.\n");
    } else {
        print("Erro ao instalar o sistema no disco ");
        print(nome);
        print(".\n");
    }
}

/* Gerenciador de Arquivos: aplicativo de sistema (.sapp) como executavel
 * SEPARADO (/sapp/arquivos.sapp). O shell carrega o binario do meio de boot
 * na area reservada da imagem (0x40F00000; ver src/userspace/shell.ld) e
 * inicia uma instancia. O app roda em passos cooperativos (arquivos_bombear)
 * enquanto o shell continua funcionando - da para ter duas janelas abertas.
 * O shell.usr nao leva a secao .app. */
#define ARQUIVOS_ENDERECO       0x40F00000u
#define ARQUIVOS_TAMANHO_MAXIMO  0x00100000u

static int carregar_arquivos(int origem_iso)
{
    const char *caminhos[2];
    if (origem_iso) {
        caminhos[0] = "/iso/sapp/arquivos.sapp";
        caminhos[1] = "/sapp/arquivos.sapp";
    } else {
        caminhos[0] = "/sapp/arquivos.sapp";
        caminhos[1] = "/iso/sapp/arquivos.sapp";
    }
    for (int i = 0; i < 2; i++) {
        int fd = syscall(SYS_ABRIR, (u32)caminhos[i], 1, 0);
        int total = 0;
        if (fd < 0) continue;
        /* zera a area reservada antes de carregar (secao .bss do app) */
        for (u32 p = 0; p < ARQUIVOS_TAMANHO_MAXIMO; p += 4)
            *(volatile u32 *)(ARQUIVOS_ENDERECO + p) = 0;
        for (;;) {
            int lido = syscall(SYS_LER_ARQUIVO, (u32)fd,
                               ARQUIVOS_ENDERECO + (u32)total,
                               ARQUIVOS_TAMANHO_MAXIMO - (u32)total);
            if (lido <= 0) break;
            total += lido;
            if ((u32)total >= ARQUIVOS_TAMANHO_MAXIMO) break;
        }
        syscall(SYS_FECHAR, (u32)fd, 0, 0);
        if (total > 0) return 1;
    }
    return 0;
}

static void comando_arquivos(int origem_iso)
{
    /* a imagem so e (re)carregada sem nenhuma instancia viva: recarregar
     * zeraria a BSS e apagaria o estado das janelas ja abertas. */
    if (!app_carregado) {
        if (!carregar_arquivos(origem_iso)) {
            print("Aplicativo nao encontrado: /sapp/arquivos.sapp\n");
            return;
        }
        app_carregado = 1;
    }
    if (arquivos_iniciar() < 0)
        print("Nao foi possivel abrir outra janela do Gerenciador de Arquivos.\n");
}

static void imprimir_ip(u32 ip)
{
    print_numero((ip >> 24) & 0xFF); print(".");
    print_numero((ip >> 16) & 0xFF); print(".");
    print_numero((ip >> 8) & 0xFF); print(".");
    print_numero(ip & 0xFF);
}

static void imprimir_mac(const u8 *mac)
{
    static const char hex[] = "0123456789abcdef";
    int i;
    for (i = 0; i < 6; i++) {
        char s[3];
        s[0] = hex[(mac[i] >> 4) & 0xF];
        s[1] = hex[mac[i] & 0xF];
        s[2] = 0;
        if (i) print(":");
        print(s);
    }
}

static void comando_rede(void)
{
    info_rede_t info;
    if (syscall(SYS_REDE_INFO, (u32)&info, 0, 0) != 0) {
        print("Rede indisponivel.\n");
        return;
    }
    if (!info.presente) {
        print("Rede: nenhuma placa e1000 encontrada.\n");
        return;
    }
    print("Rede (e1000):\n  MAC: ");
    imprimir_mac(info.mac);
    print("\n  IP: ");
    imprimir_ip(info.ip);
    print("  Mascara: ");
    imprimir_ip(info.mascara);
    print("\n  Gateway: ");
    imprimir_ip(info.gateway);
    print("\n  DNS: ");
    if (info.dns) imprimir_ip(info.dns);
    else print("(nenhum)");
    print("\n  Pacotes RX: ");
    print_numero(info.rx_pacotes);
    print(" (");
    print_numero(info.rx_bytes);
    print(" bytes)  TX: ");
    print_numero(info.tx_pacotes);
    print(" (");
    print_numero(info.tx_bytes);
    print(" bytes)\n  Falhas de TX: ");
    print_numero(info.falhas_tx);
    print("\n  ARP/ICMP/UDP/TCP: ");
    print_numero(info.arp);
    print("/");
    print_numero(info.icmp);
    print("/");
    print_numero(info.udp);
    print("/");
    print_numero(info.tcp);
    print("\n");
}

/* Converte decimal simples; retorna -1 se nao for so digitos. */
static int analisar_numero(const char *texto)
{
    int valor = 0;
    if (!*texto) return -1;
    for (; *texto; texto++) {
        if (*texto < '0' || *texto > '9') return -1;
        valor = valor * 10 + (*texto - '0');
        if (valor > 100000) return -1;
    }
    return valor;
}

static void comando_atualizar(void)
{
    pacote_atualizacao_t pacotes[ATUALIZACOES_MAXIMO];

    print("Buscando atualizacoes no GitHub (MailonSuszek/Mailos)...\n");
    int total = syscall(SYS_GITHUB_LISTAR_ATUALIZACOES, 0, (u32)pacotes,
                        ATUALIZACOES_MAXIMO);
    if (total < 0) {
        print("Nao foi possivel buscar atualizacoes no GitHub (erro ");
        if (total < 0) { print("-"); print_numero((u32)(-total)); }
        else print_numero((u32)total);
        print(").\n");
        print("Verifique: rede/DNS, internet do host (QEMU slirp) e se existe release .auto.\n");
        return;
    }
    if (!total) {
        print("Nenhum pacote de atualizacao encontrado nos Releases do GitHub.\n");
        return;
    }

    print("Pacotes de atualizacao disponiveis (GitHub Releases):\n");
    int i;
    for (i = 0; i < total; i++) {
        print_numero((u32)(i + 1));
        print(" - ");
        print(pacotes[i].nome);
        print(" (");
        print_numero(pacotes[i].tamanho);
        print(" bytes)");
        print("\n");
    }

    char resposta[32];
    print("Qual pacote deseja instalar? (numero + Enter, ou Enter para cancelar): ");
    ler_linha(resposta, sizeof(resposta), 0);
    if (!resposta[0]) {
        print("Atualizacao cancelada.\n");
        return;
    }
    int numero = analisar_numero(resposta);
    if (numero < 1 || numero > total) {
        print("Numero invalido. Atualizacao cancelada.\n");
        return;
    }

    char nome_salvo[64];
    for (i = 0; i < 64; i++) nome_salvo[i] = 0;
    print("Baixando ");
    print(pacotes[numero - 1].nome);
    print(" ...\n");
    int rb = syscall(SYS_GITHUB_BAIXAR_ATUALIZACAO, 0,
                     (u32)pacotes[numero - 1].nome, (u32)nome_salvo);
    if (rb != 0) {
        print("Falha ao baixar o pacote (erro ");
        if (rb < 0) { print("-"); print_numero((u32)(-rb)); }
        else print_numero((u32)rb);
        print(").\n");
        return;
    }
    if (!nome_salvo[0]) {
        /* usa o nome escolhido se o kernel nao preencheu */
        int k;
        for (k = 0; pacotes[numero - 1].nome[k] && k < 63; k++)
            nome_salvo[k] = pacotes[numero - 1].nome[k];
        nome_salvo[k] = 0;
    }

    print("Instalando ");
    print(nome_salvo);
    print(" ...\n");
    int r = syscall(SYS_APLICAR_ATUALIZACAO, (u32)nome_salvo, 0, 0);
    if (r != 0) {
        print("Falha ao instalar o pacote (erro ");
        if (r < 0) { print("-"); print_numero((u32)(-r)); }
        else print_numero((u32)r);
        print(").\n");
        return;
    }
    print("Pacote instalado com sucesso.\n");
    print("Reiniciar agora? Digite s e aperte Enter para reiniciar, ou Enter para sair sem reiniciar: ");
    ler_linha(resposta, sizeof(resposta), 0);
    if (texto_igual(resposta, "s") || texto_igual(resposta, "S")) {
        print("Reiniciando...\n");
        syscall(SYS_REINICIAR, 0, 0, 0);
        return;
    }
    print("Atualizacao instalada. Reinicie manualmente quando quiser para usar a nova versao.\n");
}

static void comando_sobre(int origem_iso)
{
    info_sistema_t info;
    info.versao[0] = 0;
    info.construcao[0] = 0;
    info.ultima_atualizacao[0] = 0;
    syscall(SYS_SOBRE, (u32)&info, 0, 0);

    print("Mailos Beta - sistema operacional x86 (32 bits)\n");
    print("Sistema de arquivos: Ultra\n");
    print("Versão: ");
    print(info.versao[0] ? info.versao : "desconhecida");
    print("\nConstrução: ");
    print(info.construcao[0] ? info.construcao : "desconhecida");
    /* a ISO nunca recebe atualizacao: a linha so aparece no sistema do disco */
    if (!origem_iso) {
        print("\nÚltima atualização: ");
        if (info.ultima_atualizacao[0]) print(info.ultima_atualizacao);
        else print("nunca recebeu atualização");
    }
    print("\n");
}

static void comando_ajuda(int mostrar_atualizar)
{
    /* mostrar_atualizar == 1 quando iniciado pelo disco */
    print("Comandos disponiveis:\n");
    if (!mostrar_atualizar) {
        print("  discos                  lista os discos disponiveis, com nome\n");
        print("  formatar disco <nome>   formata o disco em Ultra (vazio, sem arquivos)\n");
        print("  instalar                instala o sistema no disco Ultra (pede confirmacao)\n");
    }
    print("  rede                    mostra MAC, IP, gateway e contadores da rede\n");
    print("  arquivos                abre o Gerenciador de Arquivos (janela grafica)\n");
    if (mostrar_atualizar)
        print("  atualizar               lista os pacotes no GitHub Releases e instala o escolhido\n");
    print("  sobre                   mostra informacoes do sistema e a ultima atualizacao\n");
    print("  ajuda                   mostra esta lista\n");
}

__attribute__((noreturn)) __attribute__((section(".text._start")))
void _start(void)
{
    char linha[256];
    char palavra1[32];
    char palavra2[32];
    char palavra3[32];
    info_sistema_t sistema;
    /* origem do boot: pela ISO o comando atualizar nem existe */
    sistema.origem = 0;
    syscall(SYS_SOBRE, (u32)&sistema, 0, 0);
    int origem_iso = sistema.origem == 1;
    for (;;) {
        ler_linha(linha, sizeof(linha), "Mailos:/> ");
        extrair_palavra(linha, 0, palavra1, sizeof(palavra1));
        extrair_palavra(linha, 1, palavra2, sizeof(palavra2));
        if (!palavra1[0]) continue;

        if (origem_iso && texto_igual(palavra1, "discos")) {
            comando_discos();
        } else if (origem_iso && texto_igual(palavra1, "formatar")) {
            extrair_palavra(linha, 1, palavra2, sizeof(palavra2));
            if (texto_igual(palavra2, "disco")) {
                extrair_palavra(linha, 2, palavra3, sizeof(palavra3));
                comando_formatar(palavra3);
            } else {
                comando_formatar(palavra2);
            }
        } else if (origem_iso && texto_igual(palavra1, "instalar")) {
            comando_instalar();
        } else if (texto_igual(palavra1, "arquivos")) {
            comando_arquivos(origem_iso);
        } else if (texto_igual(palavra1, "rede")) {
            comando_rede();
        } else if (!origem_iso && texto_igual(palavra1, "atualizar")) {
            comando_atualizar();
        } else if (texto_igual(palavra1, "sobre")) {
            comando_sobre(origem_iso);
        } else if (texto_igual(palavra1, "ajuda")) {
            comando_ajuda(!origem_iso);
        } else {
            print("Comando desconhecido: ");
            print(palavra1);
            print("\nDigite 'ajuda' para ver os comandos.\n");
        }
    }
}
