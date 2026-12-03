/* mkreloc - vuelve reubicable un programa de la tienda (.BIN, modulo PCBM).
 *
 *   tools/mkreloc A.BIN B.BIN SALIDA.BIN
 *     A.BIN = el programa enlazado a 0x9000000 (MODBASE de siempre)
 *     B.BIN = el MISMO programa enlazado a 0x19000000 (--defsym=MODBASE=0x19000000)
 *
 * Todo byte que cambie entre los dos es parte de una direccion: como la diferencia es 0x10000000, en cada direccion
 * solo cambia su 4o byte (y en 0x10). Asi se encuentran todas, sin leer las reubicaciones del ELF (y sin errores con
 * las optimizaciones del enlazador). La salida es A.BIN con la tabla y la cola 'RLOC' detras (ver binload.c) y la
 * cabecera con un fin que cubre la tabla, para que un sistema viejo lo siga cargando en 0x9000000.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define BASE  0x9000000u
#define DELTA 0x10000000u

static unsigned char *slurp(const char *p, long *n)
{
    FILE *f = fopen(p, "rb");
    unsigned char *b;
    if (!f) { perror(p); exit(1); }
    fseek(f, 0, SEEK_END); *n = ftell(f); fseek(f, 0, SEEK_SET);
    b = malloc((size_t)*n + 16);
    if (!b || fread(b, 1, (size_t)*n, f) != (size_t)*n) { fprintf(stderr, "mkreloc: no pude leer %s\n", p); exit(1); }
    fclose(f);
    return b;
}

static uint32_t rd32(const unsigned char *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(unsigned char *p, uint32_t v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24); }

int main(int argc, char **argv)
{
    long na, nb, i;
    unsigned char *a, *b, *tab;
    uint32_t *offs, cnt = 0, prev = 0, tb = 0, end;
    FILE *o;
    if (argc != 4) { fprintf(stderr, "uso: mkreloc A.BIN(0x9000000) B.BIN(0x19000000) SALIDA.BIN\n"); return 1; }
    a = slurp(argv[1], &na);
    b = slurp(argv[2], &nb);
    if (na != nb) { fprintf(stderr, "mkreloc: los dos enlaces no miden lo mismo (%ld y %ld)\n", na, nb); return 1; }
    if (na < 16 || rd32(a) != 0x4D424350u || rd32(a + 12) != BASE || rd32(b + 12) != BASE + DELTA) {
        fprintf(stderr, "mkreloc: %s y %s deben ser modulos PCBM enlazados a 0x9000000 y 0x19000000\n", argv[1], argv[2]);
        return 1;
    }
    offs = malloc(sizeof *offs * (size_t)(na / 4 + 1));
    tab = malloc((size_t)na / 4 * 5 + 16);
    for (i = 0; i < na; i++) {
        long at;
        if (a[i] == b[i]) continue;
        at = i - 3;
        if (at < 0 || rd32(b + at) - rd32(a + at) != DELTA || (cnt && at < (long)offs[cnt - 1] + 4)) {
            fprintf(stderr, "mkreloc: el byte 0x%lx cambia pero no es una direccion (%02x -> %02x)\n", i, a[i], b[i]);
            return 1;
        }
        if (rd32(a + at) < BASE) {                  /* no es una direccion del programa (seria otra cosa) */
            fprintf(stderr, "mkreloc: valor raro en 0x%lx: 0x%08x\n", at, rd32(a + at));
            return 1;
        }
        offs[cnt++] = (uint32_t)at;
    }
    for (i = 0; i < (long)cnt; i++) {               /* diferencias en LEB128 */
        uint32_t d = offs[i] - prev;
        prev = offs[i];
        do {
            unsigned char c = d & 0x7F;
            d >>= 7;
            tab[tb++] = c | (d ? 0x80 : 0);
        } while (d);
    }
    end = rd32(a + 4);                              /* fin del bss: que cubra tambien la tabla y la cola */
    if (end < BASE + (uint32_t)na + tb + 16)
        wr32(a + 4, (BASE + (uint32_t)na + tb + 16 + 15) & ~15u);
    o = fopen(argv[3], "wb");
    if (!o) { perror(argv[3]); return 1; }
    fwrite(a, 1, (size_t)na, o);
    fwrite(tab, 1, tb, o);
    {
        unsigned char t[16];
        wr32(t, 0x434F4C52u); wr32(t + 4, cnt); wr32(t + 8, tb); wr32(t + 12, (uint32_t)na);
        fwrite(t, 1, 16, o);
    }
    fclose(o);
    printf("mkreloc: %s: %u direcciones, tabla de %u bytes (%.1f%% mas)\n", argv[3], cnt, tb + 16, 100.0 * (tb + 16) / na);
    return 0;
}
