/* Mailos Beta v0.1 - shell de usuario em espaco de usuario (ring 3)
 * Programa SEPARADO do nucleo (arquivo proprio /usr/shell.usr).
 * Fala com o kernel SOMENTE por int 0x80. Sem libc de kernel, sem hardware.
 *
 * Comandos:
 *   discos                  lista os discos disponiveis, com nome
 *   formatar disco <nome>   formata o disco em Ultra, vazio, sem arquivos
 *   instalar                instala o sistema no disco Ultra montado,
 *                           pedindo confirmacao ("s" + Enter)
 *   ajuda                   mostra estes comandos
 */

typedef unsigned int u32;
typedef unsigned char u8;

/* numeros de chamada de sistema (espelham src/include/syscall.h) */
#define SYS_ESCREVER            1
#define SYS_LER_TECLA           13
#define SYS_LISTAR_DISCOS       27
#define SYS_FORMATAR_DISCO      28
#define SYS_INSTALAR_SISTEMA    29
#define SYS_DISCO_ULTRA_MONTADO 30

/* espelho de info_disco_t (src/include/disco.h): layout identico */
typedef struct {
    char nome[16];
    char modelo[48];
    u32 setores;
    u32 tamanho_setor;
    int presente;
    int somente_leitura;
    int ultra;
    int montado;
    int instalado;
} info_disco_t;

#define DISCOS_MAXIMO 8

static int syscall(u32 num, u32 a1, u32 a2, u32 a3)
{
    int ret;
    __asm__ volatile("int $0x80"
                     : "=a"(ret)
                     : "a"(num), "b"(a1), "c"(a2), "d"(a3)
                     : "memory");
    return ret;
}

static void print(const char *s) { syscall(SYS_ESCREVER, (u32)s, 0, 0); }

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
        if (c < 0) continue;                 /* nada na fila: tenta de novo */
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
        print("O disco agora inicia o sistema sozinho (boot pelo disco).\n");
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

static void comando_ajuda(void)
{
    print("Comandos disponiveis:\n");
    print("  discos                  lista os discos disponiveis, com nome\n");
    print("  formatar disco <nome>   formata o disco em Ultra (vazio, sem arquivos)\n");
    print("  instalar                instala o sistema no disco Ultra (pede confirmacao)\n");
    print("  ajuda                   mostra esta lista\n");
}

__attribute__((noreturn)) __attribute__((section(".text._start")))
void _start(void)
{
    char linha[256];
    char palavra1[32];
    char palavra2[32];
    char palavra3[32];
    for (;;) {
        ler_linha(linha, sizeof(linha), "Mailos:/> ");
        extrair_palavra(linha, 0, palavra1, sizeof(palavra1));
        if (!palavra1[0]) continue;

        if (texto_igual(palavra1, "discos")) {
            comando_discos();
        } else if (texto_igual(palavra1, "formatar")) {
            extrair_palavra(linha, 1, palavra2, sizeof(palavra2));
            if (texto_igual(palavra2, "disco")) {
                extrair_palavra(linha, 2, palavra3, sizeof(palavra3));
                comando_formatar(palavra3);
            } else {
                comando_formatar(palavra2);
            }
        } else if (texto_igual(palavra1, "instalar")) {
            comando_instalar();
        } else if (texto_igual(palavra1, "ajuda")) {
            comando_ajuda();
        } else {
            print("Comando desconhecido: ");
            print(palavra1);
            print("\nDigite 'ajuda' para ver os comandos.\n");
        }
    }
}
