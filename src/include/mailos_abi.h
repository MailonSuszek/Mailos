/* Mailos Beta v0.1 - contrato binario entre o nucleo e o espaco de usuario
 *
 * Este cabecalho e a UNICA fonte das constantes e estruturas que atravessam
 * a fronteira ring 3 -> ring 0. Ele nao inclui nada do nucleo e pode ser
 * compilado tanto no kernel quanto nos programas/bibliotecas de usuario.
 *
 * Regras:
 *   - nunca mude a ordem/tamanho de um campo existente;
 *   - ao mudar qualquer layout ou numero de chamada, aumente
 *     MAILOS_ABI_VERSAO (a imagem de usuario leva a versao no inicio e o
 *     nucleo recusa uma imagem incompativel);
 *   - os tipos usam "unsigned int"/"int" de 32 bits do alvo i386, sem
 *     depender de tipos internos do kernel.
 */
#ifndef MAILOS_ABI_H
#define MAILOS_ABI_H

#define MAILOS_ABI_VERSAO 3

/* Cabecalho no comeco de usr/shell.usr (secao .inicio). O nucleo valida a
 * magia e a versao antes de criar os processos de usuario. */
#define MAILOS_IMAGEM_MAGIA 0x5253554Du /* "MUSR" em little-endian */

typedef struct {
    unsigned int magia;             /* MAILOS_IMAGEM_MAGIA */
    unsigned int versao;            /* MAILOS_ABI_VERSAO */
    unsigned int entrada_shell;
    unsigned int entrada_servidor;
} cabecalho_imagem_usuario_t;

/* ------------------------------------------------------------------------- */
/* Chamadas de sistema (int 0x80): eax = numero, ebx/ecx/edx = argumentos    */
/* ------------------------------------------------------------------------- */
enum {
    SYS_SAIR = 0,
    SYS_ESCREVER = 1,
    SYS_LER = 2,
    SYS_CEDER = 3,
    SYS_OBTER_PID = 4,
    SYS_DORMIR = 5,
    SYS_ABRIR = 6,
    SYS_FECHAR = 7,
    SYS_LER_ARQUIVO = 8,
    SYS_ESCREVER_ARQUIVO = 9,
    SYS_OBTER_TEMPO = 10,
    SYS_MEMORIA = 11,
    SYS_TAREFA_ATUAL = 12,
    SYS_LER_TECLA = 13,
    SYS_ALOCAR = 14,
    SYS_LIBERAR = 15,
    SYS_CRIAR_ARQUIVO = 16,
    SYS_REMOVER_ARQUIVO = 17,
    SYS_DESLIGAR = 18,
    SYS_REINICIAR = 19,
    SYS_ESTAT = 20,
    SYS_MUDAR_DIRETORIO = 21,
    SYS_IPC_CRIAR = 22,
    SYS_IPC_ENVIAR = 23,
    SYS_IPC_RECEBER = 24,
    SYS_HORA_TEXTO = 25,
    SYS_LIMPAR = 26,
    SYS_LISTAR_DISCOS = 27,
    SYS_FORMATAR_DISCO = 28,
    SYS_INSTALAR_SISTEMA = 29,
    SYS_DISCO_ULTRA_MONTADO = 30,
    SYS_REDE_INFO = 31,
    SYS_LISTAR_ATUALIZACOES = 32,
    SYS_APLICAR_ATUALIZACAO = 33,
    SYS_SOBRE = 34,
    SYS_GITHUB_BAIXAR_ATUALIZACAO = 35,
    SYS_GITHUB_LISTAR_ATUALIZACOES = 36,
    SYS_VIDEO_INFO = 37,
    SYS_VIDEO_ATUALIZAR = 38,
    SYS_LER_EVENTO = 39,
    SYS_VIDEO_CAPTURAR = 40,
    SYS_IPC_ENVIAR_MENSAGEM = 41,
    SYS_LISTAR_DIRETORIO = 42,
    SYS_SINCRONIZAR = 43,
    SYS_MOVER_ARQUIVO = 44,
    SYS_RENOMEAR_ARQUIVO = 45,
    SYS_LISTAR_APPS = 46,
    SYS_INSTALAR_APP = 47,
    SYS_REMOVER_APP = 48,
    SYS_GITHUB_LISTAR_APPS = 49,
    SYS_GITHUB_BAIXAR_APP = 50,
    SYS_OPERACAO_INICIAR = 51,
    SYS_OPERACAO_ESTADO = 52,
    SYS_OPERACAO_LISTA = 53,
    SYS_LISTAR_TAREFAS = 54,
    SYS_MEMORIA_INFO = 55,
    SYS_ENERGIA_PENDENTE = 56,
    SYS_ENERGIA_EXECUTAR = 57,
    SYS_TECLA_INJETAR = 58,
    SYS_YIELD = SYS_CEDER
};

