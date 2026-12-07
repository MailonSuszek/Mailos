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

void mouse_iniciar(void)
{
    info_video_modo_t modo;

    presente = 0;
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

    /* habilita a porta auxiliar */
    mouse_aguardar_escrita();
    porta_escrever_b(0x64, 0xA8);
    mouse_aguardar_escrita();
    porta_escrever_b(0x64, 0x20);
    mouse_aguardar_leitura();
    u8 config = porta_ler_b(0x60);
    config |= 0x02;
    config &= (u8)~0x20;
    mouse_aguardar_escrita();
    porta_escrever_b(0x64, 0x60);
    mouse_aguardar_escrita();
    porta_escrever_b(0x60, config);

    mouse_escrever(0xF6); /* padroes */
    if (mouse_ler() != 0xFA) return;

    /* tenta habilitar a roda (modo IntelliMouse): a sequencia magica de
     * taxas de amostragem 200/100/80 muda o pacote para 4 bytes, com o
     * quarto byte trazendo o movimento da roda. Se o mouse nao responder
     * com id 3/4, continua no pacote padrao de 3 bytes. */
    {
        static const u8 magia[3] = { 200, 100, 80 };
        for (int i = 0; i < 3; i++) {
            mouse_escrever(0xF3);
            if (mouse_ler() != 0xFA) return;
            mouse_escrever(magia[i]);
            if (mouse_ler() != 0xFA) return;
        }
        mouse_escrever(0xF2); /* identificacao */
        if (mouse_ler() != 0xFA) return;
        u8 id = mouse_ler();
        roda_habilitada = (id == 3 || id == 4);
    }

    mouse_escrever(0xF4); /* habilita envio */
    if (mouse_ler() != 0xFA) return;

    presente = 1;
    pic_desmascarar(12);
}

static u8 pacote[4];
static int indice_pacote;

void mouse_interrupcao(void)
{
    if (!(porta_ler_b(0x64) & 0x01)) return;
    u8 dado = porta_ler_b(0x60);
    if (!presente) return;
    if (indice_pacote == 0 && !(dado & 0x08)) return;
    pacote[indice_pacote++] = dado;
    if (indice_pacote < (roda_habilitada ? 4 : 3)) return;
    indice_pacote = 0;

    int dx = (int)(s8)pacote[1];
    int dy = (int)(s8)pacote[2];
    if (pacote[0] & 0x40) dx |= ~0xFF;
    if (pacote[0] & 0x80) dy |= ~0xFF;
    px += dx;
    py -= dy;   /* o pacote usa y para cima; a tela cresce para baixo */
    if (px < 0) px = 0;
    if (py < 0) py = 0;
    if (px > tela_largura - 1) px = tela_largura - 1;
    if (py > tela_altura - 1) py = tela_altura - 1;
    botoes = pacote[0] & 0x07;

    /* roda: quarto byte, 4 bits com sinal (positivo = para cima no hardware;
     * o evento usa positivo = para baixo, como a lista rola) */
    if (roda_habilitada) {
        int z = pacote[3] & 0x0F;
        if (z & 0x08) z -= 16;
        if (z) eventos_mouse_roda(-z, px, py);
    }

    /* eventos consumiveis por processos: movimento e mudanca de botoes */
    if (dx || dy) eventos_mouse_mover(px, py, dx, -dy, (u32)botoes);
    {
        u32 mudados = (u32)(botoes ^ botoes_anteriores);
        if (mudados) eventos_mouse_botao(mudados, px, py, (u32)botoes);
        botoes_anteriores = botoes;
    }
}

