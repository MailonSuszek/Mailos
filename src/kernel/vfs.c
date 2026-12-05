/* Mailos Beta v0.1 - VFS sobre o UltraFS, com dispositivos sinteticos em /dev */
#include "vfs.h"
#include "disco.h"
#include "ata.h"
#include "ultra.h"
#include "ahci.h"
#include "nvme.h"
#include "string.h"
#include "console.h"
#include "printf.h"
#include "io.h"
#include "relogio.h"
#include "entrada.h"
#include "serial.h"
#include "timer.h"
#include "pmm.h"
#include "heap.h"

#define VFS_INODE_DEV 0xFFFFFFFEu

enum {
    DISPOSITIVO_NENHUM = 0,
    DISPOSITIVO_CONSOLE,
    DISPOSITIVO_SERIAL,
    DISPOSITIVO_NULO,
    DISPOSITIVO_ZERO,
    DISPOSITIVO_RELOGIO,
    DISPOSITIVO_ALEATORIO,
    DISPOSITIVO_TEMPO,
    DISPOSITIVO_MEMORIA
};

typedef struct {
    int usado;
    u32 inode;
    u32 tipo;
    u32 posicao;
    u32 flags;
    int dispositivo;
    char caminho[VFS_MAX_CAMINHO];
} arquivo_vfs_t;

static dispositivo_bloco_t *disco_montado_global;
static arquivo_vfs_t arquivos[VFS_MAX_ABERTOS];
static char diretorio_atual[VFS_MAX_CAMINHO] = "/";
static int vfs_pronto;
static u32 semente_aleatoria = 0x4D41494Cu;

static const struct {
    const char *nome;
    int codigo;
    const char *descricao;
} dispositivos[] = {
    { "console",  DISPOSITIVO_CONSOLE,   "terminal do sistema" },
    { "serial",   DISPOSITIVO_SERIAL,    "porta serial COM1" },
    { "nulo",     DISPOSITIVO_NULO,      "dispositivo nulo" },
    { "zero",     DISPOSITIVO_ZERO,      "fonte de zeros" },
    { "relogio",  DISPOSITIVO_RELOGIO,   "relogio de tempo real" },
    { "aleatorio",DISPOSITIVO_ALEATORIO, "gerador pseudoaleatorio" },
    { "tempo",    DISPOSITIVO_TEMPO,     "tempo ligado" },
    { "memoria",  DISPOSITIVO_MEMORIA,   "estatisticas de memoria" }
};

#define TOTAL_DISPOSITIVOS (sizeof(dispositivos) / sizeof(dispositivos[0]))

int vfs_iniciar(void)
{
    disco_iniciar();
    cache_iniciar();
    ata_iniciar();
    ahci_iniciar();
    nvme_iniciar();

    dispositivo_bloco_t *disco = disco_principal();
    if (!disco) {
        disco_montado_global = NULL;
        vfs_pronto = 0;
        return 0;
    }
    /* Monta apenas se ja existir UltraFS; disco vazio nao e formatado no boot. */
    if (!ultra_iniciar(disco)) {
        disco_montado_global = NULL;
        vfs_pronto = 0;
        return 0;
    }
    disco_montado_global = disco;
    memset(arquivos, 0, sizeof(arquivos));
    strcpy(diretorio_atual, "/");
    vfs_pronto = 1;
    return 1;
}

int vfs_pronto_para_uso(void) { return vfs_pronto; }

void vfs_caminho_absoluto(const char *caminho, char *saida, u32 tamanho)
{
    if (!saida || !tamanho) return;
    saida[0] = 0;
    if (!caminho || !*caminho) {
        strncpy(saida, diretorio_atual, tamanho - 1);
        saida[tamanho - 1] = 0;
        return;
    }

    char bruto[VFS_MAX_CAMINHO * 2];
    bruto[0] = 0;
    if (caminho[0] != '/') {
        strncpy(bruto, diretorio_atual, sizeof(bruto) - 2);
        bruto[sizeof(bruto) - 2] = 0;
        strcat(bruto, "/");
    }
    strncat(bruto, caminho, sizeof(bruto) - strlen(bruto) - 1);

    u32 pos = 0;
    saida[pos++] = '/';
    saida[pos] = 0;
    const char *p = bruto;
    while (*p) {
        while (*p == '/') p++;
        const char *inicio = p;
        while (*p && *p != '/') p++;
        u32 comprimento = (u32)(p - inicio);
        if (!comprimento) continue;
        if (comprimento == 1 && inicio[0] == '.') continue;
        if (comprimento == 2 && inicio[0] == '.' && inicio[1] == '.') {
            if (pos > 1) {
                pos--;
                while (pos > 0 && saida[pos] != '/') pos--;
                if (pos == 0) pos = 1;
                saida[pos] = 0;
            }
            continue;
        }
        if (pos > 1 && saida[pos - 1] != '/') {
            if (pos + 1 < tamanho) saida[pos++] = '/';
        }
        for (u32 i = 0; i < comprimento && pos + 1 < tamanho; i++) {
            saida[pos++] = inicio[i];
        }
        saida[pos] = 0;
    }
    if (pos > 1 && saida[pos - 1] == '/') saida[pos - 1] = 0;
}

