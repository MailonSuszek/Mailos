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
u32  rede_ip(void);
u32  rede_gateway(void);
u32  rede_mascara(void);
const char *rede_mac_texto(void);
const char *rede_ip_texto(void);
int  rede_processar(void);
int  rede_ping(u32 destino, u32 *milissegundos);
int  rede_enviar_udp(u32 destino, u16 porta, const void *dados, u32 tamanho);
u32  texto_para_ip(const char *texto);
void ip_para_texto(u32 ip, char *destino, u32 tamanho);
void rede_listar(void);
void rede_listar_arp(void);
void rede_listar_tcp(void);

#endif
