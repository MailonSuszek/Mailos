/* Mailos Beta v0.1 - servidor grafico (processo de usuario, ring 3)
 *
 * Recebe pedidos por IPC (fila "grafico") e compoe a tela.
 *
 * Janelas: cada janela e um retangulo independente que guarda o fundo da
 * tela que cobre (para restaurar ao mover/fechar) e e redesenhada em faixas
 * pela libfer. A ordem da pilha define o foco: clicar traz a janela para a
 * frente (barra de titulo azul). Arrastar a barra de titulo move, o canto
 * inferior direito redimensiona e o X vermelho fecha. Os aplicativos abrem
 * as janelas por IPC (GRAF_JANELA_ABRIR, com titulo e geometria) e recebem
 * mouse/teclado pela fila compartilhada de eventos (GRAF_EVENTO_*).
 *
 * Console x janelas: o shell e este servidor compartilham a mesma imagem
 * mapeada, entao grafico_pedido/grafico_atendido sincronizam os dois: antes
 * de escrever, o shell pede para esconder as janelas (e o cursor) e espera o
 * servidor atender; depois pede para mostrar de novo. Assim o texto do
 * console nunca fica por baixo de pixels desatualizados.
 *
 * O cursor do mouse e a superficie 0: uma seta branca com contorno preto que
 * segue os eventos de mouse (libeventos/SYS_LER_EVENTO). Ele so aparece quando
 * ha janela aberta (a primeira janela mostra, fechar a ultima esconde).
 *
 * Roda como processo separado do shell (mesma imagem shell.usr, pilha
 * propria) e cede a CPU quando nao tem trabalho (escalonamento cooperativo).
 */
#include "mailos_abi.h"
#include "mailos_syscall.h"
#include "grafico_protocolo.h"
#include "fonte5x7.h"
#include "fer.fer"
#include "eventos.evt"
#include "janela.jan"

typedef unsigned int u32;
typedef unsigned char u8;

/* Estado compartilhado com o shell (ambos rodam na mesma imagem mapeada).
 * O shell incrementa grafico_pedido e espera grafico_atendido; o servidor
 * responde depois de esconder/mostrar as janelas. */
volatile unsigned int grafico_pedido;
volatile unsigned int grafico_atendido;
volatile int grafico_janelas_ativas;
volatile int grafico_cursor_visivel;   /* so aparece com janela aberta */
/* Foco do teclado (compartilhado com o shell): 1 = shell (area preta do
 * console), 0 = janela do topo. Clicar no console devolve o foco ao shell;
 * clicar numa janela passa o foco para ela. */
volatile int grafico_foco_shell = 1;

/* Fila de eventos do servidor para o aplicativo dono da janela (memoria
 * compartilhada: todos os processos de usuario rodam na mesma imagem).
 * O servidor grava os campos e por ultimo avanca grafico_eventos_fim. */
volatile grafico_evento_t grafico_eventos[GRAF_EVENTOS_MAXIMO];
volatile unsigned int grafico_eventos_inicio;
volatile unsigned int grafico_eventos_fim;
volatile unsigned int grafico_janelas_criadas;  /* avisa o app que a janela existe */
volatile int grafico_ultima_janela = -1;         /* indice da ultima criada */

#define MAX_SUPERFICIES 4
#define SUPERFICIE_MAX  20
#define CURSOR_TAM      12

/* formatos de superficie */
#define SUPERFICIE_RETANGULO 0
#define SUPERFICIE_CIRCULO   1
#define SUPERFICIE_SETA      2

typedef struct {
    int ativa;
    int x, y;
    int largura, altura;
    int forma;
    u32 cor;
    u32 fundo[SUPERFICIE_MAX * SUPERFICIE_MAX];
    u32 desenho[SUPERFICIE_MAX * SUPERFICIE_MAX];
} superficie_t;

/* Seta do cursor: X = contorno preto, W = branco, . = fundo preservado.
 * O bico fica em (0,0), que e o ponto exato do mouse. */
static const char cursor_seta[CURSOR_TAM][CURSOR_TAM + 1] = {
    "X...........",
    "XX..........",
    "XWX.........",
    "XWWX........",
    "XWWWX.......",
    "XWWWWX......",
    "XWWWWWX.....",
    "XWWWWWWX....",
    "XWWWWWWWX...",
    "XWWWWXXXXX..",
    "XWWWX.......",
    "XWWX........",
};

static superficie_t superficies[MAX_SUPERFICIES];  /* 0 = cursor do mouse */
static fer_modo_t modo;
static int tela_ok;
static int mouse_x, mouse_y;

/* ---------------------------------------------------------------------------
 * Janelas
 * ------------------------------------------------------------------------- */

#define MAX_JANELAS        JANELA_TOTAL
#define JANELA_MAX_LARGURA 1024   /* tela inteira (VBE 1024x768) */
#define JANELA_MAX_ALTURA  768
#define JANELA_MIN_LARGURA 200
#define JANELA_MIN_ALTURA  140
#define JANELA_BORDA       2
#define JANELA_BARRA       28
#define JANELA_BOTAO       20
#define JANELA_PEGADA      16
#define JANELA_FAIXA       16
#define JANELA_PADRAO_LARGURA 400
#define JANELA_PADRAO_ALTURA  280
/* pixels por linha do buffer de conteudo: fixo para o conteudo nao precisar
 * ser reorganizado quando a janela muda de largura (o recorte e feito pela
 * area interna visivel) */
#define JANELA_CONTEUDO_PASSO (JANELA_MAX_LARGURA - 2 * JANELA_BORDA)

/* cores (0x00RRGGBB) */
#define COR_MOLDURA      FER_RGB(42, 42, 52)
#define COR_TITULO       FER_RGB(52, 101, 164)
#define COR_TITULO_FORA  FER_RGB(126, 126, 134)
#define COR_SEPARADOR    FER_RGB(90, 90, 100)
#define COR_CORPO        FER_RGB(236, 236, 240)
#define COR_VERMELHO     FER_RGB(196, 44, 44)
#define COR_VERMELHO_FRACO FER_RGB(158, 96, 96)
#define COR_BRANCO       FER_RGB(255, 255, 255)
#define COR_PEGADA       FER_RGB(120, 120, 132)

