/* Mailos Beta v0.1 - dispatcher de chamadas de sistema (int 0x80)
 * Convencao: eax = numero, ebx/ecx/edx = argumentos, retorno em eax.
 *
 * Toda a fronteira ring 3 -> ring 0 passa por aqui. Os ponteiros vindos do
 * usuario sao validados contra as regioes realmente mapeadas (imagem,
 * pilhas e heap) por usuario_memoria_valida(); textos sao copiados para
 * buffers do nucleo com limite, nunca percorridos com strlen() sobre a
 * memoria do usuario.
 */
#include "syscall.h"
#include "console.h"
#include "entrada.h"
#include "string.h"
#include "timer.h"
#include "pmm.h"
#include "scheduler.h"
#include "vfs.h"
#include "ipc.h"
#include "relogio.h"
#include "energia.h"
#include "vmm.h"
#include "rede.h"
#include "versao.h"
#include "bootinfo.h"
#include "github.h"
#include "video.h"
#include "eventos.h"
#include "teclado.h"
#include "usuario.h"
#include "operacao.h"

/* capacidade dos buffers de texto do nucleo usados na fronteira */
#define SYSCALL_TEXTO_MAX   256
#define SYSCALL_NOME_MAX    64
#define SYSCALL_REPO_MAX    128

/* Copia um texto do usuario com limite e terminador garantido.
 * Retorno: -1 se o ponteiro nao pertence ao usuario; senao o tamanho. */
static int syscall_texto(char *destino, u32 origem, u32 capacidade)
{
    return usuario_copiar_texto(destino, origem, capacidade);
}

