#include <stdio.h>
#include <unistd.h>
#include <string.h>
/* lee lineas de la consola con fgets (read(0)) y las repite; "salir" termina */
int main(void)
{
    char l[128];
    printf("eco (NPA %d). Escribe algo; 'salir' termina:\n", getpid());
    while (fgets(l, sizeof l, stdin)) {
        if (!strncmp(l, "salir", 5) || !strncmp(l, "SALIR", 5)) break;
        printf("  te oi: %s", l);
    }
    return 7;
}
