/* Mailos Beta v0.1 - interpretador de comandos interativo */
#include "shell.h"
#include "scheduler.h"
#include "entrada.h"
#include "console.h"
#include "printf.h"
#include "string.h"
#include "timer.h"
#include "relogio.h"
#include "vfs.h"
#include "pmm.h"
#include "heap.h"
#include "vmm.h"
#include "disco.h"
#include "ata.h"
#include "pci.h"
#include "mouse.h"
#include "ipc.h"
#include "sincronizacao.h"
#include "daemons.h"
#include "registro.h"
#include "energia.h"
#include "bootinfo.h"
#include "video.h"
#include "rede.h"
#include "ahci.h"
#include "nvme.h"
#include "usb.h"
#include "libc.h"
#include "syscall.h"

#define HISTORICO_MAX 16
#define LINHA_MAX 256
#define ARGUMENTOS_MAX 20

static char linha_atual[LINHA_MAX];
static u32 linha_comprimento;
static char historico[HISTORICO_MAX][LINHA_MAX];
static int historico_total;
static int historico_posicao;
static char rascunho[LINHA_MAX];
static void cmd_ajuda(int argc, char **argv);
static void cmd_listar(int argc, char **argv);
static void cmd_entrar(int argc, char **argv);
static void cmd_onde(int argc, char **argv);
static void cmd_mostrar(int argc, char **argv);
static void cmd_criar(int argc, char **argv);
static void cmd_escrever(int argc, char **argv);
static void cmd_anexar(int argc, char **argv);
static void cmd_pasta(int argc, char **argv);
static void cmd_apagar(int argc, char **argv);
static void cmd_espaco(int argc, char **argv);
static void cmd_info(int argc, char **argv);
static void cmd_tarefas(int argc, char **argv);
static void cmd_memoria(int argc, char **argv);
static void cmd_data(int argc, char **argv);
static void cmd_hora(int argc, char **argv);
static void cmd_relogio(int argc, char **argv);
static void cmd_registro(int argc, char **argv);
static void cmd_ipc(int argc, char **argv);
static void cmd_dispositivos(int argc, char **argv);
static void cmd_pci(int argc, char **argv);
static void cmd_energia(int argc, char **argv);
static void cmd_desligar(int argc, char **argv);
static void cmd_reiniciar(int argc, char **argv);
static void cmd_historico(int argc, char **argv);
static void cmd_teste(int argc, char **argv);
static void cmd_versao(int argc, char **argv);
static void cmd_sobre(int argc, char **argv);
static void cmd_limpar(int argc, char **argv);
static void cmd_eco(int argc, char **argv);
static void cmd_mouse(int argc, char **argv);
static void cmd_daemons(int argc, char **argv);
static void cmd_rede(int argc, char **argv);
static void cmd_ping(int argc, char **argv);
static void cmd_arp(int argc, char **argv);
static void cmd_tcp(int argc, char **argv);
static void cmd_udp(int argc, char **argv);
static void cmd_sata(int argc, char **argv);
static void cmd_nvme(int argc, char **argv);
static void cmd_usb(int argc, char **argv);
static void cmd_bloco(int argc, char **argv);
static void cmd_syscall(int argc, char **argv);

typedef struct {
    const char *nome;
    const char *apelido;
    void (*funcao)(int, char **);
    const char *descricao;
    const char *uso;
} comando_t;

