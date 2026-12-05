/* Mailos Beta v0.1 - shell de usuario MINIMO em espaco de usuario (ring 3)
 * Programa SEPARADO do nucleo (arquivo proprio /usr/shell.usr).
 * Fala com o kernel SOMENTE por int 0x80. Sem libc de kernel, sem hardware.
 *
 * Shell de kernel removido; comandos do shell removidos. Esqueleto limpo:
 * prompt + leitura de linha + eco, pronto para construir comandos por syscalls.
 */

typedef unsigned int u32;

/* numeros de chamada de sistema (espelham src/include/syscall.h) */
#define SYS_ESCREVER   1
#define SYS_LER_TECLA  13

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

static int read_line(char *buf, int max)
{
    int n = 0;
    print("mailos:/> ");
    for (;;) {
        int c = syscall(SYS_LER_TECLA, 0, 0, 0);
        if (c < 0) continue;                 /* nada na fila: tenta de novo */
        if (c == '\n' || c == '\r') { buf[n] = 0; print("\n"); return n; }
        if (c == '\b' || c == 127) {         /* backspace */
            if (n > 0) { n--; print("\b \b"); }
            continue;
        }
        if (c < 32 || c > 126) continue;     /* ignora teclas especiais */
        if (n < max - 1) { buf[n++] = (char)c; char s[2]; s[0] = (char)c; s[1] = 0; print(s); }
    }
}

__attribute__((noreturn)) __attribute__((section(".text._start")))
void _start(void)
{
    print("\n=== shell de usuario (ring 3) ===\n");
    print("Shell separado do nucleo; so fala com ele por chamadas de sistema.\n");
    print("Sem comandos por enquanto.\n");

    char linha[256];
    for (;;) {
        read_line(linha, sizeof(linha));
        /* sem comandos: linha lida e descartada */
    }
}
