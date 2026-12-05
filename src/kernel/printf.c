/* Mailos Beta v0.1 - printf/snprintf do nucleo */
#include "printf.h"
#include "console.h"
#include "string.h"

typedef struct {
    void (*emitir)(void *contexto, char c);
    void *contexto;
} saida_t;

static void emitir_texto(saida_t *saida, const char *texto, int limite)
{
    int n = 0;
    while (texto[n] && (limite < 0 || n < limite)) {
        saida->emitir(saida->contexto, texto[n]);
        n++;
    }
}

static void preencher(saida_t *saida, char c, int quantidade)
{
    while (quantidade-- > 0) saida->emitir(saida->contexto, c);
}

static int formatar(saida_t *saida, const char *formato, va_list args)
{
    int escritos = 0;
    char numero[68];
    char texto[128];

    while (*formato) {
        if (*formato != '%') {
            saida->emitir(saida->contexto, *formato++);
            escritos++;
            continue;
        }
        formato++;
        if (*formato == '%') {
            saida->emitir(saida->contexto, '%');
            escritos++;
            formato++;
            continue;
        }

        int esquerda = 0, zero = 0, mais = 0, espaco = 0, cerquilha = 0;
        int largura = 0, precisao = -1, comprimento = 0;
        for (;;) {
            if (*formato == '-') { esquerda = 1; formato++; }
            else if (*formato == '0') { zero = 1; formato++; }
            else if (*formato == '+') { mais = 1; formato++; }
            else if (*formato == ' ') { espaco = 1; formato++; }
            else if (*formato == '#') { cerquilha = 1; formato++; }
            else break;
        }
        while (*formato >= '0' && *formato <= '9') {
            largura = largura * 10 + (*formato - '0');
            formato++;
        }
        if (*formato == '.') {
            formato++;
            precisao = 0;
            while (*formato >= '0' && *formato <= '9') {
                precisao = precisao * 10 + (*formato - '0');
                formato++;
            }
        }
        while (*formato == 'l' || *formato == 'h' || *formato == 'z') {
            comprimento++;
            formato++;
        }
        VAZIO(comprimento);

        char tipo = *formato;
        if (!tipo) break;
        formato++;

        if (tipo == 'd' || tipo == 'i') {
            int valor = va_arg(args, int);
            u32 positivo = (valor < 0) ? (u32)(-(valor + 1)) + 1u : (u32)valor;
            numero_para_str(positivo, numero, 10, 0, 0);
            int n = (int)strlen(numero);
            if (precisao >= 0) {
                zero = 0;
                if (n < precisao) {
                    int zeros = precisao - n;
                    memmove(numero + zeros, numero, (tamanho_t)n + 1);
                    memset(numero, '0', (tamanho_t)zeros);
                    n = precisao;
                }
            }
            char sinal = valor < 0 ? '-' : (mais ? '+' : (espaco ? ' ' : 0));
            int total = n + (sinal ? 1 : 0);
            int espacos = (largura > total) ? largura - total : 0;
            if (!esquerda && espacos && !zero) preencher(saida, ' ', espacos);
            if (sinal) { saida->emitir(saida->contexto, sinal); escritos++; }
            if (!esquerda && espacos && zero) preencher(saida, '0', espacos);
            for (int k = 0; k < n; k++) { saida->emitir(saida->contexto, numero[k]); escritos++; }
            if (esquerda) preencher(saida, ' ', espacos);
            escritos += (espacos + (sinal ? 1 : 0));
            continue;
        }
        if (tipo == 'u' || tipo == 'x' || tipo == 'X' || tipo == 'b') {
            u32 valor = va_arg(args, u32);
            u32 base = (tipo == 'u') ? 10 : (tipo == 'b' ? 2 : 16);
            numero_para_str(valor, numero, base, 0, 0);
            int n = (int)strlen(numero);
            if (tipo == 'X') {
                for (int k = 0; k < n; k++) {
                    if (numero[k] >= 'a' && numero[k] <= 'f') numero[k] = (char)(numero[k] - 32);
                }
            }
            if (precisao >= 0 && n < precisao) {
                int zeros = precisao - n;
                memmove(numero + zeros, numero, (tamanho_t)n + 1);
                memset(numero, '0', (tamanho_t)zeros);
                n = precisao;
            }
            int prefixo = (cerquilha && valor != 0 && tipo == 'x') ? 2 : 0;
            int total = n + prefixo;
            int espacos = largura > total ? largura - total : 0;
            if (!esquerda && espacos && !zero) preencher(saida, ' ', espacos);
            if (prefixo) {
                saida->emitir(saida->contexto, '0');
                saida->emitir(saida->contexto, 'x');
                escritos += 2;
            }
            if (!esquerda && espacos && zero) preencher(saida, '0', espacos);
            emitir_texto(saida, numero, -1);
            escritos += n;
            if (esquerda) preencher(saida, ' ', espacos);
            escritos += espacos;
            continue;
        }
        if (tipo == 'p') {
            u32 valor = va_arg(args, u32);
            numero_para_str(valor, numero, 16, 8, 1);
            int n = (int)strlen(numero);
            int total = n + 2;
            int espacos = largura > total ? largura - total : 0;
            if (!esquerda) preencher(saida, ' ', espacos);
            emitir_texto(saida, "0x", -1);
            emitir_texto(saida, numero, -1);
            escritos += n + 2 + espacos;
            if (esquerda) preencher(saida, ' ', espacos);
            continue;
        }
        if (tipo == 'c') {
            int c = va_arg(args, int);
            saida->emitir(saida->contexto, (char)c);
            escritos++;
            continue;
        }
        if (tipo == 's') {
            const char *s = va_arg(args, const char *);
            if (!s) s = "(nulo)";
            int n = (int)strlen(s);
            if (precisao >= 0 && n > precisao) n = precisao;
            int espacos = largura > n ? largura - n : 0;
            if (!esquerda) preencher(saida, ' ', espacos);
            emitir_texto(saida, s, n);
            escritos += n;
            if (esquerda) preencher(saida, ' ', espacos);
            escritos += espacos;
            continue;
        }
        /* conversao desconhecida */
        saida->emitir(saida->contexto, '%');
        saida->emitir(saida->contexto, tipo);
        escritos += 2;
    }
    VAZIO(texto);
    return escritos;
}

