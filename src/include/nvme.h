/* Mailos Beta v0.1 - driver NVMe */
#ifndef MAILOS_NVME_H
#define MAILOS_NVME_H

#include "tipos.h"

void nvme_iniciar(void);
int  nvme_presente(void);
u32  nvme_discos(void);
void nvme_listar(void);

#endif
