/* Mailos Beta v0.1 - sistema virtual de arquivos */
#ifndef MAILOS_VFS_H
#define MAILOS_VFS_H

#include "tipos.h"
#include "mailos_abi.h"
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

typedef void (*vfs_callback_lista)(const char *nome, u32 tipo, u32 tamanho, void *contexto);

int  vfs_iniciar(void);
/* Servicos de disco para o espaco de usuario (comandos discos/formatar/instalar). */
u32  vfs_total_discos(void);
int  vfs_info_disco(u32 indice, info_disco_t *saida);
int  vfs_disco_montado(char *saida, u32 tamanho);
int  vfs_formatar_disco(const char *alvo);       /* 0 ok, -1 nao encontrado, -2 erro */
int  vfs_instalar_sistema(const char *nome);      /* 0 ok, -1 nao montado, -2 erro */

/* Pacotes de atualizacao (.auto) de /atualização no disco montado. */
int  vfs_listar_pacotes(pacote_atualizacao_t *saida, u32 maximo); /* qtd, 0=nenhum, -1=sem disco, -2=iniciado pela ISO */
int  vfs_aplicar_pacote(const char *nome); /* 0 ok, -1 sem disco/pacote, -2 pacote invalido, -3 erro ao gravar, -4 iniciado pela ISO */
int  vfs_ultima_atualizacao(char *saida, u32 tamanho); /* 1=aplicada, 0=nunca atualizado */

/* Aplicativos externos (.app) na pasta aplicativos/ da raiz. Os .sapp sao
 * nativos do sistema e nunca entram nessa pasta. A origem de vfs_instalar_app
 * pode ser um .app direto ou um .comp (arquivo compactado do sistema, ver
 * comp.h) com o .app dentro - o .comp e descompactado e instalado como .app.
 *   vfs_listar_apps:  quantidade, -1 argumento invalido
 *   vfs_instalar_app: 0 ok, -1 origem/nome invalido, -2 origem ilegivel,
 *                     -3 erro ao criar o destino, -4 erro ao copiar
 *   vfs_remover_app:  0 ok, -1 nome invalido, -2 nao existe, -3 erro */
int  vfs_listar_apps(info_app_t *saida, u32 maximo);
int  vfs_instalar_app(const char *origem, char *nome_salvo, u32 tamanho_nome);
int  vfs_remover_app(const char *nome);
int  vfs_abrir(const char *caminho, u32 flags);
int  vfs_fechar(int descritor);
int  vfs_ler(int descritor, void *destino, u32 tamanho);
int  vfs_escrever(int descritor, const void *origem, u32 tamanho);
int  vfs_criar(const char *caminho, u32 tipo);
int  vfs_remover(const char *caminho);
int  vfs_mover(const char *origem, const char *destino); /* destino = pasta */
int  vfs_renomear(const char *caminho, const char *novo_nome); /* item dentro de /usuario */
int  vfs_estat(const char *caminho, vfs_info_t *saida);
/* Lista um diretorio em saida (ate maximo entradas). Retorno: quantidade,
 * -1 = VFS indisponivel/argumento invalido, -2 = caminho nao e diretorio. */
int  vfs_listar_diretorio(const char *caminho, vfs_info_t *saida, u32 maximo);
int  vfs_mudar_diretorio(const char *caminho);
void vfs_caminho_absoluto(const char *caminho, char *saida, u32 tamanho);
int  vfs_existe(const char *caminho);
void vfs_sincronizar(void);

/* Atualizacao baixada esperando o reinicio: marca o pacote, consulta o nome
 * pendente e aplica (chamado pelo SYS_REINICIAR).
 *   vfs_marcar_atualizacao_pendente: 0 ok, -1 erro
 *   vfs_atualizacao_pendente: 1 = ha pendente (nome em 'saida'), 0 = nenhum
 *   vfs_aplicar_pendente: 0 = nada, 1 = aplicou, negativo = erro */
int  vfs_marcar_atualizacao_pendente(const char *nome);
int  vfs_atualizacao_pendente(char *saida, u32 tamanho);
int  vfs_aplicar_pendente(void);

#endif
