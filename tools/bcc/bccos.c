/* bccos.c - BCC dentro de BASIC-OS (store/BCC.BIN): pide un archivo .C de la particion, lo compila y guarda el
 * programa en HDn.1:/APPS/NOMBRE.BIN (luego se corre desde PKG con su numero en la lista).
 *
 * Memoria (BCC.BIN se carga en 0x9000000 como cualquier programa de la tienda):
 *   0x9800000 - 0xAE00000  monticulo del compilador (22 MB)
 *   0xAE00000 - 0xAF00000  pila propia (1 MB; la del kernel es de 32 KB y el analizador es recursivo)
 *   0xAF00000 - 0xB000000  el .BIN que sale (1 MB)
 *   0xB200000 - 0xB250000  buffers del escritor FAT (fatw.h, igual que PKG)
 */
#include "kapi.h"
#include "mod_head.h"

typedef unsigned short u16;
typedef unsigned int u32;
void *memset(void *dst, int c, unsigned long n);
void *memcpy(void *dst, const void *src, unsigned long n);
unsigned long strlen(const char *s);

static const struct kapi *K;
static char *plat_read(const char *path, int *len);
static void plat_msg(const char *s);
static char *gen;                                    /* ver compilar(): el archivo "(BCC)" */
static int genlen;

#include "bcc.c"

#define MEM_LO     0x9800000ul
#define MEM_HI     0xAE00000ul
#define STACK_TOP  0xAF00000ul
#define OUT_ADDR   0xAF00000ul
#define OUT_MAX    0x100000
#define NEED_RAM   0xB300000ull
#include "sys/fatw.h"

struct bootinfo { u32 magic; u16 w, h, pitch; u8 bpp, gfx; u32 fb; u8 rs, rp, gs, gp, bs, bp; u16 e820n; u16 extkb; } __attribute__((packed));
struct e820 { u64 base, len; u32 type, attr; } __attribute__((packed));
#define BI ((const struct bootinfo *)0x6000)
#define E8 ((const struct e820 *)0x6020)

static u64 ram_end(void)
{
    u64 end = 0;
    int i;
    if (BI->e820n) {
        for (i = 0; i < BI->e820n; i++)
            if (E8[i].type == 1 && E8[i].base <= 0x4000000ull && E8[i].base + E8[i].len > 0x4000000ull)
                end = E8[i].base + E8[i].len;
    } else
        end = ((u64)BI->extkb + 1024) * 1024;
    return end;
}

static void pr(const char *s) { K->print(s); }
static void prnum(long v) { char b[24]; sfmt_num(b, v); pr(b); }
static void plat_msg(const char *s) { pr(s); }

static char *plat_read(const char *path, int *len)
{
    unsigned total = 0;
    char tmp[16], *buf;
    int n;
    if (gen && path[0] == '(' && path[1] == 'B') {   /* el que junta varios .c (ver compilar) */
        buf = zalloc((long)genlen + 1);
        memcpy(buf, gen, (unsigned long)genlen + 1);
        *len = genlen;
        return buf;
    }
    n = K->read(path, tmp, 0, &total);
    if (n < 0)
        return 0;
    buf = zalloc((long)total + 1);
    n = K->read(path, buf, (int)total, &total);
    if (n < 0)
        return 0;
    buf[n] = 0;
    *len = n;
    return buf;
}

static int readline(char *buf, int max)
{
    int len = 0;
    K->esc();
    for (;;) {
        int c = K->poll();
        if (!c) {
            if (K->esc()) { pr("\n"); return -1; }
            K->sleep(5);
            continue;
        }
        if (c == '\r' || c == '\n') { pr("\n"); buf[len] = 0; return len; }
        if ((c == 8 || c == 127 || c == 20) && len) { len--; pr("\b \b"); continue; }
        if (c >= 32 && c < 127 && len < max - 1) {
            char s[2];
            buf[len++] = (char)c;
            s[0] = (char)c; s[1] = 0;
            pr(s);
        }
    }
}

/* corre fn con la pila nueva (rsi = tope) */
int bcc_on_stack(int (*fn)(void), unsigned long top);
__asm__(".text\n.globl bcc_on_stack\nbcc_on_stack:\n"
        "push %rbp\nmov %rsp, %rbp\nmov %rsi, %rsp\ncall *%rdi\nmov %rbp, %rsp\npop %rbp\nret\n");

static char src[200];
static int out_len;

/* memoria de trabajo: un banco de 32 MB prestado por el kernel (BCC.BIN es reubicable y no toca la zona fija
 * 0x9000000). Las direcciones de arriba se usan como desplazamientos dentro del banco; sin bancos (kernel viejo),
 * las fijas de siempre. */
static unsigned long bank;
#define BMEM(a) ((a) - MEM_LO + (bank ? bank : MEM_LO))

