/* Mailos Beta v0.1 - driver Intel e1000 e pilha TCP/IP
 * Implementa ARP, IPv4, ICMP (ping), UDP e um servidor TCP de eco.
 * O e1000 e acessado por MMIO e as filas sao processadas por polling.
 */
#include "rede.h"
#include "pci.h"
#include "vmm.h"
#include "pmm.h"
#include "io.h"
#include "string.h"
#include "console.h"
#include "printf.h"
#include "timer.h"
#include "registro.h"

#define E1000_CTRL   0x0000
#define E1000_STATUS 0x0008
#define E1000_EECD   0x0010
#define E1000_EERD   0x0014
#define E1000_ICR    0x00C0
#define E1000_ITR    0x00C4
#define E1000_IMS    0x00D0
#define E1000_IMC    0x00D8
#define E1000_RCTL   0x0100
#define E1000_TCTL   0x0400
#define E1000_RDBAL  0x2800
#define E1000_RDBAH  0x2804
#define E1000_RDLEN  0x2808
#define E1000_RDH    0x2810
#define E1000_RDT    0x2818
#define E1000_TDBAL  0x3800
#define E1000_TDBAH  0x3804
#define E1000_TDLEN  0x3808
#define E1000_TDH    0x3810
#define E1000_TDT    0x3818
#define E1000_RAL0   0x5400
#define E1000_RAH0   0x5404

#define E1000_CTRL_RST 0x04000000u
#define E1000_CTRL_SLU 0x00000040u
#define E1000_CTRL_ASDE 0x00000020u
#define E1000_RCTL_EN  0x00000002u
#define E1000_RCTL_BAM 0x00008000u
#define E1000_RCTL_SECRC 0x04000000u
#define E1000_TCTL_EN  0x00000002u
#define E1000_TCTL_PSP 0x00000008u
#define E1000_TCTL_CT  0x00000100u
#define E1000_TCTL_COLD 0x00040000u

#define DESCRITORES_RX 32
#define DESCRITORES_TX 16
#define TAMANHO_PACOTE 2048

typedef struct {
    u32 endereco_baixo;
    u32 endereco_alto;
    u16 comprimento;
    u8  cso;
    u8  cmd;
    u8  status;
    u8  erros;
    u16 especial;
} __attribute__((packed)) descritor_e1000_t;

typedef struct {
    u8 destino[6];
    u8 origem[6];
    u16 tipo;
} __attribute__((packed)) cabecalho_ethernet_t;

typedef struct {
    u8 versao_ihl;
    u8 tos;
    u16 comprimento;
    u16 identificacao;
    u16 fragmento;
    u8 ttl;
    u8 protocolo;
    u16 checksum;
    u32 origem;
    u32 destino;
} __attribute__((packed)) cabecalho_ip_t;

typedef struct {
    u8 tipo;
    u8 codigo;
    u16 checksum;
    u16 identificacao;
    u16 sequencia;
} __attribute__((packed)) cabecalho_icmp_t;

typedef struct {
    u16 origem;
    u16 destino;
    u16 comprimento;
    u16 checksum;
} __attribute__((packed)) cabecalho_udp_t;

typedef struct {
    u16 origem;
    u16 destino;
    u32 sequencia;
    u32 confirmacao;
    u8 deslocamento;
    u8 sinalizadores;
    u16 janela;
    u16 checksum;
    u16 urgente;
} __attribute__((packed)) cabecalho_tcp_t;

typedef struct {
    u16 hardware;
    u16 protocolo;
    u8 tamanho_hardware;
    u8 tamanho_protocolo;
    u16 operacao;
    u8 mac_origem[6];
    u32 ip_origem;
    u8 mac_destino[6];
    u32 ip_destino;
} __attribute__((packed)) pacote_arp_t;

static volatile u8 *mmio;
static u8 mac_local[6];
static u32 ip_local = REDE_IP_PADRAO;
static u32 mascara_local = REDE_MASCARA_PADRAO;
static u32 gateway_local = REDE_GATEWAY_PADRAO;
static char mac_texto[20];
static char ip_texto[20];
static int presente;

static descritor_e1000_t *anel_rx;
static descritor_e1000_t *anel_tx;
static u8 *buffers_rx[DESCRITORES_RX];
static u8 *buffers_tx[DESCRITORES_TX];
static u32 indice_rx;
static u32 indice_tx;

