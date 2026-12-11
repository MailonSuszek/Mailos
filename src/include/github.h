/* Mailos Beta v0.1 - integracao com GitHub Releases (atualizacoes) */
#ifndef MAILOS_GITHUB_H
#define MAILOS_GITHUB_H

#include "tipos.h"
#include "vfs.h"

#define GITHUB_REPO_PADRAO  "MailonSuszek/Mailos"
/* Repositorio dos aplicativos externos (.app) publicados como .comp. */
#define GITHUB_REPO_PACOTES "MailonSuszek/Mailos-pacotes"

/* Lista pacotes .auto disponiveis nos Releases do GitHub.
 * Preenche 'lista' (ate maximo entradas) no mesmo formato do atualizar local.
 * Retorno: quantidade encontrada (>=0) ou negativo em erro. */
int github_listar_atualizacoes(const char *repo, pacote_atualizacao_t *lista,
                               u32 maximo);

/* Baixa um pacote .auto dos Releases do GitHub e salva em /atualizacao no
 * disco Ultra montado.
 * repo: "dono/repo" ou NULL/vazio para GITHUB_REPO_PADRAO.
 * nome: nome do .auto, ou NULL/vazio/"ultimo" para o mais recente.
 * nome_salvo/tam: recebe o nome do arquivo salvo (pode ser NULL).
 * Retorno: 0 ok; negativo em erro. */
int github_baixar_atualizacao(const char *repo, const char *nome,
                              char *nome_salvo, u32 tam);

/* Lista os pacotes de aplicativos externos (.comp, que embalam um .app)
 * publicados nos Releases de GITHUB_REPO_PACOTES.
 * Preenche 'lista' (ate maximo entradas) como em github_listar_atualizacoes.
 * Retorno: quantidade encontrada (>=0) ou negativo em erro. */
int github_listar_apps(pacote_atualizacao_t *lista, u32 maximo);

/* Baixa um pacote .app/.comp dos Releases de GITHUB_REPO_PACOTES para
 * /atualização no disco/overlay montado (mesmo destino das atualizacoes).
 * nome: nome exato do asset (ex.: "calculadora.app.comp").
 * nome_salvo/tam: recebe o nome do arquivo salvo (pode ser NULL).
 * Retorno: 0 ok; negativo em erro. */
int github_baixar_app(const char *nome, char *nome_salvo, u32 tam);

#endif
