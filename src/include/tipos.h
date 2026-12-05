/* Mailos Beta v0.1 - tipos basicos do sistema */
#ifndef MAILOS_TIPOS_H
#define MAILOS_TIPOS_H

typedef unsigned char      u8;
typedef signed char        s8;
typedef unsigned short     u16;
typedef signed short       s16;
typedef unsigned int       u32;
typedef signed int         s32;
typedef unsigned long long u64;
typedef signed long long   s64;
typedef unsigned int       tamanho_t;
typedef int                bool;

#ifndef NULL
#define NULL ((void *)0)
#endif

#define VERDADEIRO 1
#define FALSO      0

#define VAZIO(x) ((void)(x))
#define ALCANCE(x) ((x) - 1)
#define ALINHAR(x, a) (((x) + ((a) - 1)) & ~((a) - 1))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

#define TAMANHO_PAGINA 4096
#define KiB * 1024
#define MiB * (1024 * 1024)

#endif
