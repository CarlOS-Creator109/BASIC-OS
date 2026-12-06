#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>

/* clock_ms vivia en ulibc, que ya no entra en la compilacion. Mismo valor, con musl. */
static unsigned long clock_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long)t.tv_sec * 1000 + (unsigned long)t.tv_nsec / 1000000;
}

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
