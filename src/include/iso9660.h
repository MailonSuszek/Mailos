/* Mailos Beta v0.1 - leitor ISO9660 da ISO carregada na memoria */
#ifndef MAILOS_ISO9660_H
#define MAILOS_ISO9660_H

#include "tipos.h"
#include "mailos_abi.h"

/* Valida o descritor de volume da imagem e prepara a leitura.
 * Retorno: 1 = ISO valida, 0 = formato invalido. */
int iso9660_iniciar(const void *imagem, u32 tamanho);

/* 1 se uma ISO valida foi preparada. */
int iso9660_ativo(void);

/* Lista um diretorio (caminho relativo a raiz: "", "/", "usr", "/usr/docs").
 * Preenche saida com vfs_info_t (nome, tipo, tamanho, inode).
 * Retorno: quantidade de entradas, -1 = imagem invalida/argumento,
 * -2 = caminho inexistente ou nao e diretorio. */
int iso9660_listar(const char *caminho, vfs_info_t *saida, u32 maximo);

/* Consulta uma entrada. Retorno: 1 = achou, 0 = nao existe. */
int iso9660_estat(const char *caminho, vfs_info_t *saida);

/* Le um arquivo a partir de deslocamento. Retorno: bytes lidos (0 = fim),
 * -1 = erro/caminho invalido/diretorio. */
int iso9660_ler(const char *caminho, u32 deslocamento, void *destino,
                u32 tamanho);

#endif
