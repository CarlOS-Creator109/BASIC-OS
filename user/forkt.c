/* FORKT: el padre crea 3 hijos con fork, cada uno cuenta en paralelo, y los espera con wait */
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <sys/wait.h>
int main(void)
{
    int i, st, k;
    int x = 100;                               /* cada hijo tiene su COPIA de x */
    for (i = 0; i < 3; i++) {
        int npa = fork();
        if (npa == 0) {
            x += i;
            for (k = 0; k < 3; k++) { printf("  hijo NPA %d (padre %d): x=%d vuelta %d\n", getpid(), getppid(), x, k); usleep(200000); }
            exit(10 + i);
        }
        printf("padre NPA %d creo al hijo NPA %d\n", getpid(), npa);
    }
    for (i = 0; i < 3; i++) {
        int n = wait(&st);
        printf("padre: termino NPA %d con codigo %d\n", n, WEXITSTATUS(st));
    }
    printf("padre: x sigue en %d\n", x);
    return 0;
}
