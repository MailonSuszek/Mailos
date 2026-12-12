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
#include "comp.h"
#include "bootinfo.h"
#include "iso9660.h"
#include "operacao.h"

#define VFS_INODE_DEV 0xFFFFFFFEu

/* Arquivos e pastas criados na RAM pela arvore /iso/usuario (somem ao
 * reiniciar). O CD e somente leitura; estes itens ficam no heap do nucleo. */
#define VFS_RAM_MAXIMO 32
#define VFS_RAM_ARQUIVO_MAXIMO (1024u * 1024u)
#define VFS_RAM_ISO_USUARIO "/iso/usuario"
#define VFS_RAM_ISO_USUARIO_PREFIXO "/iso/usuario/"
#define VFS_RAM_ISO_TPRA "/iso/tpra"
#define VFS_RAM_ISO_TPRA_PREFIXO "/iso/tpra/"
#define VFS_RAM_ISO_APLICATIVOS "/iso/aplicativos"
#define VFS_RAM_ISO_APLICATIVOS_PREFIXO "/iso/aplicativos/"

typedef struct {
    int usado;
    u32 tipo;            /* VFS_TIPO_ARQUIVO ou VFS_TIPO_DIR */
    u32 tamanho;
    u32 capacidade;
    u8 *dados;
    char caminho[VFS_MAX_CAMINHO];
} arquivo_ram_t;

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
    int ram;            /* 1 = item da arvore /iso/usuario guardado na RAM */
    u32 inode;          /* UltraFS: inode; RAM: indice em arquivos_ram[] */
    u32 tipo;
    u32 posicao;
    u32 flags;
    int dispositivo;
    char caminho[VFS_MAX_CAMINHO];
} arquivo_vfs_t;

static dispositivo_bloco_t *disco_montado_global;
static arquivo_vfs_t arquivos[VFS_MAX_ABERTOS];
static arquivo_ram_t arquivos_ram[VFS_RAM_MAXIMO];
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
    /* pasta do usuario: o Gerenciador de Arquivos abre direto nela; discos
     * instalados antes desta versao ganham a pasta no primeiro boot */
    if (!vfs_existe("/usuario") &&
        vfs_criar("/usuario", VFS_TIPO_DIR))
        vfs_sincronizar();
    if (!vfs_existe("/usuario/docs") &&
        vfs_criar("/usuario/docs", VFS_TIPO_DIR))
        vfs_sincronizar();
    /* pasta de arquivos temporarios do sistema, fora da area do usuario */
    if (!vfs_existe("/tpra") &&
        vfs_criar("/tpra", VFS_TIPO_DIR))
        vfs_sincronizar();
    /* pasta dos aplicativos externos (.app) instalados no sistema */
    if (!vfs_existe("/aplicativos") &&
        vfs_criar("/aplicativos", VFS_TIPO_DIR))
        vfs_sincronizar();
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

/* Pastas que nao podem ser movidas, renomeadas nem removidas. A pasta docs
 * do usuario e a pasta de documentos do meio de boot: o conteudo dela pode
 * mudar, mas ela mesma fica sempre no lugar. */
static int caminho_protegido(const char *absoluto)
{
    return strcmp(absoluto, "/usuario/docs") == 0 ||
           strcmp(absoluto, "/iso/usuario/docs") == 0;
}

/* 1 = caminho dentro da pasta do usuario (/usuario): dados do usuario, que
 * a atualizacao nunca escreve nem remove. */
static int caminho_do_usuario(const char *absoluto)
{
    return strcmp(absoluto, "/usuario") == 0 ||
           strncmp(absoluto, "/usuario/", 9) == 0;
}

/* Nome simples de arquivo/pasta (sem caminho): 1 = valido. */
static int nome_simples_valido(const char *nome)
{
    if (!nome || !*nome) return 0;
    u32 tamanho = (u32)strlen(nome);
    if (tamanho > ULTRA_MAX_NOME) return 0;
    if (strcmp(nome, ".") == 0 || strcmp(nome, "..") == 0) return 0;
    for (u32 i = 0; i < tamanho; i++) {
        unsigned char c = (unsigned char)nome[i];
        if (c == '/' || c < 32 || c == 127) return 0;
    }
    return 1;
}

/* ------------------------------------------------------------------------- */
/* Arvore /iso/usuario guardada na RAM (arquivos e pastas)                  */
/*                                                                          */
/* O CD e somente leitura. Para testar a criacao de documentos e pastas pela */
/* ISO, /iso/usuario aceita itens virtuais no heap do nucleo. Eles aparecem  */
/* na listagem, abrem no Docs, podem ser salvos e movidos, mas somem quando  */
/* a maquina reinicia. Nada e gravado no disco.                              */
/* ------------------------------------------------------------------------- */
static int ram_caminho_permitido(const char *absoluto)
{
    if (!absoluto) return 0;
    if (strcmp(absoluto, VFS_RAM_ISO_USUARIO) == 0) return 1;
    if (strncmp(absoluto, VFS_RAM_ISO_USUARIO_PREFIXO,
                sizeof(VFS_RAM_ISO_USUARIO_PREFIXO) - 1) == 0) return 1;
    if (strcmp(absoluto, VFS_RAM_ISO_TPRA) == 0) return 1;
    if (strncmp(absoluto, VFS_RAM_ISO_TPRA_PREFIXO,
                sizeof(VFS_RAM_ISO_TPRA_PREFIXO) - 1) == 0) return 1;
    if (strcmp(absoluto, VFS_RAM_ISO_APLICATIVOS) == 0) return 1;
    return strncmp(absoluto, VFS_RAM_ISO_APLICATIVOS_PREFIXO,
                   sizeof(VFS_RAM_ISO_APLICATIVOS_PREFIXO) - 1) == 0;
}

/* Raizes da arvore RAM: ja existem no CD, nao sao criadas de novo. */
static int ram_caminho_raiz(const char *absoluto)
{
    return strcmp(absoluto, VFS_RAM_ISO_USUARIO) == 0 ||
           strcmp(absoluto, VFS_RAM_ISO_TPRA) == 0 ||
           strcmp(absoluto, VFS_RAM_ISO_APLICATIVOS) == 0;
}

