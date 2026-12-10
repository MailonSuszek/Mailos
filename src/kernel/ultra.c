/* Mailos Beta v0.1 - UltraFS
 * Sistema de arquivos proprio do Mailos: superbloco, bitmap de blocos,
 * tabela de inodes de tamanho fixo e arquivos com alocacao contigua.
 */
#include "ultra.h"
#include "disco.h"
#include "heap.h"
#include "string.h"
#include "console.h"
#include "printf.h"
#include "timer.h"

#define INODES_POR_BLOCO (TAMANHO_SETOR / ULTRA_TAMANHO_INODE)
#define ENTRADAS_POR_BLOCO (TAMANHO_SETOR / ULTRA_TAMANHO_ENTRADA)

static dispositivo_bloco_t *dispositivo_ultra;
static superbloco_ultra_t superbloco;
static info_ultra_t informacao;
static int montado;
static u32 dica_blocos;


static int ler_bloco(u32 bloco, void *destino)
{
    return cache_ler(dispositivo_ultra, bloco, destino);
}

static int gravar_bloco(u32 bloco, const void *origem)
{
    return cache_escrever(dispositivo_ultra, bloco, origem);
}

static int gravar_superbloco(void)
{
    superbloco.blocos_livres = informacao.blocos_livres;
    /* bloco 1: o bloco 0 e o setor de boot (inimin.disk), nunca o superbloco */
    return gravar_bloco(ULTRA_BLOCO_SUPERBLOCO, &superbloco);
}

static int ler_bitmap(u32 indice_bloco, u8 *mapa)
{
    u32 bloco = superbloco.inicio_bitmap + indice_bloco;
    return ler_bloco(bloco, mapa);
}

static int gravar_bitmap(u32 indice_bloco, const u8 *mapa)
{
    u32 bloco = superbloco.inicio_bitmap + indice_bloco;
    return gravar_bloco(bloco, mapa);
}

static int bloco_ocupado(u32 bloco)
{
    if (bloco >= superbloco.total_blocos) return 1;
    u8 mapa[TAMANHO_SETOR];
    u32 grupo = bloco / (TAMANHO_SETOR * 8);
    if (!ler_bitmap(grupo, mapa)) return 1;
    u32 bit = bloco % (TAMANHO_SETOR * 8);
    return (mapa[bit / 8] >> (bit % 8)) & 1;
}

static int marcar_bloco(u32 bloco, int usado)
{
    if (bloco >= superbloco.total_blocos) return 0;
    u8 mapa[TAMANHO_SETOR];
    u32 grupo = bloco / (TAMANHO_SETOR * 8);
    if (!ler_bitmap(grupo, mapa)) return 0;
    u32 bit = bloco % (TAMANHO_SETOR * 8);
    u8 mascara = (u8)(1u << (bit % 8));
    int antes = (mapa[bit / 8] & mascara) != 0;
    if (usado) mapa[bit / 8] |= mascara;
    else mapa[bit / 8] &= (u8)~mascara;
    if (!gravar_bitmap(grupo, mapa)) return 0;
    if (usado && !antes) {
        if (informacao.blocos_livres) informacao.blocos_livres--;
    } else if (!usado && antes) {
        informacao.blocos_livres++;
    }
    return 1;
}

static u32 alocar_sequencia(u32 quantidade)
{
    if (!quantidade) return 0;
    if (informacao.blocos_livres < quantidade) return 0;

    u32 total = superbloco.total_blocos;
    u32 inicio = 0;
    u32 contagem = 0;
    u8 mapa[TAMANHO_SETOR];
    u32 grupo_carregado = 0xFFFFFFFFu;

    for (u32 bloco = dica_blocos; bloco < total; bloco++) {
        u32 grupo = bloco / (TAMANHO_SETOR * 8);
        if (grupo != grupo_carregado) {
            if (!ler_bitmap(grupo, mapa)) return 0;
            grupo_carregado = grupo;
        }
        u32 bit = bloco % (TAMANHO_SETOR * 8);
        int ocupado = (mapa[bit / 8] >> (bit % 8)) & 1;
        if (ocupado) {
            contagem = 0;
            continue;
        }
        if (!contagem) inicio = bloco;
        contagem++;
        if (contagem == quantidade) {
            for (u32 i = 0; i < quantidade; i++) {
                if (!marcar_bloco(inicio + i, 1)) return 0;
            }
            dica_blocos = inicio + quantidade;
            gravar_superbloco();
            return inicio;
        }
    }
    return 0;
}