/* ---- saida para o console ------------------------------------------------ */
static void emitir_console(void *contexto, char c)
{
    VAZIO(contexto);
    console_escrever_caractere(c);
}

void console_printf(const char *formato, ...)
{
    va_list args;
    va_start(args, formato);
    saida_t saida = { emitir_console, NULL };
    formatar(&saida, formato, args);
    va_end(args);
}

/* ---- saida para buffer --------------------------------------------------- */
typedef struct {
    char *destino;
    tamanho_t tamanho;
    tamanho_t posicao;
    tamanho_t total;
} buffer_saida_t;

static void emitir_buffer(void *contexto, char c)
{
    buffer_saida_t *b = (buffer_saida_t *)contexto;
    if (b->posicao + 1 < b->tamanho) {
        b->destino[b->posicao++] = c;
    }
    b->total++;
}

int vsnprintf(char *destino, tamanho_t tamanho, const char *formato, va_list args)
{
    buffer_saida_t b;
    b.destino = destino;
    b.tamanho = tamanho;
    b.posicao = 0;
    b.total = 0;

    saida_t saida = { emitir_buffer, &b };
    formatar(&saida, formato, args);
    if (tamanho > 0) {
        tamanho_t fim = b.posicao < tamanho ? b.posicao : tamanho - 1;
        destino[fim] = 0;
    }
    return (int)b.total;
}

int snprintf(char *destino, tamanho_t tamanho, const char *formato, ...)
{
    va_list args;
    va_start(args, formato);
    int n = vsnprintf(destino, tamanho, formato, args);
    va_end(args);
    return n;
}

int sprintf(char *destino, const char *formato, ...)
{
    va_list args;
    va_start(args, formato);
    int n = vsnprintf(destino, 0x7FFFFFFFu, formato, args);
    va_end(args);
    return n;
}
