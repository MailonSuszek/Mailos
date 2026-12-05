#!/usr/bin/env python3
"""ponte.py - poe um pacote .auto na pasta /atualização do disco.img (UltraFS).

Ferramenta do host (fora do Mailos): le a imagem do disco, encontra a pasta
/atualização e grava o arquivo como um arquivo novo do UltraFS, marcando os
blocos no bitmap e atualizando o superbloco - o mesmo que o kernel faz no
comando "instalar", mas sem iniciar o sistema.

A imagem e alterada em memoria e gravada de uma vez no final (com backup
por padrao): qualquer erro deixa o disco intacto. O disco NAO pode estar
em uso (QEMU rodando) durante a execucao.

Uso:
  python3 ponte.py 0_7_2026_q.auto
  python3 ponte.py atualização/0_7_2026_q.auto --disco outro.img
  python3 ponte.py 0_7_2026_q.auto --substituir
  python3 ponte.py --listar
"""

import argparse
import os
import struct
import sys
import time

# --- formato UltraFS (espelha src/include/ultra.h) ---
TAM_BLOCO = 512
BLOCO_SUPERBLOCO = 1
BOOT_INICIO = 274          # primeiro bloco da reserva de boot
BOOT_RESERVA = 2048       # blocos reservados para o boot

MAGIA = 0x554C5452        # "ULTR"
VERSAO = 2

LIVRE = 0
ARQUIVO = 1
DIRETORIO = 2

TAM_INODE = 128
TAM_ENTRADA = 64
INODES_POR_BLOCO = TAM_BLOCO // TAM_INODE
MAX_NOME = 55

SUPERBLOCO = struct.Struct("<14I32s424s")
INODE = struct.Struct("<8I64s8I")
ENTRADA = struct.Struct("<2I56s")

NOME_ATUALIZACAO = "atualização".encode("utf-8")
ZEROS = bytes(TAM_BLOCO)


class Erro(Exception):
    pass


def agora():
    return int(time.time()) & 0xFFFFFFFF


def imagem_em_uso(caminho):
    """Retorna (pid, nome) se algum processo tem a imagem aberta, senao None."""
    try:
        alvo = os.stat(caminho)
    except OSError:
        return None
    for pid in os.listdir("/proc"):
        if not pid.isdigit():
            continue
        pasta_fds = "/proc/%s/fd" % pid
        try:
            fds = os.listdir(pasta_fds)
        except OSError:
            continue
        for fd in fds:
            try:
                info = os.stat(os.path.join(pasta_fds, fd))
            except OSError:
                continue
            if info.st_dev == alvo.st_dev and info.st_ino == alvo.st_ino:
                try:
                    with open("/proc/%s/comm" % pid) as arquivo:
                        nome = arquivo.read().strip()
                except OSError:
                    nome = "?"
                return int(pid), nome
    return None