static int ram_indice(const char *absoluto)
{
    for (int i = 0; i < VFS_RAM_MAXIMO; i++) {
        if (arquivos_ram[i].usado &&
            strcmp(arquivos_ram[i].caminho, absoluto) == 0)
            return i;
    }
    return -1;
}

static void ram_limpar(int indice)
{
    if (indice < 0 || indice >= VFS_RAM_MAXIMO) return;
    if (arquivos_ram[indice].dados) kfree(arquivos_ram[indice].dados);
    memset(&arquivos_ram[indice], 0, sizeof(arquivos_ram[indice]));
}

static int ram_criar(const char *absoluto, u32 tipo)
{
    int i = ram_indice(absoluto);
    if (i >= 0) return i;
    if (!ram_caminho_permitido(absoluto) ||
        ram_caminho_raiz(absoluto))
        return -1;
    if (tipo != VFS_TIPO_ARQUIVO && tipo != VFS_TIPO_DIR) return -1;
    for (i = 0; i < VFS_RAM_MAXIMO; i++) {
        if (arquivos_ram[i].usado) continue;
        memset(&arquivos_ram[i], 0, sizeof(arquivos_ram[i]));
        arquivos_ram[i].usado = 1;
        arquivos_ram[i].tipo = tipo;
        strncpy(arquivos_ram[i].caminho, absoluto, VFS_MAX_CAMINHO - 1);
        arquivos_ram[i].caminho[VFS_MAX_CAMINHO - 1] = 0;
        return i;
    }
    return -1;
}

static int ram_ler(int indice, u32 posicao, void *destino, u32 tamanho)
{
    if (indice < 0 || indice >= VFS_RAM_MAXIMO) return -1;
    arquivo_ram_t *r = &arquivos_ram[indice];
    if (!r->usado) return -1;
    if (posicao >= r->tamanho) return 0;
    u32 restante = r->tamanho - posicao;
    if (restante > tamanho) restante = tamanho;
    memcpy(destino, r->dados + posicao, restante);
    return (int)restante;
}

static int ram_escrever(int indice, u32 posicao, const void *origem,
                        u32 tamanho)
{
    if (indice < 0 || indice >= VFS_RAM_MAXIMO) return -1;
    arquivo_ram_t *r = &arquivos_ram[indice];
    if (!r->usado) return -1;
    if (posicao >= VFS_RAM_ARQUIVO_MAXIMO ||
        tamanho > VFS_RAM_ARQUIVO_MAXIMO - posicao)
        return -1;

    u32 fim = posicao + tamanho;
    if (fim > r->capacidade) {
        u32 nova = r->capacidade ? r->capacidade : 256;
        while (nova < fim) {
            if (nova > VFS_RAM_ARQUIVO_MAXIMO / 2) {
                nova = VFS_RAM_ARQUIVO_MAXIMO;
                break;
            }
            nova *= 2;
        }
        u8 *dados = (u8 *)krealloc(r->dados, nova);
        if (!dados) return -1;
        r->dados = dados;
        r->capacidade = nova;
    }
    if (posicao > r->tamanho)
        memset(r->dados + r->tamanho, 0, posicao - r->tamanho);
    if (tamanho) memcpy(r->dados + posicao, origem, tamanho);
    if (fim > r->tamanho) r->tamanho = fim;
    return (int)tamanho;
}

/* Acrescenta na listagem os arquivos RAM cujo pai e o diretorio pedido. */
static u32 ram_listar(const char *diretorio, vfs_info_t *saida, u32 maximo,
                      u32 inicio)
{
    char pai[VFS_MAX_CAMINHO];
    char nome[64];
    u32 qtd = inicio;
    for (int i = 0; i < VFS_RAM_MAXIMO && qtd < maximo; i++) {
        if (!arquivos_ram[i].usado) continue;
        if (!separar_pai(arquivos_ram[i].caminho, pai, nome)) continue;
        if (strcmp(pai, diretorio) != 0) continue;
        int repetido = 0;
        for (u32 j = 0; j < inicio; j++) {
            if (strcmp(saida[j].nome, nome) == 0) { repetido = 1; break; }
        }
        if (repetido) continue;
        memset(&saida[qtd], 0, sizeof(saida[qtd]));
        saida[qtd].inode = MAILOS_INODE_RAM | (u32)i;
        saida[qtd].tipo = arquivos_ram[i].tipo;
        saida[qtd].tamanho = arquivos_ram[i].tamanho;
        strncpy(saida[qtd].nome, nome, sizeof(saida[qtd].nome) - 1);
        qtd++;
    }
    return qtd;
}

/* 1 = a pasta RAM ainda tem filhos (nao pode ser removida). */
static int ram_tem_filhos(int indice)
{
    char prefixo[VFS_MAX_CAMINHO];
    u32 tamanho = (u32)strlen(arquivos_ram[indice].caminho);
    if (tamanho + 2 > VFS_MAX_CAMINHO) return 0;
    memcpy(prefixo, arquivos_ram[indice].caminho, tamanho);
    prefixo[tamanho] = '/';
    prefixo[tamanho + 1] = 0;
    for (int i = 0; i < VFS_RAM_MAXIMO; i++) {
        if (!arquivos_ram[i].usado || i == indice) continue;
        if (strncmp(arquivos_ram[i].caminho, prefixo, tamanho + 1) == 0)
            return 1;
    }
    return 0;
}

