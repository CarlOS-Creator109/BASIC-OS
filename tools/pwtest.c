/* pwtest.c - prueba en Linux la clave de sudo de BASIC-OS (pw.h, el MISMO codigo que corre en el kernel).
 * GPL-2.0-or-later.
 *
 *   make pw-test
 *
 * Comprueba que: la clave de fabrica entra, un archivo viejo en texto plano sigue valiendo (compatibilidad),
 * passwd guarda un hash donde la clave NO aparece, la sal cambia entre sistemas, y nada de lo que no es la
 * clave entra. Tambien dice cuanto tarda un intento, que es el coste de probar claves por fuerza bruta.
 */
#include <stdio.h>
#include <string.h>
#include <time.h>

typedef unsigned char u8;
typedef unsigned int u32;
typedef unsigned long long u64;
#include "sha256.h"

/* ---- lo que en la maquina pone el kernel ---- */
static char FILEBUF[256];
static int HAVE;
static u64 irq_ticks = 12345;
static unsigned seedctr = 7;
static unsigned plat_seed(void) { seedctr = seedctr * 1103515245u + 12345u; return seedctr; }
static int fs_read(const char *sp, char *b, int max, unsigned *tot)
{
    int n;
    (void)sp;
    if (!HAVE) return -1;
    n = (int)strlen(FILEBUF);
    if (n > max) n = max;
    memcpy(b, FILEBUF, (size_t)n);
    *tot = (unsigned)n;
    return n;
}
static int fs_write(const char *sp, const void *d, unsigned n)
{
    (void)sp;
    memcpy(FILEBUF, d, n);
    FILEBUF[n] = 0;
    HAVE = 1;
    return 0;
}
static int fs_mkdir(const char *sp) { (void)sp; return 0; }

#include "pw.h"

/* lo mismo que hace el syscall 401 */
static int entra(const char *pw)
{
    char salt[33], hash[65], plano[64], mio[65];
    int kind;
    salt[0] = hash[0] = plano[0] = 0;
    kind = pw_load(salt, hash, plano);
    if (kind == 1) {
        pw_hash(salt, pw, mio);
        return pw_same(mio, hash, 64);
    }
    {
        const char *e = kind == 0 ? plano : "bos";
        int i;
        for (i = 0; pw[i] && pw[i] == e[i]; i++) ;
        return !pw[i] && !e[i];
    }
}

static int fallos;
static void T(int cond, const char *msg)
{
    printf(cond ? "  ok    %s\n" : "  FALLA %s\n", msg);
    if (!cond) fallos++;
}

int main(void)
{
    (void)pw_fails; (void)pw_until;

    puts("sin archivo (clave de fabrica):");
    HAVE = 0;
    T(entra("bos") == 1, "\"bos\" entra");
    T(entra("otra") == 0, "otra clave no entra");
    T(entra("") == 0, "vacia no entra");

    puts("archivo viejo en texto plano (compatibilidad):");
    HAVE = 1;
    strcpy(FILEBUF, "secreta\n");
    T(entra("secreta") == 1, "la clave de antes sigue entrando");
    T(entra("secretA") == 0, "con otra mayuscula no entra");

    puts("passwd nuevo (hash con sal):");
    T(pw_store("MiClave123") == 0, "se guarda");
    T(strncmp(FILEBUF, "BOSPW1 ", 7) == 0, "el archivo empieza con BOSPW1");
    T(strstr(FILEBUF, "MiClave123") == NULL, "la clave NO aparece en el archivo");
    printf("        archivo: %.46s...\n", FILEBUF);
    T(entra("MiClave123") == 1, "la clave correcta entra");
    T(entra("MiClave124") == 0, "una letra distinta no entra");
    T(entra("MiClave12") == 0, "mas corta no entra");
    T(entra("MiClave1234") == 0, "mas larga no entra");
    T(entra("") == 0, "vacia no entra");

    puts("la sal es distinta en cada sistema:");
    {
        char a[256];
        pw_store("igual");
        strcpy(a, FILEBUF);
        pw_store("igual");
        T(strcmp(a, FILEBUF) != 0, "la misma clave da archivos distintos");
    }

    puts("archivo estropeado:");
    HAVE = 1;
    strcpy(FILEBUF, "BOSPW1 solosal");
    T(entra("bos") == 1, "linea incompleta -> vale la de fabrica");
    strcpy(FILEBUF, "BOSPW1 abc 00000000000000000000000000000000000000000000000000000000000000ff");
    T(entra("bos") == 0, "un hash que no cuadra no entra");

    {
        struct timespec a, b;
        char o[65];
        int i;
        clock_gettime(CLOCK_MONOTONIC, &a);
        for (i = 0; i < 10; i++) pw_hash("0123456789abcdef", "clave", o);
        clock_gettime(CLOCK_MONOTONIC, &b);
        printf("\ncoste de un intento: %.1f ms en esta maquina (%d vueltas de sha256)\n",
               ((double)(b.tv_sec - a.tv_sec) * 1e3 + (double)(b.tv_nsec - a.tv_nsec) / 1e6) / 10, PW_ITERS);
    }
    printf("%s\n", fallos ? "HAY FALLOS" : "todas las pruebas pasan");
    return fallos != 0;
}
