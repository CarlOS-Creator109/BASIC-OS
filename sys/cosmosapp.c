/* cosmosapp.c - COSMOS.APP: carga el navegador (motor MM de Cosmos Browser) desde la particion y lo ejecuta.
 *
 * Dos formatos, en este orden:
 *   COSMOS.ELF  ELF64 PIE: el kernel le presta bancos y lo pone donde quiera (binload.c). Al abrir ventana,
 *               el prestamo se lo queda el escritorio y se devuelve solo cuando la ventana se cierra.
 *   COSMOS.BIN  el de siempre, PCBM clavado en 0x7000000, para imagenes viejas o sistemas sin binload.
 *
 * No cabe en /SYS (~110 KB), asi que va en la particion grande junto a NET.BIN (ver tools/cosmos/).
 * Uso: icono COSMOS del escritorio (tecla N) o  EXEC "COSMOS.APP"  desde BASIC.
 */
#include "kapi.h"
#include "mod_head.h"

typedef unsigned int u32;
void *memset(void *dst, int c, unsigned long n);

#define CM_BASE 0x7000000u
#define CM_MAX  0x400000u           /* codigo + bss hasta 0x7400000; el monticulo del motor va despues */

struct hdr { u32 magic, end, entry, base; };

static const char *const where_elf[] = {
    "USB0.1:COSMOS.ELF", "USB1.1:COSMOS.ELF", "USB0:COSMOS.ELF", "HD0.1:COSMOS.ELF", "HD1.1:COSMOS.ELF",
    "HD2.1:COSMOS.ELF", "HD0:COSMOS.ELF", "HD1:COSMOS.ELF", "FD1:COSMOS.ELF", "FD0:COSMOS.ELF", "CD0:COSMOS.ELF", 0
};

static const char *const where[] = {
    "USB0.1:COSMOS.BIN", "USB1.1:COSMOS.BIN", "USB0:COSMOS.BIN", "HD0.1:COSMOS.BIN", "HD1.1:COSMOS.BIN",
    "HD2.1:COSMOS.BIN", "HD0:COSMOS.BIN", "HD1:COSMOS.BIN", "FD1:COSMOS.BIN", "FD0:COSMOS.BIN", "CD0:COSMOS.BIN", 0
};

/* COSMOS.ELF en bancos prestados. Devuelve -1 si no estaba (entonces se prueba con el .BIN).
 * Si abre ventana, el prestamo pasa al escritorio (binload op 2) y se devuelve al cerrarla; si el
 * programa termina sin ventana, se devuelve aqui mismo (op 1). */
static int probar_elf(const struct kapi *K)
{
    unsigned long long mem[3];
    int i;
    if (K->ver < 13 || !K->binload)
        return -1;
    for (i = 0; where_elf[i]; i++) {
        if ((int)K->binload(0, where_elf[i], 0, 0, "COSMOS", mem) != 0)
            continue;
        if (((int (*)(const struct kapi *))(unsigned long)mem[2])(K) == MOD_WINAPP) {
            const struct wapp *a = K->wm_take();
            const struct wapp *pub = a ? (const struct wapp *)(unsigned long)K->binload(2, 0, a, 0, 0, mem) : 0;
            if (pub) {
                K->wm_publish(pub);
                return MOD_WINAPP;
            }
        }
        K->binload(1, 0, 0, 0, 0, mem);
        return 0;
    }
    return -1;
}

int mod_main(const struct kapi *K)
{
    unsigned total = 0;
    int i, n = -1;
    char *dst = (char *)(unsigned long)CM_BASE;
    const struct hdr *h = (const struct hdr *)dst;
    int (*entry)(const struct kapi *);

    {   int rc = probar_elf(K);
        if (rc >= 0)
            return rc;
    }
    for (i = 0; where[i]; i++) {
        total = 0;
        n = K->read(where[i], dst, (int)CM_MAX, &total);
        if (n > 0 && (unsigned)n == total)
            break;
        n = -1;
    }
    if (n < 0) {
        K->print("\nCOSMOS: NO ENCUENTRO COSMOS.BIN EN LA PARTICION FAT\n");
        K->print("(usa pc-basic-doom.img o super-basicos.img: ver README, seccion COSMOS)\n");
        return 1;
    }
    if (n < (int)sizeof *h || h->magic != 0x4D424350u || h->base != CM_BASE ||
        h->end < CM_BASE + (unsigned)n || h->end > CM_BASE + CM_MAX ||
        h->entry < CM_BASE || h->entry >= CM_BASE + (unsigned)n) {
        K->print("\nCOSMOS: COSMOS.BIN NO ES UN MODULO VALIDO\n");
        return 1;
    }
    memset(dst + n, 0, h->end - (CM_BASE + (unsigned)n));
    entry = (int (*)(const struct kapi *))(unsigned long)h->entry;
    return entry(K);
}
