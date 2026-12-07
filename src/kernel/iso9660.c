/* Mailos Beta v0.1 - leitor ISO9660 sobre a ISO carregada na memoria
 *
 * O estagio 2 de CD carrega a ISO inteira para a memoria e o nucleo a le
 * aqui (somente leitura): listar diretorios, consultar entradas e ler
 * arquivos. O VFS expoe essa arvore em /iso quando o sistema foi iniciado
 * pela ISO (o disco Ultra continua acessivel nos caminhos normais).
 *
 * Nomes: usa o descritor Joliet (UCS-2) quando existe, senao o primario
 * (texto 8.3 maiusculo, sem ";1").
 */
#include "iso9660.h"
#include "string.h"

#define ISO_SETOR 2048u

static const u8 *iso_imagem;
static u32 iso_tamanho;
static u32 iso_raiz_lba;
static u32 iso_raiz_tamanho;
static int iso_joliet;      /* 1 = nomes do descritor Joliet (UCS-2) */
static int iso_pronto;

static u32 iso_ler32(const u8 *p)
{
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) |
           ((u32)p[3] << 24);
}

/* [lba, lba+bytes) cabe na imagem carregada? */
static int iso_setor_valido(u32 lba, u32 bytes)
{
    if (!iso_imagem) return 0;
    if (lba > iso_tamanho / ISO_SETOR) return 0;
    return bytes <= iso_tamanho - lba * ISO_SETOR;
}

static int iso_maiuscula(int c)
{
    return (c >= 'a' && c <= 'z') ? c - 32 : c;
}

static int iso_nome_igual(const char *a, const char *b)
{
    while (*a && *b) {
        if (iso_maiuscula((unsigned char)*a) != iso_maiuscula((unsigned char)*b))
            return 0;
        a++;
        b++;
    }
    return *a == *b;
}

/* Converte o identificador do registro para texto ASCII terminado em 0. */
static void iso_nome_registro(const u8 *registro, char *saida, int maximo)
{
    int tam = registro[32];
    const u8 *nome = registro + 33;
    int n = 0;
    if (maximo <= 0) return;
    if (iso_joliet) {
        /* Joliet e UCS-2 (UTF-16): converte para UTF-8, preservando os
         * acentos portugueses (antes tudo >= 128 virava '?'). */
        for (int i = 0; i + 1 < tam && n + 3 < maximo; i += 2) {
            unsigned int c = ((unsigned int)nome[i] << 8) | nome[i + 1];
            if (c == 0) break;
            if (c < 0x80) {
                saida[n++] = (char)c;
            } else if (c < 0x800) {
                saida[n++] = (char)(0xC0 | (c >> 6));
                saida[n++] = (char)(0x80 | (c & 0x3F));
            } else if (c >= 0xD800 && c <= 0xDFFF) {
                saida[n++] = '?';   /* par substituto: simplifica */
            } else {
                saida[n++] = (char)(0xE0 | (c >> 12));
                saida[n++] = (char)(0x80 | ((c >> 6) & 0x3F));
                saida[n++] = (char)(0x80 | (c & 0x3F));
            }
        }
    } else {
        for (int i = 0; i < tam && n < maximo - 1; i++) {
            if (nome[i] == ';') break;             /* remove ";1" */
            saida[n++] = (char)nome[i];
        }
        while (n > 1 && saida[n - 1] == '.') n--;  /* diretorios "USR." */
    }
    saida[n] = 0;
    /* Joliet tambem pode trazer o sufixo de versao */
    for (int i = 0; i + 1 < n; i++) {
        if (saida[i] == ';' && saida[i + 1] >= '0' && saida[i + 1] <= '9') {
            saida[i] = 0;
            break;
        }
    }
}

static int iso_eh_ponto(const char *nome)
{
    return nome[0] == '.' && (nome[1] == 0 || (nome[1] == '.' && nome[2] == 0));
}

/* Percorre os registros do diretorio (lba, tamanho). destino devolve:
 * 1 continua, 0 para (achou), -1 erro. Retorno: 1 terminou, 0 parou, -1 erro. */
