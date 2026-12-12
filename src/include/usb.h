/* Mailos Beta v0.1 - controladoras USB */
#ifndef MAILOS_USB_H
#define MAILOS_USB_H

#include "tipos.h"

void usb_iniciar(void);

/* Processa o mouse USB (chamado pelo timer, em contexto de interrupcao). */
void usb_processar(void);


#endif