typedef struct {
    int ativa;
    int fantasma;               /* 1 = nao conta no limite de janelas normais */
    int x, y;
    int largura, altura;
    char titulo[GRAF_TITULO_MAX];
    /* 1 = janela do teclado virtual: nunca recebe o foco do teclado */
    int sem_foco;
    /* fundo salvo da tela: so o servidor usa, entao fica no heap (o .bss da
     * imagem e reservado para o conteudo, que os apps escrevem direto) */
    u32 *fundo;
    /* conteudo do aplicativo na area interna (passo JANELA_CONTEUDO_PASSO) */
    u32 conteudo[JANELA_MAX_LARGURA * JANELA_MAX_ALTURA];
} janela_t;

static janela_t janelas[MAX_JANELAS];
static int ordem[MAX_JANELAS];       /* indices; o ultimo e o do topo (foco) */
static int total_janelas;
static int pausado;

/* Tabela compartilhada com os aplicativos (janela.jan, libjanela.jan): o
 * app desenha em pixels e chama janela_atualizar; o servidor recompoe. */
volatile janela_superficie_t janelas_superficies[JANELA_TOTAL];

static int arrastando = -1;          /* janela sendo movida/redimensionada */
static int arrastar_mover;           /* 1 = mover, 0 = redimensionar */
static int desloc_x, desloc_y;       /* cursor - canto da janela ao agarrar */
static int botao_janela = -1;        /* janela que recebeu o botao esquerdo */

/* porta unica para o nucleo (src/include/mailos_syscall.h) */
#define chamar(numero, a1, a2, a3) \
    mailos_syscall((numero), (a1), (a2), (a3))

static int limitar(int valor, int minimo, int maximo)
{
    if (maximo < minimo) maximo = minimo;
    if (valor < minimo) return minimo;
    if (valor > maximo) return maximo;
    return valor;
}

static int absoluto(int valor)
{
    return valor < 0 ? -valor : valor;
}

/* Copia bytes como memmove (as areas podem se sobrepor): nao ha libc no
 * espaco de usuario. */
static void mover_bytes(void *destino, const void *origem, u32 tamanho)
{
    unsigned char *d = (unsigned char *)destino;
    const unsigned char *o = (const unsigned char *)origem;
    if (d == o || !tamanho) return;
    if (d < o) {
        while (tamanho--) *d++ = *o++;
    } else {
        d += tamanho;
        o += tamanho;
        while (tamanho--) *--d = *--o;
    }
}

/* ---------------------------------------------------------------------------
 * Cursor do mouse (superficie 0)
 * ------------------------------------------------------------------------- */

/* Restaura o fundo salvo e marca a superficie como fora da tela. */
static void superficie_restaurar(superficie_t *s)
{
    fer_buffer_t buffer;
    if (!s->ativa || !tela_ok) return;
    fer_buffer_iniciar(&buffer, s->fundo, s->largura, s->altura);
    fer_atualizar_area(&buffer, 0, 0, s->largura, s->altura, s->x, s->y);
    s->ativa = 0;
}

/* Salva o fundo, desenha a superficie e envia para a tela. */
static void superficie_compor(superficie_t *s)
{
    video_captura_t captura;
    fer_buffer_t buffer;
    int total;
    int i;

    if (!tela_ok || s->largura <= 0 || s->altura <= 0) return;
    if (s->largura > SUPERFICIE_MAX) s->largura = SUPERFICIE_MAX;
    if (s->altura > SUPERFICIE_MAX) s->altura = SUPERFICIE_MAX;
    total = s->largura * s->altura;

    captura.x = (u32)s->x;
    captura.y = (u32)s->y;
    captura.largura = (u32)s->largura;
    captura.altura = (u32)s->altura;
    captura.passo = 0;
    captura.destino = s->fundo;
    if (chamar(SYS_VIDEO_CAPTURAR, (u32)&captura, 0, 0) != 0) return;

    for (i = 0; i < total; i++) s->desenho[i] = s->fundo[i];
    if (s->forma == SUPERFICIE_CIRCULO) {
        int centro_x = s->largura / 2;
        int centro_y = s->altura / 2;
        int raio = (s->largura < s->altura ? s->largura : s->altura) / 2 - 1;
        for (int y = 0; y < s->altura; y++) {
            for (int x = 0; x < s->largura; x++) {
                int dx = x - centro_x;
                int dy = y - centro_y;
                if (dx * dx + dy * dy <= raio * raio)
                    s->desenho[y * s->largura + x] = s->cor;
            }
        }
    } else if (s->forma == SUPERFICIE_SETA) {
        /* seta com contorno: so os pixels da seta mudam; o resto do
         * fundo capturado continua intacto (as linhas nao somem) */
        for (int y = 0; y < s->altura && y < CURSOR_TAM; y++) {
            for (int x = 0; x < s->largura && x < CURSOR_TAM; x++) {
                char pixel = cursor_seta[y][x];
                if (pixel == 'X')
                    s->desenho[y * s->largura + x] = 0;
                else if (pixel == 'W')
                    s->desenho[y * s->largura + x] = COR_BRANCO;
            }
        }
    } else {
        for (i = 0; i < total; i++) s->desenho[i] = s->cor;
    }

    fer_buffer_iniciar(&buffer, s->desenho, s->largura, s->altura);
    fer_atualizar_area(&buffer, 0, 0, s->largura, s->altura, s->x, s->y);
    s->ativa = 1;
}

/* Adiciona uma superficie avulsa (mensagem GRAF_SUPERFICIE): retangulo
 * simples que salva o fundo, como o cursor. */
static void superficie_adicionar(const superficie_pedido_t *pedido)
{
    if (!tela_ok) return;
    for (int i = 1; i < MAX_SUPERFICIES; i++) {
        superficie_t *s = &superficies[i];
        if (s->ativa) continue;
        s->largura = pedido->largura;
        s->altura = pedido->altura;
        if (s->largura <= 0 || s->altura <= 0) return;
        s->x = limitar(pedido->x, 0, (int)modo.largura - s->largura);
        s->y = limitar(pedido->y, 0, (int)modo.altura - s->altura);
        s->forma = SUPERFICIE_RETANGULO;
        s->cor = pedido->cor;
        superficie_compor(s);
        return;
    }
}

