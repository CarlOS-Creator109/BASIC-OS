#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    int i;
    printf("HOLA DESDE RING 3! Soy el NPA %d (mi padre es el NPA %d)\n", getpid(), getppid());
    for (i = 0; i < argc; i++)
        printf("  argv[%d] = \"%s\"\n", i, argv[i]);
    {
        char *p = malloc(100000);                      /* memoria de brk */
        int s = 0, k;
        for (k = 0; k < 100000; k++) p[k] = (char)k;
        for (k = 0; k < 100000; k++) s += p[k];
        printf("  malloc(100000) ok, suma = %d, tiempo = %lu ms\n", s, clock_ms());
        free(p);
    }
    usleep(300000);
    printf("  (dormi 300 ms) chao!\n");
    return 0;
}