static void liberar_sequencia(u32 inicio, u32 quantidade)
{
    for (u32 i = 0; i < quantidade; i++) marcar_bloco(inicio + i, 0);
    if (inicio < dica_blocos) dica_blocos = inicio;
    gravar_superbloco();
}

static int inode_para_bloco(u32 numero, u32 *bloco, u32 *deslocamento)
{
    if (!numero || numero >= superbloco.total_inodes) return 0;
    u32 indice = numero / INODES_POR_BLOCO;
    *bloco = superbloco.inicio_inodes + indice;
    *deslocamento = (numero % INODES_POR_BLOCO) * ULTRA_TAMANHO_INODE;
    return 1;
}

int ultra_ler_inode(u32 numero, inode_ultra_t *saida)
{
    u32 bloco, deslocamento;
    if (!saida || !inode_para_bloco(numero, &bloco, &deslocamento)) return 0;
    u8 buffer[TAMANHO_SETOR];
    if (!ler_bloco(bloco, buffer)) return 0;
    memcpy(saida, buffer + deslocamento, ULTRA_TAMANHO_INODE);
    return 1;
}

int ultra_gravar_inode(u32 numero, const inode_ultra_t *inode)
{
    u32 bloco, deslocamento;
    if (!inode || !inode_para_bloco(numero, &bloco, &deslocamento)) return 0;
    u8 buffer[TAMANHO_SETOR];
    if (!ler_bloco(bloco, buffer)) return 0;
    memcpy(buffer + deslocamento, inode, ULTRA_TAMANHO_INODE);
    return gravar_bloco(bloco, buffer);
}

static u32 alocar_inode(void)
{
    for (u32 numero = 2; numero < superbloco.total_inodes; numero++) {
        inode_ultra_t inode;
        if (ultra_ler_inode(numero, &inode) && inode.tipo == ULTRA_LIVRE) return numero;
    }
    return 0;
}

static int garantir_blocos(u32 numero, inode_ultra_t *inode, u32 necessarios)
{
    if (inode->blocos >= necessarios) return 1;
    u32 extras = necessarios - inode->blocos;

    if (!inode->inicio) {
        u32 inicio = alocar_sequencia(necessarios);
        if (!inicio) return 0;
        inode->inicio = inicio;
        inode->blocos = necessarios;
        u8 zero[TAMANHO_SETOR];
        memset(zero, 0, TAMANHO_SETOR);
        for (u32 i = 0; i < necessarios; i++) gravar_bloco(inicio + i, zero);
        return 1;
    }

    /* tenta crescer no lugar */
    int livre = 1;
    for (u32 i = 0; i < extras; i++) {
        if (bloco_ocupado(inode->inicio + inode->blocos + i)) { livre = 0; break; }
    }
    if (livre) {
        for (u32 i = 0; i < extras; i++) {
            if (!marcar_bloco(inode->inicio + inode->blocos + i, 1)) return 0;
        }
        u8 zero[TAMANHO_SETOR];
        memset(zero, 0, TAMANHO_SETOR);
        for (u32 i = 0; i < extras; i++) {
            gravar_bloco(inode->inicio + inode->blocos + i, zero);
        }
        inode->blocos = necessarios;
        gravar_superbloco();
        return 1;
    }

    /* realoca uma sequencia maior e copia os dados */
    u32 novo_inicio = alocar_sequencia(necessarios);
    if (!novo_inicio) return 0;
    u8 buffer[TAMANHO_SETOR];
    for (u32 i = 0; i < inode->blocos; i++) {
        if (ler_bloco(inode->inicio + i, buffer)) gravar_bloco(novo_inicio + i, buffer);
    }
    u8 zero[TAMANHO_SETOR];
    memset(zero, 0, TAMANHO_SETOR);
    for (u32 i = inode->blocos; i < necessarios; i++) gravar_bloco(novo_inicio + i, zero);
    liberar_sequencia(inode->inicio, inode->blocos);
    inode->inicio = novo_inicio;
    inode->blocos = necessarios;
    (void)numero;
    return 1;
}