static const comando_t comandos[] = {
    { "ajuda", "help", cmd_ajuda, "lista os comandos disponiveis", "ajuda" },
    { "listar", "ls", cmd_listar, "lista arquivos e diretorios", "listar [caminho]" },
    { "entrar", "cd", cmd_entrar, "muda o diretorio atual", "entrar <caminho>" },
    { "onde", "pwd", cmd_onde, "mostra o diretorio atual", "onde" },
    { "mostrar", "cat", cmd_mostrar, "mostra o conteudo de um arquivo", "mostrar <arquivo>" },
    { "criar", "touch", cmd_criar, "cria um arquivo vazio", "criar <arquivo>" },
    { "escrever", "write", cmd_escrever, "grava texto em um arquivo", "escrever <arquivo> <texto>" },
    { "anexar", "append", cmd_anexar, "acrescenta texto ao fim de um arquivo", "anexar <arquivo> <texto>" },
    { "pasta", "mkdir", cmd_pasta, "cria um diretorio", "pasta <nome>" },
    { "apagar", "rm", cmd_apagar, "remove arquivo ou diretorio vazio", "apagar <caminho>" },
    { "espaco", "df", cmd_espaco, "mostra o uso do disco Ultra", "espaco" },
    { "info", "stat", cmd_info, "mostra informacoes de um arquivo", "info <caminho>" },
    { "tarefas", "ps", cmd_tarefas, "lista tarefas do escalonador", "tarefas" },
    { "daemons", "deamons", cmd_daemons, "lista os daemons do sistema", "daemons" },
    { "memoria", "free", cmd_memoria, "mostra memoria fisica e heap", "memoria" },
    { "data", "date", cmd_data, "mostra a data do relogio", "data" },
    { "hora", "time", cmd_hora, "mostra a hora e o tempo ligado", "hora" },
    { "relogio", "clock", cmd_relogio, "mostra data e hora completas", "relogio" },
    { "registro", "log", cmd_registro, "mostra ou limpa o registro", "registro [limpar]" },
    { "ipc", "mensagens", cmd_ipc, "gerencia filas de mensagens", "ipc [criar|enviar|receber|teste] ..." },
    { "dispositivos", "dev", cmd_dispositivos, "lista dispositivos", "dispositivos" },
    { "pci", "barramento", cmd_pci, "lista dispositivos PCI", "pci" },
    { "energia", "acpi", cmd_energia, "mostra o estado de energia", "energia" },
    { "desligar", "shutdown", cmd_desligar, "desliga o computador", "desligar" },
    { "reiniciar", "reboot", cmd_reiniciar, "reinicia o computador", "reiniciar" },
    { "historico", "history", cmd_historico, "mostra o historico de comandos", "historico" },
    { "teste", "test", cmd_teste, "executa testes internos do sistema", "teste" },
    { "versao", "version", cmd_versao, "mostra a versao do Mailos", "versao" },
    { "sobre", "about", cmd_sobre, "informacoes sobre o sistema", "sobre" },
    { "limpar", "clear", cmd_limpar, "limpa a tela", "limpar" },
    { "eco", "echo", cmd_eco, "escreve os argumentos na tela", "eco <texto>" },
    { "mouse", "rato", cmd_mouse, "mostra a posicao do mouse", "mouse" },
    { "rede", "net", cmd_rede, "mostra o estado da interface de rede", "rede" },
    { "ping", "pingar", cmd_ping, "envia um ICMP de eco", "ping <endereco-ip>" },
    { "arp", "vizinhos", cmd_arp, "mostra o cache ARP", "arp" },
    { "tcp", "conexoes", cmd_tcp, "mostra as conexoes TCP", "tcp" },
    { "udp", "datagrama", cmd_udp, "envia um datagrama UDP", "udp <ip> <porta> <texto>" },
    { "sata", "ahci", cmd_sata, "mostra as controladoras e discos SATA", "sata" },
    { "nvme", "ssd", cmd_nvme, "mostra o controlador e disco NVMe", "nvme" },
    { "usb", "barramento-usb", cmd_usb, "mostra as controladoras USB", "usb" },
    { "bloco", "setor", cmd_bloco, "mostra um setor de um disco", "bloco [dispositivo] [lba]" },
    { "syscall", "chamadas", cmd_syscall, "testa as chamadas de sistema int 0x80", "syscall" },
    { "sair", "exit", NULL, "nao encerra o nucleo; use desligar", "sair" }
};

#define TOTAL_COMANDOS (sizeof(comandos) / sizeof(comandos[0]))

static void erro(const char *texto)
{
    console_cor(COR_ERRO);
    console_printf("erro: %s\n", texto);
    console_cor(COR_PADRAO);
}

static void imprimir_cabecalho(void)
{
    console_cor(COR_TITULO);
    console_printf("Mailos Beta v0.1 - Construcao 0.1.2026");
    console_cor(COR_PADRAO);
    console_printf("\nSistema operacional independente para x86 de 32 bits.\n");
    console_printf("Digite 'ajuda' para ver os comandos.\n\n");
}

static void imprimir_prompt(void)
{
    console_cor(COR_SUCESSO);
    console_escrever("mailos");
    console_cor(COR_TITULO);
    console_printf(":%s", vfs_diretorio_atual());
    console_cor(COR_PADRAO);
    console_escrever("> ");
}

static void adicionar_historico(const char *texto)
{
    if (!texto || !*texto) return;
    if (historico_total > 0 &&
        strcmp(historico[historico_total - 1], texto) == 0) return;
    if (historico_total >= HISTORICO_MAX) {
        for (int i = 1; i < HISTORICO_MAX; i++) strcpy(historico[i - 1], historico[i]);
        historico_total = HISTORICO_MAX - 1;
    }
    strncpy(historico[historico_total], texto, LINHA_MAX - 1);
    historico[historico_total][LINHA_MAX - 1] = 0;
    historico_total++;
    historico_posicao = historico_total;
}

static void substituir_linha(const char *nova)
{
    while (linha_comprimento > 0) {
        console_escrever_caractere('\b');
        linha_comprimento--;
    }
    strncpy(linha_atual, nova, LINHA_MAX - 1);
    linha_atual[LINHA_MAX - 1] = 0;
    linha_comprimento = (u32)strlen(linha_atual);
    console_escrever(linha_atual);
}

static void cancelar_linha(void)
{
    substituir_linha("");
}

