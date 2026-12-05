/* Mailos Beta v0.1 - enumeracao PCI por mecanismo 1 */
#include "pci.h"
#include "io.h"
#include "console.h"
#include "printf.h"

static dispositivo_pci_t dispositivos[PCI_MAX_DISPOSITIVOS];
static u32 total;

u32 pci_ler_config(u8 barramento, u8 slot, u8 funcao, u8 registro)
{
    u32 endereco = 0x80000000u |
                   ((u32)barramento << 16) |
                   ((u32)slot << 11) |
                   ((u32)funcao << 8) |
                   (registro & 0xFC);
    porta_escrever_l(0xCF8, endereco);
    return porta_ler_l(0xCFC);
}

void pci_escrever_config(u8 barramento, u8 slot, u8 funcao, u8 registro, u32 valor)
{
    u32 endereco = 0x80000000u |
                   ((u32)barramento << 16) |
                   ((u32)slot << 11) |
                   ((u32)funcao << 8) |
                   (registro & 0xFC);
    porta_escrever_l(0xCF8, endereco);
    porta_escrever_l(0xCFC, valor);
}

u16 pci_ler_word(u8 barramento, u8 slot, u8 funcao, u8 registro)
{
    return (u16)(pci_ler_config(barramento, slot, funcao, registro) >> ((registro & 2) * 8));
}

u32 pci_bar(u8 barramento, u8 slot, u8 funcao, int indice)
{
    return pci_ler_config(barramento, slot, funcao, (u8)(0x10 + indice * 4));
}

void pci_habilitar_barramento(u8 barramento, u8 slot, u8 funcao)
{
    u32 comando = pci_ler_config(barramento, slot, funcao, 0x04);
    comando |= 0x07; /* E/S, memoria e bus master */
    pci_escrever_config(barramento, slot, funcao, 0x04, comando);
}

void pci_iniciar(void)
{
    total = 0;
    for (u32 barramento = 0; barramento < 8 && total < PCI_MAX_DISPOSITIVOS; barramento++) {
        for (u32 slot = 0; slot < 32 && total < PCI_MAX_DISPOSITIVOS; slot++) {
            for (u32 funcao = 0; funcao < 8 && total < PCI_MAX_DISPOSITIVOS; funcao++) {
                u32 id = pci_ler_config((u8)barramento, (u8)slot, (u8)funcao, 0);
                u16 fornecedor = (u16)(id & 0xFFFF);
                if (fornecedor == 0xFFFF) {
                    if (funcao == 0) break;
                    continue;
                }
                u32 classe = pci_ler_config((u8)barramento, (u8)slot, (u8)funcao, 0x08);
                dispositivo_pci_t *d = &dispositivos[total++];
                d->barramento = (u8)barramento;
                d->slot = (u8)slot;
                d->funcao = (u8)funcao;
                d->fornecedor = fornecedor;
                d->dispositivo = (u16)(id >> 16);
                d->classe = (u8)(classe >> 24);
                d->subclasse = (u8)(classe >> 16);
                d->interface = (u8)(classe >> 8);
                d->irq = (u8)(pci_ler_config((u8)barramento, (u8)slot, (u8)funcao, 0x3C) & 0xFF);
                for (int b = 0; b < 6; b++) {
                    d->bar[b] = pci_bar((u8)barramento, (u8)slot, (u8)funcao, b);
                }
                u32 cabecalho = pci_ler_config((u8)barramento, (u8)slot, (u8)funcao, 0x0C);
                if (funcao == 0 && ((cabecalho >> 16) & 0x80) == 0) break;
            }
        }
    }
}

u32 pci_total(void) { return total; }

const dispositivo_pci_t *pci_obter(u32 indice)
{
    return indice < total ? &dispositivos[indice] : NULL;
}

const dispositivo_pci_t *pci_procurar(u8 classe, u8 subclasse)
{
    for (u32 i = 0; i < total; i++) {
        if (dispositivos[i].classe == classe &&
            (subclasse == 0xFF || dispositivos[i].subclasse == subclasse)) {
            return &dispositivos[i];
        }
    }
    return NULL;
}

const char *pci_nome_classe(u8 classe, u8 subclasse)
{
    switch (classe) {
        case 0x01:
            switch (subclasse) {
                case 0x01: return "controlador IDE";
                case 0x04: return "controlador RAID";
                case 0x05: return "controlador AHCI/SATA";
                case 0x06: return "barramento SATA";
                case 0x08: return "controlador NVMe";
                default: return "controlador de armazenamento";
            }
        case 0x02: return "controlador de rede";
        case 0x03: return "controlador de video";
        case 0x04: return "multimidia";
        case 0x06: return "ponte";
        case 0x0C:
            switch (subclasse) {
                case 0x03: return "controlador USB";
                default: return "barramento serial";
            }
        default: return "dispositivo";
    }
}

void pci_listar(void)
{
    console_printf("Dispositivos PCI: %u\n", total);
    for (u32 i = 0; i < total; i++) {
        const dispositivo_pci_t *d = &dispositivos[i];
        console_printf("  %02x:%02x.%u  %04x:%04x  %s\n",
                       d->barramento, d->slot, d->funcao,
                       d->fornecedor, d->dispositivo,
                       pci_nome_classe(d->classe, d->subclasse));
    }
}