int ultra_ler(u32 numero, u32 deslocamento, void *destino, u32 tamanho)
{
    inode_ultra_t inode;
    if (!montado || !ultra_ler_inode(numero, &inode)) return 0;
    if (inode.tipo != ULTRA_ARQUIVO && inode.tipo != ULTRA_DISPOSITIVO) return 0;
    if (deslocamento >= inode.tamanho) return 0;
    if (deslocamento + tamanho > inode.tamanho) tamanho = inode.tamanho - deslocamento;

    u8 *saida = (u8 *)destino;
    u32 restante = tamanho;
    while (restante) {
        u32 bloco_relativo = deslocamento / TAMANHO_SETOR;
        u32 dentro = deslocamento % TAMANHO_SETOR;
        u32 lote = TAMANHO_SETOR - dentro;
        if (lote > restante) lote = restante;
        if (bloco_relativo >= inode.blocos) break;
        u8 buffer[TAMANHO_SETOR];
        if (!ler_bloco(inode.inicio + bloco_relativo, buffer)) break;
        memcpy(saida, buffer + dentro, lote);
        saida += lote;
        deslocamento += lote;
        restante -= lote;
    }
    return (int)(tamanho - restante);
}

int ultra_escrever(u32 numero, u32 deslocamento, const void *origem, u32 tamanho)
{
    inode_ultra_t inode;
    if (!montado || !ultra_ler_inode(numero, &inode)) return 0;
    if (inode.tipo == ULTRA_DIRETORIO) return 0;
    if (!tamanho) return 0;

    u32 necessario = (deslocamento + tamanho + TAMANHO_SETOR - 1) / TAMANHO_SETOR;
    if (!garantir_blocos(numero, &inode, necessario)) return 0;

    const u8 *entrada = (const u8 *)origem;
    u32 restante = tamanho;
    while (restante) {
        u32 bloco_relativo = deslocamento / TAMANHO_SETOR;
        u32 dentro = deslocamento % TAMANHO_SETOR;
        u32 lote = TAMANHO_SETOR - dentro;
        if (lote > restante) lote = restante;
        u8 buffer[TAMANHO_SETOR];
        if (!ler_bloco(inode.inicio + bloco_relativo, buffer)) return 0;
        memcpy(buffer + dentro, entrada, lote);
        if (!gravar_bloco(inode.inicio + bloco_relativo, buffer)) return 0;
        entrada += lote;
        deslocamento += lote;
        restante -= lote;
    }
    if (deslocamento > inode.tamanho) inode.tamanho = deslocamento;
    inode.modificado = timer_segundos();
    ultra_gravar_inode(numero, &inode);
    return (int)tamanho;
}

int ultra_truncar(u32 numero)
{
    inode_ultra_t inode;
    if (!montado || !ultra_ler_inode(numero, &inode)) return 0;
    if (inode.inicio && inode.blocos) liberar_sequencia(inode.inicio, inode.blocos);
    inode.inicio = 0;
    inode.blocos = 0;
    inode.tamanho = 0;
    inode.modificado = timer_segundos();
    return ultra_gravar_inode(numero, &inode);
}

int ultra_listar(u32 diretorio, u32 indice, entrada_ultra_t *saida)
{
    inode_ultra_t inode;
    if (!montado || !saida || !ultra_ler_inode(diretorio, &inode)) return 0;
    if (inode.tipo != ULTRA_DIRETORIO) return 0;
    u32 total_entradas = inode.tamanho / ULTRA_TAMANHO_ENTRADA;
    if (indice >= total_entradas) return 0;

    u32 deslocamento = indice * ULTRA_TAMANHO_ENTRADA;
    u8 buffer[TAMANHO_SETOR];
    u32 bloco_relativo = deslocamento / TAMANHO_SETOR;
    if (bloco_relativo >= inode.blocos) return 0;
    if (!ler_bloco(inode.inicio + bloco_relativo, buffer)) return 0;
    memcpy(saida, buffer + (deslocamento % TAMANHO_SETOR), ULTRA_TAMANHO_ENTRADA);
    if (!saida->inode) return 2; /* entrada vazia, mas ainda ha espaco */
    return 1;
}

int ultra_encontrar(u32 pai, const char *nome, u32 *numero)
{
    inode_ultra_t dir;
    if (!montado || !nome || !ultra_ler_inode(pai, &dir)) return 0;
    if (dir.tipo != ULTRA_DIRETORIO) return 0;
    u32 total_entradas = dir.tamanho / ULTRA_TAMANHO_ENTRADA;
    for (u32 i = 0; i < total_entradas; i++) {
        entrada_ultra_t entrada;
        int r = ultra_listar(pai, i, &entrada);
        if (r <= 0) break;
        if (r == 2) continue;
        if (strcmp(entrada.nome, nome) == 0) {
            if (numero) *numero = entrada.inode;
            return 1;
        }
    }
    return 0;
}

