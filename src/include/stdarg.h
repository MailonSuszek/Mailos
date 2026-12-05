/* Mailos Beta v0.1 - stdarg minimo para compilador GCC */
#ifndef MAILOS_STDARG_H
#define MAILOS_STDARG_H

typedef __builtin_va_list va_list;

#define va_start(ap, ultimo) __builtin_va_start(ap, ultimo)
#define va_end(ap)           __builtin_va_end(ap)
#define va_arg(ap, tipo)     __builtin_va_arg(ap, tipo)
#define va_copy(dst, src)    __builtin_va_copy(dst, src)

#endif
