/* binload.c - programas de la tienda (.BIN) REUBICABLES: cada uno en sus propios bancos de RAM.
 *
 * Antes todo .BIN se enlazaba a 0x9000000 y vivia en el banco TIENDA: solo cabia uno a la vez (por eso el aviso binwin)
 * y PKG, PLAY o FORO no podian usar esa memoria mientras habia una ventana abierta. Ahora un .BIN puede traer al final
 * una tabla de reubicacion (la hace tools/mkreloc comparando dos enlaces del mismo programa, a 0x9000000 y a
 * 0x19000000). El kernel le presta bancos libres con el nombre del programa (como los ELF PIE de elfmod.c, que se
 * cargan donde el kernel diga), lo copia ahi, suma el desplazamiento a cada direccion de la tabla, pone el bss a cero y
 * devuelve donde quedo. Asi pueden estar abiertos NetSurf, un juego y PKG bajando otra cosa, cada uno en lo suyo.
 *
 * Formato (compatible hacia atras): el .BIN normal (cabecera PCBM, enlazado a 0x9000000) y detras
 *     tabla:  desplazamientos de los u32 a corregir, ordenados, como diferencias en LEB128
 *     cola:   u32 'RLOC', u32 cuantos, u32 bytes de la tabla, u32 tamano de la imagen (sin tabla ni cola)
 * Un sistema viejo lo carga en 0x9000000 como siempre: la tabla cae en el bss y se borra.
 * Se corrige el u32 bajo de cada direccion: vale para punteros de 64 bits y para inmediatos de 32 (codigo
 * -mcmodel=small), siempre que el programa quede debajo de 2 GB (los inmediatos con signo); el cargador lo asegura.
 */
#include "kernel.h"
#include "fs.h"
#include "kapi.h"
#include "module.h"
#include "elfmod.h"

#define LINK_BASE 0x9000000u               /* donde se enlazan los .BIN */
#define BANK      0x2000000ull             /* 32 MB */
#define RL_MAGIC  0x434F4C52u              /* 'RLOC' */
#define LIMIT     0x80000000ull            /* los inmediatos de 32 bits con signo no llegan mas arriba */

struct pcbm { u32 magic, end, entry, base; };
struct rltail { u32 magic, count, bytes, img; };

static int has_tail(const u8 *f, unsigned n, struct rltail *t)
{
    if (n < 16 + sizeof *t)
        return 0;
    memcpy(t, f + n - sizeof *t, sizeof *t);
    return t->magic == RL_MAGIC && t->img >= 16 && (u64)t->img + t->bytes + sizeof *t == n;
}

/* corrige la imagen ya copiada en dst (enlazada a LINK_BASE). 0 bien */
static int relocate(u8 *dst, const struct rltail *t)
{
    const u8 *p = dst + t->img, *e = p + t->bytes;
    u32 delta = (u32)((u64)(unsigned long)dst - LINK_BASE), off = 0, i;
    for (i = 0; i < t->count; i++) {
        u32 v = 0;
        int sh = 0;
        for (;;) {                                  /* LEB128: 7 bits por byte, el alto dice "sigue" */
            if (p >= e || sh > 28)
                return -1;
            v |= (u32)(*p & 0x7F) << sh;
            sh += 7;
            if (!(*p++ & 0x80))
                break;
        }
        off += v;
        if ((u64)off + 4 > t->img)
            return -1;
        *(u32 *)(dst + off) += delta;
    }
    return 0;
}

/* ---- el formato nuevo: ELF64 PIE en bancos propios ----
 * El esquema RLOC de arriba funciona, pero necesita enlazar el programa DOS veces (a 0x9000000 y a
 * 0x19000000), una herramienta nuestra (tools/mkreloc) y una cola que solo entiende BASIC-OS. Un ELF PIE
 * trae sus reubicaciones de fabrica, lo produce gcc de un tiron y lo lee cualquier otra cosa.
 *
 * Como elf64_load necesita el archivo en un sitio y la memoria de destino en otro, el archivo se lee a unos
 * bancos de paso; luego elf64_span dice cuanto ocupa de verdad una vez cargado (cuenta el bss, que en un
 * programa grande es bastante mas que el archivo), se reservan los bancos definitivos, se carga ahi y los
 * bancos de paso se devuelven antes de volver: el programa se queda solo con lo suyo.
 * Si el programa ya esta en memoria (lo que PKG acaba de bajar), no hace falta ninguno de paso. */