static int adicionar_entrada(u32 pai, const char *nome, u32 numero, u32 tipo)
{
    inode_ultra_t dir;
    if (!ultra_ler_inode(pai, &dir)) return 0;
    if (dir.tipo != ULTRA_DIRETORIO) return 0;

    u32 entradas = dir.tamanho / ULTRA_TAMANHO_ENTRADA;
    u32 indice_livre = entradas;
    for (u32 i = 0; i < entradas; i++) {
        entrada_ultra_t entrada;
        int r = ultra_listar(pai, i, &entrada);
        if (r == 2) { indice_livre = i; break; }
    }

    u32 necessario = ((indice_livre + 1) * ULTRA_TAMANHO_ENTRADA + TAMANHO_SETOR - 1) / TAMANHO_SETOR;
    if (!garantir_blocos(pai, &dir, necessario)) return 0;

    entrada_ultra_t entrada;
    memset(&entrada, 0, sizeof(entrada));
    entrada.inode = numero;
    entrada.tipo = tipo;
    strncpy(entrada.nome, nome, ULTRA_MAX_NOME);
    entrada.nome[ULTRA_MAX_NOME] = 0;

    u32 deslocamento = indice_livre * ULTRA_TAMANHO_ENTRADA;
    u32 bloco_relativo = deslocamento / TAMANHO_SETOR;
    u32 dentro = deslocamento % TAMANHO_SETOR;
    u8 buffer[TAMANHO_SETOR];
    if (!ler_bloco(dir.inicio + bloco_relativo, buffer)) return 0;
    memcpy(buffer + dentro, &entrada, ULTRA_TAMANHO_ENTRADA);
    if (!gravar_bloco(dir.inicio + bloco_relativo, buffer)) return 0;

    if (deslocamento + ULTRA_TAMANHO_ENTRADA > dir.tamanho) {
        dir.tamanho = deslocamento + ULTRA_TAMANHO_ENTRADA;
    }
    dir.modificado = timer_segundos();
    return ultra_gravar_inode(pai, &dir);
}

int ultra_criar(u32 pai, const char *nome, u32 tipo, u32 *numero_saida)
{
    if (!montado || !nome || !*nome || strlen(nome) > ULTRA_MAX_NOME) return 0;
    if (tipo != ULTRA_ARQUIVO && tipo != ULTRA_DIRETORIO) return 0;
    u32 existente;
    if (ultra_encontrar(pai, nome, &existente)) return 0;

    u32 numero = alocar_inode();
    if (!numero) return 0;

    inode_ultra_t inode;
    memset(&inode, 0, sizeof(inode));
    inode.tipo = tipo;
    inode.pai = pai;
    inode.criado = timer_segundos();
    inode.modificado = inode.criado;
    strncpy(inode.nome, nome, 63);
    if (!ultra_gravar_inode(numero, &inode)) return 0;
    if (!adicionar_entrada(pai, nome, numero, tipo)) {
        inode.tipo = ULTRA_LIVRE;
        ultra_gravar_inode(numero, &inode);
        return 0;
    }
    if (numero_saida) *numero_saida = numero;
    return 1;
}

int ultra_remover(u32 pai, const char *nome)
{
    inode_ultra_t dir, inode;
    if (!montado || !nome || !ultra_ler_inode(pai, &dir)) return 0;
    if (dir.tipo != ULTRA_DIRETORIO) return 0;

    u32 total_entradas = dir.tamanho / ULTRA_TAMANHO_ENTRADA;
    for (u32 i = 0; i < total_entradas; i++) {
        entrada_ultra_t entrada;
        int r = ultra_listar(pai, i, &entrada);
        if (r <= 0) break;
        if (r == 2 || strcmp(entrada.nome, nome) != 0) continue;
        if (!ultra_ler_inode(entrada.inode, &inode)) return 0;
        if (inode.tipo == ULTRA_DIRETORIO && inode.tamanho > 0) {
            /* permite apenas diretorios vazios */
            for (u32 j = 0; j < inode.tamanho / ULTRA_TAMANHO_ENTRADA; j++) {
                entrada_ultra_t filho;
                if (ultra_listar(entrada.inode, j, &filho) == 1) return -2;
            }
        }
        if (inode.inicio && inode.blocos) liberar_sequencia(inode.inicio, inode.blocos);

        u32 numero_inode = entrada.inode;
        entrada.inode = 0;
        entrada.tipo = 0;
        memset(entrada.nome, 0, sizeof(entrada.nome));
        u32 deslocamento = i * ULTRA_TAMANHO_ENTRADA;
        u8 buffer[TAMANHO_SETOR];
        if (!ler_bloco(dir.inicio + deslocamento / TAMANHO_SETOR, buffer)) return 0;
        memcpy(buffer + deslocamento % TAMANHO_SETOR, &entrada, ULTRA_TAMANHO_ENTRADA);
        gravar_bloco(dir.inicio + deslocamento / TAMANHO_SETOR, buffer);

        inode.tipo = ULTRA_LIVRE;
        inode.tamanho = 0;
        inode.inicio = 0;
        inode.blocos = 0;
        ultra_gravar_inode(numero_inode, &inode);
        /* A exclusao so e confirmada depois de chegar ao disco: o cache e
         * write-back e, sem esta sincronizacao, um reinicio sem
         * desligamento limpo descarta a mudanca e o arquivo reaparece. */
        ultra_sincronizar();
        return 1;
    }
    return 0;
}