/* Acoes de energia (SYS_DESLIGAR/SYS_REINICIAR e SYS_ENERGIA_*). O pedido
 * fica pendente; o shell mostra a mensagem no console (atras das janelas) e
 * chama SYS_ENERGIA_EXECUTAR para desligar/reiniciar de verdade. */
#define MAILOS_ENERGIA_DESLIGAR  1
#define MAILOS_ENERGIA_REINICIAR 2

/* Flags de abertura de arquivo (SYS_ABRIR) - mesmos valores do VFS do nucleo */
#define MAILOS_ABRIR_LER      0x01
#define MAILOS_ABRIR_ESCREVER 0x02
#define MAILOS_ABRIR_CRIAR    0x04
#define MAILOS_ABRIR_TRUNCAR  0x08
#define MAILOS_ABRIR_ANEXAR   0x10

/* ------------------------------------------------------------------------- */
/* Limites compartilhados                                                    */
/* ------------------------------------------------------------------------- */
#define MAILOS_MAX_DISCOS      8
#define ATUALIZACOES_MAXIMO    16
#define IPC_TAMANHO_DADOS      64

/* ------------------------------------------------------------------------- */
/* Discos (SYS_LISTAR_DISCOS)                                               */
/* ------------------------------------------------------------------------- */
typedef struct {
    char nome[16];
    char modelo[48];
    unsigned int setores;
    unsigned int tamanho_setor;
    int presente;
    int somente_leitura;
    int ultra;       /* 1 se o disco ja tem um UltraFS valido */
    int montado;     /* 1 se e o disco Ultra montado */
    int instalado;   /* 1 se o disco inicia o sistema */
} info_disco_t;

/* ------------------------------------------------------------------------- */
/* Rede (SYS_REDE_INFO)                                                     */
/* ------------------------------------------------------------------------- */
typedef struct {
    int presente;
    unsigned char mac[6];
    unsigned int ip;
    unsigned int mascara;
    unsigned int gateway;
    unsigned int rx_pacotes;
    unsigned int tx_pacotes;
    unsigned int rx_bytes;
    unsigned int tx_bytes;
    unsigned int falhas_tx;
    unsigned int arp;
    unsigned int icmp;
    unsigned int udp;
    unsigned int tcp;
    unsigned int dns;
} info_rede_t;

/* ------------------------------------------------------------------------- */
/* Atualizacoes (SYS_LISTAR_ATUALIZACOES / GITHUB_LISTAR_ATUALIZACOES)      */
/* ------------------------------------------------------------------------- */
typedef struct {
    char nome[64];
    unsigned int tamanho;
} pacote_atualizacao_t;

/* ------------------------------------------------------------------------- */
/* Sistema (SYS_SOBRE)                                                      */
/* ------------------------------------------------------------------------- */
typedef struct {
    char versao[16];             /* ex.: "0.1" */
    char construcao[16];         /* construcao do sistema (versao.h) */
    char ultima_atualizacao[64]; /* pacote aplicado; vazio = nunca atualizado */
    unsigned int origem;         /* 1=ISO, 2=disco */
} info_sistema_t;

/* ------------------------------------------------------------------------- */
/* IPC (SYS_IPC_*)                                                          */
/* ------------------------------------------------------------------------- */
typedef struct {
    unsigned int remetente;
    unsigned int tipo;
    unsigned int tamanho;
    unsigned char dados[IPC_TAMANHO_DADOS];
} mensagem_ipc_t;