/* Retorna o codigo do dispositivo para /dev/... ou -1. */
static int dispositivo_por_caminho(const char *absoluto)
{
    if (strncmp(absoluto, "/dev/", 5) != 0) return -1;
    const char *nome = absoluto + 5;
    if (strchr(nome, '/')) return -1;
    for (u32 i = 0; i < TOTAL_DISPOSITIVOS; i++) {
        if (strcmp(nome, dispositivos[i].nome) == 0) return dispositivos[i].codigo;
    }
    return -1;
}

static int resolver(const char *absoluto, u32 *inode, u32 *tipo)
{
    if (strcmp(absoluto, "/") == 0) {
        if (inode) *inode = ultra_raiz();
        if (tipo) *tipo = VFS_TIPO_DIR;
        return 1;
    }
    if (strcmp(absoluto, "/dev") == 0) {
        if (inode) *inode = VFS_INODE_DEV;
        if (tipo) *tipo = VFS_TIPO_DIR;
        return 1;
    }
    int disp = dispositivo_por_caminho(absoluto);
    if (disp >= 0) {
        if (inode) *inode = VFS_INODE_DEV;
        if (tipo) *tipo = VFS_TIPO_DISP;
        return 1;
    }
    if (!vfs_pronto) return 0;

    u32 atual = ultra_raiz();
    const char *p = absoluto;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        char componente[64];
        u32 n = 0;
        while (*p && *p != '/' && n + 1 < sizeof(componente)) componente[n++] = *p++;
        componente[n] = 0;
        while (*p && *p != '/') p++;

        inode_ultra_t info;
        if (!ultra_ler_inode(atual, &info) || info.tipo != VFS_TIPO_DIR) return 0;
        u32 proximo;
        if (!ultra_encontrar(atual, componente, &proximo)) return 0;
        atual = proximo;
    }
    inode_ultra_t info;
    if (!ultra_ler_inode(atual, &info)) return 0;
    if (inode) *inode = atual;
    if (tipo) *tipo = info.tipo;
    return 1;
}

static int separar_pai(const char *absoluto, char *pai, char *nome)
{
    if (!absoluto || strcmp(absoluto, "/") == 0) return 0;
    const char *ultima = strrchr(absoluto, '/');
    if (!ultima) return 0;
    u32 tamanho_pai = (u32)(ultima - absoluto);
    if (tamanho_pai == 0) {
        strcpy(pai, "/");
    } else {
        if (tamanho_pai >= VFS_MAX_CAMINHO) return 0;
        memcpy(pai, absoluto, tamanho_pai);
        pai[tamanho_pai] = 0;
    }
    strncpy(nome, ultima + 1, 63);
    nome[63] = 0;
    return nome[0] != 0;
}

int vfs_abrir(const char *caminho, u32 flags)
{
    if (!vfs_pronto || !caminho) return -1;
    char absoluto[VFS_MAX_CAMINHO];
    vfs_caminho_absoluto(caminho, absoluto, sizeof(absoluto));

    int disp = dispositivo_por_caminho(absoluto);
    u32 inode = 0, tipo = 0;
    if (disp < 0) {
        if (!resolver(absoluto, &inode, &tipo)) {
            if (!(flags & VFS_CRIAR)) return -1;
            if (!vfs_criar(absoluto, VFS_TIPO_ARQUIVO)) return -1;
            if (!resolver(absoluto, &inode, &tipo)) return -1;
        }
        if (tipo == VFS_TIPO_DIR) return -1;
        if ((flags & VFS_TRUNCAR) && (flags & VFS_ESCREVER)) {
            ultra_truncar(inode);
        }
    }

    u32 flags_cpu = desabilitar_interrupcoes();
    for (int i = 0; i < VFS_MAX_ABERTOS; i++) {
        if (arquivos[i].usado) continue;
        arquivos[i].usado = 1;
        arquivos[i].inode = inode;
        arquivos[i].tipo = disp >= 0 ? VFS_TIPO_DISP : tipo;
        arquivos[i].posicao = 0;
        arquivos[i].flags = flags;
        arquivos[i].dispositivo = disp >= 0 ? disp : DISPOSITIVO_NENHUM;
        strncpy(arquivos[i].caminho, absoluto, VFS_MAX_CAMINHO - 1);
        arquivos[i].caminho[VFS_MAX_CAMINHO - 1] = 0;
        restaurar_flags(flags_cpu);
        return i;
    }
    restaurar_flags(flags_cpu);
    return -1;
}