static u8 pacote_tx[1600];
static u8 transporte_tx[1500];
static u8 pacote_rx[TAMANHO_PACOTE];

static u32 rx_pacotes, tx_pacotes, rx_bytes, tx_bytes;
static u32 falhas_tx, ultimo_estado_tx;
static u32 contador_arp, contador_icmp, contador_udp, contador_tcp;
static volatile int processando;
static volatile int ping_recebido;
static volatile u16 ping_ultima_sequencia;

typedef struct {
    u32 ip;
    u8 mac[6];
    int valido;
    u32 idade;
} entrada_arp_t;

static entrada_arp_t arp_cache[8];

typedef struct {
    int usado;
    int estado;
    u32 ip_remoto;
    u16 porta_remota;
    u16 porta_local;
    u32 sequencia;
    u32 confirmacao;
    u32 ultimo_uso;
} conexao_tcp_t;

#define TCP_FECHADO 0
#define TCP_SIN_RECEBIDO 1
#define TCP_ESTABELECIDO 2
#define TCP_FECHANDO 3

static conexao_tcp_t conexoes[4];
static u32 sequencia_inicial;

static u16 trocar16(u16 v)
{
    return (u16)((v >> 8) | (v << 8));
}

static u32 trocar32(u32 v)
{
    return ((v & 0x000000FFu) << 24) |
           ((v & 0x0000FF00u) << 8) |
           ((v & 0x00FF0000u) >> 8) |
           ((v & 0xFF000000u) >> 24);
}

static u32 ler_reg(u32 deslocamento)
{
    return *(volatile u32 *)(mmio + deslocamento);
}

static void escrever_reg(u32 deslocamento, u32 valor)
{
    *(volatile u32 *)(mmio + deslocamento) = valor;
}

static u16 checksum_partes(const u8 *a, u32 na, const u8 *b, u32 nb)
{
    u32 soma = 0;
    for (u32 i = 0; i < na; i += 2) {
        u16 palavra = (u16)(a[i] << 8);
        if (i + 1 < na) palavra |= a[i + 1];
        soma += palavra;
    }
    for (u32 i = 0; i < nb; i += 2) {
        u16 palavra = (u16)(b[i] << 8);
        if (i + 1 < nb) palavra |= b[i + 1];
        soma += palavra;
    }
    while (soma >> 16) soma = (soma & 0xFFFF) + (soma >> 16);
    return (u16)(~soma);
}

static u16 checksum(const u8 *dados, u32 tamanho)
{
    return checksum_partes(dados, tamanho, NULL, 0);
}

static u16 eeprom_ler(u8 endereco)
{
    /* limpa dados e o bit DONE antes de iniciar a leitura */
    escrever_reg(E1000_EERD, ((u32)endereco << 8) | 1);
    for (u32 i = 0; i < 100000; i++) {
        u32 valor = ler_reg(E1000_EERD);
        if (valor & (1u << 4)) return (u16)(valor >> 16);
    }
    return 0;
}

static void ler_mac(void)
{
    for (int i = 0; i < 3; i++) {
        u16 palavra = eeprom_ler((u8)i);
        mac_local[i * 2] = (u8)(palavra & 0xFF);
        mac_local[i * 2 + 1] = (u8)(palavra >> 8);
    }
    int valido = 1;
    for (int i = 0; i < 6; i++) {
        if (mac_local[i] == 0 || mac_local[i] == 0xFF) valido = 0;
    }
    if (!valido) {
        u32 baixo = ler_reg(E1000_RAL0);
        u32 alto = ler_reg(E1000_RAH0);
        mac_local[0] = (u8)(baixo & 0xFF);
        mac_local[1] = (u8)((baixo >> 8) & 0xFF);
        mac_local[2] = (u8)((baixo >> 16) & 0xFF);
        mac_local[3] = (u8)((baixo >> 24) & 0xFF);
        mac_local[4] = (u8)(alto & 0xFF);
        mac_local[5] = (u8)((alto >> 8) & 0xFF);
    }
    snprintf(mac_texto, sizeof(mac_texto), "%02x:%02x:%02x:%02x:%02x:%02x",
             mac_local[0], mac_local[1], mac_local[2],
             mac_local[3], mac_local[4], mac_local[5]);
}

