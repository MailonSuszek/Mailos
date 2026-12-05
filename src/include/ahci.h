/* Mailos Beta v0.1 - driver SATA AHCI */
#ifndef MAILOS_AHCI_H
#define MAILOS_AHCI_H

#include "tipos.h"

void ahci_iniciar(void);
int  ahci_presente(void);
u32  ahci_portas(void);
u32  ahci_discos(void);
void ahci_listar(void);

#endif