static int elf_en_bancos(const char *spec, const void *buf, unsigned total, const char *owner,
                         unsigned long long *base, unsigned long long *size, unsigned long long *entry)
{
    const u8 *img;
    u64 paso = 0, pnb = 0, a, nb;
    unsigned long need = 0, ent = 0;
    int n, r;

    if (spec) {
        unsigned leido = 0;
        pnb = (total + BANK - 1) / BANK;
        if (!pnb || pnb > 64)
            return MODERR_TOOBIG;
        paso = ram_api(RAM_ALLOC, 0, (unsigned)pnb, "ELF (leyendo)");
        if (!paso)
            return MODERR_NOMEM;
        n = fs_read(spec, (char *)(unsigned long)paso, (int)(pnb * BANK), &leido);
        if (n < 0 || (unsigned)n != leido) {
            ram_api(RAM_FREE, paso, 0, 0);
            return n < 0 ? MODERR_NOFILE : MODERR_TOOBIG;
        }
        total = leido;
        img = (const u8 *)(unsigned long)paso;
    } else
        img = (const u8 *)buf;

    if (elf64_span(img, total, &need) || !need) {
        if (paso) ram_api(RAM_FREE, paso, 0, 0);
        return MODERR_BADHDR;
    }
    nb = (need + BANK - 1) / BANK;
    if (!nb || nb > 64) {
        if (paso) ram_api(RAM_FREE, paso, 0, 0);
        return MODERR_TOOBIG;
    }
    a = ram_api(RAM_ALLOC, 0, (unsigned)nb, owner && *owner ? owner : "PROGRAMA");
    if (!a || a + nb * BANK > LIMIT) {              /* el mismo tope que los .BIN: codigo de 32 bits debajo de 2 GB */
        if (a) ram_api(RAM_FREE, a, 0, 0);
        if (paso) ram_api(RAM_FREE, paso, 0, 0);
        return MODERR_NOMEM;
    }
    r = elf64_load(img, total, (void *)(unsigned long)a, (unsigned long)(nb * BANK), &ent);
    if (paso) ram_api(RAM_FREE, paso, 0, 0);        /* el archivo ya no hace falta */
    if (r || !ent) {
        ram_api(RAM_FREE, a, 0, 0);
        return MODERR_BADHDR;
    }
    *base = a;
    *size = nb * BANK;
    *entry = ent;
    return 0;
}

/* K->binload: carga un .BIN reubicable en bancos propios (dueno = owner, p. ej. el nombre del programa).
 *   spec != 0: lo lee del disco; si no, lo copia de buf (len bytes), p. ej. lo que PKG acaba de bajar.
 * Devuelve 0 = listo (*base = donde quedo, *size = bytes prestados, *entry = mod_main),
 *          1 = es un .BIN de los de antes (sin tabla): el que llama usa 0x9000000 como siempre,
 *          <0 = MODERR_* */
int bin_load(const char *spec, const void *buf, unsigned len, const char *owner,
             unsigned long long *base, unsigned long long *size, unsigned long long *entry)
{
    struct pcbm h;
    struct rltail t;
    unsigned total = 0, need;
    u64 nb, a;
    u8 *dst;
    int n;
    u8 head[16];
    if (spec) {
        n = fs_read(spec, (char *)head, (int)sizeof head, &total);
        if (n < 0)
            return MODERR_NOFILE;
        if (n < 16)
            return MODERR_BADHDR;
    } else {
        if (!buf || len < 16)
            return MODERR_BADHDR;
        memcpy(head, buf, sizeof head);
        total = len;
    }
    if (is_elf(head, (int)sizeof head))             /* el formato nuevo: ELF64 PIE, sin tabla ni doble enlace */
        return elf_en_bancos(spec, buf, total, owner, base, size, entry);
    memcpy(&h, head, sizeof h);
    if (h.magic != 0x4D424350u || h.base != LINK_BASE || h.end < LINK_BASE + total || h.entry < LINK_BASE)
        return MODERR_BADHDR;
    need = h.end - LINK_BASE;
    nb = (need + BANK - 1) / BANK;
    if (!nb || nb > 64)
        return MODERR_TOOBIG;
    a = ram_api(RAM_ALLOC, 0, (unsigned)nb, owner && *owner ? owner : "PROGRAMA");
    if (!a)
        return MODERR_NOMEM;
    if (a + nb * BANK > LIMIT) {                    /* muy arriba para el codigo de 32 bits: no sirve */
        ram_api(RAM_FREE, a, 0, 0);
        return MODERR_NOMEM;
    }
    dst = (u8 *)(unsigned long)a;
    if (spec) {
        n = fs_read(spec, (char *)dst, (int)(nb * BANK), &total);
        if (n < 0 || (unsigned)n != total) {
            ram_api(RAM_FREE, a, 0, 0);
            return n < 0 ? MODERR_NOFILE : MODERR_TOOBIG;
        }
    } else
        memcpy(dst, buf, total);
    if (!has_tail(dst, total, &t)) {                /* de los de antes: a 0x9000000 */
        ram_api(RAM_FREE, a, 0, 0);
        return 1;
    }
    if (relocate(dst, &t)) {
        ram_api(RAM_FREE, a, 0, 0);
        return MODERR_BADHDR;
    }
    memcpy(&h, dst, sizeof h);                      /* la cabecera tambien se corrigio: ya dice donde quedo */
    if (h.base != (u32)a || h.entry < (u32)a || h.entry >= (u32)a + t.img) {
        ram_api(RAM_FREE, a, 0, 0);
        return MODERR_BADHDR;
    }
    memset(dst + t.img, 0, need - t.img);           /* bss (la tabla de reubicacion tambien se va) */
    *base = a;
    *size = nb * BANK;
    *entry = h.entry;
    return 0;
}

