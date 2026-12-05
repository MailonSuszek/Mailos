/* Mailos Beta v0.1 - pilha de rede Ethernet/IP/TCP/UDP */
#ifndef MAILOS_REDE_H
#define MAILOS_REDE_H

#include "tipos.h"

#define REDE_IP_PADRAO      0x0A00020Fu /* 10.0.2.15 */
#define REDE_MASCARA_PADRAO 0xFFFFFF00u /* 255.255.255.0 */
#define REDE_GATEWAY_PADRAO 0x0A000202u /* 10.0.2.2 */
#define REDE_PORTA_TCP      5555
#define REDE_PORTA_UDP      5556

int  rede_iniciar(void);
int  rede_presente(void);
int  rede_processar(void);
void ip_para_texto(u32 ip, char *destino, u32 tamanho);

#endif
