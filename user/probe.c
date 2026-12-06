/* PROBE: reproduce el orden exacto de HOLA, con marcas por write() que no se bufferizan */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>
#define M(s) write(1, s, sizeof(s) - 1)

int main(int argc, char **argv)
{
    int i;
    M("A printf getpid\n");
    printf("HOLA DESDE RING 3! Soy el NPA %d (mi padre es el NPA %d)\n", getpid(), getppid());
    M("B printf argv\n");
    for (i = 0; i < argc; i++)
        printf("  argv[%d] = \"%s\"\n", i, argv[i]);
    M("C malloc\n");
    {
        char *p = malloc(100000);
        int s = 0, k;
        M("D malloc volvio\n");
        if (!p) { M("D1 NULL\n"); return 1; }
        for (k = 0; k < 100000; k++) p[k] = (char)k;
        M("E escrito\n");
        for (k = 0; k < 100000; k++) s += p[k];
        M("F leido\n");
        printf("  malloc(100000) ok, suma = %d\n", s);
        M("G printf suma ok\n");
        free(p);
        M("H free ok\n");
    }
    M("I usleep\n");
    usleep(300000);
    M("J fin\n");
    sleep(30);
    return 0;
}
