/* Mailos Beta v0.1 - leitor minimo de imagens MIMG (.img) no nucleo */
#ifndef MAILOS_IMAGEM_H
#define MAILOS_IMAGEM_H

#include "tipos.h"

/* Valida o cabecalho de uma imagem ja carregada na memoria fisica e a
 * desenha centralizada na tela (com escala inteira quando cabe).
 * Retorno: 1 = desenhou, 0 = nada a mostrar (sem imagem/video),
 *          -1 = formato invalido. */
int imagem_exibir(u32 endereco, u32 tamanho);

#endif
