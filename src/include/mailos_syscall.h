/* Mailos Beta v0.1 - porta unica do espaco de usuario para o nucleo
 *
 * Toda biblioteca/programa de usuario usa esta funcao em vez de repetir o
 * "int $0x80" e a convencao de registradores. O contrato binario fica em
 * mailos_abi.h.
 */
#ifndef MAILOS_SYSCALL_USUARIO_H
#define MAILOS_SYSCALL_USUARIO_H

static inline int mailos_syscall(unsigned int numero, unsigned int a1,
                                 unsigned int a2, unsigned int a3)
{
    int retorno;
    __asm__ volatile("int $0x80"
                     : "=a"(retorno)
                     : "a"(numero), "b"(a1), "c"(a2), "d"(a3)
                     : "memory");
    return retorno;
}

#endif
