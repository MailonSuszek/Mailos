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
#define E1000_TIPG   0x0410
#define E1000_FCTRL  0x0800
#define E1000_MTA    0x5200
#define E1000_RAL0   0x5400
#define E1000_RAH0   0x5404
#define E1000_RAH_AV 0x80000000u /* bit AV: endereco valido no RAH0 */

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

/* Configuracao IPv4 da interface: comeca nos valores padrao e o DHCP pode
 * substituir IP/mascara/gateway/DNS (ver rede_dhcp_configurar). */
static u32 mascara_local = REDE_MASCARA_PADRAO;
static u32 gateway_local = REDE_GATEWAY_PADRAO;
static u32 servidor_dns_local;
static volatile int dhcp_presente;
static volatile int dhcp_em_andamento;
static volatile int dhcp_mensagem_tipo; /* 0=nenhuma, 2=OFFER, 5=ACK, 6=NAK */
static u32 dhcp_xid_atual;
static volatile u32 dhcp_ip_negociado;
static volatile u32 dhcp_mascara_negociada;
static volatile u32 dhcp_gateway_negociado;
static volatile u32 dhcp_dns_negociado;
static volatile u32 dhcp_servidor_negociado;
static volatile u32 dhcp_concessao_segundos;

/* Cliente DNS: uma consulta por vez; a resposta e tratada em processar_udp.
 * O servidor vem do DHCP (servidor_dns_local). */
#define PORTA_DNS_LOCAL 40053
static volatile int dns_em_andamento;
static volatile int dns_resposta_pronta;
static u16 dns_id_atual;
static volatile u32 dns_ip_resolvido;
static u16 dns_proximo_id = 0x4D41;

typedef struct {
    u32 ip;
    u8 mac[6];
    int valido;
    u32 idade;
} entrada_arp_t;

static entrada_arp_t arp_cache[8];

#define TCP_RX_BUFFER 2048

typedef struct {
    int usado;
    int estado;
    int cliente; /* 1 = conexao iniciada pelo cliente TCP do nucleo */
    u32 ip_remoto;
    u16 porta_remota;
    u16 porta_local;
    u32 sequencia;
    u32 sequencia_inicial_conexao;
    u32 confirmacao;
    u32 ultimo_uso;
    u8  rx_buffer[TCP_RX_BUFFER]; /* fila circular (so o cliente le) */
    u32 rx_inicio;
    u32 rx_fim;
    int fim_recebido;
    int fin_enviado;
    int fin_confirmado;
} conexao_tcp_t;

#define TCP_FECHADO 0
#define TCP_SIN_RECEBIDO 1
#define TCP_ESTABELECIDO 2
#define TCP_FECHANDO 3
#define TCP_SYN_ENVIADO 4

static conexao_tcp_t conexoes[4];
static u32 sequencia_inicial;
static u16 proxima_porta_efemera = 40000;

static u32 tcp_rx_disponivel(const conexao_tcp_t *c);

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


void ip_para_texto(u32 ip, char *destino, u32 tamanho)
{
    if (!destino || !tamanho) return;
    snprintf(destino, tamanho, "%u.%u.%u.%u",
             (ip >> 24) & 0xFF, (ip >> 16) & 0xFF, (ip >> 8) & 0xFF, ip & 0xFF);
}