int ultra_mover(u32 pai_origem, const char *nome, u32 pai_destino)
{
    inode_ultra_t dir_origem, dir_destino, inode;
    if (!montado || !nome || !*nome) return 0;
    if (!ultra_ler_inode(pai_origem, &dir_origem)) return 0;
    if (!ultra_ler_inode(pai_destino, &dir_destino)) return 0;
    if (dir_origem.tipo != ULTRA_DIRETORIO ||
        dir_destino.tipo != ULTRA_DIRETORIO)
        return 0;
    if (pai_origem == pai_destino) return -2;

    u32 total_entradas = dir_origem.tamanho / ULTRA_TAMANHO_ENTRADA;
    for (u32 i = 0; i < total_entradas; i++) {
        entrada_ultra_t entrada;
        int r = ultra_listar(pai_origem, i, &entrada);
        if (r <= 0) break;
        if (r == 2 || strcmp(entrada.nome, nome) != 0) continue;
        if (!ultra_ler_inode(entrada.inode, &inode)) return 0;

        /* um diretorio nao pode ser movido para dentro dele mesmo */
        if (inode.tipo == ULTRA_DIRETORIO) {
            u32 atual = pai_destino;
            u32 passos = 0;
            while (atual && atual != ULTRA_INODE_RAIZ && passos < 4096) {
                if (atual == entrada.inode) return -3;
                inode_ultra_t pai;
                if (!ultra_ler_inode(atual, &pai)) break;
                atual = pai.pai;
                passos++;
            }
            if (atual == entrada.inode) return -3;
        }
        if (ultra_encontrar(pai_destino, nome, NULL)) return -4;

        /* adiciona no destino antes de remover da origem: se algo falhar,
         * o item continua acessivel na origem */
        if (!adicionar_entrada(pai_destino, nome, entrada.inode, inode.tipo))
            return 0;

        u32 deslocamento = i * ULTRA_TAMANHO_ENTRADA;
        u8 buffer[TAMANHO_SETOR];
        u32 bloco = dir_origem.inicio + deslocamento / TAMANHO_SETOR;
        if (!ler_bloco(bloco, buffer)) return 0;
        memset(buffer + deslocamento % TAMANHO_SETOR, 0,
               ULTRA_TAMANHO_ENTRADA);
        if (!gravar_bloco(bloco, buffer)) return 0;

        inode.pai = pai_destino;
        inode.modificado = timer_segundos();
        if (!ultra_gravar_inode(entrada.inode, &inode)) return 0;
        ultra_sincronizar();
        return 1;
    }
    return 0;
}

/* Troca o nome de um item dentro do proprio diretorio.
 * 1 ok, 0 invalido/nao encontrado, -2 o nome nao mudou, -3 nome ocupado. */
