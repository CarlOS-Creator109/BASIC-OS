#include <stdio.h>
#include <unistd.h>
/* bucle infinito: ESC lo detiene (el reloj del kernel revisa la tecla) */
int main(void)
{
    volatile unsigned long n = 0;
    printf("NPA %d: girando para siempre; pulsa ESC para detenerme\n", getpid());
    for (;;) n++;
}