static void executar_comando(int argc, char **argv)
{
    if (!argc) return;
    for (u32 i = 0; i < TOTAL_COMANDOS; i++) {
        if (strcmp(argv[0], comandos[i].nome) == 0 ||
            (comandos[i].apelido && strcmp(argv[0], comandos[i].apelido) == 0)) {
            if (!comandos[i].funcao) {
                console_printf("O nucleo continua ativo. Use 'desligar' ou 'reiniciar'.\n");
                return;
            }
            comandos[i].funcao(argc, argv);
            return;
        }
    }
    console_cor(COR_ALERTA);
    console_printf("comando desconhecido: %s\n", argv[0]);
    console_cor(COR_PADRAO);
    console_printf("Digite 'ajuda' para ver os comandos.\n");
}

void shell_executar_linha(const char *texto)
{
    if (!texto) return;
    char copia[LINHA_MAX];
    strncpy(copia, texto, LINHA_MAX - 1);
    copia[LINHA_MAX - 1] = 0;

    char *argv[ARGUMENTOS_MAX];
    int argc = 0;
    char *p = copia;
    while (*p && argc < ARGUMENTOS_MAX) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        argv[argc++] = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        if (*p) *p++ = 0;
    }
    executar_comando(argc, argv);
}

static void cmd_ajuda(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    console_printf("Comandos do Mailos:\n");
    for (u32 i = 0; i < TOTAL_COMANDOS; i++) {
        console_cor(COR_CIANO_CLARO);
        console_printf("  %-14s", comandos[i].nome);
        console_cor(COR_PADRAO);
        console_printf(" %s\n", comandos[i].descricao);
    }
    console_printf("\nUse 'ajuda <comando>' para ver o uso. Ex.: ajuda listar\n");
}

static void listar_callback(const char *nome, u32 tipo, u32 tamanho, void *contexto)
{
    int *total = (int *)contexto;
    (*total)++;
    console_cor(tipo == VFS_TIPO_DIR ? COR_CIANO_CLARO :
                tipo == VFS_TIPO_DISP ? COR_AMARELO : COR_PADRAO);
    console_printf("  %c %-32s", tipo == VFS_TIPO_DIR ? 'd' :
                   tipo == VFS_TIPO_DISP ? 'c' : '-', nome);
    console_cor(COR_PADRAO);
    if (tipo == VFS_TIPO_DIR) console_printf(" <diretorio>\n");
    else if (tipo == VFS_TIPO_DISP) console_printf(" <dispositivo>\n");
    else console_printf(" %u bytes\n", tamanho);
}

static void cmd_listar(int argc, char **argv)
{
    const char *caminho = argc > 1 ? argv[1] : ".";
    int total = 0;
    if (!vfs_listar(caminho, listar_callback, &total)) {
        erro("caminho nao encontrado ou nao e um diretorio");
        return;
    }
    if (!total) console_printf("  (diretorio vazio)\n");
    else console_printf("  %d entrada(s)\n", total);
}

static void cmd_entrar(int argc, char **argv)
{
    const char *caminho = argc > 1 ? argv[1] : "/";
    if (!vfs_mudar_diretorio(caminho)) erro("diretorio nao encontrado");
}

static void cmd_onde(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    console_printf("%s\n", vfs_diretorio_atual());
}

static void cmd_mostrar(int argc, char **argv)
{
    if (argc < 2) { erro("uso: mostrar <arquivo>"); return; }
    int fd = vfs_abrir(argv[1], VFS_LER);
    if (fd < 0) { erro("nao foi possivel abrir o arquivo"); return; }
    char buffer[257];
    int lido;
    int total = 0;
    while ((lido = vfs_ler(fd, buffer, 256)) > 0) {
        for (int i = 0; i < lido; i++) {
            char c = buffer[i];
            if ((u8)c < 32 && c != '\n' && c != '\t') c = '.';
            console_escrever_caractere(c);
        }
        total += lido;
    }
    vfs_fechar(fd);
    if (!total) console_printf("(arquivo vazio)\n");
}

static void juntar_argumentos(int argc, char **argv, int inicio, char *destino, u32 tamanho)
{
    destino[0] = 0;
    for (int i = inicio; i < argc; i++) {
        if (i > inicio) strncat(destino, " ", tamanho - strlen(destino) - 1);
        strncat(destino, argv[i], tamanho - strlen(destino) - 1);
    }
}

static void cmd_criar(int argc, char **argv)
{
    if (argc < 2) { erro("uso: criar <arquivo>"); return; }
    if (vfs_existe(argv[1])) { console_printf("'%s' ja existe.\n", argv[1]); return; }
    int fd = vfs_abrir(argv[1], VFS_ESCREVER | VFS_CRIAR);
    if (fd < 0) { erro("nao foi possivel criar o arquivo"); return; }
    vfs_fechar(fd);
    console_printf("arquivo '%s' criado.\n", argv[1]);
}

static void cmd_escrever(int argc, char **argv)
{
    if (argc < 3) { erro("uso: escrever <arquivo> <texto>"); return; }
    int fd = vfs_abrir(argv[1], VFS_ESCREVER | VFS_CRIAR | VFS_TRUNCAR);
    if (fd < 0) { erro("nao foi possivel abrir o arquivo para escrita"); return; }
    char texto[LINHA_MAX];
    juntar_argumentos(argc, argv, 2, texto, sizeof(texto));
    strncat(texto, "\n", sizeof(texto) - strlen(texto) - 1);
    int escrito = vfs_escrever(fd, texto, (u32)strlen(texto));
    vfs_fechar(fd);
    if (escrito < 0) erro("falha de escrita");
    else console_printf("%d bytes gravados em '%s'.\n", escrito, argv[1]);
}

