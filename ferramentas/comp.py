#!/usr/bin/env python3
"""Mailos - cria e extrai arquivos .comp (arquivos compactados do sistema).

O .comp e o formato do Mailos: cabecalho de 40 bytes ("MCMP", versao 1,
metodo 1 = LZSS, tamanho original, tamanho compactado, soma e nome do
arquivo) seguido do fluxo LZSS - o mesmo que o nucleo descompacta em
src/kernel/comp.c (janela 4096, casamento minimo 3, maximo 18).

Uso:
  comp.py compactar <arquivo> [saida.comp]
  comp.py extrair   <arquivo.comp> [pasta]
  comp.py ver       <arquivo.comp>

Sem saida informada:
  compactar <x> -> x.comp
  extrair   <x.comp> -> <x> (o nome guardado no cabecalho)
"""
import os
import struct
import sys

JANELA = 4096
MINIMO = 3
MAXIMO = 18
CABECALHO = 40
NOME_MAX = 20
MAGIA = b"MCMP"


def compactar(dados):
    """LZSS guloso: janela dos 4096 bytes anteriores, minimo 3, maximo 18."""
    n = len(dados)
    saida = bytearray()
    posicoes = {}
    pendente = bytearray()
    flags = 0
    bits = 0
    i = 0

    def emitir(bit, token):
        nonlocal flags, bits
        flags |= bit << bits
        pendente.extend(token)
        bits += 1
        if bits == 8:
            saida.append(flags)
            saida.extend(pendente)
            flags = 0
            bits = 0
            pendente.clear()

    while i < n:
        melhor_tam = 0
        melhor_off = 0
        if i + MINIMO <= n:
            chave = bytes(dados[i:i + MINIMO])
            for j in reversed(posicoes.get(chave, ())):
                if i - j > JANELA:
                    break
                tam = 0
                while (tam < MAXIMO and i + tam < n
                       and dados[j + tam] == dados[i + tam]):
                    tam += 1
                if tam > melhor_tam:
                    melhor_tam, melhor_off = tam, i - j
                    if tam == MAXIMO:
                        break
        if melhor_tam >= MINIMO:
            emitir(0, [melhor_off & 0xFF,
                       ((melhor_off >> 8) << 4) | (melhor_tam - MINIMO)])
            passo = melhor_tam
        else:
            emitir(1, [dados[i]])
            passo = 1
        for k in range(i, i + passo):
            if k + MINIMO <= n:
                posicoes.setdefault(bytes(dados[k:k + MINIMO]), []).append(k)
        i += passo

    if bits:
        saida.append(flags)
        saida.extend(pendente)
    return bytes(saida)


def descompactar(dados, esperado):
    """Espelha comp_descompactar() do nucleo (usado para conferir)."""
    janela = bytearray(JANELA)
    saida = bytearray()
    lido = 0
    while len(saida) < esperado:
        if lido >= len(dados):
            raise ValueError("fluxo truncado")
        flags = dados[lido]
        lido += 1
        for bit in range(8):
            if len(saida) >= esperado:
                break
            if flags & (1 << bit):
                if lido >= len(dados):
                    raise ValueError("fluxo truncado")
                c = dados[lido]
                lido += 1
                janela[len(saida) % JANELA] = c
                saida.append(c)
            else:
                if lido + 2 > len(dados):
                    raise ValueError("fluxo truncado")
                off = dados[lido] | ((dados[lido + 1] & 0xF0) << 4)
                tam = (dados[lido + 1] & 0x0F) + MINIMO
                lido += 2
                if off == 0:
                    raise ValueError("deslocamento invalido")
                for _ in range(tam):
                    if len(saida) >= esperado:
                        break
                    c = janela[(len(saida) - off) % JANELA]
                    janela[len(saida) % JANELA] = c
                    saida.append(c)
    return bytes(saida)


def ler_cabecalho(bruto):
    if len(bruto) < CABECALHO or bruto[:4] != MAGIA:
        raise ValueError("nao e um .comp valido")
    versao, metodo, tam_orig, tam_comp, soma = struct.unpack(
        "<HHIII", bruto[4:20])
    if versao != 1 or metodo != 1:
        raise ValueError("versao/metodo desconhecido")
    nome = bruto[20:40].split(b"\0", 1)[0].decode("latin-1")
    return versao, metodo, tam_orig, tam_comp, soma, nome


def criar(caminho, saida=None):
    dados = open(caminho, "rb").read()
    fluxo = compactar(dados)
    nome = os.path.basename(caminho).encode()[:NOME_MAX - 1]
    cab = (MAGIA
           + struct.pack("<HHIII", 1, 1, len(dados), len(fluxo),
                         sum(dados) & 0xFFFFFFFF)
           + nome.ljust(NOME_MAX, b"\0"))
    if saida is None:
        saida = caminho + ".comp"
    with open(saida, "wb") as f:
        f.write(cab + fluxo)
    print(f"{saida}: {len(dados)} -> {len(fluxo)} bytes "
          f"({100 - len(fluxo) * 100 // max(len(dados), 1)}% menor)")


def extrair(caminho, pasta=None):
    bruto = open(caminho, "rb").read()
    _, _, tam_orig, tam_comp, soma, nome = ler_cabecalho(bruto)
    fluxo = bruto[CABECALHO:CABECALHO + tam_comp]
    dados = descompactar(fluxo, tam_orig)
    if (sum(dados) & 0xFFFFFFFF) != soma:
        raise ValueError("soma nao confere (arquivo corrompido)")
    destino = os.path.join(pasta, nome) if pasta else nome
    with open(destino, "wb") as f:
        f.write(dados)
    print(f"{destino}: {len(dados)} bytes extraidos")


def ver(caminho):
    bruto = open(caminho, "rb").read()
    versao, metodo, tam_orig, tam_comp, soma, nome = ler_cabecalho(bruto)
    print(f"versao: {versao}  metodo: {metodo} (LZSS)")
    print(f"nome: {nome or '(vazio)'}")
    print(f"original: {tam_orig} bytes  compactado: {tam_comp} bytes")


def principal():
    if len(sys.argv) < 3:
        print(__doc__)
        return 1
    comando, caminho = sys.argv[1], sys.argv[2]
    if comando == "compactar":
        criar(caminho, sys.argv[3] if len(sys.argv) > 3 else None)
    elif comando == "extrair":
        extrair(caminho, sys.argv[3] if len(sys.argv) > 3 else None)
    elif comando == "ver":
        ver(caminho)
    else:
        print(__doc__)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(principal())
