/* Mailos Beta v0.1 - instancia unica da API dos apps externos (.app)
 *
 * Compilada na imagem principal do shell (nao numa secao .app_*): o shell
 * passa &api_apps_shell para a entrada do .app no momento de executa-lo.
 * Ver src/include/api_apps.h.
 */
#include "api_apps.h"

const api_apps_t api_apps_shell = {
    API_APPS_VERSAO,
    janela_abrir,
    janela_ativa,
    janela_superficie,
    janela_buffer,
    janela_atualizar,
    janela_evento_janela,
    fer_limpar,
    fer_retangulo,
    fer_ponto,
};