int ultra_renomear(u32 pai, const char *nome, const char *novo_nome)
{
    inode_ultra_t dir, inode;
    if (!montado || !nome || !*nome || !novo_nome || !*novo_nome) return 0;
    if (strlen(novo_nome) > ULTRA_MAX_NOME) return 0;
    if (strchr(novo_nome, '/') || strcmp(novo_nome, ".") == 0 ||
        strcmp(novo_nome, "..") == 0)
        return 0;
    if (!ultra_ler_inode(pai, &dir)) return 0;
    if (dir.tipo != ULTRA_DIRETORIO) return 0;
    if (strcmp(nome, novo_nome) == 0) return -2;
    if (ultra_encontrar(pai, novo_nome, NULL)) return -3;

    u32 total_entradas = dir.tamanho / ULTRA_TAMANHO_ENTRADA;
    for (u32 i = 0; i < total_entradas; i++) {
        entrada_ultra_t entrada;
        int r = ultra_listar(pai, i, &entrada);
        if (r <= 0) break;
        if (r == 2 || strcmp(entrada.nome, nome) != 0) continue;
        if (!ultra_ler_inode(entrada.inode, &inode)) return 0;

        /* renomeia a entrada do diretorio e o nome guardado no inode */
        memset(entrada.nome, 0, sizeof(entrada.nome));
        strncpy(entrada.nome, novo_nome, sizeof(entrada.nome) - 1);

        u32 deslocamento = i * ULTRA_TAMANHO_ENTRADA;
        u8 buffer[TAMANHO_SETOR];
        u32 bloco = dir.inicio + deslocamento / TAMANHO_SETOR;
        if (!ler_bloco(bloco, buffer)) return 0;
        memcpy(buffer + deslocamento % TAMANHO_SETOR, &entrada,
               ULTRA_TAMANHO_ENTRADA);
        if (!gravar_bloco(bloco, buffer)) return 0;

        memset(inode.nome, 0, sizeof(inode.nome));
        strncpy(inode.nome, novo_nome, sizeof(inode.nome) - 1);
        inode.modificado = timer_segundos();
        if (!ultra_gravar_inode(entrada.inode, &inode)) return 0;
        ultra_sincronizar();
        return 1;
    }
    return 0;
}

void ultra_sincronizar(void)
{
    if (!montado) return;
    gravar_superbloco();
    cache_sincronizar();
}


u32 ultra_raiz(void) { return superbloco.raiz; }

static int geometria_valida(const superbloco_ultra_t *sb, dispositivo_bloco_t *d)
{
    if (sb->magia != ULTRA_MAGIA || sb->versao != ULTRA_VERSAO) return 0;
    if (sb->tamanho_bloco != TAMANHO_SETOR) return 0;
    if (sb->total_blocos != d->setores) return 0;
    if (sb->inicio_bitmap < 2 || sb->blocos_bitmap < 1) return 0;
    if (sb->inicio_inodes < sb->inicio_bitmap + sb->blocos_bitmap) return 0;
    if (sb->inicio_inodes + sb->blocos_inodes != ULTRA_BOOT_INICIO) return 0;
    if (sb->inicio_dados != ULTRA_BOOT_INICIO + ULTRA_BOOT_RESERVA) return 0;
    if (sb->inicio_dados >= sb->total_blocos) return 0;
    if (sb->raiz < 1 || sb->raiz >= sb->total_inodes) return 0;
    return 1;
}

int ultra_montar(dispositivo_bloco_t *dispositivo)
{
    if (!dispositivo) return 0;
    dispositivo_ultra = dispositivo;
    montado = 0;
    if (!ler_bloco(ULTRA_BLOCO_SUPERBLOCO, &superbloco)) return 0;
    if (!geometria_valida(&superbloco, dispositivo)) return 0;

    informacao.total_blocos = superbloco.total_blocos;
    informacao.blocos_livres = superbloco.blocos_livres;
    informacao.tamanho_bloco = superbloco.tamanho_bloco;
    informacao.total_inodes = superbloco.total_inodes;
    strncpy(informacao.nome, superbloco.nome, sizeof(informacao.nome) - 1);
    dica_blocos = superbloco.inicio_dados;
    montado = 1;
    return 1;
}