static int do_compile(void)
{
    return bcc_compile(src, (u8 *)BMEM(OUT_ADDR), OUT_MAX, &out_len, (char *)BMEM(MEM_LO), (long)(MEM_HI - MEM_LO));
}

static void out_name(char *name, const char *path)
{
    int i, last = 0, k = 0;
    for (i = 0; path[i]; i++)
        if (path[i] == ':' || path[i] == '/' || path[i] == '\\') last = i + 1;
    for (i = last; path[i] && path[i] != '.' && k < 8; i++) {
        char c = path[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        name[k++] = c;
    }
    name[k] = 0;
    scat(name + k, ".BIN");
}

/* ---- la forma de bos-gcc: BCC hola.c [b.c ...] [-o HOLA.BIN] [-DX=1] [-IHD0.1:/INC] [-O2] ----
 * Varios .c se compilan juntos (BCC no tiene enlazador aparte: es como si uno incluyera a los otros, asi que dos
 * "static" con el mismo nombre en archivos distintos chocan). Sin disco en la ruta se busca en la carpeta de casa,
 * en /SRC y en la raiz. -o sin disco: va a /APPS del disco del primer .c (asi sale en PKG). */
#define MAXSRC 16
static char genbuf[1024 + MAXSRC * 112];             /* el archivo "(BCC)" que junta los .c y los -D */
static void scopy(char *d, const char *s, int max) { int i; for (i = 0; s[i] && i < max - 1; i++) d[i] = s[i]; d[i] = 0; }

static int tok(const char **pp, char *w, int max)    /* palabra de la linea de ordenes; "con espacios" vale */
{
    const char *p = *pp;
    int n = 0, q = 0;
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) { *pp = p; return 0; }
    while (*p && (q || (*p != ' ' && *p != '\t'))) {
        if (*p == '"') { q = !q; p++; continue; }
        if (n < max - 1) w[n++] = *p;
        p++;
    }
    w[n] = 0;
    *pp = p;
    return 1;
}

static int existe(const char *spec)
{
    unsigned total = 0;
    char t[4];
    return K->read(spec, t, 0, &total) >= 0;
}
/* ruta completa de un .c: tal cual si trae disco; si no, casa, /SRC y la raiz */
static int resolver(const char *n, char *o, int max)
{
    static const char *const pre[] = { "HD0.1:/HOME/BOS/", "HD0.1:/SRC/", "HD0.1:/", "HD1.1:/", 0 };
    int i;
    for (i = 0; n[i]; i++) if (n[i] == ':') { scopy(o, n, max); return existe(o); }
    for (i = 0; pre[i]; i++) {
        o[0] = 0;
        if (slen(pre[i]) + slen(n) >= (unsigned)max) continue;
        scat(scat(o, pre[i]), n);
        if (existe(o)) return 1;
    }
    scopy(o, n, max);
    return 0;
}

