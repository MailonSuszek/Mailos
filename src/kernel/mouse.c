/* Mailos Beta v0.1 - mouse PS/2 (implementacao inicial)
 * A inicializacao completa e o cursor grafico serao adicionados junto do
 * console framebuffer.
 */
#include "mouse.h"
#include "io.h"
#include "pic.h"
#include "video.h"
#include "eventos.h"

static int presente;
static int px, py;
static int botoes, botoes_anteriores;
static int tela_largura, tela_altura;
static int roda_habilitada;   /* 1 = pacote de 4 bytes (IntelliMouse) */

static void mouse_aguardar_leitura(void)
{
    for (u32 i = 0; i < 100000; i++) {
        if (porta_ler_b(0x64) & 0x01) return;
    }
}

static void mouse_aguardar_escrita(void)
{
    for (u32 i = 0; i < 100000; i++) {
        if (!(porta_ler_b(0x64) & 0x02)) return;
    }
}

static void mouse_escrever(u8 valor)
{
    mouse_aguardar_escrita();
    porta_escrever_b(0x64, 0xD4);
    mouse_aguardar_escrita();
    porta_escrever_b(0x60, valor);
}

static u8 mouse_ler(void)
{
    mouse_aguardar_leitura();
    return porta_ler_b(0x60);
}

/* Descarta bytes pendentes do controlador (teclado ou mouse). */
static void mouse_limpar_saida(void)
{
    for (int i = 0; i < 64; i++) {
        if (!(porta_ler_b(0x64) & 0x01)) return;
        (void)porta_ler_b(0x60);
    }
}

/* Envia um comando ao mouse e espera o ACK (0xFA). Reenvia em 0xFE
 * (resend) e tenta algumas vezes: dispositivos reais as vezes perdem o
 * primeiro comando. Retorno: 1 = aceito. */
static int mouse_comando(u8 comando)
{
    for (int tentativa = 0; tentativa < 5; tentativa++) {
        u8 resposta;
        mouse_escrever(comando);
        resposta = mouse_ler();
        if (resposta == 0xFA) return 1;
        if (resposta != 0xFE) return 0;
    }
    return 0;
}

void mouse_iniciar(void)
{
    info_video_modo_t modo;
    u8 config;

    presente = 0;
    roda_habilitada = 0;
    tela_largura = 1024;
    tela_altura = 768;
    if (video_obter_modo(&modo) && modo.ativo && modo.largura && modo.altura) {
        tela_largura = (int)modo.largura;
        tela_altura = (int)modo.altura;
    }
    px = tela_largura / 2;
    py = tela_altura / 2;
    botoes = 0;
    botoes_anteriores = 0;

    /* habilita a porta auxiliar e limpa o que estava pendente */
    mouse_aguardar_escrita();
    porta_escrever_b(0x64, 0xA8);
    mouse_limpar_saida();

    /* configuracao do controlador: IRQ12 ligada, clock do AUX ligado */
    mouse_aguardar_escrita();
    porta_escrever_b(0x64, 0x20);
    mouse_aguardar_leitura();
    config = porta_ler_b(0x60);
    config |= 0x02;
    config &= (u8)~0x20;
    mouse_aguardar_escrita();
    porta_escrever_b(0x64, 0x60);
    mouse_aguardar_escrita();
    porta_escrever_b(0x60, config);

    /* Alguns dispositivos (touchpads, emulacao USB legacy do BIOS) demoram
     * ou perdem o primeiro comando: tenta a sequencia inteira mais de uma vez.
     * Mesmo que nenhuma tentativa confirme, a IRQ12 fica ligada e um pacote
     * valido que chegar marca o mouse como presente. */
    for (int tentativa = 0; tentativa < 3 && !presente; tentativa++) {
        int ok;

        for (volatile u32 espera = 0; espera < 2000000; espera++)
            __asm__ volatile("pause");     /* ~20 ms */
        mouse_limpar_saida();
        mouse_comando(0xF6);            /* padroes */

        /* tenta habilitar a roda (modo IntelliMouse): a sequencia magica de
         * taxas de amostragem 200/100/80 muda o pacote para 4 bytes. Se o
         * dispositivo nao confirmar, volta aos padroes e segue com 3 bytes. */
        ok = 1;
        for (int i = 0; i < 3 && ok; i++) {
            static const u8 magia[3] = { 200, 100, 80 };
            ok = mouse_comando(0xF3) && mouse_comando(magia[i]);
        }
        if (ok && mouse_comando(0xF2)) {
            u8 id = mouse_ler();
            roda_habilitada = (id == 3 || id == 4);
        } else {
            roda_habilitada = 0;
            mouse_comando(0xF6);        /* volta ao padrao de 3 bytes */
        }

        if (mouse_comando(0xF4)) presente = 1;   /* habilita envio de dados */
    }

    /* sempre deixa a IRQ12 ligada: se o BIOS emular o mouse USB como PS/2,
     * os pacotes chegam mesmo sem a inicializacao acima ter sido aceita */
    pic_desmascarar(12);
}

static u8 pacote[4];
static int indice_pacote;

int mouse_presente(void)
{
    return presente;
}

/* Aplica um deslocamento relativo e o estado dos botoes, gerando os eventos
 * consumidos pelos processos (movimento e mudanca de botoes). */
void mouse_relativo(int dx, int dy, u32 botoes)
{
    px += dx;
    py += dy;
    if (px < 0) px = 0;
    if (py < 0) py = 0;
    if (px > tela_largura - 1) px = tela_largura - 1;
    if (py > tela_altura - 1) py = tela_altura - 1;
    botoes &= 0x07;

    if (dx || dy) eventos_mouse_mover(px, py, dx, dy, botoes);
    {
        u32 mudados = botoes ^ (u32)botoes_anteriores;
        if (mudados) eventos_mouse_botao(mudados, px, py, botoes);
        botoes_anteriores = (int)botoes;
    }
}

void mouse_interrupcao(void)
{
    u8 estado = porta_ler_b(0x64);
    u8 dado;
    if (!(estado & 0x01)) return;
    if (!(estado & 0x20)) return;      /* byte do teclado, nao do mouse */
    dado = porta_ler_b(0x60);
    if (indice_pacote == 0 && !(dado & 0x08)) return;
    if (!presente) presente = 1;   /* dispositivo respondeu: aceita */
    pacote[indice_pacote++] = dado;
    if (indice_pacote < (roda_habilitada ? 4 : 3)) return;
    indice_pacote = 0;

    int dx = (int)(s8)pacote[1];
    int dy = (int)(s8)pacote[2];
    if (pacote[0] & 0x40) dx |= ~0xFF;
    if (pacote[0] & 0x80) dy |= ~0xFF;
    botoes = pacote[0] & 0x07;

    /* roda: quarto byte, 4 bits com sinal (positivo = para cima no hardware;
     * o evento usa positivo = para baixo, como a lista rola) */
    if (roda_habilitada) {
        int z = pacote[3] & 0x0F;
        if (z & 0x08) z -= 16;
        if (z) eventos_mouse_roda(-z, px, py);
    }

    /* o pacote PS/2 usa y para cima; a convencao do HID (mouse_relativo) e
     * y para baixo */
    mouse_relativo(dx, -dy, (u32)botoes);
}

