/* c64launch.c - C64.APP: carga el emulador de Commodore 64 (C64.ELF) desde la particion grande y lo abre.
 * Como DOOM.APP: el kernel le presta bancos al ELF (binload) y, al cerrar la ventana, los devuelve solo.
 * Los ROMs y los .PRG van en /C64 (ver sys/c64app.c). Solo 64 bits. */
#include "kapi.h"
#include "mod_head.h"

static const char *const where_elf[] = {
    "USB0.1:C64.ELF", "USB1.1:C64.ELF", "USB0:C64.ELF", "HD0.1:C64.ELF", "HD1.1:C64.ELF", "HD2.1:C64.ELF",
    "HD0:C64.ELF", "HD1:C64.ELF", "FD1:C64.ELF", "FD0:C64.ELF", "CD0:C64.ELF", 0
};

int mod_main(const struct kapi *K)
{
    unsigned long long mem[3];
    int i, rc;
    if (K->ver < 19 || !K->binload) {
        K->print("C64: hace falta un kernel mas nuevo (kapi 19)\n");
        return 1;
    }
    for (i = 0; where_elf[i]; i++) {
        if ((int)K->binload(0, where_elf[i], 0, 0, "C64", mem) != 0)
            continue;
        rc = ((int (*)(const struct kapi *))(unsigned long)mem[2])(K);
        if (rc == MOD_WINAPP) {
            const struct wapp *a = K->wm_take();
            const struct wapp *pub = a ? (const struct wapp *)(unsigned long)K->binload(2, 0, a, 0, 0, mem) : 0;
            if (pub) { K->wm_publish(pub); return MOD_WINAPP; }
        }
        K->binload(1, 0, 0, 0, 0, mem);
        return rc == MOD_WINAPP ? 1 : rc;
    }
    K->print("\nC64: NO ENCUENTRO C64.ELF EN LA PARTICION\n");
    return 1;
}