int ultra_formatar(dispositivo_bloco_t *dispositivo)
{
    if (!dispositivo || dispositivo->setores < 4096) return 0;
    dispositivo_ultra = dispositivo;
    montado = 0;

    u32 total = dispositivo->setores;
    u32 inicio_bitmap = ULTRA_BLOCO_SUPERBLOCO + 1;
    u32 blocos_bitmap = 16;
    u32 inicio_inodes = inicio_bitmap + blocos_bitmap;
    u32 total_inodes = 1024;
    u32 blocos_inodes = (total_inodes * ULTRA_TAMANHO_INODE + TAMANHO_SETOR - 1) / TAMANHO_SETOR;
    /* reserva de boot (cabecalho + estagio 2 + nucleo + shell) entre os
     * inodes e os dados: os arquivos nunca ocupam esses blocos */
    u32 inicio_boot = inicio_inodes + blocos_inodes;
    u32 inicio_dados = inicio_boot + ULTRA_BOOT_RESERVA;
    if (inicio_dados + 8 >= total) return 0;

    memset(&superbloco, 0, sizeof(superbloco));
    superbloco.magia = ULTRA_MAGIA;
    superbloco.versao = ULTRA_VERSAO;
    superbloco.tamanho_bloco = TAMANHO_SETOR;
    superbloco.total_blocos = total;
    superbloco.inicio_bitmap = inicio_bitmap;
    superbloco.blocos_bitmap = blocos_bitmap;
    superbloco.inicio_inodes = inicio_inodes;
    superbloco.total_inodes = total_inodes;
    superbloco.blocos_inodes = blocos_inodes;
    superbloco.inicio_dados = inicio_dados;
    superbloco.raiz = ULTRA_INODE_RAIZ;
    superbloco.criado = timer_segundos();
    superbloco.modificado = superbloco.criado;
    strcpy(superbloco.nome, "Ultra");

    /* bitmap: marca superbloco, bitmap, inodes e raiz (disco vazio, sem arquivos) */
    u8 mapa[TAMANHO_SETOR];
    u32 usados_iniciais = inicio_dados + 4;
    for (u32 grupo = 0; grupo < blocos_bitmap; grupo++) {
        memset(mapa, 0, sizeof(mapa));
        for (u32 i = 0; i < TAMANHO_SETOR * 8; i++) {
            u32 bloco = grupo * TAMANHO_SETOR * 8 + i;
            if (bloco < usados_iniciais) mapa[i / 8] |= (u8)(1u << (i % 8));
        }
        gravar_bitmap(grupo, mapa);
    }
    informacao.blocos_livres = total - usados_iniciais;
    informacao.total_blocos = total;
    informacao.total_inodes = total_inodes;
    cache_sincronizar();

    /* tabela de inodes zerada, em blocos de 4 KB */
    u8 zeros[4096];
    memset(zeros, 0, sizeof(zeros));
    for (u32 bloco = inicio_inodes; bloco < inicio_inodes + blocos_inodes; bloco += 8) {
        u32 lote = blocos_inodes - (bloco - inicio_inodes);
        if (lote > 8) lote = 8;
        disco_escrever(dispositivo, bloco, lote, zeros);
    }

    /* setor de boot e cabecalho/estagio 2 zerados: disco recem-formatado
     * nao inicia o sistema (sem assinatura AA55) ate o comando "instalar" */
    disco_escrever(dispositivo, ULTRA_BLOCO_BOOT, 1, zeros);
    disco_escrever(dispositivo, ULTRA_BOOT_CABECALHO_BLOCO, 8, zeros);
    disco_escrever(dispositivo, ULTRA_BOOT_CABECALHO_BLOCO + 8, 1, zeros);

    /* dados da raiz zerados (nenhum arquivo criado na formatacao) */
    disco_escrever(dispositivo, inicio_dados, 4, zeros);
    cache_invalidar(dispositivo);

    inode_ultra_t raiz;
    memset(&raiz, 0, sizeof(raiz));
    raiz.tipo = ULTRA_DIRETORIO;
    raiz.pai = ULTRA_INODE_RAIZ;
    raiz.inicio = inicio_dados;
    raiz.blocos = 4;
    raiz.criado = superbloco.criado;
    raiz.modificado = superbloco.criado;
    strcpy(raiz.nome, "/");

    montado = 1;
    dica_blocos = inicio_dados + 4;
    if (!ultra_gravar_inode(ULTRA_INODE_RAIZ, &raiz)) { montado = 0; return 0; }
    gravar_superbloco();

    /* disco formatado e deixado vazio: nenhum arquivo e criado aqui */
    ultra_sincronizar();
    return 1;
}

int ultra_disco_tem_ultra(dispositivo_bloco_t *dispositivo)
{
    if (!dispositivo || !dispositivo->presente) return 0;
    u8 buffer[TAMANHO_SETOR];
    if (!cache_ler(dispositivo, ULTRA_BLOCO_SUPERBLOCO, buffer)) return 0;
    superbloco_ultra_t sb;
    memcpy(&sb, buffer, sizeof(sb));
    return geometria_valida(&sb, dispositivo);
}