static void cmd_anexar(int argc, char **argv)
{
    if (argc < 3) { erro("uso: anexar <arquivo> <texto>"); return; }
    int fd = vfs_abrir(argv[1], VFS_ESCREVER | VFS_CRIAR | VFS_ANEXAR);
    if (fd < 0) { erro("nao foi possivel abrir o arquivo"); return; }
    char texto[LINHA_MAX];
    juntar_argumentos(argc, argv, 2, texto, sizeof(texto));
    strncat(texto, "\n", sizeof(texto) - strlen(texto) - 1);
    int escrito = vfs_escrever(fd, texto, (u32)strlen(texto));
    vfs_fechar(fd);
    if (escrito < 0) erro("falha de escrita");
    else console_printf("%d bytes anexados em '%s'.\n", escrito, argv[1]);
}

static void cmd_pasta(int argc, char **argv)
{
    if (argc < 2) { erro("uso: pasta <nome>"); return; }
    if (!vfs_criar(argv[1], VFS_TIPO_DIR)) erro("nao foi possivel criar o diretorio");
    else console_printf("diretorio '%s' criado.\n", argv[1]);
}

static void cmd_apagar(int argc, char **argv)
{
    if (argc < 2) { erro("uso: apagar <caminho>"); return; }
    int r = vfs_remover(argv[1]);
    if (r == 1) console_printf("'%s' removido.\n", argv[1]);
    else if (r == -2) erro("o diretorio nao esta vazio");
    else erro("nao foi possivel remover");
}

static void cmd_espaco(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    ultra_estatisticas();
    u32 acertos, erros, sujos;
    cache_estatisticas(&acertos, &erros, &sujos);
    console_printf("Cache de blocos: %u acertos, %u leituras, %u quadros sujos\n",
                   acertos, erros, sujos);
}

static void cmd_info(int argc, char **argv)
{
    if (argc < 2) { erro("uso: info <caminho>"); return; }
    vfs_info_t info;
    if (!vfs_estat(argv[1], &info)) { erro("caminho nao encontrado"); return; }
    console_printf("nome:    %s\n", info.nome);
    console_printf("inode:   %u\n", info.inode);
    console_printf("tipo:    %s\n", info.tipo == VFS_TIPO_DIR ? "diretorio" :
                   info.tipo == VFS_TIPO_DISP ? "dispositivo" : "arquivo");
    console_printf("tamanho: %u bytes\n", info.tamanho);
    if (info.pai) console_printf("pai:     inode %u\n", info.pai);
}

static void cmd_tarefas(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    console_printf("Escalonador: %u tarefas, %u ticks, tarefa atual pid=%d\n",
                   scheduler_total_tarefas(), scheduler_ticks_totais(),
                   scheduler_pid_atual());
    console_cor(COR_CIANO_CLARO);
    console_printf("  %-6s %-22s %-12s %-8s %s\n", "pid", "nome", "estado", "ticks", "prioridade");
    console_cor(COR_PADRAO);
    for (u32 i = 0; i < scheduler_total_tarefas(); i++) {
        info_tarefa_t info;
        if (!scheduler_obter_info(i, &info)) continue;
        console_printf("  %-6u %-22s %-12s %-8u %u%s\n",
                       info.pid, info.nome, info.estado, info.ticks,
                       info.prioridade, info.ocioso ? " (ociosa)" : "");
    }
}

static void cmd_daemons(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    daemons_listar();
}

static void cmd_memoria(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    u32 total, livres, usadas;
    pmm_estatisticas(&total, &livres, &usadas);
    console_printf("Memoria fisica: %u MB no total, %u MB livres, %u MB em uso\n",
                   total * 4 / 1024, livres * 4 / 1024, usadas * 4 / 1024);
    console_printf("Heap do nucleo: %u bytes no total, %u livres, %u em uso\n",
                   heap_total(), heap_livre(), heap_usado());
    u32 paginas;
    vmm_estatisticas(&paginas);
    console_printf("Paginas virtuais mapeadas: %u (%u MB)\n",
                   paginas, paginas * 4 / 1024);
}

static void cmd_data(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    data_hora_t agora;
    relogio_ler(&agora);
    char data[16];
    relogio_formatar_data(data, sizeof(data));
    console_printf("%s, %s\n", relogio_dia_semana(agora.dia_semana), data);
}

static void cmd_hora(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    char hora[16];
    relogio_formatar_hora(hora, sizeof(hora));
    console_printf("Hora local: %s\n", hora);
    console_printf("Tempo ligado: %u segundos (%u ticks de timer)\n",
                   timer_segundos(), timer_ticks());
}