/* ------------------------------------------------------------------------- */
/* Video (SYS_VIDEO_INFO / SYS_VIDEO_ATUALIZAR / SYS_VIDEO_CAPTURAR)        */
/* ------------------------------------------------------------------------- */
typedef struct {
    unsigned int largura;
    unsigned int altura;
    unsigned int pitch;
    unsigned int bpp;
    int ativo;
} info_video_modo_t;

typedef struct {
    const unsigned int *pixels;
    unsigned int x, y;
    unsigned int largura, altura;
    unsigned int passo;
} video_quadro_t;

typedef struct {
    unsigned int x, y;
    unsigned int largura, altura;
    unsigned int passo;
    unsigned int *destino;
} video_captura_t;

/* ------------------------------------------------------------------------- */
/* Eventos de entrada (SYS_LER_EVENTO)                                      */
/* ------------------------------------------------------------------------- */
#define EVENTO_TECLA_BAIXO  1
#define EVENTO_TECLA_CIMA   2
#define EVENTO_MOUSE_MOVER  3
#define EVENTO_MOUSE_BOTAO  4
#define EVENTO_MOUSE_RODA   5   /* dy: notches da roda (positivo = para baixo) */

#define EVENTO_MOD_SHIFT  (1u << 0)
#define EVENTO_MOD_CTRL   (1u << 1)
#define EVENTO_MOD_ALT    (1u << 2)
#define EVENTO_MOD_CAPS   (1u << 3)

#define EVENTO_BOTAO_ESQ  (1u << 0)
#define EVENTO_BOTAO_DIR  (1u << 1)
#define EVENTO_BOTAO_MEIO (1u << 2)

#define EVENTO_CODIGO_ACIMA  0x148
#define EVENTO_CODIGO_ABAIXO 0x150
#define EVENTO_CODIGO_ESQ    0x14B
#define EVENTO_CODIGO_DIR    0x14D
#define EVENTO_CODIGO_HOME   0x147
#define EVENTO_CODIGO_FIM    0x14F
#define EVENTO_CODIGO_DEL    0x153

typedef struct {
    unsigned int tipo;
    unsigned int codigo;
    int caractere;
    int x;
    int y;
    int dx;
    int dy;
    unsigned int modificadores;
    unsigned int botoes;
    unsigned int ticks;
} evento_entrada_t;

/* ------------------------------------------------------------------------- */
/* Operacoes demoradas (SYS_OPERACAO_INICIAR / SYS_OPERACAO_ESTADO)          */
/*                                                                          */
/* O nucleo executa a operacao numa tarefa propria e o app acompanha pelo    */
/* estado, desenhando a barra de progresso enquanto ela roda.                */
/* ------------------------------------------------------------------------- */
#define MAILOS_OPERACAO_ATUALIZACAO 1   /* baixa e aplica um pacote .auto */
#define MAILOS_OPERACAO_APP        2    /* baixa e instala um .app */
#define MAILOS_OPERACAO_LISTAR_APPS          3  /* consulta os .app do GitHub */
#define MAILOS_OPERACAO_LISTAR_ATUALIZACOES  4  /* consulta os .auto do GitHub */

#define MAILOS_OPERACAO_LIVRE   0
#define MAILOS_OPERACAO_RODANDO 1
#define MAILOS_OPERACAO_PRONTA  2
#define MAILOS_OPERACAO_ERRO    3

#define MAILOS_OPERACAO_FASE_BAIXAR   1
#define MAILOS_OPERACAO_FASE_INSTALAR 2

typedef struct {
    int estado;                    /* MAILOS_OPERACAO_* */
    int fase;                      /* FASE_BAIXAR / FASE_INSTALAR (0 = fim) */
    unsigned int feitos;           /* bytes baixados ou entradas instaladas */
    unsigned int total;            /* total esperado (0 = desconhecido) */
    int resultado;                 /* 0 = ok; negativo = erro */
    char nome_salvo[64];           /* nome do pacote baixado */
} operacao_status_t;

