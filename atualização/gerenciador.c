/* Mailos Beta v0.1 - Gerenciador de atualizacoes (espaco de usuario, ring 3)
 *
 * Programa separado (como o shell), compilado pelo compilar.sh para
 * build/gere.atua e colocado na pasta /atualizacao da ISO e do disco.
 *
 * Este binario, sozinho, ainda apenas avisa e sai: nesta construcao nao
 * ha exec de programas de usuario, entao quem le e aplica o pacote .auto
 * e o comando "atualizar" do shell, com o servico no kernel
 * (vfs_listar_pacotes/vfs_aplicar_pacote). O pacote 0_8_2026_<letra>.auto
 * (tar com manifesto.txt, nucleo, shell, este gerenciador e os demais
 * arquivos do sistema) e gerado a cada compilacao para esse comando.
 */

typedef unsigned int u32;

/* numeros de chamada de sistema (espelham src/include/syscall.h) */
#define SYS_SAIR     0
#define SYS_ESCREVER 1

static int syscall(u32 num, u32 a1, u32 a2, u32 a3)
{
    int ret;
    __asm__ volatile("int $0x80"
                     : "=a"(ret)
                     : "a"(num), "b"(a1), "c"(a2), "d"(a3)
                     : "memory");
    return ret;
}

__attribute__((noreturn)) __attribute__((section(".text._start")))
void _start(void)
{
    syscall(SYS_ESCREVER,
            (u32)"Gerenciador de atualizacoes do Mailos\n"
                 "Ainda nao implementado nesta construcao.\n",
            0, 0);
    syscall(SYS_SAIR, 0, 0, 0);
    for (;;) { }
}