static int iso_percorrer(u32 lba, u32 tamanho,
                         int (*destino)(const u8 *, void *), void *contexto)
{
    u32 setores;
    if (!iso_setor_valido(lba, tamanho)) return -1;
    setores = (tamanho + ISO_SETOR - 1) / ISO_SETOR;
    for (u32 s = 0; s < setores; s++) {
        const u8 *setor = iso_imagem + (lba + s) * ISO_SETOR;
        u32 limite = tamanho - s * ISO_SETOR;
        u32 posicao = 0;
        if (limite > ISO_SETOR) limite = ISO_SETOR;
        while (posicao < limite) {
            u8 comprimento = setor[posicao];
            int r;
            if (!comprimento) break;      /* resto do setor sem registros */
            if (posicao + comprimento > limite) return -1;
            r = destino(setor + posicao, contexto);
            if (r < 0) return -1;
            if (r == 0) return 0;
            posicao += comprimento;
        }
    }
    return 1;
}

typedef struct {
    const char *nome;
    u32 lba, tamanho, tipo;
    char encontrado[64];
    int achou;
} iso_busca_t;

static int iso_callback_busca(const u8 *registro, void *contexto)
{
    iso_busca_t *busca = (iso_busca_t *)contexto;
    char nome[64];
    iso_nome_registro(registro, nome, sizeof(nome));
    if (iso_eh_ponto(nome)) return 1;
    if (!iso_nome_igual(nome, busca->nome)) return 1;
    busca->lba = iso_ler32(registro + 2);
    busca->tamanho = iso_ler32(registro + 10);
    busca->tipo = (registro[25] & 0x02) ? MAILOS_TIPO_DIRETORIO
                                       : MAILOS_TIPO_ARQUIVO;
    strncpy(busca->encontrado, nome, sizeof(busca->encontrado) - 1);
    busca->achou = 1;
    return 0;
}

/* Resolve um caminho relativo a raiz ("", "/", "usr", "/usr/docs").
 * Retorno: 1 achou, 0 nao existe. */
static int iso_resolver(const char *caminho, u32 *lba, u32 *tamanho, u32 *tipo,
                        u32 *pai, char *nome)
{
    u32 atual_lba = iso_raiz_lba;
    u32 atual_tam = iso_raiz_tamanho;
    u32 atual_tipo = MAILOS_TIPO_DIRETORIO;
    u32 atual_pai = iso_raiz_lba;
    char atual_nome[64] = "iso";
    const char *p = caminho;

    while (*p == '/') p++;
    while (*p) {
        char componente[64];
        int n = 0;
        iso_busca_t busca;
        while (*p && *p != '/' && n < (int)sizeof(componente) - 1)
            componente[n++] = *p++;
        componente[n] = 0;
        while (*p == '/') p++;
        if (!componente[0]) continue;
        memset(&busca, 0, sizeof(busca));
        busca.nome = componente;
        if (iso_percorrer(atual_lba, atual_tam, iso_callback_busca, &busca) < 0)
            return 0;
        if (!busca.achou) return 0;
        atual_pai = atual_lba;
        atual_lba = busca.lba;
        atual_tam = busca.tamanho;
        atual_tipo = busca.tipo;
        strncpy(atual_nome, busca.encontrado, sizeof(atual_nome) - 1);
    }
    if (lba) *lba = atual_lba;
    if (tamanho) *tamanho = atual_tam;
    if (tipo) *tipo = atual_tipo;
    if (pai) *pai = atual_pai;
    if (nome) strncpy(nome, atual_nome, 64);
    return 1;
}

