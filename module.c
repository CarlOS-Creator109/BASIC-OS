/* module.c - carga y ejecuta modulos de /SYS
 *
 * Cabecera al principio del binario (ver mod_head.h): firma 'PCBM', direccion final del bss,
 * direccion de mod_main. Se lee el archivo a su direccion de enlace, se pone a cero el bss y
 * se llama a mod_main(&api).
 */
#include "kernel.h"
#include "fs.h"
#include "kapi.h"
#include "module.h"
#include "sys.h"
#include "elfmod.h"

extern const struct kapi kernel_api;      /* kernel.c */

#define ELF_SCRATCH 0x2000000u            /* 32 MB: un banco de RAM para el archivo ELF antes de repartirlo */

struct modhdr {
    u32 magic;
    u32 end;
    u32 entry;
    u32 reserved;
};


/* Ranura de carga de cada modulo. Los PCBM la traen en su cabecera; los ELF son PIE y pueden ir a
 * cualquier lado, pero mientras el kernel no reparta ranuras solo hay que darles una fija para que
 * el escritorio y una app abierta a la vez no se pisen. Mismos valores que tenia mod.ld. */
static const struct { const char *name; unsigned base; } mod_slot[] = {
    { "GUI.SYS",      0x300000 }, { "PONG.APP",     0x400000 }, { "CALC.APP",     0x410000 },
    { "FILES.APP",    0x420000 }, { "YAAI.APP",     0x440000 }, { "BASHTERM.APP", 0x450000 },
    { "TINYCORE.APP", 0x460000 }, { "NET.APP",      0x470000 }, { "DOOM.APP",     0x480000 },
    { "PKG.APP",      0x490000 }, { "FORO.APP",     0x4D0000 }, { "IA.APP",       0x4E0000 },
    { "INSTALL.APP",  0x4F0000 }, { "PLAY.APP",     0x500000 }, { "SAY.APP",      0x510000 },
    { "COSMOS.APP",   0x540000 }, { "BN.APP",       0x550000 }, { "EDITOR.APP",   0x560000 },
#ifdef __x86_64__
    /* 0007: estas eran ELF sin ranura y caian todas en la generica 0x400000, encima de PONG: abrir dos a la vez
     * pisaba el codigo de la otra. (El kernel de 32 bits no carga ELF de 64: no las necesita y no le caben.) */
    { "MEZCLA.APP",   0x580000 }, { "C64.APP",      0x590000 }, { "TECLA.APP",    0x5A0000 },
    { "CONFIG.APP",   0x5B0000 }, { "MIDI.APP",     0x5C0000 },
#endif
};

static unsigned slot_de(const char *name)
{
    const char *b = name;
    unsigned i, k;
    for (i = 0; name[i]; i++)                      /* quitar "SYS:" u otra unidad delante */
        if (name[i] == ':') b = name + i + 1;
    for (i = 0; i < sizeof mod_slot / sizeof mod_slot[0]; i++) {
        for (k = 0; b[k] && mod_slot[i].name[k] && b[k] == mod_slot[i].name[k]; k++) { }
        if (!b[k] && !mod_slot[i].name[k]) return mod_slot[i].base;
    }
    return 0;
}

/* Carga "SYS:name" en la direccion que dice su cabecera y lo ejecuta. base != 0 solo se usa si
 * el modulo no declara direccion. */
int mod_exec(const char *name, unsigned int base)
{
    struct modhdr probe;
    char *dst;
    const struct modhdr *h;
    unsigned int total = 0;
    int n;
    int (*entry)(const struct kapi *);

    n = sys_read(name, (char *)&probe, (int)sizeof probe, &total);
    if (n < 0)
        return MODERR_NOFILE;

    /* Modulo ELF: lo cargamos con elf64_load. Scratch = un banco de RAM prestado (no una direccion fija),
     * porque el layout del archivo ELF no es la imagen en memoria. El driver se compila PIE con gcc normal. */
    if (is_elf(&probe, n)) {
        unsigned long long sc;
        unsigned long entry_addr;
        int r;
        if (base == 0) base = slot_de(name);  /* PIE: no trae base; se la damos por nombre */
        if (base == 0) base = 0x400000u;      /* desconocido: ranura generica de app */
        if (base < 0x300000u || base + MOD_MAX > 0xF00000u || (base & 0xFFF))
            return MODERR_BADHDR;
        sc = ram_api(RAM_ALLOC, 0, 1, "ELFLOAD");
        if (!sc)
            return MODERR_NOMEM;
        total = 0;
        n = sys_read(name, (char *)(unsigned long)sc, (int)ELF_SCRATCH, &total);
        if (n < 0 || total == 0) { ram_api(RAM_FREE, sc, 0, 0); return MODERR_NOFILE; }
        r = elf64_load((const unsigned char *)(unsigned long)sc, total,
                       (void *)(unsigned long)base, MOD_MAX, &entry_addr);
        ram_api(RAM_FREE, sc, 0, 0);
        if (r)
            return MODERR_BADHDR;
        entry = (int (*)(const struct kapi *))entry_addr;
        return entry(&kernel_api);
    }

    if (n < (int)sizeof probe || probe.magic != 0x4D424350u)
        return MODERR_BADHDR;
    if (probe.reserved)
        base = probe.reserved;
    if (base < 0x300000u || base + MOD_MAX > 0xF00000u || (base & 0xFFF))
        return MODERR_BADHDR;
    dst = (char *)(unsigned long)base;
    h = (const struct modhdr *)dst;
    n = sys_read(name, dst, (int)MOD_MAX, &total);
    if (n < 0)
        return MODERR_NOFILE;
    if (total > MOD_MAX)
        return MODERR_TOOBIG;
    if (n < (int)sizeof *h || h->magic != 0x4D424350u || h->end < base + (unsigned)n ||
        h->end > base + MOD_MAX || h->entry < base || h->entry >= base + (unsigned)n)
        return MODERR_BADHDR;
    memset(dst + n, 0, h->end - (base + (unsigned)n));
    entry = (int (*)(const struct kapi *))(unsigned long)h->entry;
    return entry(&kernel_api);
}