int ultra_disco_tem_boot(dispositivo_bloco_t *dispositivo)
{
    if (!dispositivo || !dispositivo->presente) return 0;
    u8 setor[TAMANHO_SETOR];
    if (!cache_ler(dispositivo, ULTRA_BLOCO_BOOT, setor)) return 0;
    if (setor[510] != 0x55 || setor[511] != 0xAA) return 0;
    if (!cache_ler(dispositivo, ULTRA_BOOT_CABECALHO_BLOCO, setor)) return 0;
    cabecalho_boot_t cab;
    memcpy(&cab, setor, sizeof(cab));
    if (cab.magia != ULTRA_BOOT_MAGIA) return 0;
    if (!cab.nucleo_setores || cab.nucleo_setores > ULTRA_BOOT_NUCLEO_MAX) return 0;
    if (!cab.shell_setores || cab.shell_setores > ULTRA_BOOT_SHELL_MAX) return 0;
    if (!cab.estagio2_setores || cab.estagio2_setores > ULTRA_BOOT_ESTAGIO2_SETORES) return 0;
    return 1;
}

static int gravar_bytes_boot(u32 bloco_inicial, const u8 *origem, u32 tamanho)
{
    if (!tamanho) return 0;
    u32 setores = (tamanho + TAMANHO_SETOR - 1) / TAMANHO_SETOR;
    for (u32 i = 0; i < setores; i++) {
        u8 buffer[TAMANHO_SETOR];
        memset(buffer, 0, sizeof(buffer));
        u32 lote = tamanho - i * TAMANHO_SETOR;
        if (lote > TAMANHO_SETOR) lote = TAMANHO_SETOR;
        memcpy(buffer, origem + i * TAMANHO_SETOR, lote);
        if (!gravar_bloco(bloco_inicial + i, buffer)) return 0;
    }
    return 1;
}

int ultra_instalar_boot(const u8 *inimin, u32 tam_inimin,
                        const u8 *inicio, u32 tam_inicio,
                        const u8 *nucleo, u32 tam_nucleo,
                        const u8 *shell, u32 tam_shell)
{
    if (!montado) return 0;
    if (!inimin || tam_inimin != TAMANHO_SETOR) return 0;
    if (!inicio || !tam_inicio || tam_inicio > ULTRA_BOOT_ESTAGIO2_SETORES * TAMANHO_SETOR) return 0;
    if (!nucleo || !tam_nucleo || tam_nucleo > ULTRA_BOOT_NUCLEO_MAX * TAMANHO_SETOR) return 0;
    if (!shell || !tam_shell || tam_shell > ULTRA_BOOT_SHELL_MAX * TAMANHO_SETOR) return 0;

    cabecalho_boot_t cab;
    memset(&cab, 0, sizeof(cab));
    cab.magia = ULTRA_BOOT_MAGIA;
    cab.nucleo_setores = (tam_nucleo + TAMANHO_SETOR - 1) / TAMANHO_SETOR;
    cab.nucleo_tamanho = tam_nucleo;
    cab.shell_setores = (tam_shell + TAMANHO_SETOR - 1) / TAMANHO_SETOR;
    cab.shell_tamanho = tam_shell;
    cab.estagio2_setores = (tam_inicio + TAMANHO_SETOR - 1) / TAMANHO_SETOR;
    cab.estagio2_tamanho = tam_inicio;

    if (!gravar_bloco(ULTRA_BOOT_CABECALHO_BLOCO, &cab)) return 0;
    if (!gravar_bytes_boot(ULTRA_BOOT_ESTAGIO2_BLOCO, inicio, tam_inicio)) return 0;
    if (!gravar_bytes_boot(ULTRA_BOOT_NUCLEO_BLOCO, nucleo, tam_nucleo)) return 0;
    if (!gravar_bytes_boot(ULTRA_BOOT_SHELL_BLOCO, shell, tam_shell)) return 0;
    /* por ultimo o setor de boot: antes disso o disco nao e inicializavel */
    if (!gravar_bloco(ULTRA_BLOCO_BOOT, inimin)) return 0;

    ultra_sincronizar();
    return 1;
}

int ultra_iniciar(dispositivo_bloco_t *dispositivo)
{
    /* Apenas monta se ja houver UltraFS valido. Um disco vazio ou sem
     * Ultra apenas nao monta: nada e formatado automaticamente no boot.
     * Formatar e uma acao explicita do usuario (aplicativo Ultra). */
    if (!dispositivo) return 0;
    return ultra_montar(dispositivo);
}

