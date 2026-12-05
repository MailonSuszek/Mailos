/* Mailos Beta v0.1 - controladoras USB */
#ifndef MAILOS_USB_H
#define MAILOS_USB_H

#include "tipos.h"

void usb_iniciar(void);
int  usb_presente(void);
u32  usb_controladoras(void);
u32  usb_dispositivos(void);
void usb_listar(void);

#endif
