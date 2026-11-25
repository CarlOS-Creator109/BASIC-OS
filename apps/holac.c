/* holac.c - HOLAC.BIN: ejemplo de programa de la tienda escrito en C ESTANDAR, con main() de verdad.
 * Nada de K->algo: printf, malloc, fopen... como en cualquier Unix. La libc (libc/) hace el puente con el Kapi.
 * Se compila con  make store  (esta en STORECAPPS). Se corre desde PKG (como todo programa de la tienda: viven en 0x9000000). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <bos.h>
#include "mod_head.h"

int main(int argc, char **argv)
{
    int i;
    char *s;
    FILE *f;

    printf("Hola desde C estandar en BASIC-OS!\n");
    printf("argc = %d\n", argc);
    for (i = 1; i < argc; i++)
        printf("  argv[%d] = %s\n", i, argv[i]);

    s = malloc(64);
    if (!s) {
        puts("malloc fallo: no hay memoria");
        return 1;
    }
    snprintf(s, 64, "malloc + snprintf al %d%%", 100);
    puts(s);
    free(s);

    f = fopen("HD0.1:/HOLAC.TXT", "w");
    if (f) {
        fprintf(f, "Escrito con fprintf desde main() en BASIC-OS.\n");
        fclose(f);
        puts("Escribi HD0.1:/HOLAC.TXT");
    } else
        puts("(no pude escribir HD0.1:/HOLAC.TXT)");
    return 0;
}

BOS_MAIN(main)
