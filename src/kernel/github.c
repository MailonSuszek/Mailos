/* Mailos Beta v0.1 - baixa pacotes de atualizacao dos Releases do GitHub
 *
 * Fluxo: consulta a API de Releases (HTTPS/JSON), escolhe um asset .auto,
 * baixa o arquivo (seguindo redirect) e grava em /atualizacao no disco
 * Ultra montado. Depende de rede+DNS+TLS do nucleo.
 */
#include "github.h"
#include "operacao.h"
#include "http.h"
#include "vfs.h"
#include "heap.h"
#include "string.h"
#include "printf.h"

#define GH_HOST_API "api.github.com"
#define GH_MAX_JSON (32 * 1024)
/* O pacote .auto cresce a cada construcao (a 0.17 ja passava de 460 KB,
 * acima do antigo limite de 256 KB: o download era truncado em silencio e
 * o "atualizar" falhava com -2 pacote invalido). 2 MB da folga para muitas
 * construcoes futuras. */
#define GH_MAX_PKG  (2 * 1024 * 1024)
#define GH_MAX_REDIRECTS 5

typedef struct {
    char nome[64];
    char url[256];
} gh_asset_t;

static char gh_minusculo(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

static int gh_igual(const char *a, const char *b)
{
    while (*a && *b) {
        if (gh_minusculo(*a) != gh_minusculo(*b)) return 0;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

static int gh_termina_com(const char *texto, const char *sufixo)
{
    u32 t = (u32)strlen(texto);
    u32 s = (u32)strlen(sufixo);
    if (s > t) return 0;
    return memcmp(texto + t - s, sufixo, s) == 0;
}

static const char *gh_acha(const char *hay, const char *needle, u32 limite)
{
    u32 n = (u32)strlen(needle);
    if (!n || n > limite) return 0;
    for (u32 i = 0; i + n <= limite; i++) {
        u32 j = 0;
        while (j < n && hay[i + j] == needle[j]) j++;
        if (j == n) return hay + i;
    }
    return 0;
}

/* extrai o valor de uma string JSON: "chave":"VALOR" */
static int gh_extrair_string(const char *json, u32 limite, const char *chave,
                             char *saida, u32 saida_tam)
{
    char padrao[96];
    u32 k = 0;
    padrao[k++] = '"';
    for (u32 i = 0; chave[i] && k + 4 < sizeof(padrao); i++) padrao[k++] = chave[i];
    padrao[k++] = '"';
    padrao[k++] = ':';
    padrao[k++] = '"';
    padrao[k] = 0;

    const char *p = gh_acha(json, padrao, limite);
    if (!p) return 0;
    p += strlen(padrao);
    u32 o = 0;
    while (*p && *p != '"' && o + 1 < saida_tam) {
        if (*p == '\\' && p[1]) {
            p++;
            /* mantem apenas escapes simples */
            if (*p == 'n') saida[o++] = '\n';
            else if (*p == 'r') saida[o++] = '\r';
            else if (*p == 't') saida[o++] = '\t';
            else saida[o++] = *p;
            p++;
        } else {
            saida[o++] = *p++;
        }
    }
    saida[o] = 0;
    return o > 0;
}

static int gh_parse_url(const char *url, char *host, u32 host_tam,
                        char *caminho, u32 caminho_tam, u16 *porta, int *https)
{
    const char *p = url;
    *https = 0;
    *porta = 443;
    if (strncmp(p, "https://", 8) == 0) { *https = 1; *porta = 443; p += 8; }
    else if (strncmp(p, "http://", 7) == 0) { *https = 0; *porta = 80; p += 7; }
    else return -1;

    u32 h = 0;
    while (*p && *p != '/' && *p != ':' && h + 1 < host_tam) host[h++] = *p++;
    host[h] = 0;
    if (!h) return -1;

    if (*p == ':') {
        p++;
        u32 pr = 0;
        while (*p >= '0' && *p <= '9') { pr = pr * 10 + (u32)(*p - '0'); p++; }
        if (pr > 0 && pr <= 0xFFFF) *porta = (u16)pr;
    }

    if (*p != '/') {
        strncpy(caminho, "/", caminho_tam - 1);
        caminho[caminho_tam - 1] = 0;
    } else {
        u32 c = 0;
        while (*p && c + 1 < caminho_tam) caminho[c++] = *p++;
        caminho[c] = 0;
    }
    return 0;
}

static int gh_obter_url(const char *url, u8 *corpo, u32 capacidade, u32 *total_out)
{
    char url_atual[4096];
    strncpy(url_atual, url, sizeof(url_atual) - 1);
    url_atual[sizeof(url_atual) - 1] = 0;

    for (int redir = 0; redir < GH_MAX_REDIRECTS; redir++) {
        char host[128];
        char caminho[4096];
        u16 porta;
        int https;
        if (gh_parse_url(url_atual, host, sizeof(host), caminho, sizeof(caminho),
                         &porta, &https) != 0)
            return -1;

        http_pedido_t pedido;
        memset(&pedido, 0, sizeof(pedido));
        pedido.host = host;
        pedido.caminho = caminho;
        pedido.porta = porta;
        pedido.corpo = corpo;
        pedido.capacidade = capacidade;
        pedido.timeout_ms = 20000;

        int r = https ? https_obter(&pedido) : http_obter(&pedido);
        if (r != 0) return -60 + r; /* -61 dns, -62 conexao/tls, -63 envio, -64 resposta */

        if (pedido.status == 301 || pedido.status == 302 ||
            pedido.status == 303 || pedido.status == 307 || pedido.status == 308) {
            if (!pedido.local[0]) return -3;
            /* Location pode ser relativa */
            if (strncmp(pedido.local, "http://", 7) == 0 ||
                strncmp(pedido.local, "https://", 8) == 0) {
                strncpy(url_atual, pedido.local, sizeof(url_atual) - 1);
                url_atual[sizeof(url_atual) - 1] = 0;
            } else {
                /* relativa: monta simples */
                char nova[4096];
                strcpy(nova, https ? "https://" : "http://");
                strcat(nova, host);
                if (pedido.local[0] != '/') strcat(nova, "/");
                /* concatena com cuidado */
                u32 base = (u32)strlen(nova);
                u32 j = 0;
                while (pedido.local[j] && base + j + 1 < sizeof(nova)) {
                    nova[base + j] = pedido.local[j];
                    j++;
                }
                nova[base + j] = 0;
                strncpy(url_atual, nova, sizeof(url_atual) - 1);
                url_atual[sizeof(url_atual) - 1] = 0;
            }
            continue;
        }

        if (pedido.status != 200) {
            console_printf("atualizar: HTTP %d em %s\n", pedido.status, host);
            return -4;
        }
        if (total_out) *total_out = (u32)pedido.total;
        /* retorna bytes guardados (limitado pela capacidade) */
        u32 guardado = (u32)pedido.total;
        if (guardado > capacidade) guardado = capacidade;
        if (total_out) *total_out = guardado;
        return (int)guardado;
    }
    return -5; /* muitos redirects */
}

static int gh_encontrar_asset(const char *json, u32 limite,
                              const char *nome_pedido, gh_asset_t *saida)
{
    /* percorre o JSON procurando objetos de asset com name *.auto */
    const char *p = json;
    const char *fim = json + limite;
    gh_asset_t primeiro;
    int tem_primeiro = 0;
    memset(&primeiro, 0, sizeof(primeiro));

    while (p < fim) {
        const char *nome_pos = gh_acha(p, "\"name\":\"", (u32)(fim - p));
        if (!nome_pos) break;

        /* captura nome */
        char nome[64];
        /* extrair manualmente a partir de nome_pos */
        const char *v = nome_pos + 8; /* strlen("\"name\":\"") */
        u32 n = 0;
        while (v < fim && *v && *v != '"' && n + 1 < sizeof(nome)) nome[n++] = *v++;
        nome[n] = 0;

        /* se nao for .auto, continua */
        if (!gh_termina_com(nome, ".auto")) {
            p = nome_pos + 8;
            continue;
        }

        /* procura browser_download_url numa janela proxima apos o nome */
        const char *janela_inicio = nome_pos;
        u32 janela = (u32)(fim - janela_inicio);
        if (janela > 1024) janela = 1024;
        char url[256];
        url[0] = 0;
        if (!gh_extrair_string(janela_inicio, janela, "browser_download_url", url, sizeof(url))) {
            /* tenta em janela maior */
            janela = (u32)(fim - janela_inicio);
            if (janela > 4096) janela = 4096;
            gh_extrair_string(janela_inicio, janela, "browser_download_url", url, sizeof(url));
        }

        if (url[0]) {
            if (!tem_primeiro) {
                strncpy(primeiro.nome, nome, sizeof(primeiro.nome) - 1);
                strncpy(primeiro.url, url, sizeof(primeiro.url) - 1);
                tem_primeiro = 1;
            }
            /* se nome_pedido foi especificado, confere match */
            if (nome_pedido && nome_pedido[0] &&
                !gh_igual(nome_pedido, "ultimo") && !gh_igual(nome_pedido, "latest")) {
                if (gh_igual(nome, nome_pedido)) {
                    strncpy(saida->nome, nome, sizeof(saida->nome) - 1);
                    strncpy(saida->url, url, sizeof(saida->url) - 1);
                    return 1;
                }
            } else {
                /* "ultimo": o primeiro encontrado (releases vem em ordem desc) */
                strncpy(saida->nome, primeiro.nome, sizeof(saida->nome) - 1);
                strncpy(saida->url, primeiro.url, sizeof(saida->url) - 1);
                return 1;
            }
        }

        p = nome_pos + 8;
    }

    /* se pediu nome especifico e nao achou, mas nao tinha pedido especifico */
    if (tem_primeiro && (!nome_pedido || !nome_pedido[0] ||
                         gh_igual(nome_pedido, "ultimo") || gh_igual(nome_pedido, "latest"))) {
        strncpy(saida->nome, primeiro.nome, sizeof(saida->nome) - 1);
        strncpy(saida->url, primeiro.url, sizeof(saida->url) - 1);
        return 1;
    }
    return 0;
}

int github_listar_atualizacoes(const char *repo, pacote_atualizacao_t *lista,
                               u32 maximo)
{
    const char *usar_repo = (repo && repo[0]) ? repo : GITHUB_REPO_PADRAO;
    if (!lista || !maximo) return -1;

    char url[256];
    strcpy(url, "https://");
    strcat(url, GH_HOST_API);
    strcat(url, "/repos/");
    u32 base = (u32)strlen(url);
    u32 i = 0;
    while (usar_repo[i] && base + i + 1 < sizeof(url) - 32) {
        url[base + i] = usar_repo[i];
        i++;
    }
    url[base + i] = 0;
    strcat(url, "/releases?per_page=10");

    u8 *json = (u8 *)kmalloc(GH_MAX_JSON);
    if (!json) return -10;
    memset(json, 0, GH_MAX_JSON);

    u32 total = 0;
    int r = gh_obter_url(url, json, GH_MAX_JSON - 1, &total);
    if (r < 0) { kfree(json); return r; }
    if (total >= GH_MAX_JSON) total = GH_MAX_JSON - 1;
    json[total] = 0;

    /* percorre assets .auto e preenche lista */
    u32 encontrados = 0;
    const char *p = (const char *)json;
    const char *fim = (const char *)json + total;
    while (p < fim && encontrados < maximo) {
        const char *nome_pos = gh_acha(p, "\"name\":\"", (u32)(fim - p));
        if (!nome_pos) break;
        const char *v = nome_pos + 8;
        char nome[64];
        u32 n = 0;
        while (v < fim && *v && *v != '"' && n + 1 < sizeof(nome)) nome[n++] = *v++;
        nome[n] = 0;
        if (gh_termina_com(nome, ".auto")) {
            /* evita duplicados */
            int dup = 0;
            for (u32 k = 0; k < encontrados; k++) {
                if (gh_igual(lista[k].nome, nome)) { dup = 1; break; }
            }
            if (!dup) {
                memset(&lista[encontrados], 0, sizeof(lista[encontrados]));
                strncpy(lista[encontrados].nome, nome, sizeof(lista[encontrados].nome) - 1);
                /* tenta pegar size (janela pequena a frente) */
                u32 janela = (u32)(fim - nome_pos);
                if (janela > 4096) janela = 4096;
                const char *sp = gh_acha(nome_pos, "\"size\":", janela);
                if (sp) {
                    sp += 7;
                    u32 sz = 0;
                    while (*sp >= '0' && *sp <= '9') { sz = sz * 10 + (u32)(*sp - '0'); sp++; }
                    lista[encontrados].tamanho = sz;
                }
                encontrados++;
            }
        }
        p = nome_pos + 8;
    }

    kfree(json);
    return (int)encontrados;
}

int github_baixar_atualizacao(const char *repo, const char *nome,
                              char *nome_salvo, u32 tam)
{
    const char *usar_repo = (repo && repo[0]) ? repo : GITHUB_REPO_PADRAO;
    const char *usar_nome = (nome && nome[0]) ? nome : "ultimo";

    /* monta URL da API */
    char url[256];
    strcpy(url, "https://");
    strcat(url, GH_HOST_API);
    strcat(url, "/repos/");
    /* concat repo com cuidado */
    u32 base = (u32)strlen(url);
    u32 i = 0;
    while (usar_repo[i] && base + i + 1 < sizeof(url) - 32) {
        url[base + i] = usar_repo[i];
        i++;
    }
    url[base + i] = 0;
    strcat(url, "/releases?per_page=10");

    u8 *json = (u8 *)kmalloc(GH_MAX_JSON);
    if (!json) return -10;
    memset(json, 0, GH_MAX_JSON);

    u32 total = 0;
    int r = gh_obter_url(url, json, GH_MAX_JSON - 1, &total);
    if (r < 0) {
        kfree(json);
        return r;
    }
    /* garante terminação */
    if (total >= GH_MAX_JSON) total = GH_MAX_JSON - 1;
    json[total] = 0;

    gh_asset_t asset;
    memset(&asset, 0, sizeof(asset));
    if (!gh_encontrar_asset((const char *)json, total, usar_nome, &asset)) {
        kfree(json);
        return -30; /* nao encontrado */
    }
    kfree(json);

    /* baixa o pacote */
    u8 *pacote = (u8 *)kmalloc(GH_MAX_PKG);
    if (!pacote) return -11;
    memset(pacote, 0, GH_MAX_PKG);

    u32 tam_pacote = 0;
    operacao_progresso_habilitar(1);
    r = gh_obter_url(asset.url, pacote, GH_MAX_PKG, &tam_pacote);
    operacao_progresso_habilitar(0);
    if (r < 0 || tam_pacote == 0 || tam_pacote >= GH_MAX_PKG) {
        int erro_release = (r < 0) ? (-40 + r) : -46;
        /* espelho de recuperacao: o .auto tambem pode estar no proprio
         * repositorio (raw.githubusercontent.com responde direto, sem o
         * redirect assinado do Release, entao funciona ate em versoes
         * antigas com buffers pequenos). Se nao existir la, mantem o erro
         * original do Release. */
        char url_espelho[512];
        snprintf(url_espelho, sizeof(url_espelho),
                 "https://raw.githubusercontent.com/%s/main/atualiza%%C3%%A7%%C3%%A3o/%s",
                 usar_repo, asset.nome);
        tam_pacote = 0;
        console_printf("atualizar: Release falhou (%d); tentando espelho %s\n",
                       erro_release, asset.nome);
        operacao_progresso_habilitar(1);
        r = gh_obter_url(url_espelho, pacote, GH_MAX_PKG, &tam_pacote);
        operacao_progresso_habilitar(0);
        if (r < 0 || tam_pacote == 0 || tam_pacote >= GH_MAX_PKG) {
            kfree(pacote);
            return erro_release;
        }
    }

    /* salva em /atualização/<nome> */
    char caminho[160];
    strcpy(caminho, "/atualização/");
    u32 cb = (u32)strlen(caminho);
    u32 j = 0;
    while (asset.nome[j] && cb + j + 1 < sizeof(caminho)) {
        caminho[cb + j] = asset.nome[j];
        j++;
    }
    caminho[cb + j] = 0;

    /* garante que a pasta existe */
    vfs_criar("/atualização", VFS_TIPO_DIR);

    /* remove se ja existir para recriar limpo */
    vfs_remover(caminho);
    if (!vfs_criar(caminho, VFS_TIPO_ARQUIVO)) {
        kfree(pacote);
        return -50;
    }

    int fd = vfs_abrir(caminho, VFS_ESCREVER);
    if (fd < 0) {
        kfree(pacote);
        return -51;
    }
    int escrito = vfs_escrever(fd, pacote, tam_pacote);
    vfs_fechar(fd);
    kfree(pacote);

    if (escrito < 0 || (u32)escrito != tam_pacote) return -52;

    if (nome_salvo && tam > 0) {
        strncpy(nome_salvo, asset.nome, tam - 1);
        nome_salvo[tam - 1] = 0;
    }
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Aplicativos externos (.app) do repositorio Mailos-pacotes                 */
/* ------------------------------------------------------------------------- */

/* Monta https://api.github.com/repos/<repo>/releases?per_page=10 */
static int gh_url_releases(const char *repo, char *url, u32 tam)
{
    const char *pedacos[3];
    u32 n = 0;
    pedacos[0] = "https://" GH_HOST_API "/repos/";
    pedacos[1] = repo;
    pedacos[2] = "/releases?per_page=10";
    for (int p = 0; p < 3; p++) {
        for (u32 i = 0; pedacos[p][i]; i++) {
            if (n + 1 >= tam) return -1;
            url[n++] = pedacos[p][i];
        }
    }
    url[n] = 0;
    return 0;
}

/* Baixa a lista de Releases do repositorio para um buffer de JSON.
 * Retorno: 0 ok (json/total preenchidos); negativo em erro. */
static int gh_obter_releases(const char *repo, u8 **json_out, u32 *total_out)
{
    char url[256];
    u8 *json;
    u32 total = 0;
    int r;

    if (gh_url_releases(repo, url, sizeof(url)) != 0) return -1;
    json = (u8 *)kmalloc(GH_MAX_JSON);
    if (!json) return -10;
    memset(json, 0, GH_MAX_JSON);

    r = gh_obter_url(url, json, GH_MAX_JSON - 1, &total);
    if (r < 0) {
        kfree(json);
        return r;
    }
    if (total >= GH_MAX_JSON) total = GH_MAX_JSON - 1;
    json[total] = 0;
    *json_out = json;
    *total_out = total;
    return 0;
}

/* Procura um asset pelo nome EXATO (qualquer extensao) e guarda nome+URL. */
static int gh_encontrar_asset_nome(const char *json, u32 limite,
                                   const char *nome_pedido, gh_asset_t *saida)
{
    const char *p = json;
    const char *fim = json + limite;

    while (p < fim) {
        const char *nome_pos = gh_acha(p, "\"name\":\"", (u32)(fim - p));
        const char *v;
        char nome[64];
        u32 n = 0;
        if (!nome_pos) break;
        v = nome_pos + 8;
        while (v < fim && *v && *v != '"' && n + 1 < sizeof(nome)) nome[n++] = *v++;
        nome[n] = 0;
        if (gh_igual(nome, nome_pedido)) {
            char url[256];
            u32 janela = (u32)(fim - nome_pos);
            url[0] = 0;
            if (janela > 1024) janela = 1024;
            if (!gh_extrair_string(nome_pos, janela, "browser_download_url",
                                   url, sizeof(url))) {
                janela = (u32)(fim - nome_pos);
                if (janela > 4096) janela = 4096;
                gh_extrair_string(nome_pos, janela, "browser_download_url",
                                  url, sizeof(url));
            }
            if (url[0]) {
                memset(saida, 0, sizeof(*saida));
                strncpy(saida->nome, nome, sizeof(saida->nome) - 1);
                strncpy(saida->url, url, sizeof(saida->url) - 1);
                return 1;
            }
        }
        p = nome_pos + 8;
    }
    return 0;
}

/* Grava o pacote baixado em /atualização/<nome> (mesmo destino dos .auto). */
static int gh_salvar_em_atualizacao(const char *nome, const u8 *dados,
                                    u32 tamanho)
{
    char caminho[160];
    u32 base, j = 0;
    int fd, escrito;

    strcpy(caminho, "/atualização/");
    base = (u32)strlen(caminho);
    while (nome[j] && base + j + 1 < sizeof(caminho)) {
        caminho[base + j] = nome[j];
        j++;
    }
    caminho[base + j] = 0;

    vfs_criar("/atualização", VFS_TIPO_DIR);
    vfs_remover(caminho);
    if (!vfs_criar(caminho, VFS_TIPO_ARQUIVO)) return -50;
    fd = vfs_abrir(caminho, VFS_ESCREVER);
    if (fd < 0) return -51;
    escrito = vfs_escrever(fd, dados, tamanho);
    vfs_fechar(fd);
    if (escrito < 0 || (u32)escrito != tamanho) return -52;
    return 0;
}

int github_listar_apps(pacote_atualizacao_t *lista, u32 maximo)
{
    u8 *json = 0;
    u32 total = 0;
    u32 encontrados = 0;
    const char *p;
    const char *fim;
    int r;

    if (!lista || !maximo) return -1;
    r = gh_obter_releases(GITHUB_REPO_PACOTES, &json, &total);
    if (r < 0) return r;

    /* Os .app sao publicados como .comp (o GitHub recusa a extensao .app
     * no nome do asset): lista somente os assets .comp dos Releases. */
    p = (const char *)json;
    fim = (const char *)json + total;
    while (p < fim && encontrados < maximo) {
        const char *nome_pos = gh_acha(p, "\"name\":\"", (u32)(fim - p));
        const char *v;
        char nome[64];
        u32 n = 0;
        if (!nome_pos) break;
        v = nome_pos + 8;
        while (v < fim && *v && *v != '"' && n + 1 < sizeof(nome)) nome[n++] = *v++;
        nome[n] = 0;
        if (gh_termina_com(nome, ".comp")) {
            int dup = 0;
            for (u32 k = 0; k < encontrados; k++) {
                if (gh_igual(lista[k].nome, nome)) { dup = 1; break; }
            }
            if (!dup) {
                u32 janela = (u32)(fim - nome_pos);
                memset(&lista[encontrados], 0, sizeof(lista[encontrados]));
                strncpy(lista[encontrados].nome, nome,
                        sizeof(lista[encontrados].nome) - 1);
                if (janela > 4096) janela = 4096;
                const char *sp = gh_acha(nome_pos, "\"size\":", janela);
                if (sp) {
                    u32 sz = 0;
                    sp += 7;
                    while (*sp >= '0' && *sp <= '9') {
                        sz = sz * 10 + (u32)(*sp - '0');
                        sp++;
                    }
                    lista[encontrados].tamanho = sz;
                }
                encontrados++;
            }
        }
        p = nome_pos + 8;
    }

    kfree(json);
    return (int)encontrados;
}

int github_baixar_app(const char *nome, char *nome_salvo, u32 tam)
{
    u8 *json = 0;
    u32 total = 0;
    gh_asset_t asset;
    u8 *pacote;
    u32 tam_pacote = 0;
    int r;

    if (!nome || !nome[0]) return -1;
    r = gh_obter_releases(GITHUB_REPO_PACOTES, &json, &total);
    if (r < 0) return r;

    memset(&asset, 0, sizeof(asset));
    if (!gh_encontrar_asset_nome((const char *)json, total, nome, &asset)) {
        kfree(json);
        return -30; /* nao encontrado */
    }
    kfree(json);

    pacote = (u8 *)kmalloc(GH_MAX_PKG);
    if (!pacote) return -11;
    memset(pacote, 0, GH_MAX_PKG);

    operacao_progresso_habilitar(1);
    r = gh_obter_url(asset.url, pacote, GH_MAX_PKG, &tam_pacote);
    operacao_progresso_habilitar(0);
    if (r < 0 || tam_pacote == 0 || tam_pacote >= GH_MAX_PKG) {
        kfree(pacote);
        return (r < 0) ? (-40 + r) : -46;
    }

    r = gh_salvar_em_atualizacao(asset.nome, pacote, tam_pacote);
    kfree(pacote);
    if (r < 0) return r;

    if (nome_salvo && tam > 0) {
        strncpy(nome_salvo, asset.nome, tam - 1);
        nome_salvo[tam - 1] = 0;
    }
    return 0;
}