int iso9660_iniciar(const void *imagem, u32 tamanho)
{
    iso_pronto = 0;
    iso_joliet = 0;
    iso_imagem = 0;
    if (!imagem || tamanho < 18 * ISO_SETOR) return 0;
    iso_imagem = (const u8 *)imagem;
    iso_tamanho = tamanho;

    const u8 *pvd = iso_imagem + 16 * ISO_SETOR;
    if (pvd[0] != 1 || memcmp(pvd + 1, "CD001", 5) != 0) return 0;
    u32 lba = iso_ler32(pvd + 156 + 2);
    u32 tam = iso_ler32(pvd + 156 + 10);

    /* Joliet: descritor secundario com a sequencia de escape "%/...".
     * Ele nao fica num setor fixo (o registro de boot El Torito ocupa o 17),
     * entao percorre os descritores ate o terminador (tipo 255). */
    const u8 *joliet = 0;
    for (u32 setor = 16; setor < 24; setor++) {
        const u8 *desc = iso_imagem + setor * ISO_SETOR;
        if (setor * ISO_SETOR + ISO_SETOR > iso_tamanho) break;
        if (memcmp(desc + 1, "CD001", 5) != 0) break;
        if (desc[0] == 0xFF) break;
        if (desc[0] == 2 && desc[88] == '%' && desc[89] == '/') joliet = desc;
    }
    if (joliet) {
        u32 lba_j = iso_ler32(joliet + 156 + 2);
        u32 tam_j = iso_ler32(joliet + 156 + 10);
        if (iso_setor_valido(lba_j, tam_j) && tam_j) {
            iso_joliet = 1;
            lba = lba_j;
            tam = tam_j;
        }
    }
    if (!tam || !iso_setor_valido(lba, tam)) return 0;
    iso_raiz_lba = lba;
    iso_raiz_tamanho = tam;
    iso_pronto = 1;
    return 1;
}

int iso9660_ativo(void)
{
    return iso_pronto;
}

typedef struct {
    vfs_info_t *saida;
    u32 maximo;
    u32 qtd;
    u32 lba_pai;
} iso_lista_t;

static int iso_callback_lista(const u8 *registro, void *contexto)
{
    iso_lista_t *lista = (iso_lista_t *)contexto;
    char nome[64];
    iso_nome_registro(registro, nome, sizeof(nome));
    if (iso_eh_ponto(nome)) return 1;
    if (!nome[0]) return 1;
    if (lista->qtd >= lista->maximo) return 0;
    vfs_info_t *info = &lista->saida[lista->qtd];
    memset(info, 0, sizeof(*info));
    info->inode = iso_ler32(registro + 2);
    info->tipo = (registro[25] & 0x02) ? MAILOS_TIPO_DIRETORIO
                                      : MAILOS_TIPO_ARQUIVO;
    info->tamanho = iso_ler32(registro + 10);
    info->pai = lista->lba_pai;
    strncpy(info->nome, nome, sizeof(info->nome) - 1);
    lista->qtd++;
    return 1;
}

int iso9660_listar(const char *caminho, vfs_info_t *saida, u32 maximo)
{
    u32 lba, tamanho, tipo;
    iso_lista_t lista;
    if (!iso_pronto || !saida || !maximo) return -1;
    if (!iso_resolver(caminho, &lba, &tamanho, &tipo, 0, 0)) return -2;
    if (tipo != MAILOS_TIPO_DIRETORIO) return -2;
    memset(&lista, 0, sizeof(lista));
    lista.saida = saida;
    lista.maximo = maximo;
    lista.lba_pai = lba;
    if (iso_percorrer(lba, tamanho, iso_callback_lista, &lista) < 0) return -1;
    return (int)lista.qtd;
}

int iso9660_estat(const char *caminho, vfs_info_t *saida)
{
    u32 lba, tamanho, tipo, pai;
    char nome[64];
    if (!iso_pronto || !saida) return 0;
    if (!iso_resolver(caminho, &lba, &tamanho, &tipo, &pai, nome)) return 0;
    memset(saida, 0, sizeof(*saida));
    saida->inode = lba;
    saida->tipo = tipo;
    saida->tamanho = tamanho;
    saida->pai = pai;
    strncpy(saida->nome, nome, sizeof(saida->nome) - 1);
    return 1;
}

int iso9660_ler(const char *caminho, u32 deslocamento, void *destino,
                u32 tamanho)
{
    u32 lba, tam, tipo;
    if (!iso_pronto || !destino || !tamanho) return 0;
    if (!iso_resolver(caminho, &lba, &tam, &tipo, 0, 0)) return -1;
    if (tipo == MAILOS_TIPO_DIRETORIO) return -1;
    if (deslocamento >= tam) return 0;
    if (tamanho > tam - deslocamento) tamanho = tam - deslocamento;
    if (!iso_setor_valido(lba, deslocamento + tamanho)) return -1;
    memcpy(destino, iso_imagem + lba * ISO_SETOR + deslocamento, tamanho);
    return (int)tamanho;
}
