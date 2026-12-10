/* Mailos Beta v0.1 - sistema de arquivos Ultra */
#ifndef MAILOS_ULTRA_H
#define MAILOS_ULTRA_H

#include "tipos.h"
#include "disco.h"

#define ULTRA_MAGIA 0x554C5452u /* "ULTR" */
#define ULTRA_VERSAO 2
#define ULTRA_INODE_RAIZ 1
#define ULTRA_TAMANHO_INODE 128
#define ULTRA_TAMANHO_ENTRADA 64
#define ULTRA_MAX_NOME 55

#define ULTRA_LIVRE 0
#define ULTRA_ARQUIVO 1
#define ULTRA_DIRETORIO 2
#define ULTRA_DISPOSITIVO 3

/* Layout do disco (versao 2) — o setor 0 e o setor de boot (inimin.disk),
 * para o disco.img iniciar o sistema sozinho; o superbloco fica no bloco 1.
 * Blocos: 0 boot | 1 superbloco | 2..17 bitmap | 18..273 inodes |
 * 274..2321 reserva de boot | 2322... dados. A reserva guarda, nesta ordem:
 * cabecalho "MBOT" (1 bloco), estagio 2 inicio.disk (8), nucleo (ate 896) e
 * shell de usuario (ate 128) — ver ULTRA_BOOT_* e src/boot/inicio.disk.asm. */
#define ULTRA_BLOCO_BOOT            0
#define ULTRA_BLOCO_SUPERBLOCO      1
#define ULTRA_BOOT_INICIO           274u
#define ULTRA_BOOT_RESERVA          2048u
#define ULTRA_BOOT_CABECALHO_BLOCO  (ULTRA_BOOT_INICIO)
#define ULTRA_BOOT_ESTAGIO2_BLOCO   (ULTRA_BOOT_INICIO + 1u)
#define ULTRA_BOOT_ESTAGIO2_SETORES 8u
#define ULTRA_BOOT_NUCLEO_BLOCO     (ULTRA_BOOT_INICIO + 1u + ULTRA_BOOT_ESTAGIO2_SETORES)
#define ULTRA_BOOT_NUCLEO_MAX       896u
#define ULTRA_BOOT_SHELL_BLOCO      (ULTRA_BOOT_NUCLEO_BLOCO + ULTRA_BOOT_NUCLEO_MAX)
#define ULTRA_BOOT_SHELL_MAX        128u
#define ULTRA_BOOT_MAGIA            0x544F424Du /* "MBOT" */

typedef struct {
    u32 magia;
    u32 nucleo_setores;
    u32 nucleo_tamanho;
    u32 shell_setores;
    u32 shell_tamanho;
    u32 estagio2_setores;
    u32 estagio2_tamanho;
    u8 reservado[484];
} cabecalho_boot_t;

typedef struct {
    u32 magia;
    u32 versao;
    u32 tamanho_bloco;
    u32 total_blocos;
    u32 blocos_livres;
    u32 inicio_bitmap;
    u32 blocos_bitmap;
    u32 inicio_inodes;
    u32 total_inodes;
    u32 blocos_inodes;
    u32 inicio_dados;
    u32 raiz;
    u32 criado;
    u32 modificado;
    char nome[32];
    u8 reservado[424];
} __attribute__((packed)) superbloco_ultra_t;

typedef struct {
    u32 tipo;
    u32 tamanho;
    u32 inicio;
    u32 blocos;
    u32 pai;
    u32 criado;
    u32 modificado;
    u32 atributos;
    char nome[64];
    u32 reservado[8];
} __attribute__((packed)) inode_ultra_t;

typedef struct {
    u32 inode;
    u32 tipo;
    char nome[56];
} __attribute__((packed)) entrada_ultra_t;

typedef struct {
    u32 total_blocos;
    u32 blocos_livres;
    u32 total_inodes;
    u32 inodes_livres;
    u32 tamanho_bloco;
    char nome[32];
} info_ultra_t;

int  ultra_iniciar(dispositivo_bloco_t *dispositivo);
int  ultra_formatar(dispositivo_bloco_t *dispositivo);
int  ultra_disco_tem_ultra(dispositivo_bloco_t *dispositivo);
int  ultra_disco_tem_boot(dispositivo_bloco_t *dispositivo);
int  ultra_instalar_boot(const u8 *inimin, u32 tam_inimin,
                         const u8 *inicio, u32 tam_inicio,
                         const u8 *nucleo, u32 tam_nucleo,
                         const u8 *shell, u32 tam_shell);
u32  ultra_raiz(void);
int  ultra_ler_inode(u32 numero, inode_ultra_t *saida);
int  ultra_gravar_inode(u32 numero, const inode_ultra_t *inode);
int  ultra_encontrar(u32 pai, const char *nome, u32 *numero);
int  ultra_criar(u32 pai, const char *nome, u32 tipo, u32 *numero);
int  ultra_listar(u32 diretorio, u32 indice, entrada_ultra_t *saida);
int  ultra_ler(u32 numero, u32 deslocamento, void *destino, u32 tamanho);
int  ultra_escrever(u32 numero, u32 deslocamento, const void *origem, u32 tamanho);
int  ultra_truncar(u32 numero);
int  ultra_remover(u32 pai, const char *nome);
int  ultra_mover(u32 pai_origem, const char *nome, u32 pai_destino);
int  ultra_renomear(u32 pai, const char *nome, const char *novo_nome);
void ultra_sincronizar(void);

#endif
