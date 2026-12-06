#!/usr/bin/env python3
"""Converte PNG para o formato MIMG (.img) do Mailos.

Ferramenta EXTERNA de desenvolvimento: nao entra na ISO, nao e instalada no
sistema operacional e nao e usada em tempo de execucao. O formato gerado e
lido pelo nucleo (leitor minimo) e pelo decodificador de /usr.

Formato MIMG v1 (little-endian) - ver src/include/mailos_abi.h:
  +0  u32 magia          'MIMG' (0x474D494D)
  +4  u16 versao         1
  +6  u16 largura        pixels
  +8  u16 altura         pixels
  +10 u8  profundidade   bits por pixel (32)
  +11 u8  formato        0 = XRGB8888
  +12 u32 passo          bytes por linha
  +16 u32 tamanho        bytes de pixels (passo * altura)
  +20 u32 reservado      0
Depois do cabecalho (24 bytes), as linhas vao de cima para baixo e cada pixel
e um u32 little-endian 0x00RRGGBB (na memoria: B, G, R, 0). O alfa do PNG e
composto sobre a cor de fundo antes de gravar.

Uso:
  python3 ferramentas/png_para_img.py imagem/logo.png imagem/logo.img \
      --aparar --max-pixels 14336
"""

import argparse
import math
import struct
import sys
import zlib

MAGIA = 0x474D494D  # "MIMG"
VERSAO = 1
PROFUNDIDADE = 32
FORMATO_XRGB8888 = 0
CABECALHO = struct.Struct("<IHHHBBIII")  # 24 bytes, igual a cabecalho_imagem_t


def erro(mensagem):
    print(f"erro: {mensagem}", file=sys.stderr)
    sys.exit(1)


# ---------------------------------------------------------------------------
# Leitura de PNG (somente a biblioteca padrao: zlib + struct)
# ---------------------------------------------------------------------------
CANAIS = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}