/* Converte "a.b.c.d" em a<<24|b<<16|c<<8|d. Retorna 1 se valido. */
int rede_analisar_ip(const char *texto, u32 *ip)
{
    u32 valor = 0;
    if (!texto || !ip) return 0;
    for (int parte = 0; parte < 4; parte++) {
        u32 octeto = 0;
        int digitos = 0;
        while (*texto >= '0' && *texto <= '9') {
            octeto = octeto * 10 + (u32)(*texto - '0');
            if (octeto > 255) return 0;
            texto++;
            digitos++;
        }
        if (!digitos) return 0;
        valor = (valor << 8) | octeto;
        if (parte < 3) {
            if (*texto != '.') return 0;
            texto++;
        }
    }
    if (*texto) return 0;
    *ip = valor;
    return 1;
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

/* Endereco cujo MAC deve ser resolvido por ARP: o proprio destino quando
 * esta na sub-rede local; caso contrario, o gateway padrao (roteamento). */
static u32 endereco_arp_para(u32 destino)
{
    if ((destino & mascara_local) == (ip_local & mascara_local))
        return destino;
    return gateway_local;
}

static int enviar_ip(u32 destino, u8 protocolo, const u8 *dados, u32 tamanho)
{
    u8 mac[6];
    u32 alvo_arp = endereco_arp_para(destino);
    if (!arp_resolver(alvo_arp, mac)) {
        arp_solicitar(alvo_arp);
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

/* Monta um datagrama UDP em transporte_tx e envia (checksum 0: opcional no
 * IPv4, como o cliente DHCP tambem faz). */
static int enviar_udp(u32 destino, u16 porta_origem, u16 porta_destino,
                      const u8 *dados, u32 tamanho)
{
    if (!dados || tamanho + 8 > sizeof(transporte_tx)) return 0;
    cabecalho_udp_t *udp = (cabecalho_udp_t *)transporte_tx;
    udp->origem = trocar16(porta_origem);
    udp->destino = trocar16(porta_destino);
    udp->comprimento = trocar16((u16)(8 + tamanho));
    udp->checksum = 0;
    memcpy(transporte_tx + 8, dados, tamanho);
    return enviar_ip(destino, 17, transporte_tx, 8 + tamanho);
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
    /* janela = espaco real que ainda cabe na fila de recepcao (cliente) */
    u16 janela = 4096;
    if (c->cliente)
        janela = (u16)(TCP_RX_BUFFER - 1 - tcp_rx_disponivel(c));
    tcp->janela = trocar16(janela);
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

static conexao_tcp_t *tcp_obter_conexao(u32 ip, u16 porta_remota, u16 porta_local)
{
    for (int i = 0; i < 4; i++) {
        if (conexoes[i].usado && conexoes[i].ip_remoto == ip &&
            conexoes[i].porta_remota == porta_remota &&
            conexoes[i].porta_local == porta_local) {
            return &conexoes[i];
        }
    }
    return NULL;
}

static conexao_tcp_t *tcp_nova_conexao(u32 ip, u16 porta_remota, u16 porta_local, int cliente)
{
    for (int i = 0; i < 4; i++) {
        if (!conexoes[i].usado) {
            conexao_tcp_t *c = &conexoes[i];
            memset(c, 0, sizeof(*c));
            c->usado = 1;
            c->cliente = cliente;
            c->estado = cliente ? TCP_SYN_ENVIADO : TCP_SIN_RECEBIDO;
            c->ip_remoto = ip;
            c->porta_remota = porta_remota;
            c->porta_local = porta_local;
            c->sequencia = sequencia_inicial + timer_ticks() * 37 + i * 101;
            c->sequencia_inicial_conexao = c->sequencia;
            c->ultimo_uso = timer_ticks();
            return c;
        }
    }
    return NULL;
}

/* Fila circular de recepcao das conexoes do cliente TCP. Um slot fica
 * sempre livre para distinguir fila cheia de fila vazia. */
static u32 tcp_rx_disponivel(const conexao_tcp_t *c)
{
    return (c->rx_fim + TCP_RX_BUFFER - c->rx_inicio) % TCP_RX_BUFFER;
}

static void tcp_rx_enfileirar(conexao_tcp_t *c, const u8 *dados, u32 tamanho)
{
    for (u32 i = 0; i < tamanho; i++) {
        u32 proximo = (c->rx_fim + 1) % TCP_RX_BUFFER;
        if (proximo == c->rx_inicio) break; /* cheia: descarta o resto */
        c->rx_buffer[c->rx_fim] = dados[i];
        c->rx_fim = proximo;
    }
}

static conexao_tcp_t *tcp_obter_cliente(u16 porta_local)
{
    for (int i = 0; i < 4; i++) {
        if (conexoes[i].usado && conexoes[i].cliente &&
            conexoes[i].porta_local == porta_local) {
            return &conexoes[i];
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

    conexao_tcp_t *c = tcp_obter_conexao(ip_origem, porta_origem, porta_destino);
    if (!c) {
        if (porta_destino != REDE_PORTA_TCP || !(sinalizadores & 0x02)) return;
        c = tcp_nova_conexao(ip_origem, porta_origem, porta_destino, 0);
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
    /* ACK do nosso FIN (fechamento completo do 4-tuple) */
    if (c->cliente && c->fin_enviado && (sinalizadores & 0x10) &&
        confirmacao == c->sequencia) {
        c->fin_confirmado = 1;
    }
    if (c->cliente && c->estado == TCP_SYN_ENVIADO) {
        /* SYN | ACK esperado em resposta ao nosso SYN */
        if ((sinalizadores & 0x02) && (sinalizadores & 0x10) &&
            confirmacao == c->sequencia) {
            c->confirmacao = sequencia + 1;
            c->estado = TCP_ESTABELECIDO;
            tcp_enviar(c, 0x10, NULL, 0); /* ACK */
            if (!dados_tamanho) return;
            /* dados junto com o SYN|ACK seguem para o tratamento abaixo */
        } else {
            return;
        }
    } else if (c->cliente && (sinalizadores & 0x02) &&
               c->estado == TCP_ESTABELECIDO) {
        /* SYN|ACK retransmitido pelo par: so reenvia o ACK */
        tcp_enviar(c, 0x10, NULL, 0);
        return;
    } else if (sinalizadores & 0x02) { /* SYN repetido (servidor) */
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
            if (c->cliente) {
                /* aceita so o que cabe na fila: o que nao coube NAO e
                 * confirmado, entao o par retransmite depois */
                u32 espaco = TCP_RX_BUFFER - 1 - tcp_rx_disponivel(c);
                u32 aceito = dados_tamanho < espaco ? dados_tamanho : espaco;
                tcp_rx_enfileirar(c, carga, aceito);
                c->confirmacao += aceito;
                tcp_enviar(c, 0x10, NULL, 0); /* ACK com a janela real */
            } else {
                c->confirmacao += dados_tamanho;
                tcp_enviar(c, 0x18, carga, dados_tamanho); /* PSH | ACK, eco */
            }
        } else {
            tcp_enviar(c, 0x10, NULL, 0); /* ACK */
        }
    }
    if (sinalizadores & 0x01) { /* FIN */
        c->confirmacao++;
        if (c->cliente) {
            /* Cliente: ACK do FIN e guarda os dados ja recebidos para
             * leitura; o slot so e liberado em rede_tcp_fechar(). */
            c->fim_recebido = 1;
            if (c->estado == TCP_ESTABELECIDO) c->estado = TCP_FECHANDO;
            tcp_enviar(c, 0x10, NULL, 0); /* ACK */
        } else {
            tcp_enviar(c, 0x11, NULL, 0); /* FIN | ACK */
            c->estado = TCP_FECHADO;
            c->usado = 0;
        }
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
    }
}

static u32 ler32_rede(const u8 *p)
{
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | (u32)p[3];
}

/* Cliente DHCP: recebe OFFER/ACK/NAK (BOOTP) destinados a porta 68. */
static void processar_dhcp(const u8 *d, u32 tamanho)
{
    if (tamanho < 240) return;
    if (d[0] != 2 || d[1] != 1 || d[2] != 6) return; /* reply, ethernet, 6B */
    if (ler32_rede(d + 4) != dhcp_xid_atual) return;
    if (d[236] != 99 || d[237] != 130 || d[238] != 83 || d[239] != 99) return;
    int tipo = 0;
    for (u32 i = 240; i < tamanho;) {
        u8 codigo = d[i];
        if (codigo == 0) { i++; continue; } /* padding */
        if (codigo == 255) break;           /* fim das opcoes */
        if (i + 1 >= tamanho) break;
        u32 tl = d[i + 1];
        if (i + 2 + tl > tamanho) break;
        const u8 *op = d + i + 2;
        switch (codigo) {
            case 53: if (tl >= 1) tipo = op[0]; break;
            case 54: if (tl >= 4) dhcp_servidor_negociado = ler32_rede(op); break;
            case 1:  if (tl >= 4) dhcp_mascara_negociada = ler32_rede(op); break;
            case 3:  if (tl >= 4) dhcp_gateway_negociado = ler32_rede(op); break;
            case 6:  if (tl >= 4) dhcp_dns_negociado = ler32_rede(op); break;
            case 51: if (tl >= 4) dhcp_concessao_segundos = ler32_rede(op); break;
            default: break;
        }
        i += 2 + tl;
    }
    if (tipo == 2 || tipo == 5) { /* OFFER / ACK */
        u32 yiaddr = ler32_rede(d + 16); /* BOOTP: yiaddr no deslocamento 16 */
        if (yiaddr) dhcp_ip_negociado = yiaddr;
        dhcp_mensagem_tipo = tipo;
    } else if (tipo == 6) {       /* NAK */
        dhcp_mensagem_tipo = 6;
    }
}

/* Resposta DNS (UDP 53): guarda o primeiro registro A do nome consultado.
 * Qualquer resposta com o id certo encerra a espera (mesmo erro/NXDOMAIN):
 * dns_ip_resolvido fica 0 quando o nome nao existe ou nao tem registro A. */
static void processar_dns_resposta(const u8 *dados, u32 tamanho)
{
    if (tamanho < 12) return;
    u16 id = (u16)(((u16)dados[0] << 8) | dados[1]);
    if (id != dns_id_atual) return;
    if (!(dados[2] & 0x80)) return;      /* nao e resposta */
    if (dados[3] & 0x0F) {               /* rcode != 0: NXDOMAIN, falha... */
        dns_resposta_pronta = 1;
        return;
    }
    u32 perguntas = ((u32)dados[4] << 8) | dados[5];
    u32 respostas = ((u32)dados[6] << 8) | dados[7];
    u32 pos = 12;
    /* pula as perguntas (nome + tipo + classe) */
    for (u32 i = 0; i < perguntas; i++) {
        while (pos < tamanho) {
            u8 c = dados[pos++];
            if (!c) break;
            if ((c & 0xC0) == 0xC0) { pos++; break; } /* ponteiro de compressao */
            pos += c;
        }
        pos += 4;
    }
    /* respostas: pega o primeiro A (tipo 1, classe IN, 4 bytes) */
    for (u32 i = 0; i < respostas && pos + 10 <= tamanho; i++) {
        while (pos < tamanho) {
            u8 c = dados[pos++];
            if (!c) break;
            if ((c & 0xC0) == 0xC0) { pos++; break; }
            pos += c;
        }
        if (pos + 10 > tamanho) return;
        u16 tipo = (u16)(((u16)dados[pos] << 8) | dados[pos + 1]);
        u16 classe = (u16)(((u16)dados[pos + 2] << 8) | dados[pos + 3]);
        u16 tam = (u16)(((u16)dados[pos + 8] << 8) | dados[pos + 9]);
        pos += 10;
        if (pos + tam > tamanho) return;
        if (tipo == 1 && classe == 1 && tam == 4) {
            dns_ip_resolvido = ((u32)dados[pos] << 24) |
                               ((u32)dados[pos + 1] << 16) |
                               ((u32)dados[pos + 2] << 8) | dados[pos + 3];
            dns_resposta_pronta = 1;
            return;
        }
        pos += tam;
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
    if (porta_destino == 68) { /* cliente DHCP */
        processar_dhcp(carga, dados_tamanho);
    } else if (porta_destino == PORTA_DNS_LOCAL && porta_origem == 53 &&
               dns_em_andamento) {
        processar_dns_resposta(carga, dados_tamanho);
    } else if (porta_destino == REDE_PORTA_UDP) {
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
    /* Durante o DHCP o IP ainda pode ser o provisorio: ofertas/ACKs UDP
     * sao aceitos mesmo destinados ao endereco negociado (o parser DHCP
     * valida xid, cookie e porta antes de aceitar). */
    if (destino != ip_local && destino != 0xFFFFFFFFu &&
        !(dhcp_em_andamento && ip->protocolo == 17)) return;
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
/* cliente DHCP (BOOTP/DHCP, UDP 68 -> 67 em broadcast)                */
/* ------------------------------------------------------------------ */

static u8 pacote_dhcp[360];

static void dhcp_opcao_ip(u8 *bootp, u32 *pos, u8 codigo, u32 ip)
{
    bootp[(*pos)++] = codigo;
    bootp[(*pos)++] = 4;
    bootp[(*pos)++] = (u8)((ip >> 24) & 0xFF);
    bootp[(*pos)++] = (u8)((ip >> 16) & 0xFF);
    bootp[(*pos)++] = (u8)((ip >> 8) & 0xFF);
    bootp[(*pos)++] = (u8)(ip & 0xFF);
}

static int enviar_dhcp(u8 tipo_mensagem, u32 ip_pedido, u32 servidor)
{
    static const u8 difusao[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    memset(pacote_dhcp, 0, sizeof(pacote_dhcp));
    u8 *bootp = pacote_dhcp + 28;
    bootp[0] = 1; /* request */
    bootp[1] = 1; /* ethernet */
    bootp[2] = 6;
    bootp[3] = 0;
    bootp[4] = (u8)((dhcp_xid_atual >> 24) & 0xFF);
    bootp[5] = (u8)((dhcp_xid_atual >> 16) & 0xFF);
    bootp[6] = (u8)((dhcp_xid_atual >> 8) & 0xFF);
    bootp[7] = (u8)(dhcp_xid_atual & 0xFF);
    bootp[10] = 0x80; /* flags: resposta em broadcast */
    memcpy(bootp + 28, mac_local, 6); /* chaddr */
    bootp[236] = 99; bootp[237] = 130; bootp[238] = 83; bootp[239] = 99;
    u32 pos = 240;
    bootp[pos++] = 53; bootp[pos++] = 1; bootp[pos++] = tipo_mensagem;
    if (tipo_mensagem == 3 && ip_pedido) dhcp_opcao_ip(bootp, &pos, 50, ip_pedido);
    if (tipo_mensagem == 3 && servidor) dhcp_opcao_ip(bootp, &pos, 54, servidor);
    bootp[pos++] = 55; bootp[pos++] = 3;
    bootp[pos++] = 1; bootp[pos++] = 3; bootp[pos++] = 6; /* mascara, gateway, DNS */
    bootp[pos++] = 12; bootp[pos++] = 6;
    memcpy(bootp + pos, "mailos", 6);
    pos += 6;
    bootp[pos++] = 255;
    u32 bootp_tam = pos;
    u32 udp_tam = 8 + bootp_tam;
    u32 ip_tam = 20 + udp_tam;

    cabecalho_ip_t *ip = (cabecalho_ip_t *)pacote_dhcp;
    ip->versao_ihl = 0x45;
    ip->tos = 0;
    ip->comprimento = trocar16((u16)ip_tam);
    ip->identificacao = trocar16((u16)(timer_ticks() & 0xFFFF));
    ip->fragmento = 0;
    ip->ttl = 64;
    ip->protocolo = 17;
    ip->origem = trocar32(0);
    ip->destino = trocar32(0xFFFFFFFFu);
    ip->checksum = trocar16(checksum(pacote_dhcp, 20));
    cabecalho_udp_t *udp = (cabecalho_udp_t *)(pacote_dhcp + 20);
    udp->origem = trocar16(68);
    udp->destino = trocar16(67);
    udp->comprimento = trocar16((u16)udp_tam);
    udp->checksum = 0;
    return enviar_ethernet(difusao, 0x0800, pacote_dhcp, ip_tam);
}

int rede_dhcp_configurar(u32 timeout_ms)
{
    if (!presente) return 0;
    if (!timeout_ms) timeout_ms = 3000;
    dhcp_xid_atual = 0x4D41494Cu ^
        (((u32)mac_local[0] << 24) | ((u32)mac_local[1] << 16) |
         ((u32)mac_local[2] << 8) | (u32)mac_local[3]);
    if (!dhcp_xid_atual) dhcp_xid_atual = 0x4D41494Cu;
    dhcp_mascara_negociada = REDE_MASCARA_PADRAO;
    dhcp_gateway_negociado = REDE_GATEWAY_PADRAO;
    dhcp_dns_negociado = 0;
    dhcp_servidor_negociado = 0;
    dhcp_ip_negociado = 0;
    dhcp_concessao_segundos = 0;
    dhcp_mensagem_tipo = 0;
    dhcp_presente = 0;
    dhcp_em_andamento = 1;
    int etapa = 1; /* 1=DISCOVER, 3=REQUEST */
    int primeira = 1;
    u32 ip_pedido = 0;
    u32 servidor = 0;
    u32 ultima = 0;
    u32 limite = timer_ticks() + (timeout_ms + 9) / 10;
    while ((s32)(timer_ticks() - limite) < 0) {
        rede_processar();
        if (dhcp_mensagem_tipo == 2 && etapa == 1) { /* OFFER */
            ip_pedido = dhcp_ip_negociado;
            servidor = dhcp_servidor_negociado;
            etapa = 3;
            primeira = 1;
        } else if (dhcp_mensagem_tipo == 5 && etapa == 3) { /* ACK */
            if (dhcp_ip_negociado) {
                ip_local = dhcp_ip_negociado;
                mascara_local = dhcp_mascara_negociada;
                if (dhcp_gateway_negociado) gateway_local = dhcp_gateway_negociado;
                servidor_dns_local = dhcp_dns_negociado;
                dhcp_presente = 1;
                dhcp_em_andamento = 0;
                /* Pre-popula o cache ARP do gateway: quem aprende nosso
                 * IP via DHCP (ex.: o servidor do QEMU) pode pular o ARP
                 * e o primeiro SYN-ACK/eco se perderia por cache vazio. */
                arp_solicitar(gateway_local);
                return 1;
            }
            dhcp_mensagem_tipo = 0;
        } else if (dhcp_mensagem_tipo == 6) { /* NAK: recomeca */
            etapa = 1;
            ip_pedido = 0;
            servidor = 0;
            dhcp_mensagem_tipo = 0;
            primeira = 1;
        }
        u32 agora = timer_ticks();
        if (primeira || (s32)(agora - ultima) >= 50) { /* retransmite a cada 500 ms */
            enviar_dhcp((u8)etapa, ip_pedido, servidor);
            ultima = agora;
            primeira = 0;
            dhcp_mensagem_tipo = 0;
        }
        timer_esperar_ticks(1);
    }
    dhcp_em_andamento = 0;
    return 0;
}

int rede_dhcp_presente(void) { return dhcp_presente; }
u32 rede_servidor_dns(void) { return servidor_dns_local; }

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

    /* Registra o MAC local no RAL0/RAH0 (com o bit AV). Sem isso, apos o
     * reset do controlador, o e1000 pode descartar os quadros unicast
     * destinados a esta placa (ex.: o SYN do servidor TCP de eco). */
    escrever_reg(E1000_RAL0, (u32)mac_local[0] | ((u32)mac_local[1] << 8) |
                 ((u32)mac_local[2] << 16) | ((u32)mac_local[3] << 24));
    escrever_reg(E1000_RAH0, (u32)mac_local[4] | ((u32)mac_local[5] << 8) |
                 E1000_RAH_AV);
    /* Limpa a tabela de enderecos multicast (128 registradores). */
    for (u32 i = 0; i < 128; i++) escrever_reg(E1000_MTA + i * 4, 0);
    /* Sem controle de fluxo (pause) e com o intervalo entre pacotes TX
     * padrao da folha de dados (IPGT=10, IPGR1=8, IPGR2=6). */
    escrever_reg(E1000_FCTRL, 0);
    escrever_reg(E1000_TIPG, 10u | (8u << 10) | (6u << 20));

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
    /* DHCP logo no boot (ate 3 s): se nao houver servidor, a interface
     * continua com o IP fixo padrao. Sem linhas de rede no console: o
     * estado fica apenas no registro interno do kernel. */
    rede_dhcp_configurar(3000);
    ip_para_texto(ip_local, ip_texto, sizeof(ip_texto));
    registro_escrever(LOG_INFO, "rede e1000 pronta: %s, IP %s", mac_texto, ip_texto);
    return 1;
}

int rede_presente(void) { return presente; }

void rede_obter_info(info_rede_t *info)
{
    if (!info) return;
    memset(info, 0, sizeof(*info));
    info->presente = presente;
    memcpy(info->mac, mac_local, 6);
    info->ip = ip_local;
    info->mascara = mascara_local;
    info->gateway = gateway_local;
    info->rx_pacotes = rx_pacotes;
    info->tx_pacotes = tx_pacotes;
    info->rx_bytes = rx_bytes;
    info->tx_bytes = tx_bytes;
    info->falhas_tx = falhas_tx;
    info->arp = contador_arp;
    info->icmp = contador_icmp;
    info->udp = contador_udp;
    info->tcp = contador_tcp;
    info->dns = servidor_dns_local;
}

/* Resolve um nome (registro A) pelo servidor DNS aprendido no DHCP. */
/* Consulta um servidor DNS. Retorno: 1 = nome resolvido; 0 = servidor nao
 * respondeu; -3 = nome sem registro A. */
static int dns_consultar(u32 servidor, const char *nome, u32 *saida,
                         u32 timeout_ms)
{
    u8 consulta[512];
    u32 pos = 0;
    u16 id = dns_proximo_id++;
    consulta[pos++] = (u8)(id >> 8);
    consulta[pos++] = (u8)(id & 0xFF);
    consulta[pos++] = 0x01; /* RD: pede recursao */
    consulta[pos++] = 0x00;
    consulta[pos++] = 0x00; consulta[pos++] = 0x01; /* 1 pergunta */
    consulta[pos++] = 0x00; consulta[pos++] = 0x00;
    consulta[pos++] = 0x00; consulta[pos++] = 0x00;
    consulta[pos++] = 0x00; consulta[pos++] = 0x00;
    const char *rotulo = nome;
    while (*rotulo) {
        const char *ponto = rotulo;
        while (*ponto && *ponto != '.') ponto++;
        u32 tamanho_rotulo = (u32)(ponto - rotulo);
        if (!tamanho_rotulo || tamanho_rotulo > 63 ||
            pos + 1 + tamanho_rotulo + 5 > sizeof(consulta)) return 0;
        consulta[pos++] = (u8)tamanho_rotulo;
        memcpy(consulta + pos, rotulo, tamanho_rotulo);
        pos += tamanho_rotulo;
        rotulo = *ponto ? ponto + 1 : ponto;
    }
    consulta[pos++] = 0;
    consulta[pos++] = 0x00; consulta[pos++] = 0x01; /* A */
    consulta[pos++] = 0x00; consulta[pos++] = 0x01; /* IN */

    dns_id_atual = id;
    dns_ip_resolvido = 0;
    dns_resposta_pronta = 0;
    dns_em_andamento = 1;
    u32 alvo_arp = endereco_arp_para(servidor);
    u32 limite = timer_ticks() + (timeout_ms + 9) / 10;
    u32 ultima_acao = 0;
    int primeira = 1;
    while ((s32)(timer_ticks() - limite) < 0 && !dns_resposta_pronta) {
        rede_processar();
        if (dns_resposta_pronta) break;
        u32 agora = timer_ticks();
        if (primeira || (s32)(agora - ultima_acao) >= 30) { /* a cada 300 ms */
            u8 mac[6];
            primeira = 0;
            ultima_acao = agora;
            if (arp_resolver(alvo_arp, mac))
                enviar_udp(servidor, PORTA_DNS_LOCAL, 53, consulta, pos);
            else
                arp_solicitar(alvo_arp);
        }
        timer_esperar_ticks(1);
    }
    dns_em_andamento = 0;
    if (!dns_resposta_pronta) return 0;  /* timeout: servidor nao respondeu */
    if (!dns_ip_resolvido) return -3;    /* nome nao encontrado / sem registro A */
    *saida = dns_ip_resolvido;
    return 1;
}

/* Acrescenta um servidor a lista de candidatos (sem repetir). */
static int dns_candidato(u32 *lista, int total, u32 servidor)
{
    if (!servidor) return total;
    for (int i = 0; i < total; i++)
        if (lista[i] == servidor) return total;
    if (total < 3) lista[total++] = servidor;
    return total;
}

int rede_resolver(const char *nome, u32 *saida, u32 timeout_ms)
{
    u32 candidatos[3];
    int total = 0;
    int resultado = 0;

    if (!nome || !*nome || !saida) return -1;
    if (!presente) return -1;
    if (!timeout_ms) timeout_ms = 3000;

    /* Ordem: DNS do DHCP; gateway (roteadores costumam ser DNS); 10.0.2.3
     * (proxy DNS convencional do NAT do QEMU e do VirtualBox - cobre redes
     * em que o DHCP nao entrega a opcao 6). */
    total = dns_candidato(candidatos, total, servidor_dns_local);
    total = dns_candidato(candidatos, total, gateway_local);
    total = dns_candidato(candidatos, total, 0x0A000203u);
    if (!total) return -2;

    for (int i = 0; i < total; i++) {
        u32 fatia = timeout_ms / (u32)(total - i);
        if (fatia > 2000) fatia = 2000;
        if (fatia < 600) fatia = 600;
        resultado = dns_consultar(candidatos[i], nome, saida, fatia);
        if (resultado == 1) {
            servidor_dns_local = candidatos[i]; /* memoriza o que respondeu */
            return 1;
        }
        if (resultado == -3) return -3;         /* nome nao existe */
    }
    return resultado;
}
/* ------------------------------------------------------------------ */
/* cliente TCP do nucleo                                               */
/* ------------------------------------------------------------------ */

int rede_tcp_conectar(u32 destino, u16 porta_destino, u16 porta_local, u32 timeout_ms)
{
    if (!presente || !destino || !porta_destino) return -1;
    if (!timeout_ms) timeout_ms = 3000;
    if (!porta_local) {
        /* porta efemera rotativa: reusar o mesmo 4-tuple logo apos fechar
         * esbarra no TIME_WAIT do servidor (SYN descartado) */
        for (u32 tentativa = 0; tentativa < 1000; tentativa++) {
            u16 candidata = (u16)(40000 + (proxima_porta_efemera++ % 1000));
            if (!tcp_obter_cliente(candidata)) { porta_local = candidata; break; }
        }
        if (!porta_local) return -1;
    }
    if (tcp_obter_cliente(porta_local)) return -1;
    conexao_tcp_t *c = tcp_nova_conexao(destino, porta_destino, porta_local, 1);
    if (!c) return -1;
    u32 alvo_arp = endereco_arp_para(destino);
    u32 limite = timer_ticks() + (timeout_ms + 9) / 10;
    u32 ultima = 0;
    int primeira = 1;
    while ((s32)(timer_ticks() - limite) < 0) {
        rede_processar();
        if (c->estado == TCP_ESTABELECIDO) return porta_local;
        if (!c->usado) return -1; /* RST do par */
        u32 agora = timer_ticks();
        if (primeira || (s32)(agora - ultima) >= 30) { /* SYN a cada 300 ms */
            u8 mac[6];
            primeira = 0;
            ultima = agora;
            if (arp_resolver(alvo_arp, mac)) {
                c->sequencia = c->sequencia_inicial_conexao;
                c->confirmacao = 0;
                tcp_enviar(c, 0x02, NULL, 0); /* SYN */
            } else {
                arp_solicitar(alvo_arp);
            }
        }
        timer_esperar_ticks(1);
    }
    c->usado = 0;
    c->estado = TCP_FECHADO;
    return -1;
}

int rede_tcp_enviar(u16 porta_local, const u8 *dados, u32 tamanho)
{
    conexao_tcp_t *c = tcp_obter_cliente(porta_local);
    if (!c || c->estado != TCP_ESTABELECIDO || !dados || !tamanho) return -1;
    u32 offset = 0;
    while (offset < tamanho) {
        u32 parte = tamanho - offset;
        if (parte > 1400) parte = 1400;
        tcp_enviar(c, 0x18, dados + offset, parte); /* PSH | ACK */
        offset += parte;
    }
    return (int)tamanho;
}

int rede_tcp_receber(u16 porta_local, u8 *buffer, u32 capacidade, u32 timeout_ms)
{
    conexao_tcp_t *c = tcp_obter_cliente(porta_local);
    if (!c || !buffer || !capacidade) return -1;
    u32 limite = timer_ticks() + (timeout_ms + 9) / 10;
    if (!timeout_ms) limite = timer_ticks(); /* so o que ja chegou */
    for (;;) {
        rede_processar();
        u32 disponivel = tcp_rx_disponivel(c);
        if (disponivel) {
            u32 n = disponivel < capacidade ? disponivel : capacidade;
            for (u32 i = 0; i < n; i++) {
                buffer[i] = c->rx_buffer[c->rx_inicio];
                c->rx_inicio = (c->rx_inicio + 1) % TCP_RX_BUFFER;
            }
            if (c->estado == TCP_ESTABELECIDO)
                tcp_enviar(c, 0x10, NULL, 0); /* avisa a janela que abriu */
            return (int)n;
        }
        if (c->fim_recebido || !c->usado || c->estado == TCP_FECHADO) return -1;
        if ((s32)(timer_ticks() - limite) >= 0) return 0;
        timer_esperar_ticks(1);
    }
}

int rede_tcp_fechar(u16 porta_local)
{
    conexao_tcp_t *c = tcp_obter_cliente(porta_local);
    if (!c) return -1;
    /* Fecha dos dois lados: se o par ja enviou FIN (estado FECHANDO),
     * ainda falta o nosso FIN - sem ele o par fica em FIN_WAIT_2 e a
     * proxima conexao no mesmo 4-tuple pode ser recusada (RST). */
    if (c->estado != TCP_FECHADO && !c->fin_enviado) {
        tcp_enviar(c, 0x11, NULL, 0); /* FIN | ACK */
        c->fin_enviado = 1;
    }
    u32 limite = timer_ticks() + 100; /* ate 1 s pelo ACK do FIN */
    while (!c->fin_confirmado && (s32)(timer_ticks() - limite) < 0) {
        rede_processar();
        timer_esperar_ticks(1);
    }
    c->usado = 0;
    c->estado = TCP_FECHADO;
    return 0;
}





