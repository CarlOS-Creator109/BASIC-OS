/* doomapp.c - DOOM.APP: carga el motor de Doom (~0.4 MB) desde la particion y lo ejecuta.
 *
 * Dos formatos, en este orden:
 *   DOOM.ELF  ELF64 PIE. El kernel le presta bancos de RAM y lo pone donde quiera (binload.c). Es el bueno:
 *             asi Doom ya no vive clavado en 0x4000000, que es exactamente donde se carga BN.BIN cada vez
 *             que alguien usa la red. Hace falta kapi 13 o mas.
 *   DOOM.BIN  el de siempre, PCBM a 0x4000000, para imagenes viejas o sistemas sin binload.
 *
 * No cabe en /SYS, asi que va en la particion grande junto al WAD (ver tools/doom/).
 * Uso: icono DOOM del escritorio (tecla D) o  EXEC "DOOM.APP"  desde BASIC.
 */
#include "kapi.h"
#include "mod_head.h"

typedef unsigned int u32;
void *memset(void *dst, int c, unsigned long n);

#define DOOM_BASE 0x4000000u
#define DOOM_MAX  0x600000u         /* hasta 0x4600000 */

struct hdr { u32 magic, end, entry, base; };

static const char *const where_elf[] = {
    "USB0.1:DOOM.ELF", "USB1.1:DOOM.ELF", "USB0:DOOM.ELF", "HD0.1:DOOM.ELF", "HD1.1:DOOM.ELF", "HD2.1:DOOM.ELF",
    "HD0:DOOM.ELF", "HD1:DOOM.ELF", "FD1:DOOM.ELF", "FD0:DOOM.ELF", "CD0:DOOM.ELF", 0
};

static const char *const where[] = {
    "USB0.1:DOOM.BIN", "USB1.1:DOOM.BIN", "USB0:DOOM.BIN", "HD0.1:DOOM.BIN", "HD1.1:DOOM.BIN", "HD2.1:DOOM.BIN",
    "HD0:DOOM.BIN", "HD1:DOOM.BIN", "FD1:DOOM.BIN", "FD0:DOOM.BIN", "CD0:DOOM.BIN", 0
};

/* el camino nuevo: DOOM.ELF en bancos prestados. Devuelve -1 si no estaba (y se prueba con el .BIN). */
static int probar_elf(const struct kapi *K)
{
    unsigned long long mem[3];
    int i, rc;
    if (K->ver < 13 || !K->binload)
        return -1;
    for (i = 0; where_elf[i]; i++) {
        if ((int)K->binload(0, where_elf[i], 0, 0, "DOOM", mem) != 0)
            continue;
        rc = ((int (*)(const struct kapi *))(unsigned long)mem[2])(K);
        if (rc == MOD_WINAPP) {             /* en una ventana (escritorio abierto): el motor sigue vivo */
            const struct wapp *a = K->wm_take();
            const struct wapp *pub = a ? (const struct wapp *)(unsigned long)K->binload(2, 0, a, 0, 0, mem) : 0;
            if (pub) { K->wm_publish(pub); return MOD_WINAPP; }
        }
        K->binload(1, 0, 0, 0, 0, mem);     /* devolver los bancos del motor */
        return rc == MOD_WINAPP ? 1 : rc;
    }
    return -1;
}

int mod_main(const struct kapi *K)
{
    unsigned total = 0;
    int i, n = -1;
    char *dst = (char *)(unsigned long)DOOM_BASE;
    const struct hdr *h = (const struct hdr *)dst;
    int (*entry)(const struct kapi *);

    {   int rc = probar_elf(K);
        if (rc >= 0)
            return rc;
    }
    for (i = 0; where[i]; i++) {
        total = 0;
        n = K->read(where[i], dst, (int)DOOM_MAX, &total);
        if (n > 0 && (unsigned)n == total)
            break;
        n = -1;
    }
    if (n < 0) {
        K->print("\nDOOM: NO ENCUENTRO DOOM.BIN EN LA PARTICION FAT\n");
        K->print("(usa la imagen pc-basic-doom.img: ver README, seccion DOOM)\n");
        return 1;
    }
    if (n < (int)sizeof *h || h->magic != 0x4D424350u || h->base != DOOM_BASE ||
        h->end < DOOM_BASE + (unsigned)n || h->end > DOOM_BASE + DOOM_MAX ||
        h->entry < DOOM_BASE || h->entry >= DOOM_BASE + (unsigned)n) {
        K->print("\nDOOM: DOOM.BIN NO ES UN MODULO VALIDO\n");
        return 1;
    }
    memset(dst + n, 0, h->end - (DOOM_BASE + (unsigned)n));
    entry = (int (*)(const struct kapi *))(unsigned long)h->entry;
    return entry(K);
}