static void cmd_relogio(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    data_hora_t agora;
    relogio_ler(&agora);
    char texto[32];
    relogio_formatar(texto, sizeof(texto));
    console_printf("%s, %s\n", relogio_dia_semana(agora.dia_semana), texto);
}

static void cmd_registro(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "limpar") == 0) {
        registro_limpar();
        console_printf("registro limpo.\n");
        return;
    }
    u32 quantidade = 12;
    if (argc > 1) strpara_numero(argv[1], &quantidade, 10);
    registro_recentes(quantidade);
}

static void cmd_ipc(int argc, char **argv)
{
    if (argc == 1 || strcmp(argv[1], "listar") == 0) {
        ipc_listar();
        return;
    }
    if (strcmp(argv[1], "criar") == 0) {
        int id = ipc_criar_fila(argc > 2 ? argv[2] : "shell");
        if (id < 0) erro("nao foi possivel criar a fila");
        else console_printf("fila %d criada.\n", id);
        return;
    }
    if (strcmp(argv[1], "enviar") == 0 && argc >= 4) {
        u32 id;
        if (!strpara_numero(argv[2], &id, 10) || id >= IPC_MAX_FILAS) { erro("fila invalida"); return; }
        char texto[IPC_TAMANHO_DADOS];
        juntar_argumentos(argc, argv, 3, texto, sizeof(texto));
        int r = ipc_enviar((int)id, 1, texto, (u32)strlen(texto) + 1, 0);
        if (r == 0) console_printf("mensagem enviada para a fila %u.\n", id);
        else erro("fila cheia ou inexistente");
        return;
    }
    if (strcmp(argv[1], "receber") == 0 && argc >= 3) {
        u32 id;
        if (!strpara_numero(argv[2], &id, 10) || id >= IPC_MAX_FILAS) { erro("fila invalida"); return; }
        mensagem_ipc_t msg;
        int r = ipc_receber((int)id, &msg, 0);
        if (r == 0) console_printf("de pid %u, tipo %u: %s\n", msg.remetente, msg.tipo, (char *)msg.dados);
        else erro("nenhuma mensagem disponivel");
        return;
    }
    if (strcmp(argv[1], "teste") == 0) {
        int id = ipc_criar_fila("teste-shell");
        if (id < 0) { erro("falha ao criar fila"); return; }
        ipc_enviar(id, 77, "ola do shell", 13, 0);
        mensagem_ipc_t msg;
        if (ipc_receber(id, &msg, 0) == 0) {
            console_printf("IPC ok: tipo=%u dados=%s\n", msg.tipo, (char *)msg.dados);
        } else erro("falha no IPC");
        ipc_fechar_fila(id);
        return;
    }
    console_printf("uso: ipc [listar|criar <nome>|enviar <fila> <texto>|receber <fila>|teste]\n");
}

static void cmd_dispositivos(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    disco_listar();
    console_printf("Controladora ATA: %s\n", ata_presente() ? "presente" : "ausente");
    console_printf("Mouse PS/2: %s, posicao (%d,%d), botoes=0x%x\n",
                   mouse_presente() ? "presente" : "ausente",
                   mouse_x(), mouse_y(), mouse_botoes());
    console_printf("Dispositivos PCI: %u\n", pci_total());
    console_printf("SATA AHCI: %s; NVMe: %s; USB: %u controladora(s)\n",
                   ahci_presente() ? "presente" : "ausente",
                   nvme_presente() ? "presente" : "ausente",
                   usb_controladoras());
    console_printf("Rede e1000: %s%s%s\n",
                   rede_presente() ? "presente " : "ausente",
                   rede_presente() ? rede_mac_texto() : "",
                   rede_presente() ? " " : "");
    if (rede_presente()) console_printf("  IP %s\n", rede_ip_texto());
    console_printf("Video: %s %ux%u\n",
                   video_ativo() ? "framebuffer" : "texto VGA",
                   video_largura(), video_altura());
}

static void cmd_pci(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    pci_listar();
}

static void cmd_energia(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    energia_listar();
    console_printf("Daemons executaram %u ciclos.\n", daemon_ticks_executados());
}

static void cmd_desligar(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    energia_desligar();
}

static void cmd_reiniciar(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    energia_reiniciar();
}

static void cmd_historico(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    for (int i = 0; i < historico_total; i++) {
        console_printf("  %2d  %s\n", i + 1, historico[i]);
    }
}

int comparar_inteiros(const void *a, const void *b)
{
    int x = *(const int *)a;
    int y = *(const int *)b;
    return (x > y) - (x < y);
}