u32 texto_para_ip(const char *texto)
{
    u32 partes[4] = { 0, 0, 0, 0 };
    int parte = 0;
    if (!texto) return 0;
    for (const char *p = texto; *p && parte < 4; p++) {
        if (*p >= '0' && *p <= '9') {
            partes[parte] = partes[parte] * 10 + (u32)(*p - '0');
            if (partes[parte] > 255) return 0;
        } else if (*p == '.') {
            parte++;
        } else {
            return 0;
        }
    }
    if (parte != 3) return 0;
    return (partes[0] << 24) | (partes[1] << 16) | (partes[2] << 8) | partes[3];
}

void ip_para_texto(u32 ip, char *destino, u32 tamanho)
{
    if (!destino || !tamanho) return;
    snprintf(destino, tamanho, "%u.%u.%u.%u",
             (ip >> 24) & 0xFF, (ip >> 16) & 0xFF, (ip >> 8) & 0xFF, ip & 0xFF);
}

static void arp_adicionar(u32 ip, const u8 *mac)
{
    int livre = -1;
    for (int i = 0; i < 8; i++) {
        if (arp_cache[i].valido && arp_cache[i].ip == ip) {
            memcpy(arp_cache[i].mac, mac, 6);
            arp_cache[i].idade = timer_ticks();
            return;
        }
        if (!arp_cache[i].valido && livre < 0) livre = i;
    }
    if (livre < 0) livre = 0;
    arp_cache[livre].valido = 1;
    arp_cache[livre].ip = ip;
    memcpy(arp_cache[livre].mac, mac, 6);
    arp_cache[livre].idade = timer_ticks();
}

static int arp_resolver(u32 ip, u8 *mac)
{
    for (int i = 0; i < 8; i++) {
        if (arp_cache[i].valido && arp_cache[i].ip == ip) {
            memcpy(mac, arp_cache[i].mac, 6);
            return 1;
        }
    }
    return 0;
}

static int enviar_ethernet(const u8 *destino, u16 tipo, const u8 *dados, u32 tamanho)
{
    if (!presente || tamanho + 14 > 1514) return 0;
    descritor_e1000_t *d = &anel_tx[indice_tx];
    u8 *buffer = buffers_tx[indice_tx];
    cabecalho_ethernet_t *eth = (cabecalho_ethernet_t *)buffer;
    memcpy(eth->destino, destino, 6);
    memcpy(eth->origem, mac_local, 6);
    eth->tipo = trocar16(tipo);
    memcpy(buffer + 14, dados, tamanho);
    u32 total = tamanho + 14;
    if (total < 60) {
        memset(buffer + total, 0, 60 - total);
        total = 60;
    }
    d->endereco_baixo = (u32)buffer;
    d->endereco_alto = 0;
    d->comprimento = (u16)total;
    d->cso = 0;
    d->cmd = 0x0B; /* EOP | IFCS | RS */
    d->status = 0;
    d->erros = 0;
    d->especial = 0;
    indice_tx = (indice_tx + 1) % DESCRITORES_TX;
    escrever_reg(E1000_TDT, indice_tx);
    volatile u8 *estado = &d->status;
    for (u32 i = 0; i < 1000000; i++) {
        if (*estado & 0x01) break;
    }
    if (!(*estado & 0x01)) {
        falhas_tx++;
        ultimo_estado_tx = *estado;
        return 0;
    }
    tx_pacotes++;
    tx_bytes += total;
    return 1;
}

