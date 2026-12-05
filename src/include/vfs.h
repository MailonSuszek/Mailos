/* Mailos Beta v0.1 - sistema virtual de arquivos */
#ifndef MAILOS_VFS_H
#define MAILOS_VFS_H

#include "tipos.h"
#include "ultra.h"

#define VFS_MAX_CAMINHO 256
#define VFS_MAX_ABERTOS 32

#define VFS_LER      0x01
#define VFS_ESCREVER 0x02
#define VFS_CRIAR    0x04
#define VFS_TRUNCAR  0x08
#define VFS_ANEXAR   0x10

#define VFS_TIPO_ARQUIVO ULTRA_ARQUIVO
#define VFS_TIPO_DIR     ULTRA_DIRETORIO
#define VFS_TIPO_DISP    ULTRA_DISPOSITIVO

typedef struct {
    u32 inode;
    u32 tipo;
    u32 tamanho;
    u32 pai;
    char nome[64];
} vfs_info_t;

typedef void (*vfs_callback_lista)(const char *nome, u32 tipo, u32 tamanho, void *contexto);

int  vfs_iniciar(void);
int  vfs_abrir(const char *caminho, u32 flags);
int  vfs_fechar(int descritor);
int  vfs_ler(int descritor, void *destino, u32 tamanho);
int  vfs_escrever(int descritor, const void *origem, u32 tamanho);
int  vfs_posicionar(int descritor, u32 posicao);
int  vfs_criar(const char *caminho, u32 tipo);
int  vfs_remover(const char *caminho);
int  vfs_estat(const char *caminho, vfs_info_t *saida);
int  vfs_listar(const char *caminho, vfs_callback_lista callback, void *contexto);
int  vfs_mudar_diretorio(const char *caminho);
const char *vfs_diretorio_atual(void);
void vfs_caminho_absoluto(const char *caminho, char *saida, u32 tamanho);
int  vfs_existe(const char *caminho);
void vfs_sincronizar(void);
const info_ultra_t *vfs_info_arquivos(void);

#endif
