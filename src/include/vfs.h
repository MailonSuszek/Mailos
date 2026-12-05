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
/* Servicos de disco para o espaco de usuario (comandos discos/formatar/instalar). */
u32  vfs_total_discos(void);
int  vfs_info_disco(u32 indice, info_disco_t *saida);
int  vfs_disco_montado(char *saida, u32 tamanho);
int  vfs_formatar_disco(const char *alvo);       /* 0 ok, -1 nao encontrado, -2 erro */
int  vfs_instalar_sistema(const char *nome);      /* 0 ok, -1 nao montado, -2 erro */

/* Pacotes de atualizacao (.auto): do disco montado (/atualizacao) e,
 * no boot pela ISO, tambem o pacote carregado em memoria pelo bootloader. */
#define ATUALIZACOES_MAXIMO 16
#define PACOTE_ORIGEM_DISCO 0
#define PACOTE_ORIGEM_ISO   1
typedef struct {
    char nome[64];
    u32  tamanho;
    u32  origem; /* PACOTE_ORIGEM_DISCO ou PACOTE_ORIGEM_ISO */
} pacote_atualizacao_t;

int  vfs_listar_pacotes(pacote_atualizacao_t *saida, u32 maximo); /* qtd, 0=nenhum, -1=sem disco */
int  vfs_aplicar_pacote(const char *nome, u32 origem); /* 0 ok, -1 sem disco/pacote, -2 pacote invalido, -3 erro ao gravar */
int  vfs_abrir(const char *caminho, u32 flags);
int  vfs_fechar(int descritor);
int  vfs_ler(int descritor, void *destino, u32 tamanho);
int  vfs_escrever(int descritor, const void *origem, u32 tamanho);
int  vfs_criar(const char *caminho, u32 tipo);
int  vfs_remover(const char *caminho);
int  vfs_estat(const char *caminho, vfs_info_t *saida);
int  vfs_mudar_diretorio(const char *caminho);
void vfs_caminho_absoluto(const char *caminho, char *saida, u32 tamanho);
int  vfs_existe(const char *caminho);
void vfs_sincronizar(void);

#endif