static int testar_syscalls(void)
{
    int ok = 1;
    if (syscall_chamar(SYS_OBTER_PID, 0, 0, 0) <= 0) ok = 0;
    if (syscall_chamar(SYS_OBTER_TEMPO, 0, 0, 0) < 0) ok = 0;

    char caminho[] = "/chamada-teste.txt";
    const char *texto = "texto gravado via int 0x80";
    u32 tamanho = (u32)strlen(texto);
    int fd = syscall_chamar(SYS_ABRIR, (u32)caminho,
                            VFS_ESCREVER | VFS_CRIAR | VFS_TRUNCAR, 0);
    if (fd < 0) return 0;
    if (syscall_chamar(SYS_ESCREVER_ARQUIVO, (u32)fd, (u32)texto, tamanho) != (int)tamanho)
        ok = 0;
    syscall_chamar(SYS_FECHAR, (u32)fd, 0, 0);

    fd = syscall_chamar(SYS_ABRIR, (u32)caminho, VFS_LER, 0);
    if (fd < 0) {
        ok = 0;
    } else {
        char buffer[64];
        int lido = syscall_chamar(SYS_LER_ARQUIVO, (u32)fd, (u32)buffer,
                                  sizeof(buffer) - 1);
        if (lido <= 0) {
            ok = 0;
        } else {
            buffer[lido] = 0;
            if (strcmp(buffer, texto) != 0) ok = 0;
        }
        syscall_chamar(SYS_FECHAR, (u32)fd, 0, 0);
    }
    syscall_chamar(SYS_REMOVER_ARQUIVO, (u32)caminho, 0, 0);

    u8 *bloco = (u8 *)syscall_chamar(SYS_ALOCAR, 64, 0, 0);
    if (!bloco) {
        ok = 0;
    } else {
        memset(bloco, 0x5A, 64);
        if (bloco[0] != 0x5A || bloco[63] != 0x5A) ok = 0;
        syscall_chamar(SYS_LIBERAR, (u32)bloco, 0, 0);
    }
    return ok;
}

static void cmd_syscall(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    console_printf("Chamadas de sistema via int 0x80:\n");
    console_printf("  pid atual: %d\n",
                   syscall_chamar(SYS_OBTER_PID, 0, 0, 0));
    console_printf("  tempo ligado: %d s\n",
                   syscall_chamar(SYS_OBTER_TEMPO, 0, 0, 0));
    console_printf("  memoria livre: %d KB\n",
                   syscall_chamar(SYS_MEMORIA, 0, 0, 0) / 1024);
    char hora[32];
    hora[0] = 0;
    syscall_chamar(SYS_HORA_TEXTO, (u32)hora, sizeof(hora), 0);
    console_printf("  hora formatada: %s\n", hora);
    console_printf("  arquivos e heap: %s\n",
                   testar_syscalls() ? "ok" : "falha");
    syscall_chamar(SYS_ESCREVER,
                   (u32)"  escrita via chamada de sistema: ok\n", 0, 0);
}

static void cmd_teste(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    console_printf("Executando testes internos...\n");

    mutex_t m;
    mutex_iniciar(&m, "teste");
    mutex_travar(&m);
    int ok_mutex = m.bloqueado && mutex_tentar(&m) == 0;
    mutex_destravar(&m);
    console_printf("  mutex: %s\n", ok_mutex ? "ok" : "falha");

    semaforo_t s;
    semaforo_iniciar(&s, "teste", 1);
    semaforo_esperar(&s);
    int ok_semaforo = (s.valor == 0) && semaforo_tentar(&s) == 0;
    semaforo_postar(&s);
    console_printf("  semaforo: %s\n", ok_semaforo ? "ok" : "falha");

    u32 antes = timer_ticks();
    scheduler_dormir(20);
    u32 depois = timer_ticks();
    console_printf("  dormir: %s (%u ticks)\n",
                   (depois - antes) >= 15 ? "ok" : "falha", depois - antes);

    int id = ipc_criar_fila("teste-interno");
    int ok_ipc = 0;
    if (id >= 0) {
        ipc_enviar(id, 1, "teste", 6, 0);
        mensagem_ipc_t msg;
        if (ipc_receber(id, &msg, 0) == 0 && strcmp((char *)msg.dados, "teste") == 0) ok_ipc = 1;
        ipc_fechar_fila(id);
    }
    console_printf("  ipc: %s\n", ok_ipc ? "ok" : "falha");

    int ok_vfs = 0;
    int fd = vfs_abrir("/teste-interno.txt", VFS_ESCREVER | VFS_CRIAR | VFS_TRUNCAR);
    if (fd >= 0) {
        const char *texto = "escrita de teste";
        vfs_escrever(fd, texto, (u32)strlen(texto));
        vfs_fechar(fd);
        fd = vfs_abrir("/teste-interno.txt", VFS_LER);
        if (fd >= 0) {
            char buffer[32];
            int lido = vfs_ler(fd, buffer, sizeof(buffer) - 1);
            if (lido > 0) {
                buffer[lido] = 0;
                ok_vfs = strcmp(buffer, texto) == 0;
            }
            vfs_fechar(fd);
        }
        vfs_remover("/teste-interno.txt");
    }
    console_printf("  ultra/vfs: %s\n", ok_vfs ? "ok" : "falha");

    int *vetor = (int *)malloc(8 * sizeof(int));
    int ok_libc = 0;
    if (vetor) {
        vetor[0] = 7; vetor[1] = 2; vetor[2] = 9; vetor[3] = 1;
        vetor[4] = 5; vetor[5] = 3; vetor[6] = 8; vetor[7] = 4;
        extern int comparar_inteiros(const void *, const void *);
        qsort(vetor, 8, sizeof(int), comparar_inteiros);
        ok_libc = atoi("-42") == -42 && vetor[0] == 1 && vetor[7] == 9;
        free(vetor);
    }
    console_printf("  libc: %s\n", ok_libc ? "ok" : "falha");
    console_printf("  syscalls: %s\n", testar_syscalls() ? "ok" : "falha");
    console_printf("Testes concluidos.\n");
}