/* ------------------------------------------------------------------------- */
/* Tarefas do sistema (SYS_LISTAR_TAREFAS)                                   */
/*                                                                          */
/* Visao SOMENTE LEITURA das tarefas do escalonador (e dos processos de
 * usuario ring 3, com PID a partir de MAILOS_PID_USUARIO_BASE), usada pelo
 * Gerenciador de Tarefas (tarefas.sapp). Tarefas livres/mortas nao entram. */
/* ------------------------------------------------------------------------- */
#define MAILOS_TAREFAS_MAXIMO 32   /* igual a MAX_TAREFAS do escalonador */
#define MAILOS_TAREFA_NOME_MAX 32  /* igual a NOME_TAREFA do escalonador */
/* PID dos processos de usuario (ring 3), que nao sao tarefas do escalonador */
#define MAILOS_PID_USUARIO_BASE 1000u

/* mesmos valores de estado_tarefa_t (scheduler.h) */
#define MAILOS_TAREFA_LIVRE      0
#define MAILOS_TAREFA_PRONTA     1
#define MAILOS_TAREFA_EXECUTANDO 2
#define MAILOS_TAREFA_BLOQUEADA  3
#define MAILOS_TAREFA_DORMINDO   4
#define MAILOS_TAREFA_MORTA      5

typedef struct {
    unsigned int pid;
    char nome[MAILOS_TAREFA_NOME_MAX];
    unsigned int estado;        /* MAILOS_TAREFA_* */
    unsigned int ticks;         /* ticks de CPU desde a criacao */
    unsigned int prioridade;
    int ocioso;                 /* 1 = tarefa ociosa do escalonador */
} info_tarefa_t;

/* ------------------------------------------------------------------------- */
/* Memoria fisica (SYS_MEMORIA_INFO)                                         */
/* ------------------------------------------------------------------------- */
typedef struct {
    unsigned int total;         /* bytes gerenciados pelo PMM */
    unsigned int livres;        /* bytes livres */
    unsigned int usados;        /* bytes em uso */
} info_memoria_sistema_t;

/* ------------------------------------------------------------------------- */
/* VFS (SYS_ESTAT)                                                          */
/* ------------------------------------------------------------------------- */
/* valores de vfs_info_t.tipo (os mesmos do UltraFS) */
#define MAILOS_TIPO_ARQUIVO     1
#define MAILOS_TIPO_DIRETORIO   2
#define MAILOS_TIPO_DISPOSITIVO 3

/* Itens virtuais criados na RAM (pela ISO, em /iso/usuario) usam inodes a
 * partir deste valor; os inodes do UltraFS e os LBA da ISO ficam abaixo. */
#define MAILOS_INODE_RAM 0xFFFFFF00u

typedef struct {
    unsigned int inode;
    unsigned int tipo;
    unsigned int tamanho;
    unsigned int pai;
    char nome[64];
} vfs_info_t;

/* ------------------------------------------------------------------------- */
/* Aplicativos                                                              */
/*                                                                          */
/* .sapp = aplicativo NATIVO do sistema (vem na pasta sapp/ da ISO ou do     */
/*         disco, feito junto com o Mailos);                                 */
/* .app  = aplicativo EXTERNO, instalado na pasta aplicativos/ da raiz      */
/*         (no disco fica gravado; pela ISO fica na RAM e some ao           */
/*         reiniciar).                                                      */
/* ------------------------------------------------------------------------- */
#define MAILOS_APPS_MAXIMO       16
#define MAILOS_APP_NOME_MAX      64
#define MAILOS_APP_TAMANHO_MAX  (256u * 1024u)

typedef struct {
    char nome[64];
    unsigned int tamanho;
    unsigned int nativo;   /* 1 = .sapp do sistema; 0 = .app instalado */
} info_app_t;

/* Cabecalho no comeco de um .app externo (secao .inicio): identifica o
 * aplicativo, o comando que ele registra no shell e a descricao mostrada
 * em "ajuda". O shell le este cabecalho na hora de procurar o comando -
 * instalar um .app ja deixa o comando disponivel, sem reiniciar. */
#define MAILOS_APP_MAGIA      0x5050414Du /* "MAPP" em little-endian */
#define MAILOS_APP_VERSAO     2
#define MAILOS_APP_COMANDO_MAX 16
#define MAILOS_APP_DESCRICAO_MAX 48

