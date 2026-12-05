/* Mailos Beta v0.1 - implementacoes de memoria e strings */
#include "string.h"

void *memset(void *destino, int valor, tamanho_t n)
{
    u8 *d = (u8 *)destino;
    while (n--) *d++ = (u8)valor;
    return destino;
}

void *memcpy(void *destino, const void *origem, tamanho_t n)
{
    u8 *d = (u8 *)destino;
    const u8 *o = (const u8 *)origem;
    while (n--) *d++ = *o++;
    return destino;
}

void *memmove(void *destino, const void *origem, tamanho_t n)
{
    u8 *d = (u8 *)destino;
    const u8 *o = (const u8 *)origem;
    if (d < o) {
        while (n--) *d++ = *o++;
    } else if (d > o) {
        d += n;
        o += n;
        while (n--) *--d = *--o;
    }
    return destino;
}

int memcmp(const void *a, const void *b, tamanho_t n)
{
    const u8 *pa = (const u8 *)a;
    const u8 *pb = (const u8 *)b;
    while (n--) {
        if (*pa != *pb) return (int)*pa - (int)*pb;
        pa++;
        pb++;
    }
    return 0;
}

tamanho_t strlen(const char *s)
{
    tamanho_t n = 0;
    if (!s) return 0;
    while (s[n]) n++;
    return n;
}

char *strcpy(char *destino, const char *origem)
{
    char *d = destino;
    while ((*d++ = *origem++)) { }
    return destino;
}

char *strncpy(char *destino, const char *origem, tamanho_t n)
{
    tamanho_t i = 0;
    for (; i < n && origem[i]; i++) destino[i] = origem[i];
    for (; i < n; i++) destino[i] = 0;
    return destino;
}

char *strncat(char *destino, const char *origem, tamanho_t n)
{
    char *d = destino + strlen(destino);
    while (n-- && *origem) *d++ = *origem++;
    *d = 0;
    return destino;
}

char *strcat(char *destino, const char *origem)
{
    char *d = destino + strlen(destino);
    while ((*d++ = *origem++)) { }
    return destino;
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return (int)(u8)*a - (int)(u8)*b;
}

int strncmp(const char *a, const char *b, tamanho_t n)
{
    while (n && *a && *a == *b) { a++; b++; n--; }
    if (!n) return 0;
    return (int)(u8)*a - (int)(u8)*b;
}

char *strchr(const char *s, int c)
{
    while (*s) {
        if (*s == (char)c) return (char *)s;
        s++;
    }
    return (c == 0) ? (char *)s : NULL;
}

char *strrchr(const char *s, int c)
{
    const char *ultimo = NULL;
    while (*s) {
        if (*s == (char)c) ultimo = s;
        s++;
    }
    if (c == 0) return (char *)s;
    return (char *)ultimo;
}

char *strstr(const char *palheiro, const char *agulha)
{
    tamanho_t n = strlen(agulha);
    if (!n) return (char *)palheiro;
    for (; *palheiro; palheiro++) {
        if (strncmp(palheiro, agulha, n) == 0) return (char *)palheiro;
    }
    return NULL;
}

/* strdup usa kmalloc; declarado fraco para permitir uso antes do heap */
extern void *kmalloc(tamanho_t);

char *strdup(const char *s)
{
    tamanho_t n = strlen(s) + 1;
    char *novo = (char *)kmalloc(n);
    if (!novo) return NULL;
    memcpy(novo, s, n);
    return novo;
}

int strpara_numero(const char *s, u32 *resultado, u32 base)
{
    u32 valor = 0;
    int digitos = 0;
    if (!s || !*s) return 0;
    if (base < 2 || base > 16) return 0;
    while (*s == ' ') s++;
    while (*s) {
        u32 d;
        char c = *s;
        if (c >= '0' && c <= '9') d = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (u32)(c - 'A' + 10);
        else break;
        if (d >= base) break;
        valor = valor * base + d;
        digitos++;
        s++;
    }
    if (!digitos) return 0;
    *resultado = valor;
    return 1;
}

void numero_para_str(u32 valor, char *buf, u32 base, int largura, int zeros)
{
    static const char digitos[] = "0123456789ABCDEF";
    char temp[33];
    int n = 0;
    if (base < 2 || base > 16) base = 10;
    if (valor == 0) temp[n++] = '0';
    while (valor && n < 32) {
        temp[n++] = digitos[valor % base];
        valor /= base;
    }
    while (n < largura) temp[n++] = zeros ? '0' : ' ';
    for (int i = 0; i < n; i++) buf[i] = temp[n - 1 - i];
    buf[n] = 0;
}

void inteiro_para_str(int valor, char *buf)
{
    if (valor < 0) {
        *buf++ = '-';
        numero_para_str((u32)(-valor), buf, 10, 0, 0);
    } else {
        numero_para_str((u32)valor, buf, 10, 0, 0);
    }
}
