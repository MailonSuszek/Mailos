/* Mailos Beta v0.1 - espaco de usuario (ring 3) e sua fronteira com o nucleo */
#ifndef MAILOS_USUARIO_H
#define MAILOS_USUARIO_H

#include "idt.h"
#include "mailos_abi.h"

/* Layout do espaco de enderecamento de usuario. Estas faixas sao a unica
 * memoria que o nucleo aceita nos ponteiros vindos de int 0x80. */
#define USUARIO_CODIGO_BASE   0x40000000u
#define USUARIO_CODIGO_RESERVA 0x01000000u      /* 16 MB (imagem + .bss) */
#define USUARIO_PILHA_BASE    0x50000000u
#define USUARIO_PILHA_PASSO   0x00100000u       /* uma pilha por processo */
#define USUARIO_PILHA_PAGINAS 8u                /* 32 KB por pilha */
#define USUARIO_HEAP_BASE     0x60000000u
#define USUARIO_HEAP_LIMITE   0x70000000u       /* 256 MB virtuais */

/* Mapeia a imagem de usuario (shell + servidor grafico), cria as pilhas e
 * entra em ring 3 no primeiro processo; nunca retorna. */
void usuario_iniciar(void);

/* Troca cooperativamente para o proximo processo de usuario, salvando o
 * contexto atual e restaurando o proximo no quadro de interrupcao r.
 * Retorno: 1 se trocou, 0 se ha um unico processo. */
int usuario_trocar_processo(registros_t *r);

/* Validacao da fronteira ring 3 -> ring 0. Verifica se toda a faixa
 * [endereco, endereco+tamanho) pertence a uma regiao de usuario realmente
 * mapeada (imagem, pilhas ou blocos do heap de usuario). */
int usuario_memoria_valida(u32 endereco, u32 tamanho);

/* Copia uma string da memoria do usuario para o nucleo, parando no NUL ou
 * na capacidade. Retorno: bytes copiados (>=0) ou -1 se o ponteiro sair das
 * regioes de usuario. */
int usuario_copiar_texto(char *destino, u32 origem, u32 capacidade);

/* Heap de usuario: paginas fisicas mapeadas em USUARIO_HEAP_BASE e
 * devolvidas ao PMM em usuario_heap_liberar. As duas funcoes so aceitam
 * enderecos pertencentes a blocos alocados por usuario_heap_alocar. */
void *usuario_heap_alocar(u32 bytes);
int   usuario_heap_liberar(void *ponteiro);

/* Contabiliza um tick de CPU do processo de usuario em execucao (chamado
 * pelo timer do nucleo, a cada interrupcao). */
void usuario_tick(void);

/* Preenche a visao dos processos de usuario (ring 3) para o Gerenciador de
 * Tarefas: PID (MAILOS_PID_USUARIO_BASE + indice), nome, estado e ticks. */
int usuario_listar_processos(info_tarefa_t *saida, int maximo);

#endif