int vfs_fechar(int descritor)
{
    if (descritor < 0 || descritor >= VFS_MAX_ABERTOS) return 0;
    u32 flags = desabilitar_interrupcoes();
    int ok = arquivos[descritor].usado;
    arquivos[descritor].usado = 0;
    restaurar_flags(flags);
    return ok;
}

static u32 proximo_aleatorio(void)
{
    semente_aleatoria ^= semente_aleatoria << 13;
    semente_aleatoria ^= semente_aleatoria >> 17;
    semente_aleatoria ^= semente_aleatoria << 5;
    return semente_aleatoria;
}

static int ler_dispositivo(arquivo_vfs_t *a, void *destino, u32 tamanho)
{
    if (!tamanho) return 0;
    u8 *saida = (u8 *)destino;
    switch (a->dispositivo) {
        case DISPOSITIVO_CONSOLE: {
            int c = entrada_ler();
            if (c < 0) return 0;
            saida[0] = (u8)c;
            a->posicao++;
            return 1;
        }
        case DISPOSITIVO_SERIAL: {
            if (!serial_recebeu()) return 0;
            saida[0] = (u8)serial_ler();
            return 1;
        }
        case DISPOSITIVO_NULO:
            return 0;
        case DISPOSITIVO_ZERO:
            memset(destino, 0, tamanho);
            return (int)tamanho;
        case DISPOSITIVO_ALEATORIO: {
            for (u32 i = 0; i < tamanho; i++) saida[i] = (u8)proximo_aleatorio();
            return (int)tamanho;
        }
        case DISPOSITIVO_RELOGIO: {
            char texto[32];
            relogio_formatar(texto, sizeof(texto));
            strcat(texto, "\n");
            u32 comprimento = (u32)strlen(texto);
            if (a->posicao >= comprimento) return 0;
            u32 restante = comprimento - a->posicao;
            if (restante > tamanho) restante = tamanho;
            memcpy(destino, texto + a->posicao, restante);
            a->posicao += restante;
            return (int)restante;
        }
        case DISPOSITIVO_TEMPO: {
            char texto[48];
            u32 segundos = timer_segundos();
            strcpy(texto, "ligado ha ");
            char numero[16];
            numero_para_str(segundos, numero, 10, 0, 0);
            strcat(texto, numero);
            strcat(texto, " segundos\n");
            u32 comprimento = (u32)strlen(texto);
            if (a->posicao >= comprimento) return 0;
            u32 restante = comprimento - a->posicao;
            if (restante > tamanho) restante = tamanho;
            memcpy(destino, texto + a->posicao, restante);
            a->posicao += restante;
            return (int)restante;
        }
        case DISPOSITIVO_MEMORIA: {
            char texto[160];
            u32 total, livres, usadas;
            pmm_estatisticas(&total, &livres, &usadas);
            strcpy(texto, "memoria fisica: ");
            char numero[16];
            numero_para_str(livres * 4 / 1024, numero, 10, 0, 0);
            strcat(texto, numero);
            strcat(texto, " MB livres de ");
            numero_para_str(total * 4 / 1024, numero, 10, 0, 0);
            strcat(texto, numero);
            strcat(texto, " MB\n");
            u32 comprimento = (u32)strlen(texto);
            if (a->posicao >= comprimento) return 0;
            u32 restante = comprimento - a->posicao;
            if (restante > tamanho) restante = tamanho;
            memcpy(destino, texto + a->posicao, restante);
            a->posicao += restante;
            return (int)restante;
        }
        default:
            return 0;
    }
}

