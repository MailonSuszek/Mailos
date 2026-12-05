/* Mailos Beta v0.1 - daemons de registro, relogio e dispositivos */
#include "daemons.h"
#include "scheduler.h"
#include "registro.h"
#include "relogio.h"
#include "vfs.h"
#include "string.h"
#include "printf.h"
#include "console.h"
#include "disco.h"
#include "timer.h"
#include "rede.h"

static char hora_atual[32];
static u32 ticks_daemons;
static u32 ultimo_minuto = 0xFF;
static u32 ultimo_total_discos;

static void daemon_registro(void *argumento)
{
    VAZIO(argumento);
    u32 gravado = 0;
    registro_escrever(LOG_INFO, "daemon de registro iniciado");
    for (;;) {
        u32 total = registro_total();
        if (total > gravado) {
            int fd = vfs_abrir("/registro.log", VFS_ESCREVER | VFS_CRIAR | VFS_ANEXAR);
            if (fd >= 0) {
                for (u32 s = gravado + 1; s <= total; s++) {
                    u32 segundos;
                    int nivel;
                    char texto[REGISTRO_TEXTO];
                    if (!registro_obter(s, &segundos, &nivel, texto, sizeof(texto))) continue;
                    char linha[REGISTRO_TEXTO + 48];
                    snprintf(linha, sizeof(linha), "[%5u s] [%-8s] %s\n",
                             segundos, registro_nivel_nome(nivel), texto);
                    vfs_escrever(fd, linha, (u32)strlen(linha));
                }
                vfs_fechar(fd);
                gravado = total;
            }
        }
        ticks_daemons++;
        scheduler_dormir(200); /* 2 segundos */
    }
}

static void daemon_relogio(void *argumento)
{
    VAZIO(argumento);
    for (;;) {
        data_hora_t agora;
        relogio_ler(&agora);
        snprintf(hora_atual, sizeof(hora_atual), "%02u:%02u:%02u",
                 agora.hora, agora.minuto, agora.segundo);
        if (agora.minuto != ultimo_minuto) {
            char data[16];
            relogio_formatar_data(data, sizeof(data));
            registro_escrever(LOG_INFO, "relogio sincronizado: %s %s", data, hora_atual);
            ultimo_minuto = agora.minuto;
        }
        ticks_daemons++;
        scheduler_dormir(100);
    }
}

static void daemon_dispositivos(void *argumento)
{
    VAZIO(argumento);
    ultimo_total_discos = disco_total();
    for (;;) {
        u32 total = disco_total();
        if (total != ultimo_total_discos) {
            registro_escrever(LOG_AVISO, "mudanca de dispositivos de bloco: %u -> %u",
                              ultimo_total_discos, total);
            ultimo_total_discos = total;
        }
        ticks_daemons++;
        scheduler_dormir(500);
    }
}

static void daemon_rede(void *argumento)
{
    VAZIO(argumento);
    for (;;) {
        if (rede_presente()) rede_processar();
        ticks_daemons++;
        scheduler_dormir(2); /* 20 ms */
    }
}

void daemons_iniciar(void)
{
    ticks_daemons = 0;
    strcpy(hora_atual, "00:00:00");
    tarefa_criar("daemon-registro", daemon_registro, NULL);
    tarefa_criar("daemon-relogio", daemon_relogio, NULL);
    tarefa_criar("daemon-dispositivos", daemon_dispositivos, NULL);
    if (rede_presente()) tarefa_criar("daemon-rede", daemon_rede, NULL);
    registro_escrever(LOG_INFO, "daemons do sistema criados");
}

void daemon_hora_atual(char *destino, u32 tamanho)
{
    if (!destino || !tamanho) return;
    strncpy(destino, hora_atual, tamanho - 1);
    destino[tamanho - 1] = 0;
}

u32 daemon_ticks_executados(void) { return ticks_daemons; }

void daemons_listar(void)
{
    console_printf("Daemons do sistema:\n");
    u32 total = scheduler_total_tarefas();
    for (u32 i = 0; i < total; i++) {
        info_tarefa_t info;
        if (!scheduler_obter_info(i, &info)) continue;
        if (strncmp(info.nome, "daemon-", 7) != 0) continue;
        console_printf("  %-22s pid=%u estado=%-10s ticks=%u\n",
                       info.nome, info.pid, info.estado, info.ticks);
    }
    char hora[32];
    daemon_hora_atual(hora, sizeof(hora));
    console_printf("  relogio do daemon: %s\n", hora);
}