static void superficies_limpar(void)
{
    for (int i = 1; i < MAX_SUPERFICIES; i++)
        superficie_restaurar(&superficies[i]);
}

static void cursor_esconder(void)
{
    if (!tela_ok) return;
    superficie_restaurar(&superficies[0]);
}

static void cursor_redesenhar(void)
{
    superficie_t *s = &superficies[0];
    if (!tela_ok || !grafico_cursor_visivel || pausado) return;
    if (s->ativa) superficie_restaurar(s);
    s->forma = SUPERFICIE_SETA;
    s->largura = CURSOR_TAM;
    s->altura = CURSOR_TAM;
    s->cor = COR_BRANCO;
    s->x = limitar(mouse_x, 0, (int)modo.largura - CURSOR_TAM);
    s->y = limitar(mouse_y, 0, (int)modo.altura - CURSOR_TAM);
    superficie_compor(s);
}

/* ---------------------------------------------------------------------------
 * Titulo das janelas (fonte 5x7 em src/include/fonte5x7.h)
 * ------------------------------------------------------------------------- */

/* 1 se o pixel (x, y) pertence a um glifo do texto desenhado em (x0, y0). */
static int texto_pixel(const char *texto, int escala, int x0, int y0, int x, int y)
{
    int cursor = x0;
    if (y < y0 || y >= y0 + 7 * escala) return 0;
    for (const char *p = texto; *p; p++) {
        int gx = (x - cursor) / escala;
        int gy = (y - y0) / escala;
        if (gx >= 0 && gx < 5) {
            const unsigned char *linhas = fonte5x7_glifo(*p);
            if (linhas && (linhas[gy] & (0x10 >> gx))) return 1;
        }
        cursor += 6 * escala;
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * Desenho das janelas
 * ------------------------------------------------------------------------- */

static int dentro_retangulo(int x, int y, int x0, int y0, int largura, int altura)
{
    return x >= x0 && y >= y0 && x < x0 + largura && y < y0 + altura;
}

static int botao_fechar_x(const janela_t *j)
{
    return j->largura - JANELA_BORDA - 6 - JANELA_BOTAO;
}

static int botao_fechar_y(void)
{
    return JANELA_BORDA + 4;
}

/* Area interna da janela: dentro das bordas, abaixo da barra de titulo e do
 * separador. E a superficie de desenho do aplicativo (janela.jan). */
static int janela_interna_x(void)
{
    return JANELA_BORDA;
}

static int janela_interna_y(void)
{
    return JANELA_BORDA + JANELA_BARRA + 1;
}

static int janela_interna_largura(const janela_t *j)
{
    return j->largura - 2 * JANELA_BORDA;
}

static int janela_interna_altura(const janela_t *j)
{
    return j->altura - janela_interna_y() - JANELA_BORDA;
}

static u32 janela_cor(const janela_t *j, int x, int y, int foco)
{
    int w = j->largura;
    int h = j->altura;
    int bx = botao_fechar_x(j);
    int by = botao_fechar_y();

    /* moldura externa */
    if (x < JANELA_BORDA || y < JANELA_BORDA ||
        x >= w - JANELA_BORDA || y >= h - JANELA_BORDA)
        return COR_MOLDURA;

    /* botao vermelho de fechar (X) */
    if (dentro_retangulo(x, y, bx, by, JANELA_BOTAO, JANELA_BOTAO)) {
        int dx = x - bx;
        int dy = y - by;
        if (dx >= 4 && dx <= JANELA_BOTAO - 5 && dy >= 4 && dy <= JANELA_BOTAO - 5 &&
            (dx == dy || dx + dy == JANELA_BOTAO - 1))
            return COR_BRANCO;
        return foco ? COR_VERMELHO : COR_VERMELHO_FRACO;
    }

    /* barra de titulo */
    if (y < JANELA_BORDA + JANELA_BARRA) {
        if (texto_pixel(j->titulo, 2, 10, JANELA_BORDA + 7, x, y)) return COR_BRANCO;
        return foco ? COR_TITULO : COR_TITULO_FORA;
    }

    /* separador entre a barra e o corpo */
    if (y == JANELA_BORDA + JANELA_BARRA) return COR_SEPARADOR;

    /* pegada de redimensionamento no canto inferior direito */
    {
        int px = w - JANELA_BORDA - JANELA_PEGADA;
        int py = h - JANELA_BORDA - JANELA_PEGADA;
        if (x >= px && y >= py && ((x - px) + (y - py)) % 6 == 2)
            return COR_PEGADA;
    }

    /* corpo */
    return COR_CORPO;
}

/* Desenha a janela na tela em faixas (usa um buffer pequeno). A moldura, a
 * barra de titulo e os controles vem de janela_cor; a area interna vem do
 * buffer de conteudo do aplicativo. */
static void janela_desenhar(janela_t *j, int foco)
{
    static u32 faixa[JANELA_MAX_LARGURA * JANELA_FAIXA];
    fer_buffer_t buffer;
    int interna_x = janela_interna_x();
    int interna_y = janela_interna_y();
    int interna_largura = janela_interna_largura(j);
    int interna_altura = janela_interna_altura(j);

    if (!tela_ok || j->largura <= 0 || j->altura <= 0) return;
    for (int y0 = 0; y0 < j->altura; y0 += JANELA_FAIXA) {
        int altura = j->altura - y0;
        if (altura > JANELA_FAIXA) altura = JANELA_FAIXA;
        for (int y = 0; y < altura; y++) {
            int py = y0 + y;
            int dentro_altura = py >= interna_y && py < interna_y + interna_altura;
            for (int x = 0; x < j->largura; x++) {
                if (dentro_altura && x >= interna_x &&
                    x < interna_x + interna_largura)
                    faixa[y * j->largura + x] =
                        j->conteudo[(py - interna_y) * JANELA_CONTEUDO_PASSO +
                                    (x - interna_x)];
                else
                    faixa[y * j->largura + x] = janela_cor(j, x, py, foco);
            }
        }
        fer_buffer_iniciar(&buffer, faixa, j->largura, altura);
        fer_atualizar_area(&buffer, 0, 0, j->largura, altura, j->x, j->y + y0);
    }
}

/* Compoe na tela um retangulo do conteudo do aplicativo (coordenadas
 * relativas a area interna), recortado nos limites da janela. So desenha se
 * a janela estiver no topo e as janelas visiveis; caso contrario o pedido e
 * ignorado, pois o proximo redesenho (foco/retomada) usa o buffer atual. */
static void janela_conteudo_atualizar(int indice, int x, int y,
                                      int largura, int altura)
{
    janela_t *j;
    fer_buffer_t buffer;
    int interna_largura, interna_altura;

    if (indice < 0 || indice >= MAX_JANELAS) return;
    j = &janelas[indice];
    if (!j->ativa || pausado) return;
    if (total_janelas <= 0 || ordem[total_janelas - 1] != indice) return;

    interna_largura = janela_interna_largura(j);
    interna_altura = janela_interna_altura(j);
    if (x < 0) { largura += x; x = 0; }
    if (y < 0) { altura += y; y = 0; }
    if (x + largura > interna_largura) largura = interna_largura - x;
    if (y + altura > interna_altura) altura = interna_altura - y;
    if (largura <= 0 || altura <= 0) return;

    fer_buffer_iniciar(&buffer,
                       j->conteudo + y * JANELA_CONTEUDO_PASSO + x,
                       largura, altura);
    fer_buffer_passo(&buffer, JANELA_CONTEUDO_PASSO);
    fer_atualizar_area(&buffer, 0, 0, largura, altura,
                       j->x + janela_interna_x() + x,
                       j->y + janela_interna_y() + y);
}

static void janela_capturar(janela_t *j)
{
    video_captura_t captura;
    captura.x = (u32)j->x;
    captura.y = (u32)j->y;
    captura.largura = (u32)j->largura;
    captura.altura = (u32)j->altura;
    captura.passo = (u32)j->largura;
    captura.destino = j->fundo;
    chamar(SYS_VIDEO_CAPTURAR, (u32)&captura, 0, 0);
}

static void janela_restaurar(janela_t *j)
{
    fer_buffer_t buffer;
    if (!j->ativa) return;
    fer_buffer_iniciar(&buffer, j->fundo, j->largura, j->altura);
    fer_atualizar_area(&buffer, 0, 0, j->largura, j->altura, j->x, j->y);
}

/* Restaura so uma area da janela (x, y relativos a janela). */
static void janela_restaurar_area(janela_t *j, int x, int y, int largura, int altura)
{
    fer_buffer_t buffer;
    if (largura <= 0 || altura <= 0) return;
    fer_buffer_iniciar(&buffer, j->fundo + y * j->largura + x, largura, altura);
    fer_buffer_passo(&buffer, j->largura);
    fer_atualizar_area(&buffer, 0, 0, largura, altura, j->x + x, j->y + y);
}

/* Captura so uma area da tela para o fundo salvo da janela. */
static void janela_capturar_area(janela_t *j, int x, int y, int largura, int altura)
{
    video_captura_t captura;
    if (largura <= 0 || altura <= 0) return;
    captura.x = (u32)(j->x + x);
    captura.y = (u32)(j->y + y);
    captura.largura = (u32)largura;
    captura.altura = (u32)altura;
    captura.passo = (u32)j->largura;
    captura.destino = j->fundo + y * j->largura + x;
    chamar(SYS_VIDEO_CAPTURAR, (u32)&captura, 0, 0);
}

/* Desloca o fundo salvo dentro do buffer (nova_ref[x] = antiga[x + d]) para a
 * janela mudar de posicao sem apagar/recapturar a parte sobreposta. */
static void janela_deslocar_fundo(janela_t *j, int dx, int dy)
{
    u32 *b = j->fundo;
    int w = j->largura;
    int h = j->altura;
    if (!dx && !dy) return;
    if (dx <= -w || dx >= w || dy <= -h || dy >= h) return;

    if (dy > 0) {
        for (int y = 0; y < h - dy; y++) {
            u32 *destino = b + y * w;
            const u32 *origem = b + (y + dy) * w;
            if (dx > 0) mover_bytes(destino, origem + dx, (u32)(w - dx) * 4);
            else if (dx < 0) mover_bytes(destino - dx, origem, (u32)(w + dx) * 4);
            else mover_bytes(destino, origem, (u32)w * 4);
        }
    } else if (dy < 0) {
        for (int y = h - 1; y >= -dy; y--) {
            u32 *destino = b + y * w;
            const u32 *origem = b + (y + dy) * w;
            if (dx > 0) mover_bytes(destino, origem + dx, (u32)(w - dx) * 4);
            else if (dx < 0) mover_bytes(destino - dx, origem, (u32)(w + dx) * 4);
            else mover_bytes(destino, origem, (u32)w * 4);
        }
    } else {
        for (int y = 0; y < h; y++) {
            u32 *destino = b + y * w;
            if (dx > 0) mover_bytes(destino, destino + dx, (u32)(w - dx) * 4);
            else if (dx < 0) mover_bytes(destino - dx, destino, (u32)(w + dx) * 4);
        }
    }
}

/* Reorganiza o fundo salvo quando a largura/altura da janela muda (as linhas
 * trocam de passo). Roda depois de restaurar o que ficou exposto e antes de
 * capturar as faixas novas. */
static void janela_reestruturar_fundo(janela_t *j, int largura_antiga,
                                      int altura_antiga, int largura_nova,
                                      int altura_nova)
{
    u32 *b = j->fundo;
    int linhas = altura_antiga < altura_nova ? altura_antiga : altura_nova;
    int colunas = largura_antiga < largura_nova ? largura_antiga : largura_nova;
    if (largura_antiga == largura_nova || linhas <= 0) return;

    if (largura_nova > largura_antiga) {
        /* destino a direita da origem: de baixo para cima */
        for (int y = linhas - 1; y >= 0; y--)
            mover_bytes(b + y * largura_nova, b + y * largura_antiga,
                        (u32)colunas * 4);
    } else {
        for (int y = 0; y < linhas; y++)
            mover_bytes(b + y * largura_nova, b + y * largura_antiga,
                        (u32)colunas * 4);
    }
}

/* Esconde as janelas de cima para baixo (o fundo salvo de cada uma cobre as
 * de baixo, entao a ordem do topo para a base e a correta). */
static void janelas_ocultar(void)
{
    for (int k = total_janelas - 1; k >= 0; k--)
        janela_restaurar(&janelas[ordem[k]]);
}

/* Redesenha da base para o topo: cada captura inclui as janelas de baixo. */
static void janelas_mostrar(void)
{
    for (int k = 0; k < total_janelas; k++) {
        janela_t *j = &janelas[ordem[k]];
        janela_capturar(j);
        janela_desenhar(j, k == total_janelas - 1);
    }
}

static void janela_trazer_frente(int indice)
{
    int posicao = -1;
    if (!total_janelas || ordem[total_janelas - 1] == indice) return;
    for (int k = 0; k < total_janelas; k++)
        if (ordem[k] == indice) posicao = k;
    if (posicao < 0) return;
    for (int k = posicao; k < total_janelas - 1; k++)
        ordem[k] = ordem[k + 1];
    ordem[total_janelas - 1] = indice;
}

/* Cria uma janela (geometria + titulo). `fantasma` = 1 nao conta no limite
 * das janelas normais (visualizador de imagens); `sem_foco` = 1 nunca
 * recebe o foco do teclado (teclado virtual). Retorno: indice ou -1. */
static int janela_criar(int x, int y, int largura, int altura, const char *titulo,
                        int fantasma, int sem_foco)
{
    int indice = -1;
    int normais = 0;
    int fantasmas = 0;
    janela_t *j;

    if (!tela_ok) return -1;
    for (int i = 0; i < MAX_JANELAS; i++) {
        if (!janelas[i].ativa) {
            if (indice < 0) indice = i;
            continue;
        }
        if (janelas[i].fantasma) fantasmas++;
        else normais++;
    }
    if (fantasma ? fantasmas >= JANELA_FANTASMA : normais >= JANELA_MAXIMO)
        return -1;
    if (indice < 0) return -1;

    if (largura < JANELA_MIN_LARGURA) largura = JANELA_MIN_LARGURA;
    if (altura < JANELA_MIN_ALTURA) altura = JANELA_MIN_ALTURA;
    if (largura > JANELA_MAX_LARGURA) largura = JANELA_MAX_LARGURA;
    if (altura > JANELA_MAX_ALTURA) altura = JANELA_MAX_ALTURA;
    if (largura > (int)modo.largura) largura = (int)modo.largura;
    if (altura > (int)modo.altura) altura = (int)modo.altura;

    j = &janelas[indice];
    j->fundo = (u32 *)chamar(SYS_ALOCAR,
                             (u32)(JANELA_MAX_LARGURA * JANELA_MAX_ALTURA *
                                   sizeof(u32)),
                             0, 0);
    if (!j->fundo) return -1;
    j->ativa = 1;
    j->fantasma = fantasma;
    j->sem_foco = sem_foco;
    j->largura = largura;
    j->altura = altura;
    j->x = limitar(x, 0, (int)modo.largura - largura);
    j->y = limitar(y, 0, (int)modo.altura - altura);
    {
        int i = 0;
        if (titulo) {
            for (; titulo[i] && i < GRAF_TITULO_MAX - 1; i++) j->titulo[i] = titulo[i];
        }
        j->titulo[i] = 0;
    }
    /* area interna comeca toda no branco do corpo; o aplicativo pinta por
     * cima. O buffer inteiro e preenchido para que aumentar a janela depois
     * exponha area limpa (o passo e fixo). */
    for (int i = 0; i < JANELA_MAX_LARGURA * JANELA_MAX_ALTURA; i++)
        j->conteudo[i] = COR_CORPO;
    ordem[total_janelas++] = indice;
    grafico_janelas_ativas = total_janelas;
    grafico_cursor_visivel = total_janelas > 0;
    if (!sem_foco)
        grafico_foco_shell = 0;              /* janela nova recebe o foco */
    janelas_superficies[indice].pixels = j->conteudo;
    janelas_superficies[indice].passo = JANELA_CONTEUDO_PASSO;
    janelas_superficies[indice].largura = janela_interna_largura(j);
    janelas_superficies[indice].altura = janela_interna_altura(j);
    janelas_superficies[indice].ativa = 1;   /* por ultimo: estado consistente */
    return indice;
}

/* Janela que recebe o teclado: a do topo que aceita foco (o teclado virtual
 * nunca aceita). -1 = nenhuma (teclado vai para o shell). */
static int janela_foco_teclado(void)
{
    for (int k = total_janelas - 1; k >= 0; k--) {
        janela_t *j = &janelas[ordem[k]];
        if (j->ativa && !j->sem_foco) return ordem[k];
    }
    return -1;
}

static void janela_encerrar(int indice)
{
    int posicao = -1;
    if (indice < 0 || indice >= MAX_JANELAS) return;
    if (arrastando == indice) arrastando = -1;
    janelas[indice].ativa = 0;
    if (janelas[indice].fundo) {
        chamar(SYS_LIBERAR, (u32)janelas[indice].fundo, 0, 0);
        janelas[indice].fundo = 0;
    }
    janelas_superficies[indice].ativa = 0;   /* aplicativo perde a superficie */
    for (int k = 0; k < total_janelas; k++)
        if (ordem[k] == indice) posicao = k;
    if (posicao >= 0) {
        for (int k = posicao; k < total_janelas - 1; k++)
            ordem[k] = ordem[k + 1];
        total_janelas--;
    }
    grafico_janelas_ativas = total_janelas;
    grafico_cursor_visivel = total_janelas > 0;
    /* sem janela que aceite teclado (sobrou so o teclado virtual): shell */
    if (janela_foco_teclado() < 0) grafico_foco_shell = 1;
}

/* Devolve o indice da janela (slot) no ponto, do topo para a base. */
static int janela_no_ponto(int x, int y)
{
    for (int k = total_janelas - 1; k >= 0; k--) {
        janela_t *j = &janelas[ordem[k]];
        if (j->ativa && x >= j->x && y >= j->y &&
            x < j->x + j->largura && y < j->y + j->altura)
            return ordem[k];
    }
    return -1;
}

/* Diz se o retangulo encosta em alguma outra janela. O fundo salvo de uma
 * janela sobreposta guarda os pixels da janela de baixo; deslocar esse fundo
 * junto com a janela de cima deixaria riscos/linhas fantasma. */
static void janela_mover(int indice, int x, int y)
{
    janela_t *j = &janelas[indice];
    int novo_x = limitar(x - desloc_x, 0, (int)modo.largura - j->largura);
    int novo_y = limitar(y - desloc_y, 0, (int)modo.altura - j->altura);
    int dx = novo_x - j->x;
    int dy = novo_y - j->y;
    int w = j->largura;
    int h = j->altura;

    if (!dx && !dy) return;

    /* salto maior que a janela (eventos do mouse perdidos): restaura/captura
     * o retangulo inteiro. Tambem quando a janela nao esta no topo, pois
     * desenhar por cima de outra exigiria recorte por z-order.
     * No topo, mesmo encostando em outra janela, o caminho incremental vale:
     * o fundo salvo e indexado pela posicao da tela e as janelas de baixo nao
     * mudam durante o arrasto (restaurar tudo a cada pacote piscava a tela). */
    int no_topo = total_janelas > 0 && ordem[total_janelas - 1] == indice;
    if (absoluto(dx) >= w || absoluto(dy) >= h || !no_topo) {
        janela_restaurar(j);
        j->x = novo_x;
        j->y = novo_y;
        janela_capturar(j);
        janela_desenhar(j, 1);
        return;
    }

    /* 1. restaura so as faixas do retangulo antigo que o novo nao cobre */
    if (dx > 0) janela_restaurar_area(j, 0, 0, dx, h);
    else if (dx < 0) janela_restaurar_area(j, w + dx, 0, -dx, h);
    if (dy > 0) janela_restaurar_area(j, 0, 0, w, dy);
    else if (dy < 0) janela_restaurar_area(j, 0, h + dy, w, -dy);

    /* 2. desloca o fundo salvo para o novo referencial */
    janela_deslocar_fundo(j, dx, dy);

    /* 3. captura so as faixas novas (a parte sobreposta continua valida) */
    j->x = novo_x;
    j->y = novo_y;
    if (dx > 0) janela_capturar_area(j, w - dx, 0, dx, h);
    else if (dx < 0) janela_capturar_area(j, 0, 0, -dx, h);
    if (dy > 0) janela_capturar_area(j, 0, h - dy, w, dy);
    else if (dy < 0) janela_capturar_area(j, 0, 0, w, -dy);

    /* 4. redesenha: a area sobreposta tem os mesmos pixels, sem piscar */
    janela_desenhar(j, 1);
}

static void janela_redimensionar(int indice, int x, int y)
{
    janela_t *j = &janelas[indice];
    int nova_largura = limitar(x - j->x + 1, JANELA_MIN_LARGURA,
                               JANELA_MAX_LARGURA < (int)modo.largura - j->x
                                   ? JANELA_MAX_LARGURA : (int)modo.largura - j->x);
    int nova_altura = limitar(y - j->y + 1, JANELA_MIN_ALTURA,
                              JANELA_MAX_ALTURA < (int)modo.altura - j->y
                                  ? JANELA_MAX_ALTURA : (int)modo.altura - j->y);
    int antiga_largura = j->largura;
    int antiga_altura = j->altura;

    if (nova_largura == antiga_largura && nova_altura == antiga_altura) return;

    /* 1. restaura o que o novo retangulo nao cobre (o canto superior
     * esquerdo nunca muda de lugar) */
    if (nova_largura < antiga_largura)
        janela_restaurar_area(j, nova_largura, 0,
                              antiga_largura - nova_largura, antiga_altura);
    if (nova_altura < antiga_altura)
        janela_restaurar_area(j, 0, nova_altura,
                              nova_largura < antiga_largura ? nova_largura : antiga_largura,
                              antiga_altura - nova_altura);

    /* 2. reorganiza o fundo salvo para as novas dimensoes */
    janela_reestruturar_fundo(j, antiga_largura, antiga_altura,
                              nova_largura, nova_altura);
    j->largura = nova_largura;
    j->altura = nova_altura;
    janelas_superficies[indice].largura = janela_interna_largura(j);
    janelas_superficies[indice].altura = janela_interna_altura(j);

    /* 3. captura as faixas novas */
    if (nova_largura > antiga_largura)
        janela_capturar_area(j, antiga_largura, 0,
                             nova_largura - antiga_largura, antiga_altura);
    if (nova_altura > antiga_altura)
        janela_capturar_area(j, 0, antiga_altura,
                             nova_largura, nova_altura - antiga_altura);

    /* 4. redesenha sem apagar a janela inteira antes */
    janela_desenhar(j, 1);
}

/* ---------------------------------------------------------------------------
 * Eventos de mouse
 * ------------------------------------------------------------------------- */

/* Entrega um evento ao aplicativo dono da janela (fila compartilhada).
 * Se a fila estiver cheia o evento e descartado: o proximo movimento ou
 * redesenho corrige o estado da interface. */
static void evento_enviar(int indice, u32 tipo, int x, int y,
                          int codigo, int caractere, u32 modificadores,
                          u32 ticks)
{
    u32 fim = grafico_eventos_fim;
    volatile grafico_evento_t *evento;
    if (fim - grafico_eventos_inicio >= GRAF_EVENTOS_MAXIMO) return;
    evento = &grafico_eventos[fim % GRAF_EVENTOS_MAXIMO];
    evento->janela = indice;
    evento->tipo = tipo;
    evento->x = x;
    evento->y = y;
    evento->codigo = codigo;
    evento->caractere = caractere;
    evento->modificadores = modificadores;
    evento->ticks = ticks;
    grafico_eventos_fim = fim + 1;
}

static void tratar_mouse(const evento_t *evento)
{
    if (evento->tipo == EVENTO_MOUSE_RODA) {
        /* roda: vai para a janela sob o cursor */
        if (total_janelas > 0) {
            int indice = janela_no_ponto(evento->x, evento->y);
            if (indice >= 0) {
                janela_t *j = &janelas[indice];
                int rel_x = evento->x - (j->x + janela_interna_x());
                int rel_y = evento->y - (j->y + janela_interna_y());
                if (rel_x >= 0 && rel_y >= 0 &&
                    rel_x < janela_interna_largura(j) &&
                    rel_y < janela_interna_altura(j))
                    evento_enviar(indice, GRAF_EVENTO_RODA, rel_x, rel_y,
                                  evento->dy, 0, 0, evento->ticks);
            }
        }
        return;
    }
    if (evento->tipo == EVENTO_MOUSE_MOVER) {
        if (arrastando >= 0 && (evento->botoes & EVENTO_BOTAO_ESQ)) {
            if (arrastar_mover) janela_mover(arrastando, evento->x, evento->y);
            else janela_redimensionar(arrastando, evento->x, evento->y);
        } else if (arrastando < 0 && total_janelas > 0) {
            /* movimento sobre a area interna da janela do topo: o app usa
             * para destacar o item sob o cursor */
            int indice = ordem[total_janelas - 1];
            janela_t *j = &janelas[indice];
            int rel_x = evento->x - (j->x + janela_interna_x());
            int rel_y = evento->y - (j->y + janela_interna_y());
            if (rel_x >= 0 && rel_y >= 0 &&
                rel_x < janela_interna_largura(j) &&
                rel_y < janela_interna_altura(j))
                evento_enviar(indice, GRAF_EVENTO_MOVER, rel_x, rel_y,
                              0, 0, 0, evento->ticks);
        }
        return;
    }

    /* EVENTO_MOUSE_BOTAO: so o botao esquerdo interessa */
    if (!(evento->codigo & EVENTO_BOTAO_ESQ)) return;
    if (!(evento->botoes & EVENTO_BOTAO_ESQ)) {
        /* soltou: entrega ao app que recebeu o pressionar */
        if (botao_janela >= 0) {
            janela_t *j = &janelas[botao_janela];
            if (j->ativa)
                evento_enviar(botao_janela, GRAF_EVENTO_BOTAO_CIMA,
                              evento->x - (j->x + janela_interna_x()),
                              evento->y - (j->y + janela_interna_y()),
                              0, 0, 0, evento->ticks);
            botao_janela = -1;
        }
        arrastando = -1;
        return;
    }

    {
        int indice = janela_no_ponto(evento->x, evento->y);
        if (indice >= 0) {
            janela_t *j = &janelas[indice];
            int ja_no_topo = (ordem[total_janelas - 1] == indice);
            if (!j->sem_foco)
                grafico_foco_shell = 0;     /* clique na janela: foco nela */
            if (!ja_no_topo) {
                janelas_ocultar();
                janela_trazer_frente(indice);
                janelas_mostrar();
            }
            if (dentro_retangulo(evento->x, evento->y,
                                 j->x + botao_fechar_x(j),
                                 j->y + botao_fechar_y(),
                                 JANELA_BOTAO, JANELA_BOTAO)) {
                janelas_ocultar();
                janela_encerrar(indice);
                janelas_mostrar();
            } else if (evento->y < j->y + JANELA_BORDA + JANELA_BARRA) {
                arrastando = indice;
                arrastar_mover = 1;
                desloc_x = evento->x - j->x;
                desloc_y = evento->y - j->y;
            } else if (evento->x >= j->x + j->largura - JANELA_BORDA - JANELA_PEGADA &&
                       evento->y >= j->y + j->altura - JANELA_BORDA - JANELA_PEGADA) {
                arrastando = indice;
                arrastar_mover = 0;
            } else {
                /* clique na area interna: vai para o aplicativo */
                int rel_x = evento->x - (j->x + janela_interna_x());
                int rel_y = evento->y - (j->y + janela_interna_y());
                if (rel_x >= 0 && rel_y >= 0 &&
                    rel_x < janela_interna_largura(j) &&
                    rel_y < janela_interna_altura(j)) {
                    botao_janela = indice;
                    evento_enviar(indice, GRAF_EVENTO_BOTAO_BAIXO, rel_x, rel_y,
                                  0, 0, 0, evento->ticks);
                }
            }
            return;
        }
        /* clique no fundo (area preta do console): o foco volta ao shell;
         * a janela continua na tela, mas o teclado deixa de ir para ela */
        grafico_foco_shell = 1;
    }
}

static void tratar_eventos(void)
{
    evento_t eventos[64];
    evento_t pendente;
    int tem_pendente = 0;
    int cursor_oculto = 0;
    int total;

    /* Drena a fila antes de redesenhar: se o mouse gerou muitos eventos, a
     * janela vai direto para a posicao mais recente em vez de percorrer as
     * posicoes antigas uma a uma (o que a deixava para tras do cursor). */
    for (;;) {
        total = evento_ler_varios(eventos, 64);
        if (total <= 0) break;

        for (int i = 0; i < total; i++) {
            evento_t *evento = &eventos[i];
            /* teclado: entrega a tecla ao app da janela do topo (setas,
             * Enter, Esc...). O shell esta dentro do app enquanto ele roda. */
            if (evento->tipo == EVENTO_TECLA_BAIXO) {
                int alvo = janela_foco_teclado();
                /* so entrega a janela quando ela tem o foco do teclado */
                if (!pausado && alvo >= 0 && !grafico_foco_shell)
                    evento_enviar(alvo, GRAF_EVENTO_TECLA,
                                  0, 0, (int)evento->codigo,
                                  evento->caractere, evento->modificadores,
                                  evento->ticks);
                continue;
            }
            if (evento->tipo != EVENTO_MOUSE_MOVER &&
                evento->tipo != EVENTO_MOUSE_BOTAO &&
                evento->tipo != EVENTO_MOUSE_RODA)
                continue;

            mouse_x = evento->x;
            mouse_y = evento->y;
            if (pausado) continue;

            /* esconde o cursor uma unica vez para o lote inteiro */
            if (!cursor_oculto) {
                cursor_esconder();
                cursor_oculto = 1;
            }

            if (evento->tipo == EVENTO_MOUSE_MOVER) {
                /* guarda so o movimento mais recente; ele e aplicado quando
                 * o lote de movimentos termina ou antes de um botao */
                if (arrastando >= 0 && (evento->botoes & EVENTO_BOTAO_ESQ)) {
                    pendente = *evento;
                    tem_pendente = 1;
                } else if (arrastando < 0) {
                    tratar_mouse(evento);   /* hover: app destaca o item */
                }
                continue;
            }

            /* evento de botao: aplica o ultimo movimento antes dele */
            if (tem_pendente) {
                tratar_mouse(&pendente);
                tem_pendente = 0;
            }
            tratar_mouse(evento);
        }

        if (total < 64) break;
    }

    if (tem_pendente) tratar_mouse(&pendente);
    if (cursor_oculto) cursor_redesenhar();
}

/* ---------------------------------------------------------------------------
 * Console x janelas: esconde antes de escrever, mostra depois
 * ------------------------------------------------------------------------- */

static void janelas_pausar(void)
{
    if (pausado) return;
    pausado = 1;
    cursor_esconder();
    janelas_ocultar();
}

static void janelas_retomar(void)
{
    if (!pausado) return;
    pausado = 0;
    janelas_mostrar();
    cursor_redesenhar();
}

/* ---------------------------------------------------------------------------
 * Loop principal
 * ------------------------------------------------------------------------- */

static u32 ler_u32(const u8 *dados)
{
    return (u32)dados[0] | ((u32)dados[1] << 8) |
           ((u32)dados[2] << 16) | ((u32)dados[3] << 24);
}

/* Entrada do processo servidor (tabela .inicio da imagem). */
void servidor_iniciar(void)
{
    mensagem_ipc_t mensagem;
    int fila;

    tela_ok = fer_iniciar(&modo);
    mouse_x = tela_ok ? (int)modo.largura / 2 : 512;
    mouse_y = tela_ok ? (int)modo.altura / 2 : 384;
    fila = chamar(SYS_IPC_CRIAR, (u32)"grafico", 0, 0);
    cursor_redesenhar();

    for (;;) {
        int tipo;
        while (fila >= 0 &&
               (tipo = chamar(SYS_IPC_RECEBER, (u32)fila,
                              (u32)&mensagem, sizeof(mensagem))) >= 0) {
            if (tipo == GRAF_SUPERFICIE) {
                superficie_pedido_t pedido;
                for (u32 i = 0; i < sizeof(pedido); i++)
                    ((u8 *)&pedido)[i] = mensagem.dados[i];
                superficie_adicionar(&pedido);
            } else if (tipo == GRAF_LIMPAR) {
                superficies_limpar();
            } else if (tipo == GRAF_JANELA_ABRIR ||
                       tipo == GRAF_JANELA_ABRIR_FANTASMA ||
                       tipo == GRAF_JANELA_ABRIR_TECLADO) {
                int x = 80 + total_janelas * 40;
                int y = 60 + total_janelas * 40;
                int largura = JANELA_PADRAO_LARGURA;
                int altura = JANELA_PADRAO_ALTURA;
                char titulo[GRAF_TITULO_MAX];
                int tam_titulo = 0;
                /* geometria opcional: {x, y, largura, altura} na mensagem,
                 * seguida do titulo (texto sem terminador) */
                if (mensagem.tamanho >= 4 * sizeof(int)) {
                    int pedido[4];
                    for (u32 i = 0; i < sizeof(pedido); i++)
                        ((u8 *)pedido)[i] = mensagem.dados[i];
                    x = pedido[0];
                    y = pedido[1];
                    largura = pedido[2];
                    altura = pedido[3];
                }
                if (mensagem.tamanho > 4 * sizeof(int)) {
                    tam_titulo = (int)(mensagem.tamanho - 4 * sizeof(int));
                    if (tam_titulo > GRAF_TITULO_MAX - 1)
                        tam_titulo = GRAF_TITULO_MAX - 1;
                    for (int i = 0; i < tam_titulo; i++)
                        titulo[i] = (char)mensagem.dados[4 * sizeof(int) + i];
                }
                titulo[tam_titulo] = 0;
                cursor_esconder();
                janelas_ocultar();
                grafico_ultima_janela = janela_criar(x, y, largura, altura,
                                                    titulo,
                                                    tipo == GRAF_JANELA_ABRIR_FANTASMA ||
                                                    tipo == GRAF_JANELA_ABRIR_TECLADO,
                                                    tipo == GRAF_JANELA_ABRIR_TECLADO);
                janelas_mostrar();
                cursor_redesenhar();
                grafico_janelas_criadas++;
            } else if (tipo == GRAF_JANELA_FECHAR) {
                int indice = (int)ler_u32(mensagem.dados);
                cursor_esconder();
                janelas_ocultar();
                janela_encerrar(indice);
                janelas_mostrar();
                cursor_redesenhar();
            } else if (tipo == GRAF_CONTEUDO_ATUALIZAR) {
                int pedido[5];
                if (mensagem.tamanho >= sizeof(pedido)) {
                    for (u32 i = 0; i < sizeof(pedido); i++)
                        ((u8 *)pedido)[i] = mensagem.dados[i];
                    cursor_esconder();
                    janela_conteudo_atualizar(pedido[0], pedido[1], pedido[2],
                                              pedido[3], pedido[4]);
                    cursor_redesenhar();
                }
            } else if (tipo == GRAF_PAUSAR) {
                janelas_pausar();
                grafico_atendido = ler_u32(mensagem.dados);
            } else if (tipo == GRAF_RETOMAR) {
                janelas_retomar();
                grafico_atendido = ler_u32(mensagem.dados);
            }
        }
        tratar_eventos();
        chamar(SYS_CEDER, 0, 0, 0);
    }
}