def ler_png(caminho):
    """Retorna (largura, altura, linhas RGBA), cada linha uma bytearray."""
    with open(caminho, "rb") as arquivo:
        dados = arquivo.read()
    if dados[:8] != b"\x89PNG\r\n\x1a\n":
        erro(f"{caminho}: nao e um PNG")

    pos = 8
    largura = altura = bit_depth = tipo_cor = interlace = None
    paleta = None
    transparencia = None
    idat = bytearray()
    while pos + 8 <= len(dados):
        comprimento, tipo = struct.unpack(">I4s", dados[pos:pos + 8])
        corpo = dados[pos + 8:pos + 8 + comprimento]
        pos += 12 + comprimento
        if tipo == b"IHDR":
            (largura, altura, bit_depth, tipo_cor, compressao, filtro,
             interlace) = struct.unpack(">IIBBBBB", corpo)
        elif tipo == b"PLTE":
            paleta = corpo
        elif tipo == b"tRNS":
            transparencia = corpo
        elif tipo == b"IDAT":
            idat += corpo
        elif tipo == b"IEND":
            break

    if largura is None:
        erro(f"{caminho}: PNG sem IHDR")
    if bit_depth != 8:
        erro(f"{caminho}: so PNG de 8 bits por canal e suportado "
             f"(encontrado {bit_depth})")
    if tipo_cor not in CANAIS:
        erro(f"{caminho}: tipo de cor PNG {tipo_cor} nao suportado")
    if interlace:
        erro(f"{caminho}: PNG entrelacado nao e suportado")
    if tipo_cor == 3 and not paleta:
        erro(f"{caminho}: PNG com paleta sem PLTE")

    canais = CANAIS[tipo_cor]
    por_pixel = canais
    passo = largura * por_pixel
    bruto = zlib.decompress(bytes(idat))
    if len(bruto) < (passo + 1) * altura:
        erro(f"{caminho}: dados IDAT truncados")

    linhas = []
    anterior = bytearray(passo)
    pos = 0
    for _ in range(altura):
        filtro = bruto[pos]
        pos += 1
        linha = bytearray(bruto[pos:pos + passo])
        pos += passo
        if filtro == 1:          # Sub
            for i in range(por_pixel, passo):
                linha[i] = (linha[i] + linha[i - por_pixel]) & 0xFF
        elif filtro == 2:        # Up
            for i in range(passo):
                linha[i] = (linha[i] + anterior[i]) & 0xFF
        elif filtro == 3:        # Average
            for i in range(passo):
                esq = linha[i - por_pixel] if i >= por_pixel else 0
                linha[i] = (linha[i] + ((esq + anterior[i]) >> 1)) & 0xFF
        elif filtro == 4:        # Paeth
            for i in range(passo):
                a = linha[i - por_pixel] if i >= por_pixel else 0
                b = anterior[i]
                c = anterior[i - por_pixel] if i >= por_pixel else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pred = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                linha[i] = (linha[i] + pred) & 0xFF
        elif filtro != 0:
            erro(f"{caminho}: filtro PNG desconhecido {filtro}")
        linhas.append(linha)
        anterior = linha

    # converte cada linha para RGBA
    rgba = []
    for linha in linhas:
        saida = bytearray(largura * 4)
        if tipo_cor == 0:            # cinza
            for x in range(largura):
                g = linha[x]
                saida[x * 4:x * 4 + 4] = bytes((g, g, g, 255))
        elif tipo_cor == 2:         # RGB
            for x in range(largura):
                r, g, b = linha[x * 3:x * 3 + 3]
                saida[x * 4:x * 4 + 4] = bytes((r, g, b, 255))
        elif tipo_cor == 3:         # paleta
            for x in range(largura):
                i = linha[x]
                r, g, b = paleta[i * 3:i * 3 + 3]
                a = transparencia[i] if transparencia and i < len(transparencia) else 255
                saida[x * 4:x * 4 + 4] = bytes((r, g, b, a))
        elif tipo_cor == 4:         # cinza + alfa
            for x in range(largura):
                g, a = linha[x * 2:x * 2 + 2]
                saida[x * 4:x * 4 + 4] = bytes((g, g, g, a))
        else:                       # RGBA
            saida[:] = linha
        rgba.append(saida)
    return largura, altura, rgba


# ---------------------------------------------------------------------------
# Operacoes: recorte, redimensionamento e composicao
# ---------------------------------------------------------------------------
def recortar(largura, altura, linhas):
    """Recorta as margens totalmente transparentes (caixa do alfa > 0)."""
    x0, y0, x1, y1 = largura, altura, 0, 0
    for y in range(altura):
        linha = linhas[y]
        for x in range(largura):
            if linha[x * 4 + 3]:
                if x < x0: x0 = x
                if x >= x1: x1 = x + 1
                if y < y0: y0 = y
                if y >= y1: y1 = y + 1
    if x1 <= x0 or y1 <= y0:
        return largura, altura, linhas
    novas = [linhas[y][x0 * 4:x1 * 4] for y in range(y0, y1)]
    return x1 - x0, y1 - y0, novas


def dimensionar(largura, altura, largura_max, altura_max, max_pixels):
    escala = 1.0
    if largura_max:
        escala = min(escala, largura_max / largura)
    if altura_max:
        escala = min(escala, altura_max / altura)
    if max_pixels and largura * altura > max_pixels:
        escala = min(escala, math.sqrt(max_pixels / (largura * altura)))
    nova_l = max(1, int(largura * escala))
    nova_a = max(1, int(altura * escala))
    while max_pixels and nova_l * nova_a > max_pixels:
        if nova_l >= nova_a:
            nova_l -= 1
        else:
            nova_a -= 1
    return nova_l, nova_a


