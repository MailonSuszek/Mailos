/* Mailos Beta v0.1 - leitura e validacao das informacoes do bootloader */
#include "bootinfo.h"
#include "console.h"
#include "printf.h"
#include "string.h"

static info_memoria_t mapa_memoria;
static info_video_t   informacao_video;
static info_boot_t    informacao_boot;
static int boot_valido;

/* Tamanho do manifesto para cada versao: a versao 1 (bootloader antigo) nao
 * tem os campos da imagem no fim, e a 2 nao tem os da ISO; campos alem do
 * tamanho da versao nao podem ser lidos. */
#define BOOT_TAMANHO_V1 36u
#define BOOT_TAMANHO_V2 44u

static int faixa_boot_valida(const info_boot_t *info)
{
    if (info->magia != MAGIA_BOOT) return 0;
    if (info->versao < 1 || info->versao > VERSAO_BOOT) return 0;
    if (info->origem != 1 && info->origem != 2) return 0;
    if (info->nucleo_endereco != BOOT_NUCLEO_ENDERECO) return 0;
    if (info->shell_endereco != BOOT_SHELL_ENDERECO) return 0;
    if (info->nucleo_tamanho == 0 || info->nucleo_tamanho > BOOT_NUCLEO_MAX)
        return 0;
    if (info->shell_tamanho > BOOT_SHELL_MAX) return 0;
    if (info->mapa_memoria != ENDERECO_MEMORIA) return 0;
    if (info->video != ENDERECO_VIDEO) return 0;
    if (info->versao >= 2) {
        if (info->imagem_tamanho > BOOT_IMAGEM_MAX) return 0;
        if (info->imagem_tamanho &&
            info->imagem_endereco != BOOT_IMAGEM_ENDERECO) return 0;
        if (!info->imagem_tamanho && info->imagem_endereco != 0 &&
            info->imagem_endereco != BOOT_IMAGEM_ENDERECO) return 0;
    }
    if (info->versao >= 3) {
        if (info->iso_tamanho > BOOT_ISO_MAX) return 0;
        if (info->iso_tamanho &&
            info->iso_endereco != BOOT_ISO_ENDERECO) return 0;
        if (!info->iso_tamanho && info->iso_endereco != 0 &&
            info->iso_endereco != BOOT_ISO_ENDERECO) return 0;
    }
    return 1;
}

/* Kernel antigo/novo bootloader: se o manifesto nao existir, continua
 * aceitando os enderecos legados gravados pelo estagio 2 anterior. */
static void carregar_boot_legado(void)
{
    memset(&informacao_boot, 0, sizeof(informacao_boot));
    informacao_boot.origem = *(volatile u32 *)ENDERECO_ORIGEM == 1 ? 1u : 2u;
    informacao_boot.nucleo_endereco = BOOT_NUCLEO_ENDERECO;
    informacao_boot.shell_endereco = BOOT_SHELL_ENDERECO;
    informacao_boot.nucleo_tamanho = *(volatile u32 *)ENDERECO_NUCLEO_INFO;
    informacao_boot.shell_tamanho = *(volatile u32 *)ENDERECO_SHELL_INFO;
    informacao_boot.mapa_memoria = ENDERECO_MEMORIA;
    informacao_boot.video = ENDERECO_VIDEO;
    if (informacao_boot.nucleo_tamanho > BOOT_NUCLEO_MAX)
        informacao_boot.nucleo_tamanho = 0;
    if (informacao_boot.shell_tamanho > BOOT_SHELL_MAX)
        informacao_boot.shell_tamanho = 0;
}

void bootinfo_iniciar(void)
{
    const info_boot_t *origem = (const info_boot_t *)ENDERECO_BOOT;

    boot_valido = 0;
    memset(&informacao_boot, 0, sizeof(informacao_boot));
    if (faixa_boot_valida(origem)) {
        u32 tamanho = origem->versao >= 3 ? sizeof(informacao_boot)
                      : origem->versao == 2 ? BOOT_TAMANHO_V2
                                           : BOOT_TAMANHO_V1;
        memcpy(&informacao_boot, origem, tamanho);
        boot_valido = 1;
    } else {
        carregar_boot_legado();
    }

    info_memoria_t *mapa = (info_memoria_t *)informacao_boot.mapa_memoria;
    memset(&mapa_memoria, 0, sizeof(mapa_memoria));
    if (mapa->magia == MAGIA_MEMORIA &&
        mapa->quantidade > 0 && mapa->quantidade <= 32) {
        mapa_memoria.magia = MAGIA_MEMORIA;
        mapa_memoria.quantidade = mapa->quantidade;
        memcpy(mapa_memoria.entradas, mapa->entradas,
               mapa_memoria.quantidade * sizeof(entrada_e820_t));
    } else {
        /* fallback conservador: 64 MB a partir de 1 MB */
        mapa_memoria.magia = MAGIA_MEMORIA;
        mapa_memoria.quantidade = 2;
        mapa_memoria.entradas[0].base = 0;
        mapa_memoria.entradas[0].tamanho = 0x9FC00;
        mapa_memoria.entradas[0].tipo = 1;
        mapa_memoria.entradas[1].base = 0x100000;
        mapa_memoria.entradas[1].tamanho = 64 MiB;
        mapa_memoria.entradas[1].tipo = 1;
    }

    memset(&informacao_video, 0, sizeof(informacao_video));
    volatile u32 *video = (volatile u32 *)informacao_boot.video;
    if (video && *video == MAGIA_VIDEO) {
        informacao_video.framebuffer = video[1];
        informacao_video.largura = (u16)(video[2] & 0xFFFF);
        informacao_video.altura  = (u16)((video[2] >> 16) & 0xFFFF);
        informacao_video.pitch   = (u16)(video[3] & 0xFFFF);
        informacao_video.bpp     = (u8)(video[3] >> 16);
        informacao_video.ativo   = (u8)(video[3] >> 24);
        if (informacao_video.bpp != 32 || informacao_video.largura < 320 ||
            informacao_video.altura < 200 || informacao_video.pitch == 0) {
            informacao_video.ativo = 0;
        }
    }
}

const info_boot_t *bootinfo_obter(void)
{
    return &informacao_boot;
}

int bootinfo_valido(void)
{
    return boot_valido;
}

u32 bootinfo_nucleo_tamanho(void)
{
    return informacao_boot.nucleo_tamanho;
}

u32 bootinfo_shell_tamanho(void)
{
    return informacao_boot.shell_tamanho;
}

u32 bootinfo_nucleo_endereco(void)
{
    return informacao_boot.nucleo_endereco;
}

u32 bootinfo_shell_endereco(void)
{
    return informacao_boot.shell_endereco;
}

u32 bootinfo_imagem_endereco(void)
{
    return informacao_boot.imagem_tamanho ? informacao_boot.imagem_endereco : 0;
}

u32 bootinfo_imagem_tamanho(void)
{
    return informacao_boot.imagem_tamanho;
}

u32 bootinfo_iso_endereco(void)
{
    return informacao_boot.iso_tamanho ? informacao_boot.iso_endereco : 0;
}

u32 bootinfo_iso_tamanho(void)
{
    return informacao_boot.iso_tamanho;
}

const info_memoria_t *bootinfo_memoria(void)
{
    return &mapa_memoria;
}

const info_video_t *bootinfo_video(void)
{
    return &informacao_video;
}

int bootinfo_origem_iso(void)
{
    return informacao_boot.origem == 1;
}