int vfs_abrir(const char *caminho, u32 flags)
{
    if (!caminho) return -1;
    char absoluto[VFS_MAX_CAMINHO];
    vfs_caminho_absoluto(caminho, absoluto, sizeof(absoluto));

    /* Primeiro a RAM: ela sombreia a ISO e aceita escrita/criacao. */
    int ram = ram_indice(absoluto);
    if (ram < 0 && (flags & VFS_CRIAR) &&
        ram_caminho_permitido(absoluto) &&
        !ram_caminho_raiz(absoluto))
        ram = ram_criar(absoluto, VFS_TIPO_ARQUIVO);
    if (ram >= 0) {
        if (arquivos_ram[ram].tipo == VFS_TIPO_DIR) return -1;
        if (flags & VFS_TRUNCAR) arquivos_ram[ram].tamanho = 0;
        for (int i = 0; i < VFS_MAX_ABERTOS; i++) {
            if (arquivos[i].usado) continue;
            memset(&arquivos[i], 0, sizeof(arquivos[i]));
            arquivos[i].usado = 1;
            arquivos[i].ram = 1;
            arquivos[i].inode = (u32)ram;
            arquivos[i].tipo = VFS_TIPO_ARQUIVO;
            arquivos[i].posicao = (flags & VFS_ANEXAR)
                                      ? arquivos_ram[ram].tamanho : 0;
            arquivos[i].flags = flags;
            arquivos[i].dispositivo = DISPOSITIVO_NENHUM;
            strncpy(arquivos[i].caminho, absoluto, VFS_MAX_CAMINHO - 1);
            arquivos[i].caminho[VFS_MAX_CAMINHO - 1] = 0;
            return i;
        }
        return -1;
    }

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
        memset(&arquivos[i], 0, sizeof(arquivos[i]));
        arquivos[i].usado = 1;
        arquivos[i].iso = 0;
        arquivos[i].ram = 0;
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
    if (a->ram) {
        int lido = ram_ler((int)a->inode, a->posicao, destino, tamanho);
        if (lido > 0) a->posicao += (u32)lido;
        return lido;
    }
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
    if (!a->usado) return -1;
    if (!(a->flags & VFS_ESCREVER)) return -1;
    if (a->ram) {
        if (a->flags & VFS_ANEXAR) {
            if (a->inode < VFS_RAM_MAXIMO)
                a->posicao = arquivos_ram[a->inode].tamanho;
        }
        int escrito = ram_escrever((int)a->inode, a->posicao, origem, tamanho);
        if (escrito > 0) a->posicao += (u32)escrito;
        return escrito;
    }
    if (a->iso) return -1;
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
    if (!caminho) return 0;
    char absoluto[VFS_MAX_CAMINHO];
    vfs_caminho_absoluto(caminho, absoluto, sizeof(absoluto));

    /* Arvore do usuario da ISO: arquivos e pastas ficam na RAM, nunca no
     * disco. */
    if (ram_caminho_permitido(absoluto) &&
        !ram_caminho_raiz(absoluto)) {
        if (tipo != VFS_TIPO_ARQUIVO && tipo != VFS_TIPO_DIR) return 0;
        if (vfs_existe(absoluto)) return 0;
        char pai[VFS_MAX_CAMINHO];
        char nome[64];
        vfs_info_t info;
        if (!separar_pai(absoluto, pai, nome)) return 0;
        if (!vfs_estat(pai, &info) || info.tipo != VFS_TIPO_DIR) return 0;
        return ram_criar(absoluto, tipo) >= 0;
    }

    if (!vfs_pronto) return 0;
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
    if (!caminho) return 0;
    char absoluto[VFS_MAX_CAMINHO];
    vfs_caminho_absoluto(caminho, absoluto, sizeof(absoluto));
    if (caminho_protegido(absoluto)) return 0;

    int ram = ram_indice(absoluto);
    if (ram >= 0) {
        if (arquivos_ram[ram].tipo == VFS_TIPO_DIR &&
            ram_tem_filhos(ram))
            return 0;
        ram_limpar(ram);
        return 1;
    }

    if (!vfs_pronto) return 0;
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

/* Move um item da RAM para outra pasta virtual (mantem o nome).
 * 0 ok, -1 invalido, -2 mesma pasta, -3 nome ocupado, -4 dentro dela mesma,
 * -5 fora da arvore do usuario. */
static int ram_mover(int indice, const char *destino)
{
    if (indice < 0 || indice >= VFS_RAM_MAXIMO ||
        !arquivos_ram[indice].usado)
        return -1;
    if (!ram_caminho_permitido(destino)) return -5;

    const char *origem = arquivos_ram[indice].caminho;
    char pai[VFS_MAX_CAMINHO];
    char nome[64];
    if (!separar_pai(origem, pai, nome)) return -1;
    if (strcmp(pai, destino) == 0) return -2;

    vfs_info_t info;
    if (!vfs_estat(destino, &info) || info.tipo != VFS_TIPO_DIR)
        return -1;

    char novo[VFS_MAX_CAMINHO];
    u32 tam_destino = (u32)strlen(destino);
    u32 tam_nome = (u32)strlen(nome);
    if (tam_destino + 1 + tam_nome + 1 > VFS_MAX_CAMINHO) return -1;
    strcpy(novo, destino);
    if (tam_destino > 1) strcat(novo, "/");
    strcat(novo, nome);

    u32 tam_origem = (u32)strlen(origem);
    if (arquivos_ram[indice].tipo == VFS_TIPO_DIR) {
        if (strcmp(destino, origem) == 0 ||
            (strncmp(destino, origem, tam_origem) == 0 &&
             destino[tam_origem] == '/'))
            return -4;
    }
    if (vfs_existe(novo)) return -3;

    u32 tam_novo = (u32)strlen(novo);
    /* valida todos os caminhos antes de alterar qualquer entrada */
    for (int i = 0; i < VFS_RAM_MAXIMO; i++) {
        if (!arquivos_ram[i].usado) continue;
        const char *caminho = arquivos_ram[i].caminho;
        int afetado = strcmp(caminho, origem) == 0 ||
                      (strncmp(caminho, origem, tam_origem) == 0 &&
                       caminho[tam_origem] == '/');
        if (!afetado) continue;
        u32 extra = (u32)strlen(caminho) - tam_origem;
        if (tam_novo + extra + 1 > VFS_MAX_CAMINHO) return -1;
        if (strcmp(caminho, origem) != 0) {
            char verificado[VFS_MAX_CAMINHO];
            strcpy(verificado, novo);
            strcat(verificado, caminho + tam_origem);
            if (vfs_existe(verificado)) return -3;
        }
    }

    for (int i = 0; i < VFS_RAM_MAXIMO; i++) {
        if (!arquivos_ram[i].usado) continue;
        const char *caminho = arquivos_ram[i].caminho;
        int afetado = strcmp(caminho, origem) == 0 ||
                      (strncmp(caminho, origem, tam_origem) == 0 &&
                       caminho[tam_origem] == '/');
        if (!afetado) continue;
        char temp[VFS_MAX_CAMINHO];
        strcpy(temp, novo);
        strcat(temp, caminho + tam_origem);
        strcpy(arquivos_ram[i].caminho, temp);
    }
    return 0;
}

/* Troca o nome de um item da RAM (pasta mantem os filhos).
 * 0 ok, -1 invalido, -2 o nome nao mudou, -3 nome ocupado. */
static int ram_renomear(int indice, const char *novo_nome)
{
    if (indice < 0 || indice >= VFS_RAM_MAXIMO ||
        !arquivos_ram[indice].usado)
        return -1;

    const char *origem = arquivos_ram[indice].caminho;
    char pai[VFS_MAX_CAMINHO];
    char nome[64];
    if (!separar_pai(origem, pai, nome)) return -1;
    if (strcmp(nome, novo_nome) == 0) return -2;

    char novo[VFS_MAX_CAMINHO];
    u32 tam_pai = (u32)strlen(pai);
    u32 tam_nome = (u32)strlen(novo_nome);
    if (tam_pai + (tam_pai > 1 ? 1 : 0) + tam_nome + 1 > VFS_MAX_CAMINHO)
        return -1;
    strcpy(novo, pai);
    if (tam_pai > 1) strcat(novo, "/");
    strcat(novo, novo_nome);
    if (vfs_existe(novo)) return -3;

    u32 tam_origem = (u32)strlen(origem);
    u32 tam_novo = (u32)strlen(novo);
    /* valida todos os caminhos antes de alterar qualquer entrada */
    for (int i = 0; i < VFS_RAM_MAXIMO; i++) {
        if (!arquivos_ram[i].usado) continue;
        const char *caminho = arquivos_ram[i].caminho;
        int afetado = strcmp(caminho, origem) == 0 ||
                      (strncmp(caminho, origem, tam_origem) == 0 &&
                       caminho[tam_origem] == '/');
        if (!afetado) continue;
        u32 extra = (u32)strlen(caminho) - tam_origem;
        if (tam_novo + extra + 1 > VFS_MAX_CAMINHO) return -1;
        if (strcmp(caminho, origem) != 0) {
            char verificado[VFS_MAX_CAMINHO];
            strcpy(verificado, novo);
            strcat(verificado, caminho + tam_origem);
            if (vfs_existe(verificado)) return -3;
        }
    }

    for (int i = 0; i < VFS_RAM_MAXIMO; i++) {
        if (!arquivos_ram[i].usado) continue;
        const char *caminho = arquivos_ram[i].caminho;
        int afetado = strcmp(caminho, origem) == 0 ||
                      (strncmp(caminho, origem, tam_origem) == 0 &&
                       caminho[tam_origem] == '/');
        if (!afetado) continue;
        char temp[VFS_MAX_CAMINHO];
        strcpy(temp, novo);
        strcat(temp, caminho + tam_origem);
        strcpy(arquivos_ram[i].caminho, temp);
    }
    return 0;
}

/* Move um item para a pasta destino (o nome e mantido).
 * 0 ok, -1 invalido, -2 mesma pasta, -3 nome ocupado, -4 destino dentro da
 * propria pasta, -5 fora da arvore /usuario (raiz somente leitura). */
int vfs_mover(const char *origem, const char *destino)
{
    if (!origem || !destino) return -1;
    char abs_origem[VFS_MAX_CAMINHO];
    char abs_destino[VFS_MAX_CAMINHO];
    vfs_caminho_absoluto(origem, abs_origem, sizeof(abs_origem));
    vfs_caminho_absoluto(destino, abs_destino, sizeof(abs_destino));
    if (caminho_protegido(abs_origem)) return -5;

    int ram = ram_indice(abs_origem);
    if (ram >= 0) return ram_mover(ram, abs_destino);
    if (caminho_da_iso(abs_origem)) return -5; /* CD somente leitura */
    if (!vfs_pronto) return -1;

    /* /usuario e a raiz gravavel do usuario */
    if (strcmp(abs_origem, "/usuario") == 0 ||
        strncmp(abs_origem, "/usuario/", 9) != 0)
        return -5;
    if (strcmp(abs_destino, "/usuario") != 0 &&
        strncmp(abs_destino, "/usuario/", 9) != 0)
        return -5;

    char pai_caminho[VFS_MAX_CAMINHO];
    char nome[64];
    if (!separar_pai(abs_origem, pai_caminho, nome)) return -1;
    u32 pai_origem, tipo_origem;
    u32 inode_destino, tipo_destino;
    if (!resolver(pai_caminho, &pai_origem, &tipo_origem) ||
        tipo_origem != VFS_TIPO_DIR)
        return -1;
    if (!resolver(abs_destino, &inode_destino, &tipo_destino) ||
        tipo_destino != VFS_TIPO_DIR)
        return -1;
    if (pai_origem == inode_destino) return -2;

    int r = ultra_mover(pai_origem, nome, inode_destino);
    if (r == -2) return -2;
    if (r == -3) return -4;
    if (r == -4) return -3;
    if (r <= 0) return -1;
    return 0;
}

/* Troca o nome de um item dentro da propria pasta (pasta mantem os filhos).
 * 0 ok, -1 invalido, -2 o nome nao mudou, -3 nome ocupado, -5 fora da arvore
 * /usuario (raiz e pastas de sistema somente leitura). */
int vfs_renomear(const char *caminho, const char *novo_nome)
{
    if (!caminho || !nome_simples_valido(novo_nome)) return -1;
    char absoluto[VFS_MAX_CAMINHO];
    vfs_caminho_absoluto(caminho, absoluto, sizeof(absoluto));
    if (caminho_protegido(absoluto)) return -5;

    int ram = ram_indice(absoluto);
    if (ram >= 0) return ram_renomear(ram, novo_nome);
    if (caminho_da_iso(absoluto)) return -5; /* CD somente leitura */
    if (!vfs_pronto) return -1;

    /* nao permite renomear a propria pasta /usuario */
    if (strncmp(absoluto, "/usuario/", 9) != 0) return -5;

    char pai_caminho[VFS_MAX_CAMINHO];
    char nome[64];
    if (!separar_pai(absoluto, pai_caminho, nome)) return -1;
    u32 pai, tipo_pai;
    if (!resolver(pai_caminho, &pai, &tipo_pai) || tipo_pai != VFS_TIPO_DIR)
        return -1;

    int r = ultra_renomear(pai, nome, novo_nome);
    if (r == -2) return -2;
    if (r == -3) return -3;
    if (r <= 0) return -1;
    return 0;
}

int vfs_estat(const char *caminho, vfs_info_t *saida)
{
    if (!caminho || !saida) return 0;
    char absoluto[VFS_MAX_CAMINHO];
    vfs_caminho_absoluto(caminho, absoluto, sizeof(absoluto));

    int ram = ram_indice(absoluto);
    if (ram >= 0) {
        char pai[VFS_MAX_CAMINHO];
        char nome[64];
        memset(saida, 0, sizeof(*saida));
        saida->inode = MAILOS_INODE_RAM | (u32)ram;
        saida->tipo = arquivos_ram[ram].tipo;
        saida->tamanho = arquivos_ram[ram].tamanho;
        if (separar_pai(absoluto, pai, nome))
            strncpy(saida->nome, nome, sizeof(saida->nome) - 1);
        return 1;
    }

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
    if (caminho_da_iso(absoluto)) {
        int total = iso9660_listar(relativo_da_iso(absoluto), saida, maximo);
        if (total < 0) total = 0;
        return (int)ram_listar(absoluto, saida, maximo, (u32)total);
    }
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

/* copia um arquivo da ISO montada (/iso) para o disco Ultra */
static int instalar_da_iso(const char *origem_iso, const char *destino);

/* Copia TODOS os arquivos de uma pasta da ISO para uma pasta do disco.
 * Assim o instalador nunca fica desatualizado: qualquer app ou biblioteca
 * novo que entra na ISO entra tambem no sistema instalado. desvio_nome /
 * desvio_destino (opcional) mandam um arquivo para outro destino (ex.: a
 * fonte do console fica em /fontes). Retorno: 1 ok, 0 erro. */
static int instalar_pasta_da_iso(const char *pasta_iso, const char *pasta_disco,
                                 const char *desvio_nome,
                                 const char *desvio_destino)
{
    vfs_info_t entradas[32];
    char caminho_lista[100];
    char relativo[100];
    char destino[100];
    int total;

    if (strlen(pasta_iso) + 6 >= sizeof(caminho_lista)) return 0;
    strcpy(caminho_lista, "/iso/");
    strcat(caminho_lista, pasta_iso);
    total = vfs_listar_diretorio(caminho_lista, entradas, 32);
    if (total < 0) return 0;
    for (int i = 0; i < total; i++) {
        if (entradas[i].tipo != VFS_TIPO_ARQUIVO) continue;
        entradas[i].nome[sizeof(entradas[i].nome) - 1] = 0;
        if (!entradas[i].nome[0]) continue;
        if (strlen(pasta_iso) + 1 + strlen(entradas[i].nome) >= sizeof(relativo))
            continue;
        strcpy(relativo, pasta_iso);
        strcat(relativo, "/");
        strcat(relativo, entradas[i].nome);
        if (desvio_nome && strcmp(entradas[i].nome, desvio_nome) == 0) {
            if (strlen(desvio_destino) >= sizeof(destino)) continue;
            strcpy(destino, desvio_destino);
        } else {
            if (strlen(pasta_disco) + 1 + strlen(entradas[i].nome) >=
                sizeof(destino))
                continue;
            strcpy(destino, pasta_disco);
            strcat(destino, "/");
            strcat(destino, entradas[i].nome);
        }
        if (!instalar_da_iso(relativo, destino)) return 0;
    }
    return 1;
}

/* copia um arquivo da ISO montada (/iso) para o disco Ultra */
static int instalar_da_iso(const char *origem_iso, const char *destino)
{
    char caminho[100];
    if (strlen(origem_iso) + 6 >= sizeof(caminho)) return 0;
    strcpy(caminho, "/iso/");
    strcat(caminho, origem_iso);
    int entrada = vfs_abrir(caminho, VFS_LER);
    if (entrada < 0) return 0;
    if (vfs_existe(destino)) vfs_remover(destino);
    if (!vfs_criar(destino, VFS_TIPO_ARQUIVO)) { vfs_fechar(entrada); return 0; }
    int saida = vfs_abrir(destino, VFS_ESCREVER);
    if (saida < 0) { vfs_fechar(entrada); return 0; }
    u8 buffer[512];
    int ok = 1;
    for (;;) {
        int lido = vfs_ler(entrada, buffer, sizeof(buffer));
        if (lido < 0) { ok = 0; break; }
        if (lido == 0) break;
        if (!escrever_tudo(saida, buffer, (u32)lido)) { ok = 0; break; }
    }
    vfs_fechar(saida);
    vfs_fechar(entrada);
    return ok;
}

/* le um arquivo da ISO para um buffer (area de boot) */
static int ler_da_iso(const char *origem_iso, u8 *destino, u32 maximo)
{
    char caminho[100];
    if (strlen(origem_iso) + 6 >= sizeof(caminho)) return -1;
    strcpy(caminho, "/iso/");
    strcat(caminho, origem_iso);
    int fd = vfs_abrir(caminho, VFS_LER);
    if (fd < 0) return -1;
    u32 total = 0;
    while (total < maximo) {
        int lido = vfs_ler(fd, destino + total, maximo - total);
        if (lido < 0) { vfs_fechar(fd); return -1; }
        if (lido == 0) break;
        total += (u32)lido;
    }
    vfs_fechar(fd);
    return (int)total;
}

int vfs_instalar_sistema(const char *nome)
{
    if (!vfs_pronto || !disco_montado_global || !nome) return -1;
    if (strcmp(nome, disco_montado_global->nome) != 0) return -1;
    /* so faz sentido com a ISO disponivel: e de la que vem os arquivos.
     * (o shell tambem so oferece "instalar" quando iniciado pela ISO) */
    if (!bootinfo_origem_iso()) return -2;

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
     * nos blocos reservados): bootloaders vem da ISO, nucleo/shell da imagem
     * em execucao. E isso que faz o disco.img iniciar sozinho. */
    static u8 buf_inimin[TAMANHO_SETOR];
    static u8 buf_inicio[ULTRA_BOOT_ESTAGIO2_SETORES * TAMANHO_SETOR];
    int tam_inimin = ler_da_iso("inicio/disco/inimin.disk", buf_inimin, sizeof(buf_inimin));
    int tam_inicio = ler_da_iso("inicio/disco/inicio.disk", buf_inicio, sizeof(buf_inicio));
    if (tam_inimin <= 0 || tam_inicio <= 0) return -2;
    if (!ultra_instalar_boot(buf_inimin, (u32)tam_inimin,
                             buf_inicio, (u32)tam_inicio,
                             (const u8 *)nucleo_endereco, tamanho_nucleo,
                             (const u8 *)shell_endereco, tamanho_shell)) {
        return -2;
    }

    /* estrutura de pastas do disco (sem inicio/iso: o boot do CD fica so na
     * ISO): nucleo/, usr/, fontes/, disco/, docs/, imagem/, sapp/ e
     * atualização/ (destino dos pacotes baixados pela internet) */
    if (vfs_existe("/mailos.krn")) vfs_remover("/mailos.krn");
    if (vfs_existe("/shell.usr")) vfs_remover("/shell.usr");
    static const char *const pastas[] = {
        "/nucleo", "/usr", "/fontes", "/disco", "/docs", "/atualização",
        "/imagem", "/sapp", "/usuario", "/usuario/docs", "/tpra",
        "/aplicativos"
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
    /* pastas do sistema: copia tudo o que a ISO traz (a versao em uso) */
    if (!instalar_pasta_da_iso("sapp", "/sapp", 0, 0)) return -2;
    if (!instalar_pasta_da_iso("usr", "/usr", "mailos-12x24.fnt",
                               "/fontes/mailos-12x24.fnt")) return -2;
    if (!instalar_pasta_da_iso("imagem", "/imagem", 0, 0)) return -2;
    if (!instalar_pasta_da_iso("docs", "/docs", 0, 0)) return -2;
    /* copias dos bootloaders de disco: o "instalar" tambem os grava nos
     * setores de boot; aqui ficam como arquivos visiveis em /disco (mesmo
     * destino que o pacote de atualizacao usa) */
    if (!instalar_pasta_da_iso("inicio/disco", "/disco", 0, 0)) return -2;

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

/* ------------------------------------------------------------------ */
/* Aplicativos externos (.app): listar, instalar e remover            */
/*                                                                    */
/* .sapp sao NATIVOS do sistema (pasta sapp/). .app sao aplicativos    */
/* EXTERNOS, guardados na pasta aplicativos/ da raiz. Pela ISO a pasta */
/* fica na RAM: instalar funciona, mas some ao reiniciar; no disco     */
/* fica gravado de verdade.                                           */
/* ------------------------------------------------------------------ */
static int termina_com(const char *texto, const char *sufixo)
{
    if (!texto || !sufixo) return 0;
    u32 t = (u32)strlen(texto);
    u32 s = (u32)strlen(sufixo);
    if (s > t) return 0;
    return strcmp(texto + t - s, sufixo) == 0;
}

/* Pastas dos aplicativos no meio de boot atual. */
static const char *raiz_apps_nativos(void)
{
    return bootinfo_origem_iso() ? "/iso/sapp" : "/sapp";
}

static const char *raiz_apps_externos(void)
{
    return bootinfo_origem_iso() ? "/iso/aplicativos" : "/aplicativos";
}

/* pasta + "/" + nome; 0 = nao coube. */
static int caminho_de_app(char *saida, u32 tamanho, const char *pasta,
                          const char *nome)
{
    u32 p = (u32)strlen(pasta);
    u32 n = (u32)strlen(nome);
    if (p + 1 + n + 1 > tamanho) return 0;
    memcpy(saida, pasta, p);
    saida[p] = '/';
    memcpy(saida + p + 1, nome, n + 1);
    return 1;
}

/* Acrescenta a listagem os arquivos da pasta com a extensao pedida. */
static u32 apps_da_pasta(const char *pasta, const char *extensao, u32 nativo,
                         info_app_t *saida, u32 maximo, u32 qtd)
{
    vfs_info_t entradas[MAILOS_APPS_MAXIMO];
    int total = vfs_listar_diretorio(pasta, entradas, MAILOS_APPS_MAXIMO);
    for (int i = 0; i < total && qtd < maximo; i++) {
        if (entradas[i].tipo != VFS_TIPO_ARQUIVO) continue;
        entradas[i].nome[sizeof(entradas[i].nome) - 1] = 0;
        if (!termina_com(entradas[i].nome, extensao)) continue;
        memset(&saida[qtd], 0, sizeof(saida[qtd]));
        strncpy(saida[qtd].nome, entradas[i].nome,
                sizeof(saida[qtd].nome) - 1);
        saida[qtd].tamanho = entradas[i].tamanho;
        saida[qtd].nativo = nativo;
        qtd++;
    }
    return qtd;
}

int vfs_listar_apps(info_app_t *saida, u32 maximo)
{
    if (!saida || !maximo) return -1;
    if (maximo > MAILOS_APPS_MAXIMO) maximo = MAILOS_APPS_MAXIMO;
    u32 qtd = apps_da_pasta(raiz_apps_nativos(), ".sapp", 1, saida, maximo, 0);
    qtd = apps_da_pasta(raiz_apps_externos(), ".app", 0, saida, maximo, qtd);
    /* nativos primeiro, cada grupo em ordem alfabetica */
    for (u32 i = 0; i < qtd; i++) {
        for (u32 j = i + 1; j < qtd; j++) {
            int troca = saida[j].nativo != saida[i].nativo
                            ? saida[j].nativo > saida[i].nativo
                            : strcmp(saida[j].nome, saida[i].nome) < 0;
            if (troca) {
                info_app_t tmp = saida[i];
                saida[i] = saida[j];
                saida[j] = tmp;
            }
        }
    }
    return (int)qtd;
}

/* Tamanho maximo do fluxo de um .comp: o pior caso do LZSS e 9 bits para
 * cada 8 bytes (todos literais) - nada maior que isso e valido. */
#define COMP_COMPACTADO_MAX ((MAILOS_APP_TAMANHO_MAX / 8u) * 9u + 16u)

/* Instala um .app embalado em .comp: o cabecalho traz o nome de destino
 * (sempre *.app) e o fluxo LZSS e descompactado para a pasta dos apps
 * externos. Retorno: os mesmos codigos de vfs_instalar_app. */
static int instalar_app_comp(const char *origem, char *nome_salvo,
                             u32 tamanho_nome)
{
    u8 cabecalho[COMP_CABECALHO_TAMANHO];
    comp_cabecalho_t info;
    char destino[VFS_MAX_CAMINHO];
    u8 *compactado = NULL;
    u8 *original = NULL;
    int fd_origem;
    int fd_destino;
    u32 tamanho = 0;
    u32 soma = 0;
    int resultado = 0;

    fd_origem = vfs_abrir(origem, VFS_LER);
    if (fd_origem < 0) return -2;
    if (vfs_ler(fd_origem, cabecalho, sizeof(cabecalho)) !=
            (int)sizeof(cabecalho) ||
        comp_cabecalho_ler(cabecalho, &info) != 0 ||
        !nome_simples_valido(info.nome) || !termina_com(info.nome, ".app") ||
        info.tamanho_original > MAILOS_APP_TAMANHO_MAX ||
        info.tamanho_compactado > COMP_COMPACTADO_MAX) {
        vfs_fechar(fd_origem);
        return -2;
    }

    operacao_progresso(0, 2, MAILOS_OPERACAO_FASE_INSTALAR);
    compactado = (u8 *)kmalloc(info.tamanho_compactado);
    original = (u8 *)kmalloc(info.tamanho_original);
    if (!compactado || !original) { resultado = -4; goto fim; }
    if (vfs_ler(fd_origem, compactado, info.tamanho_compactado) !=
        (int)info.tamanho_compactado) {
        resultado = -2;
        goto fim;
    }
    if (!comp_descompactar(compactado, info.tamanho_compactado, original,
                           info.tamanho_original, &tamanho, &soma) ||
        tamanho != info.tamanho_original || soma != info.soma) {
        resultado = -4;
        goto fim;
    }
    operacao_progresso(1, 2, MAILOS_OPERACAO_FASE_INSTALAR);

    if (!caminho_de_app(destino, sizeof(destino), raiz_apps_externos(),
                        info.nome)) {
        resultado = -1;
        goto fim;
    }
    if (vfs_existe(destino)) vfs_remover(destino);
    fd_destino = vfs_abrir(destino, VFS_ESCREVER | VFS_CRIAR | VFS_TRUNCAR);
    if (fd_destino < 0) { resultado = -3; goto fim; }
    if (!escrever_tudo(fd_destino, original, tamanho)) {
        vfs_fechar(fd_destino);
        vfs_remover(destino);
        resultado = -4;
        goto fim;
    }
    vfs_fechar(fd_destino);
    vfs_sincronizar();
    operacao_progresso(2, 2, MAILOS_OPERACAO_FASE_INSTALAR);
    if (nome_salvo && tamanho_nome) {
        strncpy(nome_salvo, info.nome, tamanho_nome - 1);
        nome_salvo[tamanho_nome - 1] = 0;
    }

fim:
    if (compactado) kfree(compactado);
    if (original) kfree(original);
    vfs_fechar(fd_origem);
    return resultado;
}

int vfs_instalar_app(const char *origem, char *nome_salvo, u32 tamanho_nome)
{
    static u8 buffer[4096];
    char absoluto[VFS_MAX_CAMINHO];
    char destino[VFS_MAX_CAMINHO];
    const char *nome;
    int fd_origem, fd_destino;
    u32 total = 0;
    int ok = 1;

    if (!origem || !*origem) return -1;
    vfs_caminho_absoluto(origem, absoluto, sizeof(absoluto));
    nome = strrchr(absoluto, '/');
    nome = nome ? nome + 1 : absoluto;
    if (!nome_simples_valido(nome)) return -1;
    /* .comp: arquivo compactado do sistema; o .app vem dentro */
    if (termina_com(nome, ".comp"))
        return instalar_app_comp(absoluto, nome_salvo, tamanho_nome);
    if (!termina_com(nome, ".app")) return -1;

    if (!caminho_de_app(destino, sizeof(destino), raiz_apps_externos(), nome))
        return -1;
    if (strcmp(absoluto, destino) == 0) return -1;   /* ja esta na pasta */

    fd_origem = vfs_abrir(absoluto, VFS_LER);
    if (fd_origem < 0) return -2;

    if (vfs_existe(destino)) vfs_remover(destino);
    fd_destino = vfs_abrir(destino, VFS_ESCREVER | VFS_CRIAR | VFS_TRUNCAR);
    if (fd_destino < 0) {
        vfs_fechar(fd_origem);
        return -3;
    }

    for (;;) {
        int lido = vfs_ler(fd_origem, buffer, sizeof(buffer));
        if (lido < 0) { ok = 0; break; }
        if (lido == 0) break;
        if (vfs_escrever(fd_destino, buffer, (u32)lido) != lido) { ok = 0; break; }
        total += (u32)lido;
        if (total > MAILOS_APP_TAMANHO_MAX) { ok = 0; break; }
    }
    vfs_fechar(fd_destino);
    vfs_fechar(fd_origem);

    if (!ok || total == 0) {
        vfs_remover(destino);
        return -4;
    }
    vfs_sincronizar();
    if (nome_salvo && tamanho_nome) {
        strncpy(nome_salvo, nome, tamanho_nome - 1);
        nome_salvo[tamanho_nome - 1] = 0;
    }
    return 0;
}

int vfs_remover_app(const char *nome)
{
    char caminho[VFS_MAX_CAMINHO];
    if (!nome || !nome_simples_valido(nome) || !termina_com(nome, ".app"))
        return -1;
    if (!caminho_de_app(caminho, sizeof(caminho), raiz_apps_externos(), nome))
        return -1;
    if (!vfs_existe(caminho)) return -2;
    if (!vfs_remover(caminho)) return -3;
    vfs_sincronizar();
    return 0;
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

/* Nome de entrada do pacote: caminho relativo sem "." nem ".." em nenhum
 * componente. Isso impede que um pacote escape para fora da arvore (ex.:
 * "sapp/../../usuario/docs/x") e alcance dados do usuario. */
static int nome_pacote_valido(const char *nome)
{
    if (!nome || !*nome || nome[0] == '/') return 0;
    const char *p = nome;
    while (*p) {
        while (*p == '/') p++;
        const char *inicio = p;
        while (*p && *p != '/') p++;
        u32 n = (u32)(p - inicio);
        if (n == 1 && inicio[0] == '.') return 0;
        if (n == 2 && inicio[0] == '.' && inicio[1] == '.') return 0;
    }
    return 1;
}

/* REGRA DO PROJETO: o que muda na ISO muda no disco pela atualizacao.
 * Cada entrada do pacote e gravada no disco no MESMO caminho relativo que
 * tem na ISO (ex.: usr/shell.usr -> /usr/shell.usr; novo/x -> /novo/x),
 * com as excecoes de layout que o "instalar" fixa (fontes/ e disco/) e
 * duas exclusoes: manifesto.txt (metadado do pacote) e inicio/iso/ (boot
 * do CD, so serve na ISO). Nomes antigos seguem aceitos para os pacotes
 * ja publicados. */
static const char *destino_do_pacote(const char *nome)
{
    static char destino[128];
    if (strcmp(nome, "manifesto.txt") == 0) return NULL;
    if (strncmp(nome, "inicio/iso/", 11) == 0) return NULL;
    /* excecoes de layout do disco (mesmos lugares que o "instalar" usa) */
    if (strcmp(nome, "usr/mailos-12x24.fnt") == 0 ||
        strcmp(nome, "fontes/mailos-12x24.fnt") == 0) return "/fontes/mailos-12x24.fnt";
    if (strcmp(nome, "inicio/disco/inimin.disk") == 0 ||
        strcmp(nome, "disco/inimin.disk") == 0) return "/disco/inimin.disk";
    if (strcmp(nome, "inicio/disco/inicio.disk") == 0 ||
        strcmp(nome, "disco/inicio.disk") == 0) return "/disco/inicio.disk";
    /* todo o resto: igual a ISO */
    if (strlen(nome) + 2 > sizeof(destino)) return NULL;
    destino[0] = '/';
    strcpy(destino + 1, nome);
    /* /usuario e do usuario: a atualizacao nunca grava nem apaga ali, para
     * nenhum arquivo criado pelo usuario sumir (mesmo que o pacote traga
     * um caminho com esse nome) */
    if (caminho_do_usuario(destino)) return NULL;
    return destino;
}

/* cria as pastas intermediarias de um caminho absoluto (/novo/sub/arq) */
static int garantir_pasta(const char *caminho)
{
    char parcial[128];
    u32 n = (u32)strlen(caminho);
    if (n >= sizeof(parcial)) return 0;
    memcpy(parcial, caminho, n + 1);
    for (u32 i = 1; i < n; i++) {
        if (parcial[i] != '/') continue;
        parcial[i] = 0;
        if (!vfs_existe(parcial) && !vfs_criar(parcial, VFS_TIPO_DIR)) return 0;
        parcial[i] = '/';
    }
    return 1;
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
    int total_entradas = 0;
    for (;;) {
        entrada_tar_t entrada;
        int r = tar_ler_cabecalho(&fonte, &entrada);
        if (r < 0) { valido = 0; break; }
        if (r == 0) break;
        total_entradas++;
        if (!nome_pacote_valido(entrada.nome)) { valido = 0; break; }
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

    /* as pastas de destino sao criadas sob demanda (garantir_pasta), igual a
     * ISO: qualquer caminho novo do pacote chega no disco sem lista fixa */

    /* passada 2: substitui os arquivos e captura as imagens de boot */
    u8 *buf_inimin = NULL, *buf_inicio = NULL, *buf_nucleo = NULL, *buf_shell = NULL;
    u32 tam_inimin = 0, tam_inicio = 0, tam_nucleo = 0, tam_shell = 0;
    int ok = 1;
    int entradas_lidas = 0;
    if (!fonte_abrir_pacote(caminho, &fonte)) return -3;
    for (;;) {
        entrada_tar_t entrada;
        int r = tar_ler_cabecalho(&fonte, &entrada);
        if (r < 0) { ok = 0; break; }
        if (r == 0) break;
        entradas_lidas++;
        operacao_progresso((u32)entradas_lidas, (u32)total_entradas,
                           MAILOS_OPERACAO_FASE_INSTALAR);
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
            if (!garantir_pasta(destino)) { ok = 0; break; }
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

/* ------------------------------------------------------------------ */
/* Atualizacao pendente: o pacote e baixado na hora, mas so e aplicado  */
/* quando o sistema reinicia - a sessao em uso continua normalmente.   */
/* ------------------------------------------------------------------ */
#define ATUALIZACAO_PENDENTE "/atualização/PENDENTE.TXT"

int vfs_marcar_atualizacao_pendente(const char *nome)
{
    if (!vfs_pronto || !disco_montado_global || !nome || !*nome) return -1;
    if (vfs_existe(ATUALIZACAO_PENDENTE)) vfs_remover(ATUALIZACAO_PENDENTE);
    if (!vfs_criar(ATUALIZACAO_PENDENTE, VFS_TIPO_ARQUIVO)) return -1;
    int fd = vfs_abrir(ATUALIZACAO_PENDENTE, VFS_ESCREVER);
    if (fd < 0) return -1;
    int ok = escrever_tudo(fd, (const u8 *)nome, (u32)strlen(nome));
    vfs_fechar(fd);
    vfs_sincronizar();
    return ok ? 0 : -1;
}

/* Nome do pacote pendente; 0 = nenhum. */
int vfs_atualizacao_pendente(char *saida, u32 tamanho)
{
    int fd, lido;
    if (!vfs_pronto || !disco_montado_global || !saida || tamanho < 2) return 0;
    saida[0] = 0;
    if (!vfs_existe(ATUALIZACAO_PENDENTE)) return 0;
    fd = vfs_abrir(ATUALIZACAO_PENDENTE, VFS_LER);
    if (fd < 0) return 0;
    lido = vfs_ler(fd, saida, tamanho - 1);
    vfs_fechar(fd);
    if (lido <= 0) { saida[0] = 0; return 0; }
    saida[lido] = 0;
    while (lido > 0 && (saida[lido - 1] == '\n' || saida[lido - 1] == '\r'))
        saida[--lido] = 0;
    return lido > 0;
}

/* Aplica a atualizacao pendente (chamado antes de reiniciar).
 * Retorno: 0 = nao havia nada; 1 = aplicou; negativo = erro. */
int vfs_aplicar_pendente(void)
{
    char nome[64];
    int r;
    if (!vfs_atualizacao_pendente(nome, sizeof(nome))) return 0;
    r = vfs_aplicar_pacote(nome);
    if (r == 0) {
        vfs_remover(ATUALIZACAO_PENDENTE);
        vfs_sincronizar();
        return 1;
    }
    return r;
}
