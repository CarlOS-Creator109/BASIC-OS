/* hola3.c - un programa de Linux (anillo 3) para BASIC-OS: C normal con la libc musl.
 *   Compilar:  musl-gcc -static-pie -Os hola3.c -o HOLA3.ELF      (Arch: sudo pacman -S musl)
 *   Meterlo:   ../../tools/mkbfs meter super-basicos.img HOLA3.ELF /BIN
 *   Correrlo:  RUN3 "HD0.1:/BIN/HOLA3.ELF","UNO DOS"        (en la consola o en una TERMINAL del escritorio)
 * BASIC-OS hace de Linux: read/write, archivos, carpetas, tiempo, termios, poll, fork/exec, tubos y sockets TCP.
 * Las rutas son de Unix (/TMP/X.TXT) o con unidad (HD1.1:/X.TXT). Mas en docs/RING3.md. */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <dirent.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    struct timespec t0, t1;
    DIR *d;
    struct dirent *e;
    int i, n = 0;
    long long suma = 0;
    printf("Hola desde anillo 3 (musl) en BASIC-OS!\n");
    for (i = 0; i < argc; i++) printf("  argv[%d] = %s\n", i, argv[i]);

    printf("\nLa raiz del disco:\n");
    if ((d = opendir("/"))) {
        while ((e = readdir(d)) && n++ < 12) printf("  %s\n", e->d_name);
        closedir(d);
    }

    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (i = 0; i < 50000000; i++) suma += i % 7;
    clock_gettime(CLOCK_MONOTONIC, &t1);
    printf("\n50 millones de vueltas en %ld ms (suma %lld)\n",
           (t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000, suma);

    {
        FILE *f = fopen("/TMP/HOLA3.TXT", "w");
        char linea[64] = "";
        if (f) { fprintf(f, "escrito por HOLA3.ELF\n"); fclose(f); }
        if ((f = fopen("/TMP/HOLA3.TXT", "r"))) { fgets(linea, sizeof linea, f); fclose(f); }
        printf("/TMP/HOLA3.TXT dice: %s", linea);
    }
    return 0;
}
