/* Mailos Beta v0.1 - camada de dispositivos de bloco */
#ifndef MAILOS_DISCO_H
#define MAILOS_DISCO_H

#include "tipos.h"
#include "mailos_abi.h"

#define TAMANHO_SETOR 512
#define MAX_DISPOSITIVOS_BLOCO MAILOS_MAX_DISCOS

typedef struct dispositivo_bloco dispositivo_bloco_t;

struct dispositivo_bloco {
    char nome[16];
    char modelo[48];
    u32 setores;
    u32 tamanho_setor;
    int presente;
    int somente_leitura;
    int (*ler)(dispositivo_bloco_t *dispositivo, u32 lba, u32 quantidade, void *destino);
    int (*escrever)(dispositivo_bloco_t *dispositivo, u32 lba, u32 quantidade, const void *origem);
    void *privado;
};

/* info_disco_t e compartilhada com o espaco de usuario (mailos_abi.h). */
void disco_iniciar(void);
int  disco_registrar(dispositivo_bloco_t *dispositivo);
u32  disco_total(void);
dispositivo_bloco_t *disco_obter(u32 indice);
dispositivo_bloco_t *disco_principal(void);
dispositivo_bloco_t *disco_por_nome(const char *nome);
int  disco_ler(dispositivo_bloco_t *dispositivo, u32 lba, u32 quantidade, void *destino);
int  disco_escrever(dispositivo_bloco_t *dispositivo, u32 lba, u32 quantidade, const void *origem);

/* cache de buffers */
void cache_iniciar(void);
int  cache_ler(dispositivo_bloco_t *dispositivo, u32 lba, void *destino);
int  cache_escrever(dispositivo_bloco_t *dispositivo, u32 lba, const void *origem);
void cache_sincronizar(void);
void cache_invalidar(dispositivo_bloco_t *dispositivo);

#endif
