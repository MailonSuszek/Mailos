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
#include "versao.h"
#include "bootinfo.h"
#include "iso9660.h"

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
    int iso;            /* 1 = arquivo da ISO (somente leitura, em /iso) */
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
static int iso_montado;   /* ISO do CD carregada na memoria e lida em /iso */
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

/* A ISO carregada pelo bootloader (boot por CD) fica em /iso, somente
 * leitura. O disco Ultra continua montado nos caminhos normais. */
static int caminho_da_iso(const char *absoluto)
{
    if (!iso_montado || !absoluto) return 0;
    if (strcmp(absoluto, "/iso") == 0) return 1;
    return strncmp(absoluto, "/iso/", 5) == 0;
}

/* "/iso/usr" -> "/usr" (a raiz da ISO vira "") */
static const char *relativo_da_iso(const char *absoluto)
{
    return absoluto + 4;
}

int vfs_iniciar(void)
{
    iso_montado = 0;
    if (bootinfo_iso_tamanho() &&
        iso9660_iniciar((const void *)bootinfo_iso_endereco(),
                        bootinfo_iso_tamanho()))
        iso_montado = 1;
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
    if (!caminho) return -1;
    char absoluto[VFS_MAX_CAMINHO];
    vfs_caminho_absoluto(caminho, absoluto, sizeof(absoluto));

    if (caminho_da_iso(absoluto)) {
        vfs_info_t info;
        if (!iso9660_estat(relativo_da_iso(absoluto), &info) ||
            info.tipo == MAILOS_TIPO_DIRETORIO)
            return -1;
        if (flags & (VFS_CRIAR | VFS_ESCREVER | VFS_TRUNCAR | VFS_ANEXAR))
            return -1;                       /* a ISO e somente leitura */
        for (int i = 0; i < VFS_MAX_ABERTOS; i++) {
            if (arquivos[i].usado) continue;
            memset(&arquivos[i], 0, sizeof(arquivos[i]));
            arquivos[i].usado = 1;
            arquivos[i].iso = 1;
            arquivos[i].tipo = VFS_TIPO_ARQUIVO;
            arquivos[i].flags = flags;
            arquivos[i].dispositivo = DISPOSITIVO_NENHUM;
            strncpy(arquivos[i].caminho, absoluto, VFS_MAX_CAMINHO - 1);
            return i;
        }
        return -1;
    }

    if (!vfs_pronto) return -1;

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
        arquivos[i].iso = 0;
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
    if (a->iso) {
        int lido = iso9660_ler(a->caminho + 4, a->posicao, destino, tamanho);
        if (lido > 0) a->posicao += (u32)lido;
        return lido;
    }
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
    if (!a->usado || a->iso) return -1;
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
    if (!caminho || !saida) return 0;
    char absoluto[VFS_MAX_CAMINHO];
    vfs_caminho_absoluto(caminho, absoluto, sizeof(absoluto));
    if (caminho_da_iso(absoluto))
        return iso9660_estat(relativo_da_iso(absoluto), saida);
    if (!vfs_pronto) return 0;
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


/* Lista as entradas de um diretorio (nome, tipo, tamanho, inode) para o
 * espaco de usuario (Gerenciador de Arquivos). O caminho vem absoluto e o
 * diretorio atual do processo nao muda. */
int vfs_listar_diretorio(const char *caminho, vfs_info_t *saida, u32 maximo)
{
    if (!saida || !maximo) return -1;
    char absoluto[VFS_MAX_CAMINHO];
    vfs_caminho_absoluto(caminho, absoluto, sizeof(absoluto));
    if (caminho_da_iso(absoluto))
        return iso9660_listar(relativo_da_iso(absoluto), saida, maximo);
    if (!vfs_pronto) return -1;

    /* /dev e sintetico: lista os dispositivos conhecidos */
    if (strcmp(absoluto, "/dev") == 0) {
        u32 qtd = 0;
        for (u32 i = 0; i < TOTAL_DISPOSITIVOS && qtd < maximo; i++) {
            memset(&saida[qtd], 0, sizeof(saida[qtd]));
            saida[qtd].inode = VFS_INODE_DEV;
            saida[qtd].tipo = VFS_TIPO_DISP;
            strncpy(saida[qtd].nome, dispositivos[i].nome,
                    sizeof(saida[qtd].nome) - 1);
            qtd++;
        }
        return (int)qtd;
    }

    u32 diretorio, tipo;
    if (!resolver(absoluto, &diretorio, &tipo) || tipo != VFS_TIPO_DIR)
        return -2;
    inode_ultra_t info;
    if (!ultra_ler_inode(diretorio, &info)) return -2;

    u32 total = info.tamanho / ULTRA_TAMANHO_ENTRADA;
    u32 qtd = 0;
    for (u32 i = 0; i < total && qtd < maximo; i++) {
        entrada_ultra_t entrada;
        if (!ultra_listar(diretorio, i, &entrada) || !entrada.inode) continue;
        entrada.nome[sizeof(entrada.nome) - 1] = 0;
        inode_ultra_t arquivo;
        if (!ultra_ler_inode(entrada.inode, &arquivo)) continue;
        memset(&saida[qtd], 0, sizeof(saida[qtd]));
        saida[qtd].inode = entrada.inode;
        saida[qtd].tipo = entrada.tipo;
        saida[qtd].tamanho = arquivo.tamanho;
        saida[qtd].pai = diretorio;
        strncpy(saida[qtd].nome, entrada.nome, sizeof(saida[qtd].nome) - 1);
        qtd++;
    }
    return (int)qtd;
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

/* ------------------------------------------------------------------ */
/* Pacote de atualizacao (.auto): o "instalar" regenera no disco o     */
/* mesmo tar ustar que o compilar.sh gera na pasta do projeto, a partir */
/* dos arquivos em memoria e embutidos. A leitura/aplicacao do pacote  */
/* esta em vfs_aplicar_pacote logo abaixo (comando "atualizar").       */
/* ------------------------------------------------------------------ */

static int escrever_tudo(int fd, const u8 *dados, u32 tamanho)
{
    u32 deslocamento = 0;
    while (deslocamento < tamanho) {
        u32 lote = tamanho - deslocamento;
        if (lote > TAMANHO_SETOR) lote = TAMANHO_SETOR;
        int escrito = vfs_escrever(fd, dados + deslocamento, lote);
        if (escrito <= 0) return 0;
        deslocamento += (u32)escrito;
    }
    return 1;
}

/* Ultima atualizacao aplicada: um arquivo de texto no disco com o nome do
 * pacote instalado (vazio/ausente = nunca recebeu atualizacao). */
#define ULTIMA_ATUALIZACAO "/atualização/ULTIMA.TXT"

static int registrar_atualizacao(const char *nome)
{
    if (vfs_existe(ULTIMA_ATUALIZACAO)) vfs_remover(ULTIMA_ATUALIZACAO);
    if (!vfs_criar(ULTIMA_ATUALIZACAO, VFS_TIPO_ARQUIVO)) return 0;
    int fd = vfs_abrir(ULTIMA_ATUALIZACAO, VFS_ESCREVER);
    if (fd < 0) return 0;
    int ok = escrever_tudo(fd, (const u8 *)nome, (u32)strlen(nome));
    vfs_fechar(fd);
    return ok;
}

int vfs_ultima_atualizacao(char *saida, u32 tamanho)
{
    if (!vfs_pronto || !disco_montado_global || !saida || tamanho < 2) return 0;
    saida[0] = 0;
    /* a ISO nunca recebe atualizacao: so o sistema instalado no disco */
    if (bootinfo_origem_iso()) return 0;
    if (!vfs_existe(ULTIMA_ATUALIZACAO)) return 0;
    int fd = vfs_abrir(ULTIMA_ATUALIZACAO, VFS_LER);
    if (fd < 0) return 0;
    int lido = vfs_ler(fd, saida, tamanho - 1);
    vfs_fechar(fd);
    if (lido <= 0) { saida[0] = 0; return 0; }
    saida[lido] = 0;
    while (lido > 0 && (saida[lido - 1] == '\n' || saida[lido - 1] == '\r'))
        saida[--lido] = 0;
    return lido > 0;
}

static void tar_campo_octal(u8 *destino, u32 largura, u32 valor)
{
    destino[largura - 1] = 0;
    for (int i = (int)largura - 2; i >= 0; i--) {
        destino[i] = (u8)('0' + (valor & 7u));
        valor >>= 3;
    }
}

static int tar_adicionar(int fd, const char *nome, const u8 *dados, u32 tamanho)
{
    u8 cabecalho[512];
    u32 nome_tam = (u32)strlen(nome);
    if (nome_tam == 0 || nome_tam > 100) return 0;
    memset(cabecalho, 0, sizeof(cabecalho));
    memcpy(cabecalho, nome, nome_tam);
    tar_campo_octal(cabecalho + 100, 8, 0644);  /* modo */
    tar_campo_octal(cabecalho + 108, 8, 0);     /* uid */
    tar_campo_octal(cabecalho + 116, 8, 0);     /* gid */
    tar_campo_octal(cabecalho + 124, 12, tamanho);
    tar_campo_octal(cabecalho + 136, 12, 0);    /* mtime (deterministico) */
    memset(cabecalho + 148, ' ', 8);            /* soma de verificacao */
    cabecalho[156] = '0';                       /* tipo: arquivo regular */
    memcpy(cabecalho + 257, "ustar", 5);
    memcpy(cabecalho + 263, "00", 2);
    tar_campo_octal(cabecalho + 329, 8, 0);     /* devmajor */
    tar_campo_octal(cabecalho + 337, 8, 0);     /* devminor */
    u32 soma = 0;
    for (u32 i = 0; i < sizeof(cabecalho); i++) soma += cabecalho[i];
    for (int i = 5; i >= 0; i--) {
        cabecalho[148 + i] = (u8)('0' + (soma & 7u));
        soma >>= 3;
    }
    cabecalho[154] = 0;
    cabecalho[155] = ' ';
    if (!escrever_tudo(fd, cabecalho, sizeof(cabecalho))) return 0;
    if (tamanho && !escrever_tudo(fd, dados, tamanho)) return 0;
    u32 resto = tamanho % 512u;
    if (resto) {
        u8 zeros[512];
        memset(zeros, 0, sizeof(zeros));
        if (!escrever_tudo(fd, zeros, 512u - resto)) return 0;
    }
    return 1;
}

static const char leia_me[] =
    "MAILOS BETA v0.1 - CONSTRUCAO " MAILOS_CONSTRUCAO "\n"
    "Sistema operacional independente para arquitetura x86 (32 bits).\n"
    "Disco inicializavel com a mesma estrutura de pastas da ISO:\n"
    "  nucleo/   usr/   fontes/   disco/   docs/   atualização/\n"
    "O setor 0 (inimin.disk) e os blocos reservados iniciam o sistema sem a ISO.\n";

/* Arquivos de usuario embutidos no nucleo (src/kernel/atualiza.asm): sao os
 * mesmos que o compilar.sh poe em usr/ na ISO. Eles vao para /usr no disco,
 * entram no pacote .auto regenerado pelo "instalar" e sao substituidos
 * quando um pacote de atualizacao e aplicado. */
typedef struct {
    const char *nome;       /* caminho dentro do pacote ("usr/...") */
    const u8 *dados;
    const u8 *fim;
} arquivo_usr_t;

extern const u8 gfx_gfx[], gfx_gfx_fim[];
extern const u8 libgfx_gfx[], libgfx_gfx_fim[];
extern const u8 fer_fer[], fer_fer_fim[];
extern const u8 libfer_fer[], libfer_fer_fim[];
extern const u8 janela_jan[], janela_jan_fim[];
extern const u8 libjanela_jan[], libjanela_jan_fim[];
extern const u8 imagem_img[], imagem_img_fim[];
extern const u8 libimagem_img[], libimagem_img_fim[];
extern const u8 texto_str[], texto_str_fim[];
extern const u8 libtexto_str[], libtexto_str_fim[];
extern const u8 console_con[], console_con_fim[];
extern const u8 libconsole_con[], libconsole_con_fim[];
extern const u8 memoria_mem[], memoria_mem_fim[];
extern const u8 libmemoria_mem[], libmemoria_mem_fim[];
extern const u8 eventos_evt[], eventos_evt_fim[];
extern const u8 libeventos_evt[], libeventos_evt_fim[];
extern const u8 logo_img[], logo_img_fim[];
extern const u8 inimin_iso[], inimin_iso_fim[];
extern const u8 inicio_iso[], inicio_iso_fim[];
extern const u8 arquivos_sapp[], arquivos_sapp_fim[];

static const arquivo_usr_t arquivos_usr[] = {
    { "usr/gfx.gfx", gfx_gfx, gfx_gfx_fim },
    { "usr/libgfx.gfx", libgfx_gfx, libgfx_gfx_fim },
    { "usr/fer.fer", fer_fer, fer_fer_fim },
    { "usr/libfer.fer", libfer_fer, libfer_fer_fim },
    { "usr/janela.jan", janela_jan, janela_jan_fim },
    { "usr/libjanela.jan", libjanela_jan, libjanela_jan_fim },
    { "usr/imagem.img", imagem_img, imagem_img_fim },
    { "usr/libimagem.img", libimagem_img, libimagem_img_fim },
    { "usr/texto.str", texto_str, texto_str_fim },
    { "usr/libtexto.str", libtexto_str, libtexto_str_fim },
    { "usr/console.con", console_con, console_con_fim },
    { "usr/libconsole.con", libconsole_con, libconsole_con_fim },
    { "usr/memoria.mem", memoria_mem, memoria_mem_fim },
    { "usr/libmemoria.mem", libmemoria_mem, libmemoria_mem_fim },
    { "usr/eventos.evt", eventos_evt, eventos_evt_fim },
    { "usr/libeventos.evt", libeventos_evt, libeventos_evt_fim },
    /* o resto da arvore da ISO (o pacote espelha a ISO inteira) */
    { "imagem/logo.img", logo_img, logo_img_fim },
    { "inicio/iso/inimin.iso", inimin_iso, inimin_iso_fim },
    { "inicio/iso/inicio.iso", inicio_iso, inicio_iso_fim },
    { "sapp/arquivos.sapp", arquivos_sapp, arquivos_sapp_fim },
};

static u32 tamanho_arquivo_usr(const arquivo_usr_t *arquivo)
{
    return (u32)(arquivo->fim - arquivo->dados);
}

static int instalar_pacote(const char *caminho, const u8 *nucleo, u32 tam_nucleo,
                           const u8 *shell, u32 tam_shell)
{
    extern const u8 pacote_manifesto[], pacote_manifesto_fim[];
    extern const u8 gere_atua[], gere_atua_fim[];
    extern const u8 fonte_mailos_12x24[];
    extern const u8 disco_inimin[], disco_inimin_fim[];
    extern const u8 disco_inicio[], disco_inicio_fim[];
    if (vfs_existe(caminho)) vfs_remover(caminho);
    if (!vfs_criar(caminho, VFS_TIPO_ARQUIVO)) return 0;
    int fd = vfs_abrir(caminho, VFS_ESCREVER);
    if (fd < 0) return 0;
    int ok =
        tar_adicionar(fd, "manifesto.txt", pacote_manifesto,
                      (u32)(pacote_manifesto_fim - pacote_manifesto)) &&
        tar_adicionar(fd, "nucleo/mailos.krn", nucleo, tam_nucleo) &&
        tar_adicionar(fd, "usr/shell.usr", shell, tam_shell) &&
        tar_adicionar(fd, "atualização/gere.atua", gere_atua,
                      (u32)(gere_atua_fim - gere_atua)) &&
        tar_adicionar(fd, "usr/mailos-12x24.fnt", fonte_mailos_12x24,
                      256u * 24u * 2u) &&
        tar_adicionar(fd, "docs/LEIAME.TXT", (const u8 *)leia_me,
                      (u32)(sizeof(leia_me) - 1)) &&
        tar_adicionar(fd, "inicio/disco/inimin.disk", disco_inimin,
                      (u32)(disco_inimin_fim - disco_inimin)) &&
        tar_adicionar(fd, "inicio/disco/inicio.disk", disco_inicio,
                      (u32)(disco_inicio_fim - disco_inicio));
    /* bibliotecas de usuario: mesma lista do compilar.sh (usr/ na ISO) */
    for (u32 i = 0; ok && i < sizeof(arquivos_usr) / sizeof(arquivos_usr[0]); i++)
        ok = tar_adicionar(fd, arquivos_usr[i].nome, arquivos_usr[i].dados,
                           tamanho_arquivo_usr(&arquivos_usr[i]));
    if (ok) {
        u8 zeros[1024];
        memset(zeros, 0, sizeof(zeros));
        ok = escrever_tudo(fd, zeros, sizeof(zeros));
    }
    vfs_fechar(fd);
    return ok;
}

int vfs_instalar_sistema(const char *nome)
{
    if (!vfs_pronto || !disco_montado_global || !nome) return -1;
    if (strcmp(nome, disco_montado_global->nome) != 0) return -1;

    extern u8 __bss_end[];
    u32 nucleo_endereco = bootinfo_nucleo_endereco();
    u32 shell_endereco = bootinfo_shell_endereco();
    if (!nucleo_endereco) nucleo_endereco = BOOT_NUCLEO_ENDERECO;
    if (!shell_endereco) shell_endereco = BOOT_SHELL_ENDERECO;
    u32 tamanho_nucleo = bootinfo_nucleo_tamanho();
    if (!tamanho_nucleo) {
        /* boot sem o tamanho gravado: usa tudo ate o fim do nucleo */
        tamanho_nucleo = (u32)__bss_end - nucleo_endereco;
    }
    u32 tamanho_shell = bootinfo_shell_tamanho();
    if (!tamanho_nucleo || tamanho_nucleo > BOOT_NUCLEO_MAX) return -2;
    if (!tamanho_shell || tamanho_shell > BOOT_SHELL_MAX) return -2;

    /* area de boot do disco (setor 0 + cabecalho + estagio 2 + nucleo + shell
     * nos blocos reservados): e isso que faz o disco.img iniciar sozinho */
    extern const u8 disco_inimin[], disco_inimin_fim[];
    extern const u8 disco_inicio[], disco_inicio_fim[];
    extern const u8 fonte_mailos_12x24[];
    u32 tam_inimin = (u32)(disco_inimin_fim - disco_inimin);
    u32 tam_inicio = (u32)(disco_inicio_fim - disco_inicio);
    if (!ultra_instalar_boot(disco_inimin, tam_inimin,
                             disco_inicio, tam_inicio,
                             (const u8 *)nucleo_endereco, tamanho_nucleo,
                             (const u8 *)shell_endereco, tamanho_shell)) {
        return -2;
    }

    /* estrutura de pastas do disco igual a da ISO, sem a pasta iso/ (o boot
     * do CD fica so na ISO, nao vai para o disco): nucleo/, usr/, fontes/,
     * disco/, docs/ e atualização/ (gerenciador + pacote .auto) */
    if (vfs_existe("/mailos.krn")) vfs_remover("/mailos.krn");
    if (vfs_existe("/shell.usr")) vfs_remover("/shell.usr");
    static const char *const pastas[] = {
        "/nucleo", "/usr", "/fontes", "/disco", "/docs", "/atualização",
        "/imagem", "/inicio", "/inicio/iso", "/sapp"
    };
    for (u32 i = 0; i < sizeof(pastas) / sizeof(pastas[0]); i++) {
        if (!vfs_existe(pastas[i]) &&
            !vfs_criar(pastas[i], VFS_TIPO_DIR)) {
            return -2;
        }
    }
    /* instalacao nova: nao ha atualizacao aplicada neste sistema */
    if (vfs_existe("/atualização/ULTIMA.TXT")) vfs_remover("/atualização/ULTIMA.TXT");

    if (!instalar_arquivo("/nucleo/mailos.krn",
                          (const u8 *)nucleo_endereco, tamanho_nucleo)) return -2;
    if (!instalar_arquivo("/usr/shell.usr",
                          (const u8 *)shell_endereco, tamanho_shell)) return -2;
    if (!instalar_arquivo("/disco/inimin.disk",
                          disco_inimin, tam_inimin)) return -2;
    if (!instalar_arquivo("/disco/inicio.disk",
                          disco_inicio, tam_inicio)) return -2;
    if (!instalar_arquivo("/fontes/mailos-12x24.fnt",
                          fonte_mailos_12x24, 256u * 24u * 2u)) return -2;
    if (!instalar_arquivo("/docs/LEIAME.TXT",
                          (const u8 *)leia_me, (u32)strlen(leia_me))) return -2;
    /* bibliotecas de usuario: /usr/<nome> para cada arquivo da lista */
    for (u32 i = 0; i < sizeof(arquivos_usr) / sizeof(arquivos_usr[0]); i++) {
        char destino[64];
        destino[0] = '/';
        strncpy(destino + 1, arquivos_usr[i].nome, sizeof(destino) - 2);
        destino[sizeof(destino) - 1] = 0;
        if (!instalar_arquivo(destino, arquivos_usr[i].dados,
                              tamanho_arquivo_usr(&arquivos_usr[i]))) return -2;
    }

    /* pasta de atualizacao no disco: o gerenciador e o pacote .auto (tar
     * regenerado aqui com os mesmos arquivos da pasta do projeto) */
    extern const u8 gere_atua[], gere_atua_fim[];
    extern const u8 pacote_nome[], pacote_nome_fim[];
    if (!instalar_arquivo("/atualização/gere.atua", gere_atua,
                          (u32)(gere_atua_fim - gere_atua))) return -2;
    char caminho_pacote[64];
    char nome_pacote[32];
    u32 tam_nome = (u32)(pacote_nome_fim - pacote_nome);
    if (!tam_nome || tam_nome >= sizeof(nome_pacote)) return -2;
    memcpy(nome_pacote, pacote_nome, tam_nome);
    nome_pacote[tam_nome] = 0;
    strcpy(caminho_pacote, "/atualização/");
    strcat(caminho_pacote, nome_pacote);
    if (!instalar_pacote(caminho_pacote,
                         (const u8 *)nucleo_endereco, tamanho_nucleo,
                         (const u8 *)shell_endereco, tamanho_shell)) return -2;

    vfs_sincronizar();
    return 0;
}

/* ------------------------------------------------------------------ */
/* Gerenciador de atualizacoes: listar e aplicar pacotes .auto         */
/* ------------------------------------------------------------------ */

static int nome_eh_pacote(const char *nome)
{
    u32 tam = (u32)strlen(nome);
    return tam > 5 && strcmp(nome + tam - 5, ".auto") == 0;
}

int vfs_listar_pacotes(pacote_atualizacao_t *saida, u32 maximo)
{
    /* atualizacao existe so no disco: iniciado pela ISO, nada a listar */
    if (bootinfo_origem_iso()) return -2;
    if (!vfs_pronto || !disco_montado_global || !saida || !maximo) return -1;
    u32 qtd = 0;
    u32 diretorio, tipo;
    if (resolver("/atualização", &diretorio, &tipo) && tipo == VFS_TIPO_DIR) {
        inode_ultra_t info;
        if (ultra_ler_inode(diretorio, &info)) {
            u32 total = info.tamanho / ULTRA_TAMANHO_ENTRADA;
            for (u32 i = 0; i < total && qtd < maximo; i++) {
                entrada_ultra_t entrada;
                if (!ultra_listar(diretorio, i, &entrada) || !entrada.inode) continue;
                if (entrada.tipo != VFS_TIPO_ARQUIVO) continue;
                entrada.nome[sizeof(entrada.nome) - 1] = 0;
                if (!nome_eh_pacote(entrada.nome)) continue;
                inode_ultra_t arquivo;
                if (!ultra_ler_inode(entrada.inode, &arquivo)) continue;
                memset(&saida[qtd], 0, sizeof(saida[qtd]));
                strncpy(saida[qtd].nome, entrada.nome, sizeof(saida[qtd].nome) - 1);
                saida[qtd].tamanho = arquivo.tamanho;
                qtd++;
            }
        }
    }
    /* ordena por nome (a data/letra do pacote vem no nome) */
    for (u32 i = 0; i < qtd; i++) {
        for (u32 j = i + 1; j < qtd; j++) {
            if (strcmp(saida[j].nome, saida[i].nome) < 0) {
                pacote_atualizacao_t tmp = saida[i];
                saida[i] = saida[j];
                saida[j] = tmp;
            }
        }
    }
    return (int)qtd;
}

typedef struct {
    char nome[101];
    u32 tamanho;
} entrada_tar_t;

/* Fonte do tar: arquivo .auto no disco Ultra */
typedef struct {
    int fd;
} fonte_tar_t;

static int fonte_ler_tudo(fonte_tar_t *f, u8 *destino, u32 tamanho)
{
    u32 off = 0;
    while (off < tamanho) {
        int lido = vfs_ler(f->fd, destino + off, tamanho - off);
        if (lido <= 0) return 0;
        off += (u32)lido;
    }
    return 1;
}

/* le ate tamanho bytes; retorna quantos leu (0=EOF limpo) ou -1 */
static int fonte_ler_ate(fonte_tar_t *f, u8 *destino, u32 tamanho)
{
    u32 off = 0;
    while (off < tamanho) {
        int lido = vfs_ler(f->fd, destino + off, tamanho - off);
        if (lido < 0) return -1;
        if (lido == 0) break;
        off += (u32)lido;
    }
    return (int)off;
}

static int fonte_pular_bytes(fonte_tar_t *f, u32 quantidade)
{
    u8 buffer[512];
    while (quantidade) {
        u32 lote = quantidade < sizeof(buffer) ? quantidade : sizeof(buffer);
        if (!fonte_ler_tudo(f, buffer, lote)) return 0;
        quantidade -= lote;
    }
    return 1;
}

static int fonte_abrir_pacote(const char *caminho, fonte_tar_t *f)
{
    f->fd = -1;
    if (!vfs_existe(caminho)) return 0;
    f->fd = vfs_abrir(caminho, VFS_LER);
    return f->fd >= 0;
}

static void fonte_fechar(fonte_tar_t *f)
{
    if (f->fd >= 0) vfs_fechar(f->fd);
    f->fd = -1;
}

static u32 tar_ler_octal(const u8 *campo, u32 largura)
{
    u32 valor = 0;
    for (u32 i = 0; i < largura; i++) {
        u8 c = campo[i];
        if (c == 0 || c == ' ') break;
        if (c < '0' || c > '7') break;
        valor = valor * 8u + (u32)(c - '0');
    }
    return valor;
}

/* 1=entrada lida, 0=fim (blocos zerados ou EOF limpo), -1=invalido/truncado */
static int tar_ler_cabecalho(fonte_tar_t *f, entrada_tar_t *entrada)
{
    u8 cabecalho[512];
    int lidos = fonte_ler_ate(f, cabecalho, sizeof(cabecalho));
    if (lidos < 0) return -1;
    if (lidos == 0) return 0;
    if (lidos < (int)sizeof(cabecalho)) return -1;
    int zerado = 1;
    for (u32 i = 0; i < sizeof(cabecalho); i++) {
        if (cabecalho[i]) { zerado = 0; break; }
    }
    if (zerado) return 0;
    if (memcmp(cabecalho + 257, "ustar", 5) != 0) return -1;
    if (cabecalho[156] != 0 && cabecalho[156] != '0') return -1;
    u32 soma = 0;
    for (u32 i = 0; i < sizeof(cabecalho); i++)
        soma += (i >= 148 && i < 156) ? (u32)' ' : cabecalho[i];
    if (soma != tar_ler_octal(cabecalho + 148, 8)) return -1;
    memset(entrada, 0, sizeof(*entrada));
    memcpy(entrada->nome, cabecalho, 100);
    entrada->tamanho = tar_ler_octal(cabecalho + 124, 12);
    if (entrada->tamanho > ULTRA_BOOT_NUCLEO_MAX * TAMANHO_SETOR) return -1;
    return 1;
}

static int tar_pular_entrada(fonte_tar_t *f, u32 tamanho)
{
    u32 resto = (512u - (tamanho % 512u)) % 512u;
    return fonte_pular_bytes(f, tamanho) && fonte_pular_bytes(f, resto);
}

static const char *destino_do_pacote(const char *nome)
{
    static char destino_usr[80];
    if (strcmp(nome, "nucleo/mailos.krn") == 0) return "/nucleo/mailos.krn";
    if (strcmp(nome, "docs/LEIAME.TXT") == 0) return "/docs/LEIAME.TXT";
    if (strcmp(nome, "atualização/gere.atua") == 0) return "/atualização/gere.atua";
    /* o pacote usa o layout novo (fonte em usr/, boot em inicio/disco/), mas o
     * destino no disco continua o do instalar: a estrutura do disco nao muda.
     * Os nomes antigos seguem aceitos para os pacotes ja publicados. */
    if (strcmp(nome, "usr/mailos-12x24.fnt") == 0 ||
        strcmp(nome, "fontes/mailos-12x24.fnt") == 0) return "/fontes/mailos-12x24.fnt";
    if (strcmp(nome, "inicio/disco/inimin.disk") == 0 ||
        strcmp(nome, "disco/inimin.disk") == 0) return "/disco/inimin.disk";
    if (strcmp(nome, "inicio/disco/inicio.disk") == 0 ||
        strcmp(nome, "disco/inicio.disk") == 0) return "/disco/inicio.disk";
    if (strcmp(nome, "imagem/logo.img") == 0) return "/imagem/logo.img";
    if (strcmp(nome, "inicio/iso/inimin.iso") == 0) return "/inicio/iso/inimin.iso";
    if (strcmp(nome, "inicio/iso/inicio.iso") == 0) return "/inicio/iso/inicio.iso";
    /* qualquer arquivo de usr/ ou sapp/ (shell, bibliotecas, apps) vai para
     * a mesma pasta no disco, com o mesmo nome */
    {
        static const char *const pastas[] = { "usr/", "sapp/" };
        for (u32 i = 0; i < sizeof(pastas) / sizeof(pastas[0]); i++) {
            u32 tam = (u32)strlen(pastas[i]);
            if (strncmp(nome, pastas[i], tam) != 0) continue;
            if (!nome[tam] || strchr(nome + tam, '/')) continue;
            strcpy(destino_usr, "/");
            strncpy(destino_usr + 1, nome, sizeof(destino_usr) - 2);
            destino_usr[sizeof(destino_usr) - 1] = 0;
            return destino_usr;
        }
    }
    return NULL; /* manifesto.txt e desconhecidos: nao sao copiados */
}

#define PACOTE_VIU_INIMIN  0x01
#define PACOTE_VIU_INICIO  0x02
#define PACOTE_VIU_NUCLEO  0x04
#define PACOTE_VIU_SHELL   0x08
#define PACOTE_VIU_BOOT    0x0F

static int pacote_entrada_boot(const char *nome, u32 tamanho, int *qual)
{
    /* qual: 1=inimin.disk 2=inicio.disk 3=mailos.krn 4=shell.usr; 0=outra */
    *qual = 0;
    if (strcmp(nome, "inicio/disco/inimin.disk") == 0 ||
        strcmp(nome, "disco/inimin.disk") == 0) {
        if (tamanho != TAMANHO_SETOR) return 0;
        *qual = 1; return PACOTE_VIU_INIMIN;
    }
    if (strcmp(nome, "inicio/disco/inicio.disk") == 0 ||
        strcmp(nome, "disco/inicio.disk") == 0) {
        if (tamanho == 0 || tamanho > ULTRA_BOOT_ESTAGIO2_SETORES * TAMANHO_SETOR) return 0;
        *qual = 2; return PACOTE_VIU_INICIO;
    }
    if (strcmp(nome, "nucleo/mailos.krn") == 0) {
        if (tamanho == 0 || tamanho > ULTRA_BOOT_NUCLEO_MAX * TAMANHO_SETOR) return 0;
        *qual = 3; return PACOTE_VIU_NUCLEO;
    }
    if (strcmp(nome, "usr/shell.usr") == 0) {
        if (tamanho == 0 || tamanho > ULTRA_BOOT_SHELL_MAX * TAMANHO_SETOR) return 0;
        *qual = 4; return PACOTE_VIU_SHELL;
    }
    return 0;
}

int vfs_aplicar_pacote(const char *nome)
{
    /* atualizacao existe so no disco: iniciado pela ISO, nao aplica */
    if (bootinfo_origem_iso()) return -4;
    if (!vfs_pronto || !disco_montado_global || !nome || !*nome) return -1;
    if (strchr(nome, '/') || !nome_eh_pacote(nome)) return -1;
    char caminho[80];
    if (strlen(nome) + 16 >= sizeof(caminho)) return -1;
    strcpy(caminho, "/atualização/");
    strcat(caminho, nome);

    /* passada 1: valida o tar inteiro e as entradas de boot, sem escrever */
    fonte_tar_t fonte;
    if (!fonte_abrir_pacote(caminho, &fonte)) return -1;
    int vistos = 0;
    int valido = 1;
    for (;;) {
        entrada_tar_t entrada;
        int r = tar_ler_cabecalho(&fonte, &entrada);
        if (r < 0) { valido = 0; break; }
        if (r == 0) break;
        int qual;
        int mascara = pacote_entrada_boot(entrada.nome, entrada.tamanho, &qual);
        int eh_boot =
            strcmp(entrada.nome, "inicio/disco/inimin.disk") == 0 ||
            strcmp(entrada.nome, "disco/inimin.disk") == 0 ||
            strcmp(entrada.nome, "inicio/disco/inicio.disk") == 0 ||
            strcmp(entrada.nome, "disco/inicio.disk") == 0 ||
            strcmp(entrada.nome, "nucleo/mailos.krn") == 0 ||
            strcmp(entrada.nome, "usr/shell.usr") == 0;
        if (eh_boot && !mascara) { valido = 0; break; } /* tamanho fora do limite de boot */
        vistos |= mascara;
        if (!tar_pular_entrada(&fonte, entrada.tamanho)) { valido = 0; break; }
    }
    fonte_fechar(&fonte);
    if (!valido || vistos != PACOTE_VIU_BOOT) return -2;

    /* pastas de destino (mesmas do instalar) */
    static const char *const pastas[] = {
        "/nucleo", "/usr", "/fontes", "/disco", "/docs", "/atualização",
        "/imagem", "/inicio", "/inicio/iso", "/sapp"
    };
    for (u32 i = 0; i < sizeof(pastas) / sizeof(pastas[0]); i++) {
        if (!vfs_existe(pastas[i]) && !vfs_criar(pastas[i], VFS_TIPO_DIR))
            return -3;
    }

    /* passada 2: substitui os arquivos e captura as imagens de boot */
    u8 *buf_inimin = NULL, *buf_inicio = NULL, *buf_nucleo = NULL, *buf_shell = NULL;
    u32 tam_inimin = 0, tam_inicio = 0, tam_nucleo = 0, tam_shell = 0;
    int ok = 1;
    if (!fonte_abrir_pacote(caminho, &fonte)) return -3;
    for (;;) {
        entrada_tar_t entrada;
        int r = tar_ler_cabecalho(&fonte, &entrada);
        if (r < 0) { ok = 0; break; }
        if (r == 0) break;
        const char *destino = destino_do_pacote(entrada.nome);
        int qual;
        pacote_entrada_boot(entrada.nome, entrada.tamanho, &qual);
        u8 **captura = NULL;
        u32 *tam_captura = NULL;
        if (qual == 1) { captura = &buf_inimin; tam_captura = &tam_inimin; }
        else if (qual == 2) { captura = &buf_inicio; tam_captura = &tam_inicio; }
        else if (qual == 3) { captura = &buf_nucleo; tam_captura = &tam_nucleo; }
        else if (qual == 4) { captura = &buf_shell; tam_captura = &tam_shell; }
        if (!destino && !captura) {
            if (!tar_pular_entrada(&fonte, entrada.tamanho)) { ok = 0; break; }
            continue;
        }
        if (captura) {
            if (*captura) kfree(*captura);
            *captura = (u8 *)kmalloc(entrada.tamanho ? entrada.tamanho : 1);
            if (!*captura) { ok = 0; break; }
            *tam_captura = entrada.tamanho;
        }
        int saida = -1;
        if (destino) {
            if (vfs_existe(destino)) vfs_remover(destino);
            if (!vfs_criar(destino, VFS_TIPO_ARQUIVO)) { ok = 0; break; }
            saida = vfs_abrir(destino, VFS_ESCREVER);
            if (saida < 0) { ok = 0; break; }
        }
        u8 buffer[512];
        u32 restante = entrada.tamanho;
        u32 capturados = 0;
        while (restante && ok) {
            u32 lote = restante < sizeof(buffer) ? restante : sizeof(buffer);
            if (!fonte_ler_tudo(&fonte, buffer, lote)) { ok = 0; break; }
            if (saida >= 0 && !escrever_tudo(saida, buffer, lote)) { ok = 0; break; }
            if (captura) {
                memcpy(*captura + capturados, buffer, lote);
                capturados += lote;
            }
            restante -= lote;
        }
        if (saida >= 0) vfs_fechar(saida);
        if (!ok) break;
        u32 resto = (512u - (entrada.tamanho % 512u)) % 512u;
        if (resto && !fonte_pular_bytes(&fonte, resto)) { ok = 0; break; }
    }
    fonte_fechar(&fonte);
    if (ok && buf_inimin && buf_inicio && buf_nucleo && buf_shell) {
        ok = ultra_instalar_boot(buf_inimin, tam_inimin, buf_inicio, tam_inicio,
                                 buf_nucleo, tam_nucleo, buf_shell, tam_shell);
    } else {
        ok = 0;
    }
    kfree(buf_inimin);
    kfree(buf_inicio);
    kfree(buf_nucleo);
    kfree(buf_shell);
    if (!ok) return -3;
    if (!registrar_atualizacao(nome)) return -3;
    vfs_sincronizar();
    return 0;
}
