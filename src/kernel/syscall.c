/* Mailos Beta v0.1 - dispatcher de chamadas de sistema (int 0x80)
 * Convencao: eax = numero, ebx/ecx/edx = argumentos, retorno em eax.
 */
#include "syscall.h"
#include "console.h"
#include "entrada.h"
#include "string.h"
#include "timer.h"
#include "pmm.h"
#include "heap.h"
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
#include "usuario.h"

static int ponteiro_valido(u32 ponteiro)
{
    return ponteiro >= 0x1000 && ponteiro < HEAP_VIRTUAL_MAX;
}

static int ponteiro_escrevivel(u32 ponteiro, u32 tamanho)
{
    if (!tamanho) return ponteiro_valido(ponteiro);
    if (ponteiro > 0xFFFFFFFFu - (tamanho - 1)) return 0;
    return ponteiro_valido(ponteiro) && ponteiro_valido(ponteiro + tamanho - 1);
}

void syscall_despachar(registros_t *r)
{
    switch (r->eax) {
        case SYS_ESCREVER: {
            const char *texto = (const char *)r->ebx;
            if (ponteiro_valido(r->ebx)) console_escrever(texto);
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
                !ponteiro_escrevivel(r->ebx, maximo * sizeof(evento_entrada_t)))
                r->eax = (u32)-1;
            else
                r->eax = (u32)eventos_ler((evento_entrada_t *)r->ebx, (int)maximo);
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
        case SYS_SAIR:
            scheduler_encerrar_atual();
            r->eax = 0;
            break;
        case SYS_ABRIR:
            if (ponteiro_valido(r->ebx)) r->eax = (u32)vfs_abrir((const char *)r->ebx, r->ecx);
            else r->eax = (u32)-1;
            break;
        case SYS_FECHAR:
            r->eax = (u32)vfs_fechar((int)r->ebx);
            break;
        case SYS_LER_ARQUIVO:
            if (ponteiro_escrevivel(r->ecx, r->edx))
                r->eax = (u32)vfs_ler((int)r->ebx, (void *)r->ecx, r->edx);
            else
                r->eax = 0;
            break;
        case SYS_ESCREVER_ARQUIVO:
            if (ponteiro_valido(r->ecx))
                r->eax = (u32)vfs_escrever((int)r->ebx, (const void *)r->ecx, r->edx);
            else
                r->eax = 0;
            break;
        case SYS_CRIAR_ARQUIVO:
            if (ponteiro_valido(r->ebx)) {
                u32 tipo = r->ecx ? VFS_TIPO_DIR : VFS_TIPO_ARQUIVO;
                r->eax = vfs_criar((const char *)r->ebx, tipo) ? 0 : (u32)-1;
            } else r->eax = (u32)-1;
            break;
        case SYS_REMOVER_ARQUIVO:
            if (ponteiro_valido(r->ebx)) r->eax = (u32)vfs_remover((const char *)r->ebx);
            else r->eax = (u32)-1;
            break;
        case SYS_ESTAT:
            if (ponteiro_valido(r->ebx) && ponteiro_escrevivel(r->ecx, sizeof(vfs_info_t)))
                r->eax = vfs_estat((const char *)r->ebx, (vfs_info_t *)r->ecx) ? 0 : (u32)-1;
            else r->eax = (u32)-1;
            break;
        case SYS_MUDAR_DIRETORIO:
            if (ponteiro_valido(r->ebx))
                r->eax = vfs_mudar_diretorio((const char *)r->ebx) ? 0 : (u32)-1;
            else r->eax = (u32)-1;
            break;
        case SYS_ALOCAR:
            r->eax = (u32)kmalloc(r->ebx);
            break;
        case SYS_LIBERAR:
            kfree((void *)r->ebx);
            r->eax = 0;
            break;
        case SYS_DESLIGAR:
            energia_desligar();
            r->eax = 0;
            break;
        case SYS_REINICIAR:
            energia_reiniciar();
            r->eax = 0;
            break;
        case SYS_IPC_CRIAR:
            if (ponteiro_valido(r->ebx)) r->eax = (u32)ipc_criar_fila((const char *)r->ebx);
            else r->eax = (u32)-1;
            break;
        case SYS_IPC_ENVIAR:
            if (ponteiro_valido(r->ecx)) {
                const char *texto = (const char *)r->ecx;
                r->eax = (u32)ipc_enviar((int)r->ebx, 1, texto,
                                         (u32)strlen(texto) + 1, 0);
            } else r->eax = (u32)-1;
            break;
        case SYS_IPC_RECEBER: {
            if (!ponteiro_escrevivel(r->ecx, r->edx)) { r->eax = (u32)-1; break; }
            mensagem_ipc_t mensagem;
            if (ipc_receber((int)r->ebx, &mensagem, 0) == 0) {
                if (r->edx >= sizeof(mensagem_ipc_t)) {
                    /* buffer do tamanho da mensagem: entrega tipo/tamanho/dados */
                    memcpy((void *)r->ecx, &mensagem, sizeof(mensagem));
                } else {
                    u32 copia = mensagem.tamanho < r->edx ? mensagem.tamanho : r->edx;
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
            if (!ponteiro_valido(r->ecx) ||
                !ponteiro_valido(r->ecx + sizeof(mensagem_ipc_t) - 1)) {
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
            if (ponteiro_escrevivel(r->ebx, r->ecx))
                relogio_formatar((char *)r->ebx, r->ecx);
            r->eax = 0;
            break;
        case SYS_LIMPAR:
            console_limpar();
            r->eax = 0;
            break;
        case SYS_LISTAR_DISCOS: {
            u32 maximo = r->ecx > MAX_DISPOSITIVOS_BLOCO ? MAX_DISPOSITIVOS_BLOCO : r->ecx;
            if (!maximo || !ponteiro_escrevivel(r->ebx, maximo * sizeof(info_disco_t))) {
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
        case SYS_FORMATAR_DISCO:
            if (ponteiro_valido(r->ebx))
                r->eax = (u32)vfs_formatar_disco((const char *)r->ebx);
            else
                r->eax = (u32)-1;
            break;
        case SYS_INSTALAR_SISTEMA:
            if (ponteiro_valido(r->ebx))
                r->eax = (u32)vfs_instalar_sistema((const char *)r->ebx);
            else
                r->eax = (u32)-1;
            break;
        case SYS_DISCO_ULTRA_MONTADO:
            if (ponteiro_escrevivel(r->ebx, 16))
                r->eax = vfs_disco_montado((char *)r->ebx, 16) ? 1 : 0;
            else
                r->eax = 0;
            break;
        case SYS_REDE_INFO:
            if (ponteiro_escrevivel(r->ebx, sizeof(info_rede_t))) {
                rede_obter_info((info_rede_t *)r->ebx);
                r->eax = 0;
            } else
                r->eax = (u32)-1;
            break;
        case SYS_LISTAR_ATUALIZACOES: {
            u32 maximo = r->ecx > ATUALIZACOES_MAXIMO ? ATUALIZACOES_MAXIMO : r->ecx;
            if (!maximo ||
                !ponteiro_escrevivel(r->ebx, maximo * sizeof(pacote_atualizacao_t)))
                r->eax = (u32)-1;
            else
                r->eax = (u32)vfs_listar_pacotes((pacote_atualizacao_t *)r->ebx, maximo);
            break;
        }
        case SYS_APLICAR_ATUALIZACAO:
            /* ebx = nome do pacote (ex.: "0_12_2026_a.auto") */
            if (ponteiro_valido(r->ebx))
                r->eax = (u32)vfs_aplicar_pacote((const char *)r->ebx);
            else
                r->eax = (u32)-1;
            break;
        case SYS_GITHUB_BAIXAR_ATUALIZACAO: {
            /* ebx = repo "dono/repo" (0 = padrao), ecx = nome/"ultimo" (0 = ultimo),
             * edx = buffer para nome salvo (64 bytes, opcional) */
            const char *repo = 0;
            const char *nome = 0;
            char *saida = 0;
            if (r->ebx) {
                if (!ponteiro_valido(r->ebx)) { r->eax = (u32)-1; break; }
                repo = (const char *)r->ebx;
            }
            if (r->ecx) {
                if (!ponteiro_valido(r->ecx)) { r->eax = (u32)-1; break; }
                nome = (const char *)r->ecx;
            }
            if (r->edx) {
                if (!ponteiro_escrevivel(r->edx, 64)) { r->eax = (u32)-1; break; }
                saida = (char *)r->edx;
            }
            r->eax = (u32)github_baixar_atualizacao(repo, nome, saida, 64);
            break;
        }
        case SYS_GITHUB_LISTAR_ATUALIZACOES: {
            /* ebx = repo (0 = padrao), ecx = buffer pacote_atualizacao_t[], edx = maximo */
            const char *repo = 0;
            if (r->ebx) {
                if (!ponteiro_valido(r->ebx)) { r->eax = (u32)-1; break; }
                repo = (const char *)r->ebx;
            }
            u32 maximo = r->edx > ATUALIZACOES_MAXIMO ? ATUALIZACOES_MAXIMO : r->edx;
            if (!maximo || !ponteiro_escrevivel(r->ecx, maximo * sizeof(pacote_atualizacao_t))) {
                r->eax = (u32)-1;
                break;
            }
            r->eax = (u32)github_listar_atualizacoes(repo,
                        (pacote_atualizacao_t *)r->ecx, maximo);
            break;
        }
        case SYS_SOBRE:
            /* ebx = info_sistema_t: versao, construcao, ultima atualizacao
             * e origem do boot */
            if (ponteiro_escrevivel(r->ebx, sizeof(info_sistema_t))) {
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
            if (ponteiro_escrevivel(r->ebx, sizeof(info_video_modo_t))) {
                video_obter_modo((info_video_modo_t *)r->ebx);
                r->eax = 0;
            } else {
                r->eax = (u32)-1;
            }
            break;
        case SYS_VIDEO_ATUALIZAR: {
            /* ebx = video_quadro_t: copia pixels do usuario para a tela */
            if (!ponteiro_escrevivel(r->ebx, sizeof(video_quadro_t))) {
                r->eax = (u32)-1;
                break;
            }
            video_quadro_t *quadro = (video_quadro_t *)r->ebx;
            u32 passo = quadro->passo ? quadro->passo : quadro->largura;
            u32 bytes = 0;
            int ok = quadro->pixels && passo && quadro->altura;
            if (ok) {
                if (passo > 0xFFFFFFFFu / quadro->altura) ok = 0;
                else {
                    bytes = passo * quadro->altura;
                    if (bytes > 0xFFFFFFFFu / 4) ok = 0;
                    else bytes *= 4;
                }
            }
            if (ok && ponteiro_escrevivel((u32)quadro->pixels, bytes))
                r->eax = (u32)video_atualizar(quadro);
            else
                r->eax = (u32)-1;
            break;
        }
        case SYS_VIDEO_CAPTURAR: {
            /* ebx = video_captura_t: copia pixels da tela para o usuario */
            if (!ponteiro_valido(r->ebx) ||
                !ponteiro_valido(r->ebx + sizeof(video_captura_t) - 1)) {
                r->eax = (u32)-1;
                break;
            }
            video_captura_t *captura = (video_captura_t *)r->ebx;
            u32 passo = captura->passo ? captura->passo : captura->largura;
            u32 bytes = 0;
            int ok = captura->destino && passo && captura->altura;
            if (ok) {
                if (passo > 0xFFFFFFFFu / captura->altura) ok = 0;
                else {
                    bytes = passo * captura->altura;
                    if (bytes > 0xFFFFFFFFu / 4) ok = 0;
                    else bytes *= 4;
                }
            }
            if (ok && ponteiro_escrevivel((u32)captura->destino, bytes))
                r->eax = (u32)video_capturar(captura);
            else
                r->eax = (u32)-1;
            break;
        }
        default:
            r->eax = (u32)-1;
            break;
    }
}