static void enviar_arp(u16 operacao, const u8 *mac_destino, u32 ip_destino)
{
    static const u8 difusao[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    u8 quadro[60];
    memset(quadro, 0, sizeof(quadro));
    pacote_arp_t *arp = (pacote_arp_t *)quadro;
    arp->hardware = trocar16(1);
    arp->protocolo = trocar16(0x0800);
    arp->tamanho_hardware = 6;
    arp->tamanho_protocolo = 4;
    arp->operacao = trocar16(operacao);
    memcpy(arp->mac_origem, mac_local, 6);
    arp->ip_origem = trocar32(ip_local);
    if (mac_destino) memcpy(arp->mac_destino, mac_destino, 6);
    else memset(arp->mac_destino, 0xFF, 6);
    arp->ip_destino = trocar32(ip_destino);
    enviar_ethernet(mac_destino ? mac_destino : difusao, 0x0806, quadro, 60);
    contador_arp++;
}

static void arp_solicitar(u32 ip)
{
    u8 difusao[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    enviar_arp(1, difusao, ip);
}

static int enviar_ip(u32 destino, u8 protocolo, const u8 *dados, u32 tamanho)
{
    u8 mac[6];
    if (!arp_resolver(destino, mac)) {
        arp_solicitar(destino);
        return 0;
    }
    if (tamanho + 20 + 14 > 1514) return 0;
    cabecalho_ip_t *ip = (cabecalho_ip_t *)pacote_tx;
    memset(ip, 0, 20);
    ip->versao_ihl = 0x45;
    ip->tos = 0;
    ip->comprimento = trocar16((u16)(20 + tamanho));
    ip->identificacao = trocar16((u16)(timer_ticks() & 0xFFFF));
    ip->fragmento = trocar16(0x4000);
    ip->ttl = 64;
    ip->protocolo = protocolo;
    ip->origem = trocar32(ip_local);
    ip->destino = trocar32(destino);
    ip->checksum = 0;
    ip->checksum = trocar16(checksum((const u8 *)ip, 20));
    if (tamanho) memcpy(pacote_tx + 20, dados, tamanho);
    return enviar_ethernet(mac, 0x0800, pacote_tx, 20 + tamanho);
}

static void enviar_icmp_echo(u32 destino, u16 identificacao, u16 sequencia, int resposta)
{
    cabecalho_icmp_t *icmp = (cabecalho_icmp_t *)transporte_tx;
    memset(icmp, 0, sizeof(*icmp));
    icmp->tipo = resposta ? 0 : 8;
    icmp->codigo = 0;
    icmp->identificacao = trocar16(identificacao);
    icmp->sequencia = trocar16(sequencia);
    icmp->checksum = 0;
    icmp->checksum = trocar16(checksum((const u8 *)icmp, sizeof(*icmp)));
    enviar_ip(destino, 1, transporte_tx, sizeof(*icmp));
    contador_icmp++;
}

/* ------------------------------------------------------------------ */
/* TCP                                                                */
/* ------------------------------------------------------------------ */

static void tcp_enviar(conexao_tcp_t *c, u8 sinalizadores, const u8 *dados, u32 tamanho)
{
    if (!c || c->estado == TCP_FECHADO) return;
    if (tamanho > 1400) tamanho = 1400;
    cabecalho_tcp_t *tcp = (cabecalho_tcp_t *)transporte_tx;
    memset(tcp, 0, sizeof(*tcp));
    tcp->origem = trocar16(c->porta_local);
    tcp->destino = trocar16(c->porta_remota);
    tcp->sequencia = trocar32(c->sequencia);
    tcp->confirmacao = trocar32(c->confirmacao);
    tcp->deslocamento = (u8)((sizeof(cabecalho_tcp_t) / 4) << 4);
    tcp->sinalizadores = sinalizadores;
    tcp->janela = trocar16(4096);
    tcp->checksum = 0;
    if (tamanho && dados) memcpy(transporte_tx + sizeof(cabecalho_tcp_t), dados, tamanho);

    u8 pseudo[12];
    u32 ip_rede = trocar32(ip_local);
    u32 destino_rede = trocar32(c->ip_remoto);
    memcpy(pseudo, &ip_rede, 4);
    memcpy(pseudo + 4, &destino_rede, 4);
    pseudo[8] = 0;
    pseudo[9] = 6;
    pseudo[10] = (u8)((sizeof(cabecalho_tcp_t) + tamanho) >> 8);
    pseudo[11] = (u8)((sizeof(cabecalho_tcp_t) + tamanho) & 0xFF);
    u16 soma = checksum_partes(pseudo, 12, transporte_tx, sizeof(cabecalho_tcp_t) + tamanho);
    tcp->checksum = trocar16(soma);

    if (enviar_ip(c->ip_remoto, 6, transporte_tx, sizeof(cabecalho_tcp_t) + tamanho)) {
        c->sequencia += tamanho;
        if (sinalizadores & 0x02) c->sequencia++; /* SYN */
        if (sinalizadores & 0x01) c->sequencia++; /* FIN */
        contador_tcp++;
    }
}

static conexao_tcp_t *tcp_obter_conexao(u32 ip, u16 porta_remota)
{
    for (int i = 0; i < 4; i++) {
        if (conexoes[i].usado && conexoes[i].ip_remoto == ip &&
            conexoes[i].porta_remota == porta_remota) {
            return &conexoes[i];
        }
    }
    return NULL;
}

static conexao_tcp_t *tcp_nova_conexao(u32 ip, u16 porta_remota, u16 porta_local)
{
    for (int i = 0; i < 4; i++) {
        if (!conexoes[i].usado) {
            conexao_tcp_t *c = &conexoes[i];
            memset(c, 0, sizeof(*c));
            c->usado = 1;
            c->estado = TCP_SIN_RECEBIDO;
            c->ip_remoto = ip;
            c->porta_remota = porta_remota;
            c->porta_local = porta_local;
            c->sequencia = sequencia_inicial + timer_ticks() * 37 + i * 101;
            c->ultimo_uso = timer_ticks();
            return c;
        }
    }
    return NULL;
}

static void tcp_receber(const u8 *dados, u32 tamanho, u32 ip_origem)
{
    if (tamanho < 20) return;
    const cabecalho_tcp_t *tcp = (const cabecalho_tcp_t *)dados;
    u16 porta_origem = trocar16(tcp->origem);
    u16 porta_destino = trocar16(tcp->destino);
    u32 sequencia = trocar32(tcp->sequencia);
    u32 confirmacao = trocar32(tcp->confirmacao);
    u8 sinalizadores = tcp->sinalizadores;
    u32 cabecalho = (u32)(tcp->deslocamento >> 4) * 4;
    if (cabecalho < 20 || cabecalho > tamanho) return;
    u32 dados_tamanho = tamanho - cabecalho;
    const u8 *carga = dados + cabecalho;

    conexao_tcp_t *c = tcp_obter_conexao(ip_origem, porta_origem);
    if (!c) {
        if (porta_destino != REDE_PORTA_TCP || !(sinalizadores & 0x02)) return;
        c = tcp_nova_conexao(ip_origem, porta_origem, porta_destino);
        if (!c) return;
        c->confirmacao = sequencia + 1;
        tcp_enviar(c, 0x12, NULL, 0); /* SYN | ACK */
        return;
    }

    if (sinalizadores & 0x04) { /* RST */
        c->usado = 0;
        c->estado = TCP_FECHADO;
        return;
    }
    if (sinalizadores & 0x02) { /* SYN repetido */
        c->confirmacao = sequencia + 1;
        c->sequencia = sequencia_inicial + timer_ticks() * 37;
        tcp_enviar(c, 0x12, NULL, 0);
        return;
    }
    if (c->estado == TCP_SIN_RECEBIDO) {
        if ((sinalizadores & 0x10) && confirmacao == c->sequencia) {
            c->estado = TCP_ESTABELECIDO;
        } else {
            return;
        }
    }
    if (c->estado == TCP_ESTABELECIDO && dados_tamanho > 0) {
        if (sequencia == c->confirmacao) {
            c->confirmacao += dados_tamanho;
            tcp_enviar(c, 0x18, carga, dados_tamanho); /* PSH | ACK, eco */
        } else {
            tcp_enviar(c, 0x10, NULL, 0); /* ACK */
        }
    }
    if (sinalizadores & 0x01) { /* FIN */
        c->confirmacao++;
        tcp_enviar(c, 0x11, NULL, 0); /* FIN | ACK */
        c->estado = TCP_FECHADO;
        c->usado = 0;
    }
}

/* ------------------------------------------------------------------ */
/* recepcao                                                           */
/* ------------------------------------------------------------------ */

static void processar_arp(const u8 *dados, u32 tamanho)
{
    if (tamanho < (u32)sizeof(pacote_arp_t)) return;
    const pacote_arp_t *arp = (const pacote_arp_t *)dados;
    if (trocar16(arp->hardware) != 1 || trocar16(arp->protocolo) != 0x0800) return;
    u32 ip_origem = trocar32(arp->ip_origem);
    u32 ip_destino = trocar32(arp->ip_destino);
    u16 operacao = trocar16(arp->operacao);
    arp_adicionar(ip_origem, arp->mac_origem);
    if (operacao == 1 && ip_destino == ip_local) {
        enviar_arp(2, arp->mac_origem, ip_origem);
    }
}

static void processar_icmp(const u8 *dados, u32 tamanho, u32 ip_origem)
{
    if (tamanho < 8) return;
    const cabecalho_icmp_t *icmp = (const cabecalho_icmp_t *)dados;
    if (icmp->tipo == 8) {
        enviar_icmp_echo(ip_origem, trocar16(icmp->identificacao),
                         trocar16(icmp->sequencia), 1);
    } else if (icmp->tipo == 0 && trocar16(icmp->identificacao) == 0x4D41) {
        ping_recebido = 1;
        ping_ultima_sequencia = trocar16(icmp->sequencia);
    }
}

static void processar_udp(const u8 *dados, u32 tamanho, u32 ip_origem)
{
    if (tamanho < 8) return;
    const cabecalho_udp_t *udp = (const cabecalho_udp_t *)dados;
    u16 porta_destino = trocar16(udp->destino);
    u16 porta_origem = trocar16(udp->origem);
    u16 comprimento = trocar16(udp->comprimento);
    if (comprimento < 8 || comprimento > tamanho) return;
    u32 dados_tamanho = comprimento - 8;
    const u8 *carga = dados + 8;
    contador_udp++;
    if (porta_destino == REDE_PORTA_UDP) {
        /* servidor de eco UDP */
        u8 resposta[1400];
        if (dados_tamanho > sizeof(resposta)) dados_tamanho = sizeof(resposta);
        memcpy(resposta, carga, dados_tamanho);
        u8 *saida = transporte_tx;
        cabecalho_udp_t *novo = (cabecalho_udp_t *)saida;
        novo->origem = trocar16(REDE_PORTA_UDP);
        novo->destino = trocar16(porta_origem);
        novo->comprimento = trocar16((u16)(8 + dados_tamanho));
        novo->checksum = 0;
        memcpy(saida + 8, resposta, dados_tamanho);
        enviar_ip(ip_origem, 17, saida, 8 + dados_tamanho);
    }
}

static void processar_ip(const u8 *dados, u32 tamanho)
{
    if (tamanho < 20) return;
    const cabecalho_ip_t *ip = (const cabecalho_ip_t *)dados;
    if ((ip->versao_ihl >> 4) != 4) return;
    u32 cabecalho = (u32)(ip->versao_ihl & 0x0F) * 4;
    if (cabecalho < 20 || cabecalho > tamanho) return;
    u16 comprimento = trocar16(ip->comprimento);
    if (comprimento < cabecalho || comprimento > tamanho) return;
    u32 origem = trocar32(ip->origem);
    u32 destino = trocar32(ip->destino);
    if (destino != ip_local && destino != 0xFFFFFFFFu) return;
    const u8 *carga = dados + cabecalho;
    u32 carga_tamanho = comprimento - cabecalho;

    switch (ip->protocolo) {
        case 1: processar_icmp(carga, carga_tamanho, origem); break;
        case 6: tcp_receber(carga, carga_tamanho, origem); break;
        case 17: processar_udp(carga, carga_tamanho, origem); break;
        default: break;
    }
}

static void processar_ethernet(const u8 *quadro, u32 tamanho)
{
    if (tamanho < 14) return;
    const cabecalho_ethernet_t *eth = (const cabecalho_ethernet_t *)quadro;
    u16 tipo = trocar16(eth->tipo);
    const u8 *carga = quadro + 14;
    u32 carga_tamanho = tamanho - 14;
    if (tipo == 0x0806) processar_arp(carga, carga_tamanho);
    else if (tipo == 0x0800) processar_ip(carga, carga_tamanho);
}

int rede_processar(void)
{
    if (!presente) return 0;
    u32 flags = desabilitar_interrupcoes();
    if (processando) { restaurar_flags(flags); return 0; }
    processando = 1;
    restaurar_flags(flags);

    int processados = 0;
    for (int rodada = 0; rodada < DESCRITORES_RX; rodada++) {
        descritor_e1000_t *d = &anel_rx[indice_rx];
        if (!(d->status & 0x01)) break; /* DD */
        u32 tamanho = d->comprimento;
        if (tamanho > TAMANHO_PACOTE) tamanho = TAMANHO_PACOTE;
        memcpy(pacote_rx, (const void *)d->endereco_baixo, tamanho);
        d->status = 0;
        indice_rx = (indice_rx + 1) % DESCRITORES_RX;
        escrever_reg(E1000_RDT, (indice_rx + DESCRITORES_RX - 1) % DESCRITORES_RX);
        rx_pacotes++;
        rx_bytes += tamanho;
        processar_ethernet(pacote_rx, tamanho);
        processados++;
    }

    for (int i = 0; i < 4; i++) {
        if (conexoes[i].usado && conexoes[i].estado == TCP_FECHADO) conexoes[i].usado = 0;
    }

    u32 fim = desabilitar_interrupcoes();
    processando = 0;
    restaurar_flags(fim);
    return processados;
}

/* ------------------------------------------------------------------ */
/* interface publica                                                  */
/* ------------------------------------------------------------------ */

int rede_iniciar(void)
{
    presente = 0;
    memset(arp_cache, 0, sizeof(arp_cache));
    memset(conexoes, 0, sizeof(conexoes));
    rx_pacotes = tx_pacotes = rx_bytes = tx_bytes = 0;
    falhas_tx = ultimo_estado_tx = 0;
    contador_arp = contador_icmp = contador_udp = contador_tcp = 0;
    sequencia_inicial = 0x4D41494Cu;
    processando = 0;
    ping_recebido = 0;
    ping_ultima_sequencia = 0;

    const dispositivo_pci_t *pci = NULL;
    for (u32 i = 0; i < pci_total(); i++) {
        const dispositivo_pci_t *d = pci_obter(i);
        if (d && d->classe == 0x02 && d->fornecedor == 0x8086) { pci = d; break; }
    }
    if (!pci) {
        registro_escrever(LOG_AVISO, "nenhuma placa de rede Intel encontrada");
        return 0;
    }
    u32 bar = pci->bar[0] & 0xFFFFFFF0u;
    if (!bar) {
        registro_escrever(LOG_ERRO, "BAR da placa de rede invalido");
        return 0;
    }
    vmm_mapear_faixa(bar, bar, 0x20000,
                     VMM_PRESENTE | VMM_ESCRITA | VMM_PCD);
    mmio = (volatile u8 *)bar;
    pci_habilitar_barramento(pci->barramento, pci->slot, pci->funcao);

    /* reinicia o controlador */
    escrever_reg(E1000_IMC, 0xFFFFFFFF);
    escrever_reg(E1000_CTRL, ler_reg(E1000_CTRL) | E1000_CTRL_RST);
    for (u32 i = 0; i < 1000000; i++) {
        if (!(ler_reg(E1000_CTRL) & E1000_CTRL_RST)) break;
    }
    escrever_reg(E1000_IMC, 0xFFFFFFFF);
    escrever_reg(E1000_ITR, 0);

    ler_mac();

    anel_rx = (descritor_e1000_t *)pmm_alocar_pagina();
    anel_tx = (descritor_e1000_t *)pmm_alocar_pagina();
    if (!anel_rx || !anel_tx) return 0;
    memset(anel_rx, 0, 4096);
    memset(anel_tx, 0, 4096);

    for (int i = 0; i < DESCRITORES_RX; i++) {
        buffers_rx[i] = (u8 *)pmm_alocar_pagina();
        if (!buffers_rx[i]) return 0;
        anel_rx[i].endereco_baixo = (u32)buffers_rx[i];
        anel_rx[i].status = 0;
    }
    for (int i = 0; i < DESCRITORES_TX; i++) {
        buffers_tx[i] = (u8 *)pmm_alocar_pagina();
        if (!buffers_tx[i]) return 0;
        memset(buffers_tx[i], 0, TAMANHO_PACOTE);
        anel_tx[i].status = 0;
        anel_tx[i].cmd = 0;
    }

    indice_rx = 0;
    indice_tx = 0;
    escrever_reg(E1000_RDBAL, (u32)anel_rx);
    escrever_reg(E1000_RDBAH, 0);
    escrever_reg(E1000_RDLEN, DESCRITORES_RX * sizeof(descritor_e1000_t));
    escrever_reg(E1000_RDH, 0);
    escrever_reg(E1000_RDT, DESCRITORES_RX - 1);
    escrever_reg(E1000_TDBAL, (u32)anel_tx);
    escrever_reg(E1000_TDBAH, 0);
    escrever_reg(E1000_TDLEN, DESCRITORES_TX * sizeof(descritor_e1000_t));
    escrever_reg(E1000_TDH, 0);
    escrever_reg(E1000_TDT, 0);

    escrever_reg(E1000_CTRL, ler_reg(E1000_CTRL) | E1000_CTRL_SLU | E1000_CTRL_ASDE);
    escrever_reg(E1000_RCTL, E1000_RCTL_EN | E1000_RCTL_BAM | E1000_RCTL_SECRC);
    escrever_reg(E1000_TCTL, E1000_TCTL_EN | E1000_TCTL_PSP | E1000_TCTL_CT | E1000_TCTL_COLD);

    presente = 1;
    ip_para_texto(ip_local, ip_texto, sizeof(ip_texto));
    registro_escrever(LOG_INFO, "rede e1000 pronta: %s, IP %s", mac_texto, ip_texto);
    return 1;
}

int rede_presente(void) { return presente; }
u32 rede_ip(void) { return ip_local; }
u32 rede_gateway(void) { return gateway_local; }
u32 rede_mascara(void) { return mascara_local; }
const char *rede_mac_texto(void) { return mac_texto; }
const char *rede_ip_texto(void) { return ip_texto; }

int rede_ping(u32 destino, u32 *milissegundos)
{
    if (!presente) return 0;
    ping_recebido = 0;
    ping_ultima_sequencia = 0;
    u32 inicio = timer_ticks();
    for (int tentativa = 0; tentativa < 300; tentativa++) {
        if (tentativa == 0 || (tentativa % 20) == 0) {
            enviar_icmp_echo(destino, 0x4D41, (u16)(tentativa / 20 + 1), 0);
        }
        rede_processar();
        if (ping_recebido) {
            if (milissegundos) *milissegundos = (timer_ticks() - inicio) * 10;
            return 1;
        }
        timer_esperar_ticks(1);
    }
    return 0;
}

int rede_enviar_udp(u32 destino, u16 porta, const void *dados, u32 tamanho)
{
    if (!presente || tamanho > 1400) return 0;
    cabecalho_udp_t *udp = (cabecalho_udp_t *)transporte_tx;
    udp->origem = trocar16(5557);
    udp->destino = trocar16(porta);
    udp->comprimento = trocar16((u16)(8 + tamanho));
    udp->checksum = 0;
    if (tamanho) memcpy(transporte_tx + 8, dados, tamanho);
    return enviar_ip(destino, 17, transporte_tx, 8 + tamanho);
}

void rede_listar(void)
{
    if (!presente) {
        console_printf("Rede: nenhuma interface ativa.\n");
        return;
    }
    char gw[20], mascara[20];
    ip_para_texto(gateway_local, gw, sizeof(gw));
    ip_para_texto(mascara_local, mascara, sizeof(mascara));
    console_printf("Interface e1000: %s\n", mac_texto);
    console_printf("  IP %s  mascara %s  gateway %s\n", ip_texto, mascara, gw);
    u32 status = ler_reg(E1000_STATUS);
    console_printf("  link: %s  RX %u pacotes/%u bytes  TX %u/%u bytes\n",
                   (status & 0x02) ? "ativo" : "sem link",
                   rx_pacotes, rx_bytes, tx_pacotes, tx_bytes);
    console_printf("  ARP %u  ICMP %u  UDP %u  TCP %u\n",
                   contador_arp, contador_icmp, contador_udp, contador_tcp);
    if (falhas_tx) console_printf("  falhas de transmissao: %u (ultimo status 0x%02x)\n",
                                  falhas_tx, ultimo_estado_tx);
    console_printf("  servidor TCP na porta %u, eco UDP na porta %u\n",
                   REDE_PORTA_TCP, REDE_PORTA_UDP);
}

void rede_listar_arp(void)
{
    console_printf("Cache ARP:\n");
    int total = 0;
    for (int i = 0; i < 8; i++) {
        if (!arp_cache[i].valido) continue;
        char ip[20];
        ip_para_texto(arp_cache[i].ip, ip, sizeof(ip));
        console_printf("  %-15s %02x:%02x:%02x:%02x:%02x:%02x\n", ip,
                       arp_cache[i].mac[0], arp_cache[i].mac[1], arp_cache[i].mac[2],
                       arp_cache[i].mac[3], arp_cache[i].mac[4], arp_cache[i].mac[5]);
        total++;
    }
    if (!total) console_printf("  (vazio)\n");
}

void rede_listar_tcp(void)
{
    console_printf("TCP: escutando na porta %u\n", REDE_PORTA_TCP);
    for (int i = 0; i < 4; i++) {
        if (!conexoes[i].usado) continue;
        char ip[20];
        ip_para_texto(conexoes[i].ip_remoto, ip, sizeof(ip));
        console_printf("  [%d] %s:%u -> local:%u estado=%d seq=%u ack=%u\n",
                       i, ip, conexoes[i].porta_remota, conexoes[i].porta_local,
                       conexoes[i].estado, conexoes[i].sequencia, conexoes[i].confirmacao);
    }
}
