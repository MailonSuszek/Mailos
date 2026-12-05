/* Mailos Beta v0.1 - leitura do relogio CMOS e formatacao */
#include "relogio.h"
#include "io.h"
#include "string.h"
#include "timer.h"

#define CMOS_ENDERECO 0x70
#define CMOS_DADOS    0x71

static u8 ler_cmos(u8 registro, int com_nmi)
{
    porta_escrever_b(CMOS_ENDERECO, (u8)((com_nmi ? 0 : 0x80) | registro));
    return porta_ler_b(CMOS_DADOS);
}

static int atualizando(void)
{
    return ler_cmos(0x0A, 1) & 0x80;
}

static u8 bcd_para_binario(u8 valor)
{
    return (u8)((valor & 0x0F) + ((valor >> 4) * 10));
}

void relogio_iniciar(void)
{
    /* apenas garante que o NMI volte ao normal */
    (void)ler_cmos(0x00, 0);
}

void relogio_ler(data_hora_t *saida)
{
    if (!saida) return;
    while (atualizando()) { }
    u8 segundo = ler_cmos(0x00, 1);
    u8 minuto = ler_cmos(0x02, 1);
    u8 hora = ler_cmos(0x04, 1);
    u8 dia = ler_cmos(0x07, 1);
    u8 mes = ler_cmos(0x08, 1);
    u8 ano = ler_cmos(0x09, 1);
    u8 semana = ler_cmos(0x06, 1);
    u8 registro_b = ler_cmos(0x0B, 1);
    u8 seculo = ler_cmos(0x32, 1);
    while (atualizando()) { }

    if (!(registro_b & 0x04)) {
        segundo = bcd_para_binario(segundo);
        minuto = bcd_para_binario(minuto);
        hora = bcd_para_binario((u8)(hora & 0x7F)) | (hora & 0x80);
        dia = bcd_para_binario(dia);
        mes = bcd_para_binario(mes);
        ano = bcd_para_binario(ano);
        semana = bcd_para_binario(semana);
        if (seculo != 0xFF) seculo = bcd_para_binario(seculo);
    }
    if (!(registro_b & 0x02) && (hora & 0x80)) {
        hora = (u8)(((hora & 0x7F) + 12) % 24);
    }
    hora &= 0x7F;

    saida->segundo = segundo;
    saida->minuto = minuto;
    saida->hora = hora;
    saida->dia = dia;
    saida->mes = mes;
    saida->dia_semana = (u8)(semana & 0x07);
    u16 ano_completo = 2000 + ano;
    if (seculo != 0 && seculo != 0xFF) ano_completo = (u16)(seculo * 100 + ano);
    saida->ano = ano_completo;
}

static void dois_digitos(char *destino, u32 valor)
{
    destino[0] = (char)('0' + (valor / 10) % 10);
    destino[1] = (char)('0' + valor % 10);
    destino[2] = 0;
}

void relogio_formatar_hora(char *destino, u32 tamanho)
{
    if (!destino || tamanho < 9) { if (destino && tamanho) destino[0] = 0; return; }
    data_hora_t agora;
    relogio_ler(&agora);
    dois_digitos(destino, agora.hora);
    destino[2] = ':';
    dois_digitos(destino + 3, agora.minuto);
    destino[5] = ':';
    dois_digitos(destino + 6, agora.segundo);
    destino[8] = 0;
}

void relogio_formatar_data(char *destino, u32 tamanho)
{
    if (!destino || tamanho < 11) { if (destino && tamanho) destino[0] = 0; return; }
    data_hora_t agora;
    relogio_ler(&agora);
    dois_digitos(destino, agora.dia);
    destino[2] = '/';
    dois_digitos(destino + 3, agora.mes);
    destino[5] = '/';
    destino[6] = (char)('0' + (agora.ano / 1000) % 10);
    destino[7] = (char)('0' + (agora.ano / 100) % 10);
    destino[8] = (char)('0' + (agora.ano / 10) % 10);
    destino[9] = (char)('0' + agora.ano % 10);
    destino[10] = 0;
}

void relogio_formatar(char *destino, u32 tamanho)
{
    if (!destino || tamanho < 20) { if (destino && tamanho) destino[0] = 0; return; }
    char data[11];
    char hora[9];
    relogio_formatar_data(data, sizeof(data));
    relogio_formatar_hora(hora, sizeof(hora));
    strcpy(destino, data);
    strcat(destino, " ");
    strcat(destino, hora);
}

const char *relogio_dia_semana(u8 dia)
{
    static const char *dias[] = {
        "domingo", "segunda-feira", "terca-feira", "quarta-feira",
        "quinta-feira", "sexta-feira", "sabado"
    };
    return dias[dia & 7];
}
