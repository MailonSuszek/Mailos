/* Mailos Beta v0.1 - leitor minimo de imagens MIMG (.img)
 *
 * O bootloader carrega o arquivo bruto na memoria fisica e passa endereco e
 * tamanho pelo manifesto de boot. Aqui so validamos o cabecalho compartilhado
 * (mailos_abi.h) e entregamos os pixels ao video; a decodificacao completa
 * fica na biblioteca de /usr.
 */
#include "imagem.h"
#include "mailos_abi.h"
#include "video.h"
#include "string.h"

#define IMAGEM_DIMENSAO_MAX 4096u  /* limite de sanidade do leitor */

int imagem_exibir(u32 endereco, u32 tamanho)
{
    if (!endereco || !tamanho) return 0;
    if (tamanho < sizeof(cabecalho_mimg_t)) return -1;

    cabecalho_mimg_t cabecalho;
    memcpy(&cabecalho, (const void *)endereco, sizeof(cabecalho));

    if (cabecalho.magia != MAILOS_MIMG_MAGIA ||
        cabecalho.versao != MAILOS_MIMG_VERSAO)
        return -1;
    if (cabecalho.profundidade != 32 ||
        cabecalho.formato != MAILOS_MIMG_XRGB8888)
        return -1;
    if (!cabecalho.largura || !cabecalho.altura) return -1;
    if (cabecalho.largura > IMAGEM_DIMENSAO_MAX ||
        cabecalho.altura > IMAGEM_DIMENSAO_MAX)
        return -1;
    if (cabecalho.passo < (u32)cabecalho.largura * 4u ||
        (cabecalho.passo & 3u))
        return -1;
    if (cabecalho.altura > 0xFFFFFFFFu / cabecalho.passo) return -1;
    u32 esperado = cabecalho.passo * cabecalho.altura;
    if (cabecalho.tamanho < esperado) return -1;
    if (cabecalho.tamanho > tamanho - sizeof(cabecalho)) return -1;

    info_video_modo_t modo;
    if (video_obter_modo(&modo) < 0 || !modo.ativo) return 0;

    /* escala inteira (ate 4x) para a logo ficar legivel sem guardar mais
     * pixels na memoria baixa do boot */
    u32 escala = 4;
    if (escala > modo.largura / cabecalho.largura)
        escala = modo.largura / cabecalho.largura;
    if (escala > modo.altura / cabecalho.altura)
        escala = modo.altura / cabecalho.altura;
    if (!escala) escala = 1;

    u32 desenho_l = (u32)cabecalho.largura * escala;
    u32 desenho_a = (u32)cabecalho.altura * escala;
    u32 x = desenho_l < modo.largura ? (modo.largura - desenho_l) / 2 : 0;
    u32 y = desenho_a < modo.altura ? (modo.altura - desenho_a) / 2 : 0;

    const u32 *pixels = (const u32 *)(endereco + sizeof(cabecalho));
    if (video_imagem(x, y, cabecalho.largura, cabecalho.altura, pixels,
                     cabecalho.passo / 4u, escala) < 0)
        return -1;
    return 1;
}
