/* TIC [n] [ms]: cuenta n veces cada ms milisegundos (para ver varios procesos a la vez: TIC 5 300 & y TOC...) */
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
int main(int argc, char **argv)
{
    int n = argc > 1 ? atoi(argv[1]) : 5, ms = argc > 2 ? atoi(argv[2]) : 500, i;
    for (i = 1; i <= n; i++) {
        printf("[NPA %d] tic %d/%d\n", getpid(), i, n);
        usleep((unsigned)ms * 1000);
    }
    return 0;
}
