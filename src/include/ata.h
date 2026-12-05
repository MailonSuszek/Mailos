/* Mailos Beta v0.1 - driver ATA PIO (LBA28) */
#ifndef MAILOS_ATA_H
#define MAILOS_ATA_H

#include "tipos.h"
#include "disco.h"

#define ATA_PRIMARIO   0x1F0
#define ATA_SECUNDARIO 0x170

typedef struct {
    u16 porta_base;
    u16 porta_controle;
    int irq;
    int mestre;
} barramento_ata_t;

void ata_iniciar(void);
int  ata_presente(void);

#endif