static void cmd_versao(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    console_printf("Mailos Beta v0.1 - Construcao 0.1.2026\n");
    console_printf("Compilado em %s %s\n", __DATE__, __TIME__);
    console_printf("Arquitetura x86 32 bits, nucleo monolito.\n");
}

static void cmd_sobre(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    console_printf("Mailos e um sistema operacional experimental criado do zero.\n");
    console_printf("Bootloader proprio, GDT/IDT, paginacao, escalonador preemptivo,\n");
    console_printf("mutexes, semaforos, IPC, VFS, UltraFS, ATA, rede e console grafico.\n");
    console_printf("Todos os textos e nomes internos estao em portugues.\n");
}

static void cmd_limpar(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    console_limpar();
    console_cor(COR_TITULO);
    console_printf("Mailos Beta v0.1 - Construcao 0.1.2026");
    console_cor(COR_PADRAO);
    console_printf("\n");
}

static void cmd_eco(int argc, char **argv)
{
    char texto[LINHA_MAX];
    juntar_argumentos(argc, argv, 1, texto, sizeof(texto));
    console_printf("%s\n", texto);
}

static void cmd_mouse(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    console_printf("Mouse: %s em (%d, %d), botoes=0x%x\n",
                   mouse_presente() ? "presente" : "ausente",
                   mouse_x(), mouse_y(), mouse_botoes());
}

static void cmd_rede(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    rede_listar();
    if (!rede_presente()) return;
    u32 gateway = rede_gateway();
    u32 mascara = rede_mascara();
    u32 ip = rede_ip();
    u32 rede = ip & mascara;
    console_printf("  rede local: %u.%u.%u.%u\n",
                   (rede >> 24) & 0xFF, (rede >> 16) & 0xFF,
                   (rede >> 8) & 0xFF, rede & 0xFF);
    console_printf("  gateway: use 'ping %u.%u.%u.%u' para testar\n",
                   (gateway >> 24) & 0xFF, (gateway >> 16) & 0xFF,
                   (gateway >> 8) & 0xFF, gateway & 0xFF);
}

static void cmd_ping(int argc, char **argv)
{
    if (argc < 2) { erro("uso: ping <endereco-ip>"); return; }
    u32 destino = texto_para_ip(argv[1]);
    if (!destino) { erro("endereco IP invalido"); return; }
    if (!rede_presente()) { erro("interface de rede indisponivel"); return; }
    console_printf("Ping para %s...\n", argv[1]);
    u32 milissegundos = 0;
    if (rede_ping(destino, &milissegundos)) {
        console_cor(COR_SUCESSO);
        console_printf("resposta de %s: tempo=%u ms\n", argv[1], milissegundos);
        console_cor(COR_PADRAO);
    } else {
        erro("sem resposta (tempo esgotado)");
    }
}

static void cmd_arp(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    rede_listar_arp();
}

static void cmd_tcp(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    rede_listar_tcp();
}

static void cmd_udp(int argc, char **argv)
{
    if (argc < 4) { erro("uso: udp <ip> <porta> <texto>"); return; }
    u32 destino = texto_para_ip(argv[1]);
    if (!destino) { erro("endereco IP invalido"); return; }
    u32 porta;
    if (!strpara_numero(argv[2], &porta, 10) || porta > 65535) {
        erro("porta invalida");
        return;
    }
    char texto[256];
    juntar_argumentos(argc, argv, 3, texto, sizeof(texto));
    if (rede_enviar_udp(destino, (u16)porta, texto, (u32)strlen(texto) + 1)) {
        console_printf("datagrama UDP enviado para %s:%u (%u bytes).\n",
                       argv[1], porta, (u32)strlen(texto) + 1);
    } else {
        erro("falha ao enviar (ARP pendente ou rede indisponivel)");
    }
}

static void cmd_sata(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    ahci_listar();
}

static void cmd_nvme(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    nvme_listar();
}

static void cmd_usb(int argc, char **argv)
{
    VAZIO(argc); VAZIO(argv);
    usb_listar();
}

