/* Mailos Beta v0.1 - contrato de inicializacao (bootloader -> nucleo)
 *
 * O estagio 2 publica um bloco unico em 0x4F00 com tudo o que o nucleo
 * precisa saber sobre a carga feita por ele. Os blocos maiores (mapa de
 * memoria e video) continuam em 0x5000/0x6000, mas agora sao apontados por
 * este manifesto e validados pelo nucleo.
 *
 * O layout e reproduzido nos dois estagios 2 (src/boot/estagio2.asm e
 * src/boot/inicio.disk.asm). Mantenha os offsets em sincronia.
 */
#ifndef MAILOS_BOOTINFO_H
#define MAILOS_BOOTINFO_H

#include "tipos.h"

#define MAGIA_BOOT       0x544F4F42u  /* "BOOT" */
/* 1 = sem imagem; 2 = com imagem; 3 = com imagem e a ISO inteira na memoria */
#define VERSAO_BOOT      3u

#define ENDERECO_BOOT        0x00004F00u
#define ENDERECO_MEMORIA     0x00005000u
#define ENDERECO_VIDEO       0x00006000u
#define ENDERECO_ORIGEM      0x00004FECu  /* legado: 1=ISO, 2=disco */
#define ENDERECO_NUCLEO_INFO 0x00004FF4u  /* legado: tamanho do nucleo */
#define ENDERECO_SHELL_INFO  0x00004FF8u  /* legado: tamanho do shell */

#define BOOT_NUCLEO_ENDERECO 0x00010000u
#define BOOT_SHELL_ENDERECO  0x00080000u
#define BOOT_NUCLEO_MAX      0x00070000u  /* 448 KiB (reserva do boot de disco) */
#define BOOT_SHELL_MAX       0x00010000u  /* 64 KiB */
/* Logo opcional carregado pelo estagio 2 de CD (imagem/logo.img). Fica entre
 * o shell (0x80000..0x90000) e a EBDA, regiao reservada pelo PMM. */
#define BOOT_IMAGEM_ENDERECO 0x00090000u
#define BOOT_IMAGEM_MAX      0x0000E000u  /* 56 KiB */
/* ISO inteira carregada pelo estagio 2 de CD (para o Gerenciador de Arquivos
 * listar o conteudo do CD). Fica acima de 1 MB, fora do nucleo/shell/logo. */
#define BOOT_ISO_ENDERECO 0x00200000u
#define BOOT_ISO_MAX      0x01000000u  /* 16 MiB */

#define MAGIA_MEMORIA 0x504D454Du  /* "PMEM" */
#define MAGIA_VIDEO   0x44495631u  /* "VID1" */

typedef struct {
    u64 base;
    u64 tamanho;
    u32 tipo;
    u32 atributos;
} __attribute__((packed)) entrada_e820_t;

typedef struct {
    u32 magia;
    u32 quantidade;
    entrada_e820_t entradas[32];
} info_memoria_t;

typedef struct {
    u32 framebuffer;
    u16 largura;
    u16 altura;
    u16 pitch;
    u8  bpp;
    u8  ativo;
} info_video_t;

/* Manifesto publicado pelo estagio 2. Todos os campos sao validados pelo
 * nucleo antes de serem usados. */
typedef struct {
    u32 magia;            /* MAGIA_BOOT */
    u32 versao;           /* VERSAO_BOOT */
    u32 origem;           /* 1=ISO, 2=disco */
    u32 nucleo_endereco;  /* BOOT_NUCLEO_ENDERECO */
    u32 nucleo_tamanho;   /* bytes uteis do nucleo */
    u32 shell_endereco;   /* BOOT_SHELL_ENDERECO */
    u32 shell_tamanho;    /* bytes uteis do shell (0 = ausente) */
    u32 mapa_memoria;     /* ENDERECO_MEMORIA */
    u32 video;            /* ENDERECO_VIDEO */
    u32 imagem_endereco;  /* versao 2+: BOOT_IMAGEM_ENDERECO ou 0 */
    u32 imagem_tamanho;   /* versao 2+: bytes do .img (0 = ausente) */
    u32 iso_endereco;     /* versao 3+: BOOT_ISO_ENDERECO ou 0 */
    u32 iso_tamanho;      /* versao 3+: bytes da ISO carregada (0 = ausente) */
} info_boot_t;

/* O estagio 2 grava estes campos em offsets fixos (publicar_info_boot). */
_Static_assert(sizeof(info_boot_t) == 52, "layout de info_boot_t mudou");
_Static_assert(__builtin_offsetof(info_boot_t, versao) == 4,
               "offset de versao no manifesto mudou");
_Static_assert(__builtin_offsetof(info_boot_t, origem) == 8,
               "offset de origem no manifesto mudou");
_Static_assert(__builtin_offsetof(info_boot_t, nucleo_endereco) == 12,
               "offset de nucleo_endereco no manifesto mudou");
_Static_assert(__builtin_offsetof(info_boot_t, nucleo_tamanho) == 16,
               "offset de nucleo_tamanho no manifesto mudou");
_Static_assert(__builtin_offsetof(info_boot_t, shell_endereco) == 20,
               "offset de shell_endereco no manifesto mudou");
_Static_assert(__builtin_offsetof(info_boot_t, shell_tamanho) == 24,
               "offset de shell_tamanho no manifesto mudou");
_Static_assert(__builtin_offsetof(info_boot_t, mapa_memoria) == 28,
               "offset de mapa_memoria no manifesto mudou");
_Static_assert(__builtin_offsetof(info_boot_t, video) == 32,
               "offset de video no manifesto mudou");
_Static_assert(__builtin_offsetof(info_boot_t, imagem_endereco) == 36,
               "offset de imagem_endereco no manifesto mudou");
_Static_assert(__builtin_offsetof(info_boot_t, imagem_tamanho) == 40,
               "offset de imagem_tamanho no manifesto mudou");
_Static_assert(__builtin_offsetof(info_boot_t, iso_endereco) == 44,
               "offset de iso_endereco no manifesto mudou");
_Static_assert(__builtin_offsetof(info_boot_t, iso_tamanho) == 48,
               "offset de iso_tamanho no manifesto mudou");
_Static_assert(sizeof(info_video_t) == 12, "layout de info_video_t mudou");
_Static_assert(__builtin_offsetof(info_video_t, largura) == 4,
               "offset de largura no video mudou");
_Static_assert(__builtin_offsetof(info_video_t, pitch) == 8,
               "offset de pitch no video mudou");
_Static_assert(__builtin_offsetof(info_video_t, bpp) == 10,
               "offset de bpp no video mudou");
_Static_assert(__builtin_offsetof(info_video_t, ativo) == 11,
               "offset de ativo no video mudou");
_Static_assert(sizeof(info_memoria_t) == 776,
               "layout de info_memoria_t mudou");

void bootinfo_iniciar(void);
const info_boot_t *bootinfo_obter(void);
int  bootinfo_valido(void);
u32  bootinfo_nucleo_tamanho(void);
u32  bootinfo_shell_tamanho(void);
u32  bootinfo_nucleo_endereco(void);
u32  bootinfo_shell_endereco(void);
u32  bootinfo_imagem_endereco(void);  /* 0 = nenhuma imagem carregada */
u32  bootinfo_imagem_tamanho(void);
u32  bootinfo_iso_endereco(void);     /* 0 = ISO nao carregada na memoria */
u32  bootinfo_iso_tamanho(void);
const info_memoria_t *bootinfo_memoria(void);
const info_video_t *bootinfo_video(void);
int  bootinfo_origem_iso(void);  /* 1=iniciado pela ISO, 0=pelo disco */

#endif