int vfs_ler(int descritor, void *destino, u32 tamanho)
{
    if (descritor < 0 || descritor >= VFS_MAX_ABERTOS || !destino) return -1;
    arquivo_vfs_t *a = &arquivos[descritor];
    if (!a->usado) return -1;
    if (a->tipo == VFS_TIPO_DISP) return ler_dispositivo(a, destino, tamanho);
    int lido = ultra_ler(a->inode, a->posicao, destino, tamanho);
    if (lido > 0) a->posicao += (u32)lido;
    return lido;
}

static int escrever_dispositivo(arquivo_vfs_t *a, const void *origem, u32 tamanho)
{
    const char *texto = (const char *)origem;
    switch (a->dispositivo) {
        case DISPOSITIVO_CONSOLE:
            for (u32 i = 0; i < tamanho; i++) console_escrever_caractere(texto[i]);
            return (int)tamanho;
        case DISPOSITIVO_SERIAL:
            for (u32 i = 0; i < tamanho; i++) serial_escrever_caractere(texto[i]);
            return (int)tamanho;
        case DISPOSITIVO_NULO:
        case DISPOSITIVO_ZERO:
        case DISPOSITIVO_ALEATORIO:
            return (int)tamanho;
        default:
            return -1;
    }
}

int vfs_escrever(int descritor, const void *origem, u32 tamanho)
{
    if (descritor < 0 || descritor >= VFS_MAX_ABERTOS || !origem) return -1;
    arquivo_vfs_t *a = &arquivos[descritor];
    if (!a->usado) return -1;
    if (!(a->flags & VFS_ESCREVER)) return -1;
    if (a->tipo == VFS_TIPO_DISP) return escrever_dispositivo(a, origem, tamanho);

    if (a->flags & VFS_ANEXAR) {
        inode_ultra_t info;
        if (ultra_ler_inode(a->inode, &info)) a->posicao = info.tamanho;
    }
    int escrito = ultra_escrever(a->inode, a->posicao, origem, tamanho);
    if (escrito > 0) a->posicao += (u32)escrito;
    return escrito;
}


int vfs_criar(const char *caminho, u32 tipo)
{
    if (!vfs_pronto || !caminho) return 0;
    char absoluto[VFS_MAX_CAMINHO];
    vfs_caminho_absoluto(caminho, absoluto, sizeof(absoluto));
    if (strcmp(absoluto, "/") == 0 || strcmp(absoluto, "/dev") == 0) return 0;
    if (strncmp(absoluto, "/dev/", 5) == 0) return 0;

    char pai_caminho[VFS_MAX_CAMINHO];
    char nome[64];
    if (!separar_pai(absoluto, pai_caminho, nome)) return 0;
    u32 pai, tipo_pai;
    if (!resolver(pai_caminho, &pai, &tipo_pai) || tipo_pai != VFS_TIPO_DIR) return 0;
    if (pai == VFS_INODE_DEV) return 0;
    return ultra_criar(pai, nome, tipo, NULL);
}

int vfs_remover(const char *caminho)
{
    if (!vfs_pronto || !caminho) return 0;
    char absoluto[VFS_MAX_CAMINHO];
    vfs_caminho_absoluto(caminho, absoluto, sizeof(absoluto));
    if (strcmp(absoluto, "/") == 0 || strcmp(absoluto, "/dev") == 0) return 0;
    if (strncmp(absoluto, "/dev/", 5) == 0) return 0;
    char pai_caminho[VFS_MAX_CAMINHO];
    char nome[64];
    if (!separar_pai(absoluto, pai_caminho, nome)) return 0;
    u32 pai, tipo_pai;
    if (!resolver(pai_caminho, &pai, &tipo_pai) || tipo_pai != VFS_TIPO_DIR) return 0;
    if (pai == VFS_INODE_DEV) return 0;
    return ultra_remover(pai, nome);
}

int vfs_estat(const char *caminho, vfs_info_t *saida)
{
    if (!vfs_pronto || !caminho || !saida) return 0;
    char absoluto[VFS_MAX_CAMINHO];
    vfs_caminho_absoluto(caminho, absoluto, sizeof(absoluto));
    if (strcmp(absoluto, "/dev") == 0) {
        memset(saida, 0, sizeof(*saida));
        saida->inode = VFS_INODE_DEV;
        saida->tipo = VFS_TIPO_DIR;
        strcpy(saida->nome, "dev");
        return 1;
    }
    int disp = dispositivo_por_caminho(absoluto);
    if (disp >= 0) {
        memset(saida, 0, sizeof(*saida));
        saida->inode = VFS_INODE_DEV;
        saida->tipo = VFS_TIPO_DISP;
        strncpy(saida->nome, strrchr(absoluto, '/') + 1, sizeof(saida->nome) - 1);
        return 1;
    }
    u32 inode, tipo;
    if (!resolver(absoluto, &inode, &tipo)) return 0;
    inode_ultra_t info;
    if (!ultra_ler_inode(inode, &info)) return 0;
    memset(saida, 0, sizeof(*saida));
    saida->inode = inode;
    saida->tipo = tipo;
    saida->tamanho = info.tamanho;
    saida->pai = info.pai;
    strncpy(saida->nome, info.nome, sizeof(saida->nome) - 1);
    return 1;
}