static void cmd_bloco(int argc, char **argv)
{
    dispositivo_bloco_t *d = NULL;
    u32 lba = 0;
    if (argc > 1) d = disco_por_nome(argv[1]);
    if (!d && argc > 1) {
        /* permite omitir o nome e informar apenas o LBA */
        u32 possivel;
        if (strpara_numero(argv[1], &possivel, 10)) {
            lba = possivel;
            d = disco_principal();
        }
    }
    if (!d) d = disco_principal();
    if (!d) { erro("nenhum disco de bloco disponivel"); return; }
    if (argc > 2) {
        if (!strpara_numero(argv[2], &lba, 10)) { erro("LBA invalido"); return; }
    }
    if (lba >= d->setores) { erro("LBA fora do disco"); return; }
    u8 buffer[512];
    if (!disco_ler(d, lba, 1, buffer)) { erro("falha de leitura do setor"); return; }
    console_printf("Disco %s, setor %u (%u bytes):\n", d->nome, lba, d->tamanho_setor);
    for (u32 linha = 0; linha < 4; linha++) {
        console_printf("  %04x:", linha * 16);
        for (u32 i = 0; i < 16; i++) console_printf(" %02x", buffer[linha * 16 + i]);
        console_printf("  ");
        for (u32 i = 0; i < 16; i++) {
            u8 c = buffer[linha * 16 + i];
            console_escrever_caractere((c >= 32 && c < 127) ? (char)c : '.');
        }
        console_printf("\n");
    }
}

static void shell_preparar_arquivos(void)
{
    if (!vfs_existe("/sistema")) vfs_criar("/sistema", VFS_TIPO_DIR);
    if (!vfs_existe("/documentos")) vfs_criar("/documentos", VFS_TIPO_DIR);
    if (!vfs_existe("/exemplos")) vfs_criar("/exemplos", VFS_TIPO_DIR);
    if (!vfs_existe("/documentos/notas.txt")) {
        int fd = vfs_abrir("/documentos/notas.txt", VFS_ESCREVER | VFS_CRIAR);
        if (fd >= 0) {
            const char *texto =
                "Este disco foi formatado automaticamente pelo UltraFS.\n"
                "Use 'escrever', 'anexar', 'pasta' e 'apagar' para manipular arquivos.\n";
            vfs_escrever(fd, texto, (u32)strlen(texto));
            vfs_fechar(fd);
        }
    }
}

static void shell_tarefa(void *argumento)
{
    VAZIO(argumento);
    linha_comprimento = 0;
    linha_atual[0] = 0;
    historico_total = 0;
    historico_posicao = 0;

    registro_espelhar(0);
    imprimir_cabecalho();
    imprimir_prompt();

    for (;;) {
        int c = entrada_ler();
        if (c < 0) {
            scheduler_dormir(1);
            continue;
        }
        if (c == '\r') c = '\n';

        if (c == '\n') {
            console_escrever_caractere('\n');
            linha_atual[linha_comprimento] = 0;
            if (linha_comprimento) {
                adicionar_historico(linha_atual);
                shell_executar_linha(linha_atual);
            }
            linha_comprimento = 0;
            linha_atual[0] = 0;
            historico_posicao = historico_total;
            imprimir_prompt();
            continue;
        }
        if (c == '\b' || c == TECLA_DEL) {
            if (linha_comprimento > 0) {
                linha_comprimento--;
                linha_atual[linha_comprimento] = 0;
                console_escrever_caractere('\b');
            }
            continue;
        }
        if (c == 3) { /* Ctrl+C */
            cancelar_linha();
            console_printf("^C\n");
            linha_comprimento = 0;
            linha_atual[0] = 0;
            imprimir_prompt();
            continue;
        }
        if (c == 12) { /* Ctrl+L */
            console_limpar();
            imprimir_cabecalho();
            imprimir_prompt();
            console_escrever(linha_atual);
            continue;
        }
        if (c == 21) { /* Ctrl+U */
            cancelar_linha();
            continue;
        }
        if (c == TECLA_ACIMA) {
            if (historico_total == 0) continue;
            if (historico_posicao == historico_total) {
                strncpy(rascunho, linha_atual, LINHA_MAX - 1);
                rascunho[LINHA_MAX - 1] = 0;
            }
            if (historico_posicao > 0) {
                historico_posicao--;
                substituir_linha(historico[historico_posicao]);
            }
            continue;
        }
        if (c == TECLA_ABAIXO) {
            if (historico_posicao < historico_total) {
                historico_posicao++;
                if (historico_posicao == historico_total) substituir_linha(rascunho);
                else substituir_linha(historico[historico_posicao]);
            }
            continue;
        }
        if (c == TECLA_ESQ || c == TECLA_DIR || c == TECLA_HOME || c == TECLA_FIM) {
            continue; /* edicao no meio da linha sera adicionada futuramente */
        }
        if (c == '\t') {
            for (int i = 0; i < 4 && linha_comprimento < LINHA_MAX - 1; i++) {
                linha_atual[linha_comprimento++] = ' ';
                console_escrever_caractere(' ');
            }
            continue;
        }
        if (c >= 32 && c <= 255 && linha_comprimento < LINHA_MAX - 1) {
            linha_atual[linha_comprimento++] = (char)c;
            linha_atual[linha_comprimento] = 0;
            console_escrever_caractere((char)c);
        }
    }
}

void shell_iniciar(void)
{
    shell_preparar_arquivos();
    tarefa_criar("shell", shell_tarefa, NULL);
}
