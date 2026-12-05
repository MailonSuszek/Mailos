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

/* Converte "a.b.c.d" em a<<24|b<<16|c<<8|d. Retorna 1 se valido. */
int  rede_analisar_ip(const char *texto, u32 *ip);

/* Informacoes da interface de rede (espelhada no shell de usuario) */
typedef struct {
    int  presente;
    u8   mac[6];
    u32  ip;
    u32  mascara;
    u32  gateway;
    u32  rx_pacotes;
    u32  tx_pacotes;
    u32  rx_bytes;
    u32  tx_bytes;
    u32  falhas_tx;
    u32  arp;
    u32  icmp;
    u32  udp;
    u32  tcp;
    u32  dns;      /* servidor DNS em uso (0 = nenhum) */
} info_rede_t;

void rede_obter_info(info_rede_t *info);

/* Cliente DHCP (BOOTP/DHCP): DISCOVER -> OFFER -> REQUEST -> ACK com
 * retransmissoes ate timeout_ms. Em caso de sucesso, configura IP, mascara,
 * gateway e servidor DNS da interface e retorna 1. Se nada responder,
 * mantem os valores padrao (IP fixo) e retorna 0. Chamado por rede_iniciar()
 * logo apos o driver subir; tambem pode ser chamado pelo nucleo depois. */
int  rede_dhcp_configurar(u32 timeout_ms);
int  rede_dhcp_presente(void); /* 1 se o ultimo DHCP configurou a interface */
u32  rede_servidor_dns(void);  /* DNS aprendido via DHCP (0 se nenhum) */

/* Resolve um nome DNS (registro A) usando o servidor aprendido no DHCP.
 * Retorna 1 e o IP em *saida; -1 sem rede; -2 sem servidor DNS;
 * -3 nome nao encontrado; 0 sem resposta (timeout). */
int  rede_resolver(const char *nome, u32 *saida, u32 timeout_ms);

/* Cliente TCP do nucleo (sem comando no shell). As funcoes sao bloqueantes
 * com limite de tempo, para uso por tarefas e daemons do nucleo. destino
 * usa o mesmo formato de IP de REDE_IP_PADRAO;
 * quando porta_local e 0, uma porta efemera (40000+) e escolhida.
 * rede_tcp_conectar() retorna a porta local (o identificador da conexao)
 * ou -1. rede_tcp_enviar() retorna os bytes enfileirados ou -1.
 * rede_tcp_receber() retorna bytes lidos (>0), 0 em timeout sem dados ou
 * -1 se a conexao fechou/nao existe. rede_tcp_fechar() envia FIN e
 * libera o slot. */
int  rede_tcp_conectar(u32 destino, u16 porta_destino, u16 porta_local, u32 timeout_ms);
int  rede_tcp_enviar(u16 porta_local, const u8 *dados, u32 tamanho);
int  rede_tcp_receber(u16 porta_local, u8 *buffer, u32 capacidade, u32 timeout_ms);
int  rede_tcp_fechar(u16 porta_local);

#endif