int vfs_mudar_diretorio(const char *caminho)
{
    if (!vfs_pronto || !caminho) return 0;
    char absoluto[VFS_MAX_CAMINHO];
    vfs_caminho_absoluto(caminho, absoluto, sizeof(absoluto));
    u32 inode, tipo;
    if (!resolver(absoluto, &inode, &tipo) || tipo != VFS_TIPO_DIR) return 0;
    strncpy(diretorio_atual, absoluto, sizeof(diretorio_atual) - 1);
    diretorio_atual[sizeof(diretorio_atual) - 1] = 0;
    return 1;
}


int vfs_existe(const char *caminho)
{
    vfs_info_t info;
    return vfs_estat(caminho, &info);
}

void vfs_sincronizar(void)
{
    if (vfs_pronto) ultra_sincronizar();
}


/* ------------------------------------------------------------------ */
/* Discos para o espaco de usuario: listar, formatar e instalar       */
/* ------------------------------------------------------------------ */

/* Enderecos onde o bootloader (estagio 2) deixou o sistema em memoria. */
#define SISTEMA_NUCLEO_ENDERECO 0x00010000u
#define SISTEMA_NUCLEO_INFO     0x00004FF4u /* tamanho gravado pelo estagio 2 */
#define SISTEMA_SHELL_ENDERECO  0x00080000u
#define SISTEMA_SHELL_INFO      0x00004FF8u /* tamanho gravado pelo estagio 2 */

u32 vfs_total_discos(void)
{
    return disco_total();
}

int vfs_info_disco(u32 indice, info_disco_t *saida)
{
    dispositivo_bloco_t *d = disco_obter(indice);
    if (!d || !saida) return 0;
    memset(saida, 0, sizeof(*saida));
    strncpy(saida->nome, d->nome, sizeof(saida->nome) - 1);
    strncpy(saida->modelo, d->modelo, sizeof(saida->modelo) - 1);
    saida->setores = d->setores;
    saida->tamanho_setor = d->tamanho_setor;
    saida->presente = d->presente;
    saida->somente_leitura = d->somente_leitura;
    saida->ultra = ultra_disco_tem_ultra(d);
    saida->montado = (d == disco_montado_global);
    saida->instalado = ultra_disco_tem_boot(d);
    return 1;
}

int vfs_disco_montado(char *saida, u32 tamanho)
{
    if (!vfs_pronto || !disco_montado_global || !saida || !tamanho) return 0;
    strncpy(saida, disco_montado_global->nome, tamanho - 1);
    saida[tamanho - 1] = 0;
    return 1;
}

/* ALVO pode ser o nome do disco ("ata0m") ou o indice ("0", "1", ...). */
int vfs_formatar_disco(const char *alvo)
{
    if (!alvo || !*alvo) return -1;

    dispositivo_bloco_t *d = disco_por_nome(alvo);
    if (!d) {
        u32 indice = 0;
        int numerico = 1;
        for (const char *p = alvo; *p; p++) {
            if (*p < '0' || *p > '9') { numerico = 0; break; }
            indice = indice * 10 + (u32)(*p - '0');
        }
        if (numerico) d = disco_obter(indice);
    }
    if (!d) return -1;
    if (!d->presente || d->somente_leitura) return -2;

    /* A montagem muda de disco: nenhum arquivo aberto continua valido. */
    memset(arquivos, 0, sizeof(arquivos));
    disco_montado_global = NULL;
    vfs_pronto = 0;

    if (!ultra_formatar(d)) return -2;

    disco_montado_global = d;
    strcpy(diretorio_atual, "/");
    vfs_pronto = 1;
    ultra_sincronizar();
    return 0;
}