def redimensionar(largura, altura, linhas, nova_l, nova_a):
    if (nova_l, nova_a) == (largura, altura):
        return linhas
    saida = []
    for ty in range(nova_a):
        y0 = ty * altura // nova_a
        y1 = max(y0 + 1, (ty + 1) * altura // nova_a)
        linha = bytearray(nova_l * 4)
        for tx in range(nova_l):
            x0 = tx * largura // nova_l
            x1 = max(x0 + 1, (tx + 1) * largura // nova_l)
            r = g = b = a = 0
            n = 0
            for sy in range(y0, y1):
                origem = linhas[sy]
                base = x0 * 4
                for sx in range(x0, x1):
                    r += origem[base]
                    g += origem[base + 1]
                    b += origem[base + 2]
                    a += origem[base + 3]
                    base += 4
                    n += 1
            linha[tx * 4:tx * 4 + 4] = bytes((r // n, g // n, b // n, a // n))
        saida.append(linha)
    return saida


def compor_fundo(largura, altura, linhas, fundo):
    fr, fg, fb = fundo
    dados = bytearray()
    for y in range(altura):
        linha = linhas[y]
        for x in range(largura):
            i = x * 4
            a = linha[i + 3]
            if a == 255:
                r, g, b = linha[i], linha[i + 1], linha[i + 2]
            elif a == 0:
                r, g, b = fr, fg, fb
            else:
                r = (linha[i] * a + fr * (255 - a) + 127) // 255
                g = (linha[i + 1] * a + fg * (255 - a) + 127) // 255
                b = (linha[i + 2] * a + fb * (255 - a) + 127) // 255
            # u32 little-endian 0x00RRGGBB: B, G, R, 0
            dados += bytes((b, g, r, 0))
    return dados


def cor_hex(texto):
    texto = texto.lstrip("#")
    if len(texto) != 6:
        raise argparse.ArgumentTypeError("cor deve ser RRGGBB")
    try:
        return tuple(int(texto[i:i + 2], 16) for i in (0, 2, 4))
    except ValueError:
        raise argparse.ArgumentTypeError("cor deve ser RRGGBB")


def principal():
    parser = argparse.ArgumentParser(
        description="Converte um PNG para o formato MIMG (.img) do Mailos.")
    parser.add_argument("entrada", help="arquivo PNG de origem")
    parser.add_argument("saida", nargs="?", help="arquivo .img de destino")
    parser.add_argument("--aparar", action="store_true",
                        help="recorta as margens transparentes")
    parser.add_argument("--largura-max", type=int, default=0)
    parser.add_argument("--altura-max", type=int, default=0)
    parser.add_argument("--max-pixels", type=int, default=0,
                        help="limite de pixels (o logo do boot usa 14336)")
    parser.add_argument("--fundo", type=cor_hex, default=(0, 0, 0),
                        help="cor RRGGBB para compor o alfa (padrao: 000000)")
    args = parser.parse_args()

    if not args.saida:
        if not args.entrada.lower().endswith(".png"):
            erro("informe o arquivo de saida quando a entrada nao e .png")
        args.saida = args.entrada[:-4] + ".img"

    largura, altura, linhas = ler_png(args.entrada)
    if args.aparar:
        largura, altura, linhas = recortar(largura, altura, linhas)
    nova_l, nova_a = dimensionar(largura, altura, args.largura_max,
                                 args.altura_max, args.max_pixels)
    linhas = redimensionar(largura, altura, linhas, nova_l, nova_a)
    pixels = compor_fundo(nova_l, nova_a, linhas, args.fundo)

    passo = nova_l * 4
    cabecalho = CABECALHO.pack(MAGIA, VERSAO, nova_l, nova_a, PROFUNDIDADE,
                              FORMATO_XRGB8888, passo, passo * nova_a, 0)
    with open(args.saida, "wb") as arquivo:
        arquivo.write(cabecalho)
        arquivo.write(pixels)
    print(f"{args.saida}: {nova_l}x{nova_a}, {PROFUNDIDADE} bpp, "
          f"{len(cabecalho) + len(pixels)} bytes")


if __name__ == "__main__":
    principal()