static int compilar(const char *linea)
{
    static char srcs[MAXSRC][96], incs[8][96], defs[1024], out[96], w[128];
    int nsrc = 0, ninc = 0, i, r;
    const char *p = linea;
    unsigned t0;
    char name[16], *o;
    defs[0] = 0; out[0] = 0;
    while (tok(&p, w, sizeof w)) {
        if (w[0] == '-') {
            /* -o NOMBRE. En BASIC todo sale en MAYUSCULAS: "-O" suelto tambien es la salida; -O2/-Os/-O1 es optimizar */
            if ((w[1] == 'o' || w[1] == 'O') && !w[2]) {
                if (tok(&p, w, sizeof w)) scopy(out, w, sizeof out);
            } else if (w[1] == 'o' && w[2]) {
                scopy(out, w + 2, sizeof out);
            } else if (w[1] == 'D' || w[1] == 'U') {
                char *d = defs + slen(defs);
                const char *v = w + 2;
                int k;
                if ((unsigned)(d - defs) + slen(w) + 16 >= sizeof defs) continue;
                if (w[1] == 'U') { d = scat(scat(d, "#undef "), v); scat(d, "\n"); continue; }
                d = scat(d, "#define ");
                for (k = 0; v[k] && v[k] != '='; k++) *d++ = v[k];
                *d++ = ' ';
                *d = 0;
                d = scat(d, v[k] == '=' ? v + k + 1 : "1");
                scat(d, "\n");
            } else if (w[1] == 'I' && ninc < 8) {
                const char *d = w[2] ? w + 2 : (tok(&p, w, sizeof w) ? w : "");
                int n = slen(d);
                scopy(incs[ninc], d, sizeof incs[0] - 2);
                if (n && d[n - 1] != '/' && d[n - 1] != ':') scat(incs[ninc], "/");
                ninc++;
            } else if (w[1] == 'c') {
                pr("BCC: -c no hace falta: BCC compila y enlaza todo junto (pasale todos los .c)\n");
            }                               /* -O, -g, -W..., -std=... : se aceptan y no cambian nada */
            continue;
        }
        if (nsrc >= MAXSRC) { pr("BCC: demasiados archivos (16 como mucho)\n"); return 1; }
        if (!resolver(w, srcs[nsrc], sizeof srcs[0])) { pr("BCC: no encuentro "); pr(w); pr("\n"); return 1; }
        nsrc++;
    }
    if (!nsrc) { pr("BCC: falta el archivo .c (BCC \"hola.c -o HOLA.BIN\")\n"); return 1; }

    /* lo que se compila: los -D y un #include de cada .c */
    bcc_nincdirs = 0;
    for (i = 0; i < ninc; i++) bcc_incdirs[bcc_nincdirs++] = incs[i];
    if (nsrc == 1 && !defs[0]) {
        scopy(src, srcs[0], sizeof src);
        gen = 0;
    } else {
        gen = genbuf;
        gen[0] = 0;
        o = scat(gen, defs);
        for (i = 0; i < nsrc; i++) { o = scat(scat(scat(o, "#include \""), srcs[i]), "\"\n"); }
        genlen = slen(gen);
        scopy(src, "(BCC)", sizeof src);
    }

    /* adonde va */
    if (!out[0]) out_name(out, srcs[0]);
    for (i = 0; out[i] && out[i] != ':'; i++) ;
    if (!out[i]) {                                  /* sin disco: /APPS del disco del primer .c */
        char d[96];
        int k;
        for (k = 0; srcs[0][k] && srcs[0][k] != ':'; k++) d[k] = srcs[0][k];
        d[k] = 0;
        if (!srcs[0][k]) scopy(d, "HD0.1", sizeof d);
        out_name(name, out);
        out[0] = 0;
        scat(scat(scat(out, d), ":/APPS/"), name);
    }
    out_name(name, out);

    pr("Compilando "); pr(nsrc == 1 ? srcs[0] : "varios archivos"); pr(" ...\n");
    t0 = K->ms();
    r = bcc_on_stack(do_compile, BMEM(STACK_TOP));
    gen = 0;
    if (r) { pr(errbuf); pr("\n"); return 1; }
    pr("Listo: "); prnum(out_len); pr(" bytes, "); prnum((long)(K->ms() - t0)); pr(" ms\n");
    if (K->ver >= 10 && K->fsop) {
        r = K->fsop(FSOP_WRITE, out, (const void *)BMEM(OUT_ADDR), (unsigned long long)out_len, 0);
        if (r < 0) {                                /* quiza falta la carpeta */
            char dir[96];
            int k, last = -1;
            for (k = 0; out[k]; k++) if (out[k] == '/') last = k;
            if (last > 0) {
                for (k = 0; k < last && k < 95; k++) dir[k] = out[k];
                dir[k] = 0;
                K->fsop(FSOP_MKDIR, dir, 0, 0, 0);
                r = K->fsop(FSOP_WRITE, out, (const void *)BMEM(OUT_ADDR), (unsigned long long)out_len, 0);
            }
        }
        if (r < 0) { pr("BCC: no pude escribir "); pr(out); pr("\n"); return 1; }
        pr("Guardado en "); pr(out); pr(" (reubicable: corre con RUNBIN, desde PKG o desde su icono)\n");
        return 0;
    }
    if (!fw.ok) { pr("(no hay disco FAT16 de la BIOS donde guardarlo)\n"); return 1; }
    r = fw_save(name, (const u8 *)BMEM(OUT_ADDR), (u32)out_len);
    if (r) { pr("BCC: no pude guardarlo en el disco (codigo "); prnum(r); pr(")\n"); return 1; }
    {   char sp[64]; fw_spec(sp, name); pr("Guardado en "); pr(sp); pr("\n"); }
    return 0;
}

int mod_main(const struct kapi *k)
{
    int r = 0;
    K = k;
    bank = 0;
    if (K->ver >= 7 && K->ram) {
        bank = (unsigned long)K->ram(RAM_ALLOC, 0, 1, "BCC");
        if (!bank) { pr("BCC: no hay un banco de RAM libre (32 MB; mira RAM en BASIC)\n"); return 1; }
    } else if (ram_end() < NEED_RAM) {
        pr("BCC necesita ~180 MB de RAM (en QEMU: -m 256)\n");
        return 1;
    }
    fw_init();
    if (K->args && K->args[0]) {                    /* BCC "hola.c -o HOLA.BIN": de una vez, como bos-gcc */
        r = compilar(K->args);
    } else {
        pr("\nBCC " BCC_VERSION " - el compilador de C de BASIC-OS (como bos-gcc: archivos.c -o NOMBRE.BIN -DX -IDIR)\n");
        for (;;) {
            pr("\nbcc> ");
            if (readline(src, sizeof src) <= 0)
                break;
            {   static char linea[96];
                scopy(linea, src, sizeof linea);
                compilar(linea); }
        }
    }
    if (bank) K->ram(RAM_FREE, bank, 0, 0);
    return r;
}