/* ---- ventanas de programas reubicables: el kernel guarda su struct wapp y cambia su stop por uno propio, que al
 * cerrarse la ventana quita sus tareas, llama al stop del programa y devuelve sus bancos. Asi cualquiera (el escritorio,
 * PKG...) puede abrir la ventana sin tener que seguir vivo para limpiar. */
#define MAXADOPT 8
static struct adopt {
    int used;
    unsigned long long mem[2];
    struct wapp app;
    void (*stop)(struct wctx *);
} ad[MAXADOPT];

static void ad_stop(int i, struct wctx *c)
{
    if (!ad[i].used)
        return;
#ifdef __x86_64__
    task_api(TASK_KILLRANGE, (void (*)(void *))(unsigned long)ad[i].mem[0],
             (void *)(unsigned long)(ad[i].mem[0] + ad[i].mem[1]), 0);
#endif
    if (ad[i].stop && c)                            /* c = 0: la ventana ni llego a abrirse */
        ad[i].stop(c);
    ram_api(RAM_FREE, ad[i].mem[0], 0, 0);
    ad[i].used = 0;
}
static void ad0(struct wctx *c) { ad_stop(0, c); }
static void ad1(struct wctx *c) { ad_stop(1, c); }
static void ad2(struct wctx *c) { ad_stop(2, c); }
static void ad3(struct wctx *c) { ad_stop(3, c); }
static void ad4(struct wctx *c) { ad_stop(4, c); }
static void ad5(struct wctx *c) { ad_stop(5, c); }
static void ad6(struct wctx *c) { ad_stop(6, c); }
static void ad7(struct wctx *c) { ad_stop(7, c); }
static void (*const ad_fn[MAXADOPT])(struct wctx *) = { ad0, ad1, ad2, ad3, ad4, ad5, ad6, ad7 };

/* K->binload desde la kapi (un solo puntero: op 0 = cargar, op 1 = soltar lo prestado y sus tareas) */
long bin_api(int op, const char *spec, const void *buf, unsigned len, const char *owner, unsigned long long *out)
{
    if (op == 0) {
        if (!out)
            return MODERR_BADHDR;
        return bin_load(spec, buf, len, owner, &out[0], &out[1], &out[2]);
    }
    if (op == 1) {                                  /* out[0] = base, out[1] = size */
        if (!out || !out[0])
            return -1;
#ifdef __x86_64__
        task_api(TASK_KILLRANGE, (void (*)(void *))(unsigned long)out[0], (void *)(unsigned long)(out[0] + out[1]), 0);
#endif
        return (long)ram_api(RAM_FREE, out[0], 0, 0);
    }
    if (op == 2) {                                  /* buf = la struct wapp que publico; out = lo que dio op 0 */
        int i;
        const struct wapp *a = (const struct wapp *)buf;
        if (!a || !out)
            return 0;
        for (i = 0; i < MAXADOPT; i++)
            if (!ad[i].used) {
                ad[i].used = 1;
                ad[i].mem[0] = out[0];
                ad[i].mem[1] = out[1];
                memcpy(&ad[i].app, a, sizeof *a);
                ad[i].stop = a->stop;
                ad[i].app.stop = ad_fn[i];
                return (long)(unsigned long)&ad[i].app;
            }
        return 0;
    }
    return -1;
}