void syscall_despachar(registros_t *r)
{
    switch (r->eax) {
        case SYS_ESCREVER: {
            /* Escreve em blocos limitados; uma string longa nunca vira uma
             * leitura sem limite no espaco do usuario. */
            char texto[SYSCALL_TEXTO_MAX];
            u32 origem = r->ebx;
            int n;
            while ((n = syscall_texto(texto, origem, sizeof(texto))) >= 0) {
                if (n > 0) console_escrever(texto);
                if ((u32)n < sizeof(texto) - 1u) break;
                origem += (u32)n;
            }
            r->eax = 0;
            break;
        }
        case SYS_LER:
        case SYS_LER_TECLA:
            r->eax = (u32)entrada_ler();
            break;
        case SYS_LER_EVENTO: {
            u32 maximo = r->ecx > 64 ? 64 : r->ecx;
            if (!maximo ||
                !usuario_memoria_valida(r->ebx,
                                        maximo * sizeof(evento_entrada_t)))
                r->eax = (u32)-1;
            else
                r->eax = (u32)eventos_ler((evento_entrada_t *)r->ebx,
                                          (int)maximo);
            break;
        }
        case SYS_CEDER:
            if ((r->cs & 3u) == 3u) {
                /* processo de usuario: troca cooperativa de contexto */
                r->eax = 0;
                usuario_trocar_processo(r);
            } else {
                scheduler_ceder();
                r->eax = 0;
            }
            break;
        case SYS_OBTER_PID:
        case SYS_TAREFA_ATUAL:
            r->eax = (u32)scheduler_pid_atual();
            break;
        case SYS_DORMIR:
            scheduler_dormir(r->ebx);
            r->eax = 0;
            break;
        case SYS_OBTER_TEMPO:
            r->eax = timer_segundos();
            break;
        case SYS_MEMORIA:
            r->eax = pmm_bytes_livres();
            break;
        case SYS_MEMORIA_INFO: {
            info_memoria_sistema_t *info = (info_memoria_sistema_t *)r->ebx;
            if (!usuario_memoria_valida(r->ebx,
                                        sizeof(info_memoria_sistema_t))) {
                r->eax = (u32)-1;
            } else {
                pmm_estatisticas(&info->total, &info->livres, &info->usados);
                r->eax = 0;
            }
            break;
        }
        case SYS_LISTAR_TAREFAS: {
            u32 maximo = r->ecx;
            if (maximo > MAILOS_TAREFAS_MAXIMO) maximo = MAILOS_TAREFAS_MAXIMO;
            if (!maximo ||
                !usuario_memoria_valida(r->ebx,
                                        maximo * sizeof(info_tarefa_t))) {
                r->eax = (u32)-1;
            } else {
                int total = scheduler_listar_tarefas(
                    (info_tarefa_t *)r->ebx, (int)maximo);
                if (total < (int)maximo)
                    total += usuario_listar_processos(
                        (info_tarefa_t *)r->ebx + total,
                        (int)maximo - total);
                r->eax = (u32)total;
            }
            break;
        }
        case SYS_SAIR:
            scheduler_encerrar_atual();
            r->eax = 0;
            break;
        case SYS_ABRIR: {
            char caminho[VFS_MAX_CAMINHO];
            if (syscall_texto(caminho, r->ebx, sizeof(caminho)) >= 0)
                r->eax = (u32)vfs_abrir(caminho, r->ecx);
            else
                r->eax = (u32)-1;
            break;
        }
        case SYS_FECHAR:
            r->eax = (u32)vfs_fechar((int)r->ebx);
            break;
        case SYS_LER_ARQUIVO:
            if (usuario_memoria_valida(r->ecx, r->edx))
                r->eax = (u32)vfs_ler((int)r->ebx, (void *)r->ecx, r->edx);
            else
                r->eax = 0;
            break;
        case SYS_ESCREVER_ARQUIVO:
            if (usuario_memoria_valida(r->ecx, r->edx))
                r->eax = (u32)vfs_escrever((int)r->ebx,
                                           (const void *)r->ecx, r->edx);
            else
                r->eax = 0;
            break;
        case SYS_CRIAR_ARQUIVO: {
            char caminho[VFS_MAX_CAMINHO];
            if (syscall_texto(caminho, r->ebx, sizeof(caminho)) >= 0) {
                u32 tipo = r->ecx ? VFS_TIPO_DIR : VFS_TIPO_ARQUIVO;
                r->eax = vfs_criar(caminho, tipo) ? 0 : (u32)-1;
            } else {
                r->eax = (u32)-1;
            }
            break;
        }
        case SYS_REMOVER_ARQUIVO: {
            char caminho[VFS_MAX_CAMINHO];
            if (syscall_texto(caminho, r->ebx, sizeof(caminho)) >= 0)
                r->eax = (u32)vfs_remover(caminho);
            else
                r->eax = (u32)-1;
            break;
        }
        case SYS_MOVER_ARQUIVO: {
            char origem[VFS_MAX_CAMINHO];
            char destino[VFS_MAX_CAMINHO];
            if (syscall_texto(origem, r->ebx, sizeof(origem)) >= 0 &&
                syscall_texto(destino, r->ecx, sizeof(destino)) >= 0)
                r->eax = (u32)vfs_mover(origem, destino);
            else
                r->eax = (u32)-1;
            break;
        }
        case SYS_RENOMEAR_ARQUIVO: {
            char origem[VFS_MAX_CAMINHO];
            char novo_nome[64];
            if (syscall_texto(origem, r->ebx, sizeof(origem)) >= 0 &&
                syscall_texto(novo_nome, r->ecx, sizeof(novo_nome)) >= 0)
                r->eax = (u32)vfs_renomear(origem, novo_nome);
            else
                r->eax = (u32)-1;
            break;
        }
        case SYS_LISTAR_APPS: {
            /* ebx = info_app_t[], ecx = maximo de entradas */
            u32 maximo = r->ecx > MAILOS_APPS_MAXIMO ? MAILOS_APPS_MAXIMO : r->ecx;
            if (!maximo ||
                !usuario_memoria_valida(r->ebx, maximo * sizeof(info_app_t))) {
                r->eax = (u32)-1;
            } else {
                r->eax = (u32)vfs_listar_apps((info_app_t *)r->ebx, maximo);
            }
            break;
        }
        case SYS_INSTALAR_APP: {
            /* ebx = origem, ecx = nome salvo (saida), edx = tamanho da saida */
            char origem[VFS_MAX_CAMINHO];
            char nome[MAILOS_APP_NOME_MAX];
            u32 tam = r->edx > MAILOS_APP_NOME_MAX ? MAILOS_APP_NOME_MAX : r->edx;
            if (syscall_texto(origem, r->ebx, sizeof(origem)) < 0 ||
                (tam && !usuario_memoria_valida(r->ecx, tam))) {
                r->eax = (u32)-1;
                break;
            }
            int ret = vfs_instalar_app(origem, nome, sizeof(nome));
            if (ret == 0 && tam) {
                strncpy((char *)r->ecx, nome, tam - 1);
                ((char *)r->ecx)[tam - 1] = 0;
            }
            r->eax = (u32)ret;
            break;
        }
        case SYS_REMOVER_APP: {
            char nome[MAILOS_APP_NOME_MAX];
            if (syscall_texto(nome, r->ebx, sizeof(nome)) >= 0)
                r->eax = (u32)vfs_remover_app(nome);
            else
                r->eax = (u32)-1;
            break;
        }
        case SYS_ESTAT: {
            char caminho[VFS_MAX_CAMINHO];
            if (syscall_texto(caminho, r->ebx, sizeof(caminho)) >= 0 &&
                usuario_memoria_valida(r->ecx, sizeof(vfs_info_t)))
                r->eax = vfs_estat(caminho, (vfs_info_t *)r->ecx)
                             ? 0 : (u32)-1;
            else
                r->eax = (u32)-1;
            break;
        }
        case SYS_LISTAR_DIRETORIO: {
            /* ebx = caminho, ecx = vfs_info_t[], edx = maximo de entradas */
            char caminho[VFS_MAX_CAMINHO];
            u32 maximo = r->edx > 128 ? 128 : r->edx;
            if (!maximo ||
                !usuario_memoria_valida(r->ecx, maximo * sizeof(vfs_info_t))) {
                r->eax = (u32)-1;
            } else if (syscall_texto(caminho, r->ebx, sizeof(caminho)) < 0) {
                r->eax = (u32)-1;
            } else {
                r->eax = (u32)vfs_listar_diretorio(
                             caminho, (vfs_info_t *)r->ecx, maximo);
            }
            break;
        }
        case SYS_MUDAR_DIRETORIO: {
            char caminho[VFS_MAX_CAMINHO];
            if (syscall_texto(caminho, r->ebx, sizeof(caminho)) >= 0)
                r->eax = vfs_mudar_diretorio(caminho) ? 0 : (u32)-1;
            else
                r->eax = (u32)-1;
            break;
        }
        case SYS_SINCRONIZAR:
            vfs_sincronizar();
            r->eax = 0;
            break;
        case SYS_ALOCAR:
            r->eax = (u32)usuario_heap_alocar(r->ebx);
            break;
        case SYS_LIBERAR:
            r->eax = (u32)usuario_heap_liberar((void *)r->ebx);
            break;
        case SYS_DESLIGAR:
            energia_solicitar(MAILOS_ENERGIA_DESLIGAR);
            r->eax = 0;
            break;
        case SYS_REINICIAR:
            /* fica pendente: o shell mostra a mensagem no console (atras das
             * janelas) e chama SYS_ENERGIA_EXECUTAR */
            energia_solicitar(MAILOS_ENERGIA_REINICIAR);
            r->eax = 0;
            break;
        case SYS_ENERGIA_PENDENTE:
            r->eax = (u32)energia_pendente_acao();
            break;
        case SYS_ENERGIA_EXECUTAR:
            energia_executar((int)r->ebx);
            r->eax = 0;
            break;
        case SYS_TECLA_INJETAR:
            /* teclado virtual: mesma rota do teclado fisico (fila do shell
             * e fila de eventos das janelas) */
            teclado_injetar((u32)r->ebx, (int)r->ecx, (u32)r->edx);
            r->eax = 0;
            break;
        case SYS_IPC_CRIAR: {
            char nome[24];
            if (syscall_texto(nome, r->ebx, sizeof(nome)) >= 0)
                r->eax = (u32)ipc_criar_fila(nome);
            else
                r->eax = (u32)-1;
            break;
        }
        case SYS_IPC_ENVIAR: {
            char texto[SYSCALL_TEXTO_MAX];
            int n = syscall_texto(texto, r->ecx, sizeof(texto));
            if (n >= 0)
                r->eax = (u32)ipc_enviar((int)r->ebx, 1, texto,
                                         (u32)n + 1u, 0);
            else
                r->eax = (u32)-1;
            break;
        }
        case SYS_IPC_RECEBER: {
            if (!usuario_memoria_valida(r->ecx, r->edx)) {
                r->eax = (u32)-1;
                break;
            }
            mensagem_ipc_t mensagem;
            if (ipc_receber((int)r->ebx, &mensagem, 0) == 0) {
                if (r->edx >= sizeof(mensagem_ipc_t)) {
                    /* buffer do tamanho da mensagem: entrega tipo/tamanho/dados */
                    memcpy((void *)r->ecx, &mensagem, sizeof(mensagem));
                } else {
                    u32 copia = mensagem.tamanho < r->edx
                                    ? mensagem.tamanho : r->edx;
                    memcpy((void *)r->ecx, mensagem.dados, copia);
                }
                r->eax = mensagem.tipo;
            } else {
                r->eax = (u32)-1;
            }
            break;
        }
        case SYS_IPC_ENVIAR_MENSAGEM: {
            /* ebx = fila, ecx = mensagem_ipc_t (tipo/tamanho/dados) */
            mensagem_ipc_t mensagem;
            if (!usuario_memoria_valida(r->ecx, sizeof(mensagem))) {
                r->eax = (u32)-1;
                break;
            }
            memcpy(&mensagem, (const void *)r->ecx, sizeof(mensagem));
            if (mensagem.tamanho > IPC_TAMANHO_DADOS)
                mensagem.tamanho = IPC_TAMANHO_DADOS;
            r->eax = (u32)ipc_enviar((int)r->ebx, mensagem.tipo,
                                     mensagem.dados, mensagem.tamanho, 0);
            break;
        }
        case SYS_HORA_TEXTO:
            if (r->ecx > 1 && usuario_memoria_valida(r->ebx, r->ecx))
                relogio_formatar((char *)r->ebx, r->ecx);
            r->eax = 0;
            break;
        case SYS_LIMPAR:
            console_limpar();
            r->eax = 0;
            break;
        case SYS_LISTAR_DISCOS: {
            u32 maximo = r->ecx > MAX_DISPOSITIVOS_BLOCO
                             ? MAX_DISPOSITIVOS_BLOCO : r->ecx;
            if (!maximo ||
                !usuario_memoria_valida(r->ebx,
                                        maximo * sizeof(info_disco_t))) {
                r->eax = (u32)-1;
                break;
            }
            u32 total = vfs_total_discos();
            if (total > maximo) total = maximo;
            info_disco_t *buffer = (info_disco_t *)r->ebx;
            for (u32 i = 0; i < total; i++) vfs_info_disco(i, &buffer[i]);
            r->eax = total;
            break;
        }
        case SYS_FORMATAR_DISCO: {
            char nome[32];
            if (syscall_texto(nome, r->ebx, sizeof(nome)) >= 0)
                r->eax = (u32)vfs_formatar_disco(nome);
            else
                r->eax = (u32)-1;
            break;
        }
        case SYS_INSTALAR_SISTEMA: {
            char nome[32];
            if (syscall_texto(nome, r->ebx, sizeof(nome)) >= 0)
                r->eax = (u32)vfs_instalar_sistema(nome);
            else
                r->eax = (u32)-1;
            break;
        }
        case SYS_DISCO_ULTRA_MONTADO:
            if (usuario_memoria_valida(r->ebx, 16))
                r->eax = vfs_disco_montado((char *)r->ebx, 16) ? 1 : 0;
            else
                r->eax = 0;
            break;
        case SYS_REDE_INFO:
            if (usuario_memoria_valida(r->ebx, sizeof(info_rede_t))) {
                rede_obter_info((info_rede_t *)r->ebx);
                r->eax = 0;
            } else {
                r->eax = (u32)-1;
            }
            break;
        case SYS_LISTAR_ATUALIZACOES: {
            u32 maximo = r->ecx > ATUALIZACOES_MAXIMO
                             ? ATUALIZACOES_MAXIMO : r->ecx;
            if (!maximo ||
                !usuario_memoria_valida(r->ebx,
                                        maximo * sizeof(pacote_atualizacao_t)))
                r->eax = (u32)-1;
            else
                r->eax = (u32)vfs_listar_pacotes(
                             (pacote_atualizacao_t *)r->ebx, maximo);
            break;
        }
        case SYS_APLICAR_ATUALIZACAO: {
            /* ebx = nome do pacote (ex.: "0_12_2026_a.auto") */
            char nome[SYSCALL_NOME_MAX];
            if (syscall_texto(nome, r->ebx, sizeof(nome)) >= 0)
                r->eax = (u32)vfs_aplicar_pacote(nome);
            else
                r->eax = (u32)-1;
            break;
        }
        case SYS_GITHUB_BAIXAR_ATUALIZACAO: {
            /* ebx = repo "dono/repo" (0 = padrao), ecx = nome/"ultimo"
             * (0 = ultimo), edx = buffer para nome salvo (64 bytes) */
            char repo[SYSCALL_REPO_MAX];
            char nome[SYSCALL_NOME_MAX];
            char *saida = 0;
            const char *repo_ptr = 0;
            const char *nome_ptr = 0;
            if (r->ebx) {
                if (syscall_texto(repo, r->ebx, sizeof(repo)) < 0) {
                    r->eax = (u32)-1;
                    break;
                }
                repo_ptr = repo;
            }
            if (r->ecx) {
                if (syscall_texto(nome, r->ecx, sizeof(nome)) < 0) {
                    r->eax = (u32)-1;
                    break;
                }
                nome_ptr = nome;
            }
            if (r->edx) {
                if (!usuario_memoria_valida(r->edx, SYSCALL_NOME_MAX)) {
                    r->eax = (u32)-1;
                    break;
                }
                saida = (char *)r->edx;
            }
            r->eax = (u32)github_baixar_atualizacao(repo_ptr, nome_ptr,
                                                    saida,
                                                    SYSCALL_NOME_MAX);
            break;
        }
        case SYS_GITHUB_LISTAR_ATUALIZACOES: {
            /* ebx = repo (0 = padrao), ecx = buffer pacote_atualizacao_t[],
             * edx = maximo */
            char repo[SYSCALL_REPO_MAX];
            const char *repo_ptr = 0;
            if (r->ebx) {
                if (syscall_texto(repo, r->ebx, sizeof(repo)) < 0) {
                    r->eax = (u32)-1;
                    break;
                }
                repo_ptr = repo;
            }
            u32 maximo = r->edx > ATUALIZACOES_MAXIMO
                             ? ATUALIZACOES_MAXIMO : r->edx;
            if (!maximo ||
                !usuario_memoria_valida(r->ecx,
                                        maximo * sizeof(pacote_atualizacao_t))) {
                r->eax = (u32)-1;
                break;
            }
            r->eax = (u32)github_listar_atualizacoes(repo_ptr,
                        (pacote_atualizacao_t *)r->ecx, maximo);
            break;
        }
        case SYS_GITHUB_LISTAR_APPS: {
            /* ebx = buffer pacote_atualizacao_t[], ecx = maximo */
            u32 maximo = r->ecx > ATUALIZACOES_MAXIMO
                             ? ATUALIZACOES_MAXIMO : r->ecx;
            if (!maximo ||
                !usuario_memoria_valida(r->ebx,
                                        maximo * sizeof(pacote_atualizacao_t))) {
                r->eax = (u32)-1;
                break;
            }
            r->eax = (u32)github_listar_apps(
                         (pacote_atualizacao_t *)r->ebx, maximo);
            break;
        }
        case SYS_GITHUB_BAIXAR_APP: {
            /* ebx = nome do asset, ecx = buffer para nome salvo (64 bytes) */
            char nome[SYSCALL_NOME_MAX];
            char *saida = 0;
            if (syscall_texto(nome, r->ebx, sizeof(nome)) < 0) {
                r->eax = (u32)-1;
                break;
            }
            if (r->ecx) {
                if (!usuario_memoria_valida(r->ecx, SYSCALL_NOME_MAX)) {
                    r->eax = (u32)-1;
                    break;
                }
                saida = (char *)r->ecx;
            }
            r->eax = (u32)github_baixar_app(nome, saida, SYSCALL_NOME_MAX);
            break;
        }
        case SYS_OPERACAO_INICIAR: {
            /* ebx = tipo (MAILOS_OPERACAO_*), ecx = nome do pacote,
             * edx = tamanho esperado (0 = desconhecido) */
            char nome[SYSCALL_NOME_MAX];
            if (syscall_texto(nome, r->ecx, sizeof(nome)) >= 0)
                r->eax = (u32)operacao_iniciar((int)r->ebx, nome, r->edx);
            else
                r->eax = (u32)-1;
            break;
        }
        case SYS_OPERACAO_ESTADO:
            /* ebx = operacao_status_t (estado, fase, feitos/total, erro).
             * Cada consulta tambem retoma a corrotina por um pedaco. */
            if (usuario_memoria_valida(r->ebx, sizeof(operacao_status_t))) {
                operacao_passo();
                operacao_estado((operacao_status_t *)r->ebx);
                r->eax = 0;
            } else {
                r->eax = (u32)-1;
            }
            break;
        case SYS_OPERACAO_LISTA: {
            /* ebx = pacote_atualizacao_t[], ecx = maximo */
            u32 maximo = r->ecx > ATUALIZACOES_MAXIMO
                             ? ATUALIZACOES_MAXIMO : r->ecx;
            if (!maximo ||
                !usuario_memoria_valida(r->ebx,
                                        maximo * sizeof(pacote_atualizacao_t)))
                r->eax = (u32)-1;
            else
                r->eax = (u32)operacao_lista(
                             (pacote_atualizacao_t *)r->ebx, maximo);
            break;
        }
        case SYS_SOBRE:
            /* ebx = info_sistema_t: versao, construcao, ultima atualizacao
             * e origem do boot */
            if (usuario_memoria_valida(r->ebx, sizeof(info_sistema_t))) {
                info_sistema_t *info = (info_sistema_t *)r->ebx;
                memset(info, 0, sizeof(*info));
                strncpy(info->versao, MAILOS_BETA, sizeof(info->versao) - 1);
                strncpy(info->construcao, MAILOS_CONSTRUCAO,
                        sizeof(info->construcao) - 1);
                vfs_ultima_atualizacao(info->ultima_atualizacao,
                                       sizeof(info->ultima_atualizacao));
                info->origem = bootinfo_origem_iso() ? 1u : 2u;
                r->eax = 0;
            } else {
                r->eax = (u32)-1;
            }
            break;
        case SYS_VIDEO_INFO:
            /* ebx = info_video_modo_t (resolucao/pitch/bpp/ativo) */
            if (usuario_memoria_valida(r->ebx, sizeof(info_video_modo_t))) {
                video_obter_modo((info_video_modo_t *)r->ebx);
                r->eax = 0;
            } else {
                r->eax = (u32)-1;
            }
            break;
        case SYS_VIDEO_ATUALIZAR: {
            /* ebx = video_quadro_t: copia pixels do usuario para a tela */
            video_quadro_t quadro;
            if (!usuario_memoria_valida(r->ebx, sizeof(quadro))) {
                r->eax = (u32)-1;
                break;
            }
            memcpy(&quadro, (const void *)r->ebx, sizeof(quadro));

            u32 passo = quadro.passo ? quadro.passo : quadro.largura;
            u32 bytes = 0;
            /* o nucleo le largura pixels por linha: o passo precisa cobrir
             * a linha inteira para a validacao do buffer ser suficiente */
            int ok = quadro.pixels && passo && quadro.altura &&
                     passo >= quadro.largura;
            if (ok) {
                if (passo > 0xFFFFFFFFu / quadro.altura) ok = 0;
                else {
                    bytes = passo * quadro.altura;
                    if (bytes > 0xFFFFFFFFu / 4) ok = 0;
                    else bytes *= 4;
                }
            }
            if (ok && usuario_memoria_valida((u32)quadro.pixels, bytes))
                r->eax = (u32)video_atualizar(&quadro);
            else
                r->eax = (u32)-1;
            break;
        }
        case SYS_VIDEO_CAPTURAR: {
            /* ebx = video_captura_t: copia pixels da tela para o usuario */
            video_captura_t captura;
            if (!usuario_memoria_valida(r->ebx, sizeof(captura))) {
                r->eax = (u32)-1;
                break;
            }
            memcpy(&captura, (const void *)r->ebx, sizeof(captura));

            u32 passo = captura.passo ? captura.passo : captura.largura;
            u32 bytes = 0;
            int ok = captura.destino && passo && captura.altura &&
                     passo >= captura.largura;
            if (ok) {
                if (passo > 0xFFFFFFFFu / captura.altura) ok = 0;
                else {
                    bytes = passo * captura.altura;
                    if (bytes > 0xFFFFFFFFu / 4) ok = 0;
                    else bytes *= 4;
                }
            }
            if (ok && usuario_memoria_valida((u32)captura.destino, bytes))
                r->eax = (u32)video_capturar(&captura);
            else
                r->eax = (u32)-1;
            break;
        }
        default:
            r->eax = (u32)-1;
            break;
    }
}
