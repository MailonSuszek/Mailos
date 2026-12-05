/* Mailos Beta v0.1 - sistema de arquivos Ultra */
#ifndef MAILOS_ULTRA_H
#define MAILOS_ULTRA_H

#include "tipos.h"
#include "disco.h"

#define ULTRA_MAGIA 0x554C5452u /* "ULTR" */
#define ULTRA_VERSAO 1
#define ULTRA_INODE_RAIZ 1
#define ULTRA_TAMANHO_INODE 128
#define ULTRA_TAMANHO_ENTRADA 64
#define ULTRA_MAX_NOME 55

#define ULTRA_LIVRE 0
#define ULTRA_ARQUIVO 1
#define ULTRA_DIRETORIO 2
#define ULTRA_DISPOSITIVO 3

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
int  ultra_montado(void);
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
void ultra_sincronizar(void);
const info_ultra_t *ultra_info(void);
void ultra_estatisticas(void);

#endif