typedef struct {
    unsigned int magia;                    /* MAILOS_APP_MAGIA */
    unsigned int versao;                   /* MAILOS_APP_VERSAO */
    char comando[MAILOS_APP_COMANDO_MAX];   /* ex.: "calc" */
    char descricao[MAILOS_APP_DESCRICAO_MAX]; /* ex.: "calculadora" */
    unsigned int entrada;                  /* endereco de _start ja carregado */
} cabecalho_app_t;

/* ------------------------------------------------------------------------- */
/* Imagens MIMG (.img): leitor do nucleo e decodificador de /usr            */
/*                                                                          */
/* Cabecalho de 24 bytes seguido pelos pixels. Linhas de cima para baixo;    */
/* cada linha tem 'passo' bytes e cada pixel e um u32 little-endian          */
/* 0x00RRGGBB (na memoria: B, G, R, 0). O alfa do PNG de origem e composto   */
/* sobre um fundo na conversao - o formato nao guarda transparencia.         */
/* ------------------------------------------------------------------------- */
#define MAILOS_MIMG_MAGIA    0x474D494Du /* "MIMG" em little-endian */
#define MAILOS_MIMG_VERSAO   1
#define MAILOS_MIMG_XRGB8888 0

typedef struct {
    unsigned int magia;         /* MAILOS_MIMG_MAGIA */
    unsigned short versao;      /* MAILOS_MIMG_VERSAO */
    unsigned short largura;     /* pixels */
    unsigned short altura;      /* pixels */
    unsigned char profundidade; /* bits por pixel: 32 */
    unsigned char formato;      /* MAILOS_MIMG_XRGB8888 */
    unsigned int passo;         /* bytes por linha (>= largura * 4) */
    unsigned int tamanho;       /* bytes de pixels (passo * altura) */
    unsigned int reservado;     /* 0 */
} cabecalho_mimg_t;

/* ------------------------------------------------------------------------- */
/* Verificacoes de layout feitas nos dois lados da fronteira                */
/* ------------------------------------------------------------------------- */
_Static_assert(sizeof(cabecalho_imagem_usuario_t) == 16,
               "layout de cabecalho_imagem_usuario_t mudou");
_Static_assert(sizeof(info_disco_t) == 92, "layout de info_disco_t mudou");
_Static_assert(sizeof(info_rede_t) == 64, "layout de info_rede_t mudou");
_Static_assert(sizeof(pacote_atualizacao_t) == 68,
               "layout de pacote_atualizacao_t mudou");
_Static_assert(sizeof(info_sistema_t) == 100, "layout de info_sistema_t mudou");
_Static_assert(sizeof(mensagem_ipc_t) == 76, "layout de mensagem_ipc_t mudou");
_Static_assert(sizeof(info_video_modo_t) == 20,
               "layout de info_video_modo_t mudou");
_Static_assert(sizeof(video_quadro_t) == 24, "layout de video_quadro_t mudou");
_Static_assert(sizeof(video_captura_t) == 24, "layout de video_captura_t mudou");
_Static_assert(sizeof(evento_entrada_t) == 40,
               "layout de evento_entrada_t mudou");
_Static_assert(sizeof(vfs_info_t) == 80, "layout de vfs_info_t mudou");
_Static_assert(sizeof(info_app_t) == 72, "layout de info_app_t mudou");
_Static_assert(sizeof(cabecalho_app_t) == 76, "layout de cabecalho_app_t mudou");
_Static_assert(sizeof(operacao_status_t) == 84,
               "layout de operacao_status_t mudou");
_Static_assert(sizeof(info_tarefa_t) == 52,
               "layout de info_tarefa_t mudou");
_Static_assert(sizeof(info_memoria_sistema_t) == 12,
               "layout de info_memoria_sistema_t mudou");
_Static_assert(sizeof(cabecalho_mimg_t) == 24, "layout de cabecalho_mimg_t mudou");
_Static_assert(__builtin_offsetof(cabecalho_mimg_t, passo) == 12,
               "offset de passo no MIMG mudou");
_Static_assert(__builtin_offsetof(cabecalho_mimg_t, tamanho) == 16,
               "offset de tamanho no MIMG mudou");

#endif
