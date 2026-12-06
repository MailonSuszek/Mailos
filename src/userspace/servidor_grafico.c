/* Mailos Beta v0.1 - servidor grafico (processo de usuario, ring 3)
 *
 * Recebe superficies por IPC (fila "grafico") e compoe a tela: cada
 * superficie salva o fundo antes de desenhar e o restaura ao mover/sair,
 * entao o texto do console por baixo continua intacto.
 *
 * O cursor do mouse e a superficie 0: uma bolinha branca que segue os
 * eventos de mouse (libeventos/SYS_LER_EVENTO). O comando "mouse" do shell
 * manda a mensagem que mostra/esconde a bolinha.
 *
 * Roda como processo separado do shell (mesma imagem shell.usr, pilha
 * propria) e cede a CPU quando nao tem trabalho (escalonamento cooperativo).
 */
#include "fer.fer"
#include "eventos.evt"

typedef unsigned int u32;
typedef unsigned char u8;

/* numeros de chamada de sistema (espelham src/include/syscall.h) */
#define SYS_CEDER              3
#define SYS_IPC_CRIAR          22
#define SYS_IPC_RECEBER        24
#define SYS_IPC_ENVIAR_MENSAGEM 41
#define SYS_VIDEO_CAPTURAR     40

/* protocolo com os clientes (espelhado em src/userspace/shell.c) */
#define GRAF_CURSOR_MOSTRAR  1
#define GRAF_CURSOR_ESCONDER 2
#define GRAF_SUPERFICIE      3
#define GRAF_LIMPAR          4

/* espelho de mensagem_ipc_t (src/include/ipc.h): layout identico */
typedef struct {
    u32 remetente;
    u32 tipo;
    u32 tamanho;
    u8 dados[64];
} mensagem_ipc_t;

/* espelho de video_captura_t (src/include/video.h): layout identico */
typedef struct {
    u32 x, y, largura, altura, passo;
    u32 *destino;
} video_captura_t;

/* dados da mensagem GRAF_SUPERFICIE */
typedef struct {
    int x, y, largura, altura;
    u32 cor;
} superficie_pedido_t;

#define MAX_SUPERFICIES 4
#define SUPERFICIE_MAX  20
#define CURSOR_TAM      12

typedef struct {
    int ativa;
    int x, y;
    int largura, altura;
    int redonda;
    u32 cor;
    u32 fundo[SUPERFICIE_MAX * SUPERFICIE_MAX];
    u32 desenho[SUPERFICIE_MAX * SUPERFICIE_MAX];
} superficie_t;

static superficie_t superficies[MAX_SUPERFICIES];  /* 0 = cursor do mouse */
static fer_modo_t modo;
static int tela_ok;
static int mouse_x, mouse_y;

static int chamar(u32 numero, u32 a1, u32 a2, u32 a3)
{
    int ret;
    __asm__ volatile("int $0x80"
                     : "=a"(ret)
                     : "a"(numero), "b"(a1), "c"(a2), "d"(a3)
                     : "memory");
    return ret;
}

static int limitar(int valor, int minimo, int maximo)
{
    if (maximo < minimo) maximo = minimo;
    if (valor < minimo) return minimo;
    if (valor > maximo) return maximo;
    return valor;
}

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
    if (s->redonda) {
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
    } else {
        for (i = 0; i < total; i++) s->desenho[i] = s->cor;
    }

    fer_buffer_iniciar(&buffer, s->desenho, s->largura, s->altura);
    fer_atualizar_area(&buffer, 0, 0, s->largura, s->altura, s->x, s->y);
    s->ativa = 1;
}

static void cursor_posicionar(int x, int y)
{
    superficie_t *s = &superficies[0];
    int novo_x, novo_y;

    mouse_x = x;
    mouse_y = y;
    if (!s->ativa || !tela_ok) return;
    novo_x = limitar(x - s->largura / 2, 0, (int)modo.largura - s->largura);
    novo_y = limitar(y - s->altura / 2, 0, (int)modo.altura - s->altura);
    if (novo_x == s->x && novo_y == s->y) return;
    superficie_restaurar(s);
    s->x = novo_x;
    s->y = novo_y;
    superficie_compor(s);
}

static void cursor_mostrar(void)
{
    superficie_t *s = &superficies[0];
    if (!tela_ok) return;
    if (s->ativa) superficie_restaurar(s);
    s->redonda = 1;
    s->largura = CURSOR_TAM;
    s->altura = CURSOR_TAM;
    s->cor = FER_RGB(255, 255, 255);
    s->x = limitar(mouse_x - CURSOR_TAM / 2, 0, (int)modo.largura - CURSOR_TAM);
    s->y = limitar(mouse_y - CURSOR_TAM / 2, 0, (int)modo.altura - CURSOR_TAM);
    superficie_compor(s);
}

static void cursor_esconder(void)
{
    superficie_restaurar(&superficies[0]);
}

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
        s->redonda = 0;
        s->cor = pedido->cor;
        superficie_compor(s);
        return;
    }
}

static void superficies_limpar(void)
{
    for (int i = 1; i < MAX_SUPERFICIES; i++) superficie_restaurar(&superficies[i]);
}

static void tratar_eventos(void)
{
    evento_t eventos[8];
    int total = evento_ler_varios(eventos, 8);
    for (int i = 0; i < total; i++) {
        evento_t *evento = &eventos[i];
        if (evento->tipo == EVENTO_MOUSE_MOVER)
            cursor_posicionar(evento->x, evento->y);
        else if (evento->tipo == EVENTO_MOUSE_BOTAO)
            cursor_posicionar(evento->x, evento->y);
    }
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

    for (;;) {
        int tipo;
        while (fila >= 0 &&
               (tipo = chamar(SYS_IPC_RECEBER, (u32)fila,
                              (u32)&mensagem.dados, sizeof(mensagem.dados))) >= 0) {
            if (tipo == GRAF_CURSOR_MOSTRAR) {
                cursor_mostrar();
            } else if (tipo == GRAF_CURSOR_ESCONDER) {
                cursor_esconder();
            } else if (tipo == GRAF_SUPERFICIE) {
                superficie_adicionar((const superficie_pedido_t *)mensagem.dados);
            } else if (tipo == GRAF_LIMPAR) {
                superficies_limpar();
            }
        }
        tratar_eventos();
        chamar(SYS_CEDER, 0, 0, 0);
    }
}