class DiscoUltra:
    """Acesso em memoria a um disco com UltraFS (sem cache: grava no final)."""

    def __init__(self, imagem):
        self.img = bytearray(imagem)
        self._ler_superbloco()

    # ----- blocos -----
    def bloco(self, numero):
        if numero < 0 or (numero + 1) * TAM_BLOCO > len(self.img):
            raise Erro("bloco %d fora da imagem" % numero)
        return self.img[numero * TAM_BLOCO:(numero + 1) * TAM_BLOCO]

    def gravar_bloco(self, numero, dados):
        if len(dados) != TAM_BLOCO:
            raise Erro("bloco %d nao tem 512 bytes" % numero)
        if numero < 0 or (numero + 1) * TAM_BLOCO > len(self.img):
            raise Erro("bloco %d fora da imagem" % numero)
        self.img[numero * TAM_BLOCO:(numero + 1) * TAM_BLOCO] = dados

    # ----- superbloco -----
    def _ler_superbloco(self):
        (self.magia, self.versao, self.tamanho_bloco, self.total_blocos,
         self.blocos_livres, self.inicio_bitmap, self.blocos_bitmap,
         self.inicio_inodes, self.total_inodes, self.blocos_inodes,
         self.inicio_dados, self.raiz, self.criado, self.modificado,
         self.nome, self.reservado) = SUPERBLOCO.unpack(
            self.bloco(BLOCO_SUPERBLOCO))
        if len(self.img) % TAM_BLOCO:
            raise Erro("imagem nao tem tamanho multiplo de 512 bytes")
        if self.magia != MAGIA:
            raise Erro("disco.img nao tem UltraFS (magia invalida)")
        if self.versao != VERSAO:
            raise Erro("UltraFS versao %d (esperado %d)" % (self.versao, VERSAO))
        if self.tamanho_bloco != TAM_BLOCO:
            raise Erro("tamanho de bloco %d (esperado %d)" %
                       (self.tamanho_bloco, TAM_BLOCO))
        if self.total_blocos != len(self.img) // TAM_BLOCO:
            raise Erro("total de blocos do superbloco nao bate com a imagem")
        if self.inicio_bitmap < 2 or not self.blocos_bitmap:
            raise Erro("geometria invalida (bitmap)")
        if self.inicio_inodes < self.inicio_bitmap + self.blocos_bitmap:
            raise Erro("geometria invalida (inodes)")
        if self.inicio_inodes + self.blocos_inodes != BOOT_INICIO:
            raise Erro("geometria invalida (fim dos inodes)")
        if self.inicio_dados != BOOT_INICIO + BOOT_RESERVA:
            raise Erro("geometria invalida (inicio dos dados)")
        if not 1 <= self.raiz < self.total_inodes:
            raise Erro("inode raiz invalido")

    def _gravar_superbloco(self):
        dados = SUPERBLOCO.pack(
            MAGIA, VERSAO, TAM_BLOCO, self.total_blocos, self.blocos_livres,
            self.inicio_bitmap, self.blocos_bitmap, self.inicio_inodes,
            self.total_inodes, self.blocos_inodes, self.inicio_dados,
            self.raiz, self.criado, agora(), self.nome, self.reservado)
        self.gravar_bloco(BLOCO_SUPERBLOCO, dados)

    # ----- bitmap de blocos -----
    def _pos_bitmap(self, bloco):
        # o bitmap e continuo: bloco/8 byte a partir do primeiro bloco dele
        return self.inicio_bitmap * TAM_BLOCO + bloco // 8

    def ocupado(self, bloco):
        if bloco >= self.total_blocos:
            return True
        return bool((self.img[self._pos_bitmap(bloco)] >> (bloco % 8)) & 1)

    def marcar(self, bloco, usado):
        if bloco >= self.total_blocos:
            raise Erro("bloco %d fora do disco" % bloco)
        pos = self._pos_bitmap(bloco)
        mascara = 1 << (bloco % 8)
        antes = bool(self.img[pos] & mascara)
        if usado:
            self.img[pos] |= mascara
            if not antes:
                if not self.blocos_livres:
                    raise Erro("bitmap sem blocos livres")
                self.blocos_livres -= 1
        else:
            self.img[pos] &= 0xFF ^ mascara
            if antes:
                self.blocos_livres += 1

    def alocar_sequencia(self, quantidade):
        """Primeira sequencia contigua livre a partir de inicio_dados."""
        if not quantidade:
            return 0
        if self.blocos_livres < quantidade:
            return 0
        inicio = 0
        contagem = 0
        for bloco in range(self.inicio_dados, self.total_blocos):
            if self.ocupado(bloco):
                contagem = 0
                continue
            if not contagem:
                inicio = bloco
            contagem += 1
            if contagem == quantidade:
                for i in range(quantidade):
                    self.marcar(inicio + i, True)
                return inicio
        return 0

    def liberar_sequencia(self, inicio, quantidade):
        for i in range(quantidade):
            self.marcar(inicio + i, False)

    # ----- inodes -----
    def _pos_inode(self, numero):
        if numero < 1 or numero >= self.total_inodes:
            raise Erro("inode %d invalido" % numero)
        return ((self.inicio_inodes + numero // INODES_POR_BLOCO) * TAM_BLOCO +
                (numero % INODES_POR_BLOCO) * TAM_INODE)

    def ler_inode(self, numero):
        campos = INODE.unpack_from(self.img, self._pos_inode(numero))
        return {
            "tipo": campos[0], "tamanho": campos[1], "inicio": campos[2],
            "blocos": campos[3], "pai": campos[4], "criado": campos[5],
            "modificado": campos[6], "atributos": campos[7],
            "nome": campos[8], "reservado": campos[9:],
        }

    def gravar_inode(self, numero, inode):
        INODE.pack_into(self.img, self._pos_inode(numero),
                        inode["tipo"], inode["tamanho"], inode["inicio"],
                        inode["blocos"], inode["pai"], inode["criado"],
                        inode["modificado"], inode["atributos"],
                        inode["nome"], *inode["reservado"])

    def alocar_inode(self):
        for numero in range(2, self.total_inodes):
            if self.ler_inode(numero)["tipo"] == LIVRE:
                return numero
        raise Erro("sem inode livre")

    def garantir_blocos(self, inode, necessarios):
        """Garante `necessarios` blocos contiguos para o inode (como ultra.c)."""
        if inode["blocos"] >= necessarios:
            return
        extras = necessarios - inode["blocos"]
        if not inode["inicio"]:
            inicio = self.alocar_sequencia(necessarios)
            if not inicio:
                raise Erro("sem espaco livre para %d blocos" % necessarios)
            for i in range(necessarios):
                self.gravar_bloco(inicio + i, ZEROS)
            inode["inicio"] = inicio
            inode["blocos"] = necessarios
            return
        crescer_no_lugar = True
        for i in range(extras):
            if self.ocupado(inode["inicio"] + inode["blocos"] + i):
                crescer_no_lugar = False
                break
        if crescer_no_lugar:
            for i in range(extras):
                bloco = inode["inicio"] + inode["blocos"] + i
                self.marcar(bloco, True)
                self.gravar_bloco(bloco, ZEROS)
            inode["blocos"] = necessarios
            return
        novo = self.alocar_sequencia(necessarios)
        if not novo:
            raise Erro("sem espaco livre para %d blocos" % necessarios)
        for i in range(inode["blocos"]):
            self.gravar_bloco(novo + i, self.bloco(inode["inicio"] + i))
        for i in range(inode["blocos"], necessarios):
            self.gravar_bloco(novo + i, ZEROS)
        self.liberar_sequencia(inode["inicio"], inode["blocos"])
        inode["inicio"] = novo
        inode["blocos"] = necessarios

    # ----- entradas de diretorio -----
    def ler_entrada(self, diretorio, indice):
        deslocamento = indice * TAM_ENTRADA
        if deslocamento + TAM_ENTRADA > diretorio["tamanho"]:
            raise Erro("entrada %d fora do diretorio" % indice)
        bloco_relativo = deslocamento // TAM_BLOCO
        if bloco_relativo >= diretorio["blocos"]:
            raise Erro("diretorio sem bloco para a entrada %d" % indice)
        base = ((diretorio["inicio"] + bloco_relativo) * TAM_BLOCO +
                deslocamento % TAM_BLOCO)
        inode, tipo, nome = ENTRADA.unpack_from(self.img, base)
        return {"inode": inode, "tipo": tipo, "nome": nome}

    def gravar_entrada(self, diretorio, indice, inode, tipo, nome):
        deslocamento = indice * TAM_ENTRADA
        bloco_relativo = deslocamento // TAM_BLOCO
        base = ((diretorio["inicio"] + bloco_relativo) * TAM_BLOCO +
                deslocamento % TAM_BLOCO)
        ENTRADA.pack_into(self.img, base, inode, tipo, nome)

    def encontrar(self, diretorio, nome):
        for i in range(diretorio["tamanho"] // TAM_ENTRADA):
            entrada = self.ler_entrada(diretorio, i)
            if entrada["inode"] and entrada["nome"].split(b"\0", 1)[0] == nome:
                return i, entrada
        return None, None

    def adicionar_entrada(self, diretorio_numero, diretorio, nome, inode, tipo):
        entradas = diretorio["tamanho"] // TAM_ENTRADA
        indice = entradas
        for i in range(entradas):
            if not self.ler_entrada(diretorio, i)["inode"]:
                indice = i
                break
        necessario = ((indice + 1) * TAM_ENTRADA + TAM_BLOCO - 1) // TAM_BLOCO
        self.garantir_blocos(diretorio, necessario)
        self.gravar_entrada(diretorio, indice, inode, tipo,
                            nome.ljust(56, b"\0")[:56])
        if (indice + 1) * TAM_ENTRADA > diretorio["tamanho"]:
            diretorio["tamanho"] = (indice + 1) * TAM_ENTRADA
        diretorio["modificado"] = agora()
        self.gravar_inode(diretorio_numero, diretorio)

    # ----- arquivos -----
    def criar_arquivo(self, diretorio_numero, nome, conteudo, substituir):
        diretorio = self.ler_inode(diretorio_numero)
        if diretorio["tipo"] != DIRETORIO:
            raise Erro("/atualização nao e um diretorio")
        _, entrada = self.encontrar(diretorio, nome)
        if entrada:
            if not substituir:
                raise Erro("%s ja existe em /atualização (use --substituir)" %
                           nome.decode("utf-8", "replace"))
            numero = entrada["inode"]
            inode = self.ler_inode(numero)
            if inode["tipo"] != ARQUIVO:
                raise Erro("%s nao e um arquivo comum" %
                           nome.decode("utf-8", "replace"))
            if inode["inicio"] and inode["blocos"]:
                self.liberar_sequencia(inode["inicio"], inode["blocos"])
            inode["inicio"] = 0
            inode["blocos"] = 0
            inode["tamanho"] = 0
        else:
            numero = self.alocar_inode()
            inode = {"tipo": ARQUIVO, "tamanho": 0, "inicio": 0, "blocos": 0,
                     "pai": diretorio_numero, "criado": agora(),
                     "modificado": agora(), "atributos": 0,
                     "nome": nome.ljust(64, b"\0")[:64],
                     "reservado": (0,) * 8}
            self.gravar_inode(numero, inode)
            self.adicionar_entrada(diretorio_numero, diretorio, nome,
                                   numero, ARQUIVO)
        necessario = (len(conteudo) + TAM_BLOCO - 1) // TAM_BLOCO
        self.garantir_blocos(inode, necessario)
        for i in range(necessario):
            pedaco = conteudo[i * TAM_BLOCO:(i + 1) * TAM_BLOCO]
            self.gravar_bloco(inode["inicio"] + i,
                              pedaco.ljust(TAM_BLOCO, b"\0"))
        inode["tamanho"] = len(conteudo)
        inode["modificado"] = agora()
        self.gravar_inode(numero, inode)
        return numero

    def ler_conteudo(self, numero):
        inode = self.ler_inode(numero)
        dados = bytearray()
        restante = inode["tamanho"]
        for i in range(inode["blocos"]):
            if not restante:
                break
            lote = min(restante, TAM_BLOCO)
            dados += self.bloco(inode["inicio"] + i)[:lote]
            restante -= lote
        return bytes(dados)

    def listar(self, diretorio_numero):
        diretorio = self.ler_inode(diretorio_numero)
        itens = []
        for i in range(diretorio["tamanho"] // TAM_ENTRADA):
            entrada = self.ler_entrada(diretorio, i)
            if not entrada["inode"]:
                continue
            inode = self.ler_inode(entrada["inode"])
            nome = entrada["nome"].split(b"\0", 1)[0].decode("utf-8", "replace")
            itens.append((nome, inode["tamanho"], entrada["inode"],
                          entrada["tipo"]))
        return itens

    # ----- consistencia e gravacao -----
    def conferir(self):
        usados = sum(1 for b in range(self.total_blocos) if self.ocupado(b))
        if usados + self.blocos_livres != self.total_blocos:
            raise Erro("bitmap inconsistente: %d usados + %d livres != %d" %
                       (usados, self.blocos_livres, self.total_blocos))
        for numero in range(1, self.total_inodes):
            inode = self.ler_inode(numero)
            if inode["tipo"] == LIVRE:
                continue
            for i in range(inode["blocos"]):
                if not self.ocupado(inode["inicio"] + i):
                    raise Erro("inode %d usa o bloco %d, nao marcado no bitmap" %
                               (numero, inode["inicio"] + i))
        return usados

    def salvar(self, caminho, backup):
        self.conferir()
        self._gravar_superbloco()
        if backup and os.path.exists(caminho):
            with open(caminho, "rb") as origem:
                copia = origem.read()
            with open(caminho + ".bak", "wb") as destino:
                destino.write(copia)
        temporario = caminho + ".tmp"
        with open(temporario, "wb") as saida:
            saida.write(self.img)
            saida.flush()
            os.fsync(saida.fileno())
        os.replace(temporario, caminho)


def abrir_atualizacao(disco):
    raiz = disco.ler_inode(disco.raiz)
    if raiz["tipo"] != DIRETORIO:
        raise Erro("raiz do UltraFS nao e um diretorio")
    _, entrada = disco.encontrar(raiz, NOME_ATUALIZACAO)
    if not entrada:
        raise Erro("pasta /atualização nao encontrada no disco "
                   "(rode o comando instalar no Mailos antes)")
    return entrada["inode"]


def principal():
    parser = argparse.ArgumentParser(
        description="Poe um pacote .auto na pasta /atualização do disco.img (UltraFS).")
    parser.add_argument("arquivo", nargs="?",
                        help="pacote .auto (ex.: 0_7_2026_q.auto)")
    parser.add_argument("--disco", default="disco.img",
                        help="imagem do disco (padrao: disco.img)")
    parser.add_argument("--substituir", action="store_true",
                        help="substitui se o arquivo ja existe na pasta")
    parser.add_argument("--sem-backup", action="store_true",
                        help="nao cria disco.img.bak antes de gravar")
    parser.add_argument("--ignorar-uso", action="store_true",
                        help="grava mesmo com o disco aberto por outro processo")
    parser.add_argument("--listar", action="store_true",
                        help="apenas lista /atualização e sai")
    args = parser.parse_args()

    try:
        if not args.listar and not args.ignorar_uso:
            uso = imagem_em_uso(args.disco)
            if uso:
                raise Erro("disco em uso pelo processo %d (%s); feche o QEMU "
                           "antes de gravar" % uso)
        with open(args.disco, "rb") as arquivo:
            disco = DiscoUltra(arquivo.read())
        atualizacao = abrir_atualizacao(disco)

        if args.listar:
            print("/atualização em %s:" % args.disco)
            for nome, tamanho, inode, tipo in disco.listar(atualizacao):
                tipo_nome = "dir" if tipo == DIRETORIO else "arquivo"
                print("  %-24s %8d bytes  inode %-4d %s" %
                      (nome, tamanho, inode, tipo_nome))
            return 0

        if not args.arquivo:
            parser.error("informe o arquivo .auto (ou use --listar)")
        caminho = args.arquivo
        if not os.path.exists(caminho):
            alternativo = os.path.join("atualização", caminho)
            if os.path.exists(alternativo):
                caminho = alternativo
            else:
                raise Erro("arquivo nao encontrado: %s" % args.arquivo)
        with open(caminho, "rb") as arquivo:
            conteudo = arquivo.read()
        if not conteudo:
            raise Erro("arquivo vazio: %s" % caminho)
        nome = os.path.basename(caminho).encode("utf-8")
        if len(nome) > MAX_NOME:
            raise Erro("nome grande demais (%d > %d): %s" %
                       (len(nome), MAX_NOME, nome.decode("utf-8", "replace")))
        if not nome.endswith(b".auto"):
            print("aviso: %s nao termina em .auto; o comando atualizar nao "
                  "vai listar esse arquivo" % nome.decode("utf-8", "replace"))

        numero = disco.criar_arquivo(atualizacao, nome, conteudo,
                                     args.substituir)
        if disco.ler_conteudo(numero) != conteudo:
            raise Erro("conferencia falhou: conteudo gravado difere do original")
        disco.salvar(args.disco, backup=not args.sem_backup)
        print("%s (%d bytes) gravado em /atualização do %s (inode %d)" %
              (nome.decode("utf-8", "replace"), len(conteudo), args.disco,
               numero))
        if not args.sem_backup:
            print("backup: %s.bak" % args.disco)
        return 0
    except Erro as erro:
        print("erro: %s" % erro, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(principal())
