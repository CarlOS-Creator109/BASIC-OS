/* HOLAC.c - un programa en C estandar (con main, printf, malloc, fopen) que corre DENTRO del sistema, como modulo.
 *   Compilar:  ../../tools/bos-gcc HOLAC.c -o HOLAC.BIN         (con float/math.h: bos-gcc -lm ...)
 *   Meterlo:   ../../tools/mkbfs meter super-basicos.img HOLAC.BIN /APPS
 *   Correrlo:  en BASIC:  RUNBIN "HD0.1:/APPS/HOLAC.BIN"        (o desde una TERMINAL del escritorio)
 * bos-gcc le pone solo la cabecera y el arranque (mod_main -> main). La libc del kit (libc/) habla con el sistema. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int i;
    char *s;
    FILE *f;
    printf("Hola desde C estandar en BASIC-OS!\n");
    for (i = 0; i < argc; i++)
        printf("  argv[%d] = %s\n", i, argv[i]);
    s = malloc(64);
    if (!s) { puts("malloc fallo"); return 1; }
    snprintf(s, 64, "malloc + snprintf al %d%%", 100);
    puts(s);
    free(s);
    if ((f = fopen("HD0.1:/TMP/HOLAC.TXT", "w"))) {
        fprintf(f, "Escrito con fprintf desde main().\n");
        fclose(f);
        puts("Escribi HD0.1:/TMP/HOLAC.TXT");
    }
    return 0;
}
