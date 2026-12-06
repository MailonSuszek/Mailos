/* Mailos Beta v0.1 - espaco de usuario (ring 3) */
#ifndef MAILOS_USUARIO_H
#define MAILOS_USUARIO_H

#include "idt.h"

/* Mapeia a imagem de usuario (shell + servidor grafico), cria as pilhas e
 * entra em ring 3 no primeiro processo; nunca retorna. */
void usuario_iniciar(void);

/* Troca cooperativamente para o proximo processo de usuario, salvando o
 * contexto atual e restaurando o proximo no quadro de interrupcao r.
 * Retorno: 1 se trocou, 0 se ha um unico processo. */
int usuario_trocar_processo(registros_t *r);

#endif