static int instalar_arquivo(const char *caminho, const u8 *origem, u32 tamanho)
{
    if (vfs_existe(caminho)) vfs_remover(caminho);
    if (!vfs_criar(caminho, VFS_TIPO_ARQUIVO)) return 0;
    int fd = vfs_abrir(caminho, VFS_ESCREVER);
    if (fd < 0) return 0;

    u32 deslocamento = 0;
    while (deslocamento < tamanho) {
        u32 lote = tamanho - deslocamento;
        if (lote > TAMANHO_SETOR) lote = TAMANHO_SETOR;
        int escrito = vfs_escrever(fd, origem + deslocamento, lote);
        if (escrito <= 0) {
            vfs_fechar(fd);
            return 0;
        }
        deslocamento += (u32)escrito;
    }
    vfs_fechar(fd);
    return 1;
}

int vfs_instalar_sistema(const char *nome)
{
    if (!vfs_pronto || !disco_montado_global || !nome) return -1;
    if (strcmp(nome, disco_montado_global->nome) != 0) return -1;

    extern u8 __bss_end[];
    u32 tamanho_nucleo = *(volatile u32 *)SISTEMA_NUCLEO_INFO;
    if (!tamanho_nucleo) {
        /* boot sem o tamanho gravado: usa tudo ate o fim do nucleo */
        tamanho_nucleo = (u32)__bss_end - SISTEMA_NUCLEO_ENDERECO;
    }
    u32 tamanho_shell = *(volatile u32 *)SISTEMA_SHELL_INFO;
    if (!tamanho_nucleo || tamanho_nucleo > 0x00070000u) return -2;
    if (!tamanho_shell || tamanho_shell > 0x00010000u) return -2;

    /* area de boot do disco (setor 0 + cabecalho + estagio 2 + nucleo + shell
     * nos blocos reservados): e isso que faz o disco.img iniciar sozinho */
    extern const u8 disco_inimin[], disco_inimin_fim[];
    extern const u8 disco_inicio[], disco_inicio_fim[];
    extern const u8 fonte_mailos_12x24[];
    u32 tam_inimin = (u32)(disco_inimin_fim - disco_inimin);
    u32 tam_inicio = (u32)(disco_inicio_fim - disco_inicio);
    if (!ultra_instalar_boot(disco_inimin, tam_inimin,
                             disco_inicio, tam_inicio,
                             (const u8 *)SISTEMA_NUCLEO_ENDERECO, tamanho_nucleo,
                             (const u8 *)SISTEMA_SHELL_ENDERECO, tamanho_shell)) {
        return -2;
    }

    /* estrutura de pastas do disco igual a da ISO, sem a pasta iso/ (o boot
     * do CD fica so na ISO, nao vai para o disco): nucleo/, usr/, fontes/,
     * disco/ e docs/ */
    if (vfs_existe("/mailos.krn")) vfs_remover("/mailos.krn");
    if (vfs_existe("/shell.usr")) vfs_remover("/shell.usr");
    static const char *const pastas[] = {
        "/nucleo", "/usr", "/fontes", "/disco", "/docs"
    };
    for (u32 i = 0; i < sizeof(pastas) / sizeof(pastas[0]); i++) {
        if (!vfs_existe(pastas[i]) &&
            !vfs_criar(pastas[i], VFS_TIPO_DIR)) {
            return -2;
        }
    }

    static const char leia_me[] =
        "MAILOS BETA v0.1 - CONSTRUCAO 0.5.2026\n"
        "Sistema operacional independente para arquitetura x86 (32 bits).\n"
        "Disco inicializavel com a mesma estrutura de pastas da ISO:\n"
        "  nucleo/   usr/   fontes/   disco/   docs/\n"
        "O setor 0 (inimin.disk) e os blocos reservados iniciam o sistema sem a ISO.\n";

    if (!instalar_arquivo("/nucleo/mailos.krn",
                          (const u8 *)SISTEMA_NUCLEO_ENDERECO, tamanho_nucleo)) return -2;
    if (!instalar_arquivo("/usr/shell.usr",
                          (const u8 *)SISTEMA_SHELL_ENDERECO, tamanho_shell)) return -2;
    if (!instalar_arquivo("/disco/inimin.disk",
                          disco_inimin, tam_inimin)) return -2;
    if (!instalar_arquivo("/disco/inicio.disk",
                          disco_inicio, tam_inicio)) return -2;
    if (!instalar_arquivo("/fontes/mailos-12x24.fnt",
                          fonte_mailos_12x24, 256u * 24u * 2u)) return -2;
    if (!instalar_arquivo("/docs/LEIAME.TXT",
                          (const u8 *)leia_me, (u32)strlen(leia_me))) return -2;

    vfs_sincronizar();
    return 0;
}
