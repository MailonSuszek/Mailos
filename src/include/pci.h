/* Mailos Beta v0.1 - barramento PCI */
#ifndef MAILOS_PCI_H
#define MAILOS_PCI_H

#include "tipos.h"

#define PCI_MAX_DISPOSITIVOS 64

typedef struct {
    u8  barramento;
    u8  slot;
    u8  funcao;
    u16 fornecedor;
    u16 dispositivo;
    u8  classe;
    u8  subclasse;
    u8  interface;
    u8  irq;
    u32 bar[6];
} dispositivo_pci_t;

void pci_iniciar(void);
u32  pci_ler_config(u8 barramento, u8 slot, u8 funcao, u8 registro);
void pci_escrever_config(u8 barramento, u8 slot, u8 funcao, u8 registro, u32 valor);
u16  pci_ler_word(u8 barramento, u8 slot, u8 funcao, u8 registro);
u32  pci_bar(u8 barramento, u8 slot, u8 funcao, int indice);
void pci_habilitar_barramento(u8 barramento, u8 slot, u8 funcao);
u32  pci_total(void);
const dispositivo_pci_t *pci_obter(u32 indice);
const dispositivo_pci_t *pci_procurar(u8 classe, u8 subclasse);
const char *pci_nome_classe(u8 classe, u8 subclasse);
void pci_listar(void);

#endif
