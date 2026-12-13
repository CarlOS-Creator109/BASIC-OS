/* libc.c - la biblioteca estandar de C de BASIC-OS.
 *
 * Objetivo: que codigo C ajeno (empezando por las bibliotecas de NetSurf) compile SIN editarlo.
 * Por eso los nombres son los estandar (malloc, snprintf, strlen...), no prefijos propios.
 *
 * - memset/memcpy/memmove/memcmp/strlen NO estan aqui: vienen de lib.c, que ya enlaza cada modulo.
 * - Todo va sobre el Kapi: memoria con K->ram (bancos de 32 MB), archivos con los descriptores
 *   (K->f_open... kapi v11), salida con K->print.
 * - Solo enteros: los modulos se compilan con -mgeneral-regs-only (sin FPU/SSE). Nada de double.
 */
#include "kapi.h"
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#include <limits.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/select.h>
#include <sys/utsname.h>
#include <dirent.h>
#include <locale.h>
#include <getopt.h>
#include <iconv.h>
#include <signal.h>
#include <errno.h>
#include <time.h>
#include <bos.h>

static const struct kapi *K;
int errno;

/* ======================================================================== ctype */

int isascii(int c)  { return c >= 0 && c < 128; }
int isdigit(int c)  { return c >= '0' && c <= '9'; }
int islower(int c)  { return c >= 'a' && c <= 'z'; }
int isupper(int c)  { return c >= 'A' && c <= 'Z'; }
int isalpha(int c)  { return islower(c) || isupper(c); }
int isalnum(int c)  { return isalpha(c) || isdigit(c); }
int isxdigit(int c) { return isdigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
int isspace(int c)  { return c == ' ' || (c >= '\t' && c <= '\r'); }
int isblank(int c)  { return c == ' ' || c == '\t'; }
int iscntrl(int c)  { return (c >= 0 && c < 32) || c == 127; }
int isprint(int c)  { return c >= 32 && c < 127; }
int isgraph(int c)  { return c > 32 && c < 127; }
int ispunct(int c)  { return isgraph(c) && !isalnum(c); }
int tolower(int c)  { return isupper(c) ? c + 32 : c; }
int toupper(int c)  { return islower(c) ? c - 32 : c; }

/* ======================================================================== string */

void *memchr(const void *s, int c, size_t n)
{
    const unsigned char *p = (const unsigned char *)s;
    size_t i;
    for (i = 0; i < n; i++) if (p[i] == (unsigned char)c) return (void *)(p + i);
    return 0;
}

size_t strnlen(const char *s, size_t max) { size_t n = 0; while (n < max && s[n]) n++; return n; }

char *strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++) != 0) ; return r; }

char *strncpy(char *d, const char *s, size_t n)
{
    size_t i = 0;
    for (; i < n && s[i]; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = 0;
    return d;
}

size_t strlcpy(char *d, const char *s, size_t n)
{
    size_t len = strlen(s);
    if (n) { size_t c = len < n - 1 ? len : n - 1; memcpy(d, s, c); d[c] = 0; }
    return len;
}

char *strcat(char *d, const char *s) { strcpy(d + strlen(d), s); return d; }

char *strncat(char *d, const char *s, size_t n)
{
    char *e = d + strlen(d);
    size_t i = 0;
    for (; i < n && s[i]; i++) e[i] = s[i];
    e[i] = 0;
    return d;
}

size_t strlcat(char *d, const char *s, size_t n)
{
    size_t dl = strnlen(d, n);
    if (dl == n) return n + strlen(s);
    return dl + strlcpy(d + dl, s, n - dl);
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        if (a[i] != b[i]) return (int)(unsigned char)a[i] - (int)(unsigned char)b[i];
        if (!a[i]) break;
    }
    return 0;
}

int strcoll(const char *a, const char *b) { return strcmp(a, b); }

int strcasecmp(const char *a, const char *b)
{
    while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { a++; b++; }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

int strncasecmp(const char *a, const char *b, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        int x = tolower((unsigned char)a[i]), y = tolower((unsigned char)b[i]);
        if (x != y) return x - y;
        if (!x) break;
    }
    return 0;
}

char *strchr(const char *s, int c)
{
    for (; *s; s++) if (*s == (char)c) return (char *)s;
    return c ? 0 : (char *)s;
}

char *strrchr(const char *s, int c)
{
    const char *r = 0;
    for (; *s; s++) if (*s == (char)c) r = s;
    return c ? (char *)r : (char *)s;
}

char *strstr(const char *h, const char *n)
{
    size_t nl = strlen(n);
    if (!nl) return (char *)h;
    for (; *h; h++) if (*h == *n && !strncmp(h, n, nl)) return (char *)h;
    return 0;
}

size_t strspn(const char *s, const char *a) { size_t n = 0; while (s[n] && strchr(a, s[n])) n++; return n; }
size_t strcspn(const char *s, const char *r) { size_t n = 0; while (s[n] && !strchr(r, s[n])) n++; return n; }
char *strpbrk(const char *s, const char *a) { s += strcspn(s, a); return *s ? (char *)s : 0; }

char *strtok_r(char *s, const char *delim, char **save)
{
    char *e;
    if (!s) s = *save;
    if (!s) return 0;
    s += strspn(s, delim);
    if (!*s) { *save = 0; return 0; }
    e = s + strcspn(s, delim);
    if (*e) { *e = 0; *save = e + 1; } else *save = 0;
    return s;
}

char *strtok(char *s, const char *delim) { static char *save; return strtok_r(s, delim, &save); }

char *strdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = (char *)malloc(n);
    if (d) memcpy(d, s, n);
    return d;
}

char *strndup(const char *s, size_t n)
{
    size_t l = strnlen(s, n);
    char *d = (char *)malloc(l + 1);
    if (d) { memcpy(d, s, l); d[l] = 0; }
    return d;
}

char *strerror(int e)
{
    switch (e) {
    case 0:       return "Sin error";
    case EPERM:   return "Operacion no permitida";
    case ENOENT:  return "No existe el archivo";
    case EIO:     return "Error de entrada/salida";
    case EBADF:   return "Descriptor no valido";
    case ENOMEM:  return "Sin memoria";
    case EACCES:  return "Permiso denegado";
    case EEXIST:  return "Ya existe";
    case EINVAL:  return "Argumento no valido";
    case EMFILE:  return "Demasiados archivos abiertos";
    case EFBIG:   return "Archivo demasiado grande";
    case ENOSPC:  return "No queda espacio";
    case EROFS:   return "Sistema de archivos de solo lectura";
    case ERANGE:  return "Resultado fuera de rango";
    case ENOSYS:  return "Funcion no implementada";
    default:      return "Error desconocido";
    }
}

/* ======================================================================== memoria
 * Bancos de 32 MB del asignador del sistema (dueno "LIBC"), mas el hueco que sobra del banco TIENDA.
 * Dentro: bloques con etiquetas de limite (cada cabecera sabe el tamano del bloque de atras), listas libres por
 * potencia de dos, y fusion con los vecinos al liberar sin recorrer nada. Un banco que queda vacio se devuelve al
 * sistema (menos el banco TIENDA). Todo lo que quede se devuelve junto en libc_fini con RAM_FREEALL. */

#define ARENA   0x2000000ull                    /* 32 MB = un banco */
#define HDR     32u                             /* cabecera de 32 bytes: el dato queda alineado a 16 */
#define F_USED  1u
#define F_START 2u                              /* primer bloque de su arena */
#define F_HOME  4u                              /* arena del banco TIENDA: no se devuelve */
#define F_MASK  15u
#define NBINS   48

struct blk { size_t size; size_t prev; struct blk *nf, *pf; };   /* size = bytes de datos | banderas */
static struct blk *bins[NBINS];
static int used_home;

#define BSIZE(b)  ((b)->size & ~(size_t)F_MASK)
#define NEXT(b)   ((struct blk *)((char *)(b) + HDR + BSIZE(b)))
#define PREV(b)   ((struct blk *)((char *)(b) - HDR - (b)->prev))

/* El programa vive en sus bancos: el banco TIENDA (0x9000000) si es de los de antes, o los que le presto el kernel si es
 * reubicable (binload.c). El primer heap es lo que sobra de esos bancos tras el programa: uno normal no gasta otro. */
extern char __mod_end[] __attribute__((weak));  /* lo define mod.ld; si no existe vale 0 */
extern char __mod_base[] __attribute__((weak)); /* inicio del programa (mod.ld); se corrige al reubicar */

/* las arenas que pedimos al sistema: se devuelven una por una al terminar (no RAM_FREEALL: puede haber otros
 * programas con libc abiertos a la vez, cada uno con las suyas) */
#define MAXARENA 128
static unsigned long arenas[MAXARENA];
static int narenas;
static void arena_forget(unsigned long a)
{
    int i;
    for (i = 0; i < narenas; i++)
        if (arenas[i] == a) { arenas[i] = arenas[--narenas]; return; }
}

static int bin_of(size_t n) { int b = 63 - __builtin_clzll((unsigned long long)n); return b >= NBINS ? NBINS - 1 : b; }

static void bin_put(struct blk *b)
{
    int i = bin_of(BSIZE(b));
    b->pf = 0;
    b->nf = bins[i];
    if (bins[i]) bins[i]->pf = b;
    bins[i] = b;
}

static void bin_take(struct blk *b)
{
    int i = bin_of(BSIZE(b));
    if (b->pf) b->pf->nf = b->nf; else bins[i] = b->nf;
    if (b->nf) b->nf->pf = b->pf;
}

/* prepara [base, base+bytes) como arena: un bloque libre y un centinela "usado" de tamano 0 al final */
static void make_arena(unsigned long base, size_t bytes, size_t flags)
{
    struct blk *b = (struct blk *)base, *end = (struct blk *)(base + bytes - HDR);
    b->size = (bytes - 2 * HDR) | F_START | flags;
    b->prev = 0;
    end->size = F_USED;
    end->prev = BSIZE(b);
    bin_put(b);
}

static int new_arena(size_t need)
{
    unsigned long long a;
    size_t nb;
    if (!used_home) {
        unsigned long lo = ((unsigned long)__mod_end + 15) & ~15ul;
        unsigned long home_lo = __mod_base ? (unsigned long)__mod_base : 0x9000000ul;
        unsigned long home_hi = home_lo + ((lo - home_lo + ARENA - 1) / ARENA) * ARENA;   /* fin de su ultimo banco */
        used_home = 1;
        if (__mod_end && lo >= home_lo && lo < home_hi && home_hi - lo >= need + 3 * HDR) {
            make_arena(lo, home_hi - lo, F_HOME);
            return 1;
        }
    }
    if (!K || K->ver < 7 || !K->ram || narenas >= MAXARENA) return 0;
    nb = (size_t)((need + 2 * HDR + ARENA - 1) / ARENA);
    a = K->ram(RAM_ALLOC, 0, (unsigned)nb, "LIBC");
    if (!a) return 0;
    arenas[narenas++] = (unsigned long)a;
    make_arena((unsigned long)a, nb * ARENA, 0);
    return 1;
}

void *malloc(size_t n)
{
    int i;
    if (!n) n = 1;
    if (n > ((size_t)1 << 40)) { errno = ENOMEM; return 0; }
    n = (n + 15) & ~(size_t)15;
    for (;;) {
        for (i = bin_of(n); i < NBINS; i++) {
            struct blk *b;
            for (b = bins[i]; b; b = b->nf) {
                size_t sz = BSIZE(b);
                if (sz < n) continue;
                bin_take(b);
                if (sz >= n + HDR + 32) {                  /* partir: lo que sobra queda libre */
                    struct blk *r = (struct blk *)((char *)b + HDR + n);
                    r->size = sz - n - HDR;
                    r->prev = n;
                    NEXT(r)->prev = BSIZE(r);
                    b->size = n | (b->size & F_MASK);
                    bin_put(r);
                }
                b->size |= F_USED;
                return (char *)b + HDR;
            }
        }
        if (!new_arena(n)) { errno = ENOMEM; return 0; }
    }
}

void free(void *p)
{
    struct blk *b, *nx;
    if (!p) return;
    b = (struct blk *)((char *)p - HDR);
    if (!(b->size & F_USED)) return;                    /* doble free: no romper el heap */
    b->size &= ~(size_t)F_USED;
    nx = NEXT(b);
    if (!(nx->size & F_USED)) {                         /* fusionar con el de adelante */
        bin_take(nx);
        b->size += HDR + BSIZE(nx);
        NEXT(b)->prev = BSIZE(b);
    }
    if (!(b->size & F_START)) {                         /* y con el de atras */
        struct blk *pv = PREV(b);
        if (!(pv->size & F_USED)) {
            bin_take(pv);
            pv->size += HDR + BSIZE(b);
            b = pv;
            NEXT(b)->prev = BSIZE(b);
        }
    }
    nx = NEXT(b);
    if ((b->size & F_START) && !(b->size & F_HOME) && BSIZE(nx) == 0 && K && K->ram) {
        arena_forget((unsigned long)b);
        K->ram(RAM_FREE, (unsigned long long)(unsigned long)b, 0, 0);   /* la arena quedo vacia: al sistema */
        return;
    }
    bin_put(b);
}

void *calloc(size_t n, size_t sz)
{
    size_t t = n * sz;
    void *p;
    if (sz && t / sz != n) { errno = ENOMEM; return 0; }     /* desbordamiento */
    p = malloc(t);
    if (p) memset(p, 0, t);
    return p;
}

void *realloc(void *p, size_t n)
{
    struct blk *b, *nx;
    void *q;
    size_t need;
    if (!p) return malloc(n);
    if (!n) { free(p); return 0; }
    b = (struct blk *)((char *)p - HDR);
    need = (n + 15) & ~(size_t)15;
    if (BSIZE(b) >= need) return p;                     /* ya cabe */
    nx = NEXT(b);
    if (!(nx->size & F_USED) && BSIZE(b) + HDR + BSIZE(nx) >= need) {   /* crecer hacia el vecino libre */
        size_t tot;
        bin_take(nx);
        tot = BSIZE(b) + HDR + BSIZE(nx);
        if (tot >= need + HDR + 32) {
            struct blk *r = (struct blk *)((char *)b + HDR + need);
            r->size = tot - need - HDR;
            r->prev = need;
            b->size = need | (b->size & F_MASK);
            NEXT(r)->prev = BSIZE(r);
            bin_put(r);
        } else {
            b->size = tot | (b->size & F_MASK);
            NEXT(b)->prev = BSIZE(b);
        }
        return p;
    }
    q = malloc(n);
    if (!q) return 0;
    memcpy(q, p, BSIZE(b));
    free(p);
    return q;
}

/* ======================================================================== numeros */

int abs(int v) { return v < 0 ? -v : v; }
long labs(long v) { return v < 0 ? -v : v; }
long long llabs(long long v) { return v < 0 ? -v : v; }
div_t div(int a, int b) { div_t r; r.quot = a / b; r.rem = a % b; return r; }
ldiv_t ldiv(long a, long b) { ldiv_t r; r.quot = a / b; r.rem = a % b; return r; }

static int digit_val(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'z') return c - 'a' + 10;
    if (c >= 'A' && c <= 'Z') return c - 'A' + 10;
    return 99;
}

/* el nucleo de toda la familia strto*: devuelve el valor absoluto y si era negativo */
static unsigned long long strto_core(const char *s, char **end, int base, int *neg, int *ovf)
{
    const char *p = s, *start;
    unsigned long long v = 0;
    int any = 0;
    *neg = 0; *ovf = 0;
    while (isspace((unsigned char)*p)) p++;
    if (*p == '-') { *neg = 1; p++; } else if (*p == '+') p++;
    if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X') && isxdigit((unsigned char)p[2])) {
        p += 2; base = 16;
    } else if (base == 0) base = p[0] == '0' ? 8 : 10;
    start = p;
    for (;; p++) {
        int d = digit_val((unsigned char)*p);
        if (d >= base) break;
        if (v > (~0ull - (unsigned)d) / (unsigned)base) *ovf = 1;
        v = v * (unsigned)base + (unsigned)d;
        any = 1;
    }
    if (end) *end = (char *)(any ? p : s);
    (void)start;
    return v;
}

unsigned long long strtoull(const char *s, char **end, int base)
{
    int neg, ovf;
    unsigned long long v = strto_core(s, end, base, &neg, &ovf);
    if (ovf) { errno = ERANGE; return ~0ull; }
    return neg ? (unsigned long long)(-(long long)v) : v;
}

long long strtoll(const char *s, char **end, int base)
{
    int neg, ovf;
    unsigned long long v = strto_core(s, end, base, &neg, &ovf);
    if (ovf || v > (unsigned long long)LLONG_MAX + (unsigned)neg) {
        errno = ERANGE;
        return neg ? LLONG_MIN : LLONG_MAX;
    }
    return neg ? -(long long)v : (long long)v;
}

unsigned long strtoul(const char *s, char **end, int base)
{
    int neg, ovf;
    unsigned long long v = strto_core(s, end, base, &neg, &ovf);
    if (ovf || v > ULONG_MAX) { errno = ERANGE; return ULONG_MAX; }
    return neg ? (unsigned long)(-(long)v) : (unsigned long)v;
}

long strtol(const char *s, char **end, int base)
{
    int neg, ovf;
    unsigned long long v = strto_core(s, end, base, &neg, &ovf);
    if (ovf || v > (unsigned long long)LONG_MAX + (unsigned)neg) {
        errno = ERANGE;
        return neg ? LONG_MIN : LONG_MAX;
    }
    return neg ? -(long)v : (long)v;
}

int atoi(const char *s) { return (int)strtol(s, 0, 10); }
long atol(const char *s) { return strtol(s, 0, 10); }
long long atoll(const char *s) { return strtoll(s, 0, 10); }

/* ======================================================================== qsort / bsearch */

static void swap_bytes(char *a, char *b, size_t n)
{
    while (n--) { char t = *a; *a++ = *b; *b++ = t; }
}

/* shellsort: sin recursion (no se come la pila del modulo) y sin pedir memoria */
void qsort(void *base, size_t n, size_t sz, int (*cmp)(const void *, const void *))
{
    char *a = (char *)base;
    size_t gap, i, j;
    for (gap = n / 2; gap > 0; gap /= 2)
        for (i = gap; i < n; i++)
            for (j = i; j >= gap && cmp(a + (j - gap) * sz, a + j * sz) > 0; j -= gap)
                swap_bytes(a + (j - gap) * sz, a + j * sz, sz);
}

void *bsearch(const void *key, const void *base, size_t n, size_t sz, int (*cmp)(const void *, const void *))
{
    size_t lo = 0, hi = n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const char *e = (const char *)base + mid * sz;
        int c = cmp(key, e);
        if (!c) return (void *)e;
        if (c < 0) hi = mid; else lo = mid + 1;
    }
    return 0;
}

static unsigned long rand_state = 1;
int rand(void) { rand_state = rand_state * 1103515245ul + 12345ul; return (int)((rand_state >> 1) & RAND_MAX); }
void srand(unsigned seed) { rand_state = seed ? seed : 1; }

char *getenv(const char *name) { (void)name; return 0; }

/* ======================================================================== vsnprintf
 * Flags - + espacio # 0, ancho y precision (tambien con *), modificadores hh h l ll z j t,
 * conversiones d i u o x X c s p n %. Sin coma flotante: %f %e %g salen tal cual. */

struct out { char *s; size_t n, len; };

static void put(struct out *o, char c)
{
    if (o->len + 1 < o->n) o->s[o->len] = c;
    o->len++;
}

static void put_pad(struct out *o, char c, int n) { while (n-- > 0) put(o, c); }

static void fmt_num(struct out *o, unsigned long long v, int neg, int base, int upper,
                    int width, int prec, int left, int zero, int plus, int space, int alt)
{
    char buf[72];
    const char *dig = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    int n = 0, len, pre = 0, zeros;
    char sign = neg ? '-' : plus ? '+' : space ? ' ' : 0;
    const char *pfx = "";

    if (!(v == 0 && prec == 0))
        do { buf[n++] = dig[v % (unsigned)base]; v /= (unsigned)base; } while (v);
    if (alt && base == 16 && n && !(n == 1 && buf[0] == '0')) pfx = upper ? "0X" : "0x";
    if (alt && base == 8 && (n == 0 || buf[n - 1] != '0')) buf[n++] = '0';
    zeros = prec > n ? prec - n : 0;
    if (prec >= 0) zero = 0;                               /* con precision el 0 de relleno no cuenta */
    pre = (sign ? 1 : 0) + (int)strlen(pfx);
    len = pre + zeros + n;
    if (!left && !zero) put_pad(o, ' ', width - len);
    if (sign) put(o, sign);
    { const char *p = pfx; while (*p) put(o, *p++); }
    if (!left && zero) put_pad(o, '0', width - len);
    put_pad(o, '0', zeros);
    while (n) put(o, buf[--n]);
    if (left) put_pad(o, ' ', width - len);
}

/* lo pone libc/libm.o; si el programa no la enlaza, %f se escribe tal cual */
extern int libc_fmt_double(char *out, size_t cap, va_list ap, int conv, int prec, int plus, int space, int alt)
    __attribute__((weak));

int vsnprintf(char *s, size_t n, const char *f, va_list ap)
{
    struct out o;
    o.s = s; o.n = n; o.len = 0;

    for (; *f; f++) {
        int left = 0, zero = 0, plus = 0, space = 0, alt = 0, width = 0, prec = -1, lmod = 0;
        if (*f != '%') { put(&o, *f); continue; }
        f++;
        for (;; f++) {                                     /* flags */
            if (*f == '-') left = 1;
            else if (*f == '0') zero = 1;
            else if (*f == '+') plus = 1;
            else if (*f == ' ') space = 1;
            else if (*f == '#') alt = 1;
            else break;
        }
        if (*f == '*') { width = va_arg(ap, int); if (width < 0) { left = 1; width = -width; } f++; }
        else while (isdigit((unsigned char)*f)) width = width * 10 + (*f++ - '0');
        if (*f == '.') {
            f++;
            prec = 0;
            if (*f == '*') { prec = va_arg(ap, int); f++; }
            else while (isdigit((unsigned char)*f)) prec = prec * 10 + (*f++ - '0');
        }
        /* lmod: 0 int, 1 char, 2 short, 3 long, 4 long long, 5 size_t/intmax/ptrdiff (64 bits) */
        if (*f == 'h') { lmod = 2; f++; if (*f == 'h') { lmod = 1; f++; } }
        else if (*f == 'l') { lmod = 3; f++; if (*f == 'l') { lmod = 4; f++; } }
        else if (*f == 'z' || *f == 'j' || *f == 't') { lmod = 5; f++; }

        switch (*f) {
        case 'd': case 'i': {
            long long v;
            if (lmod == 3) v = va_arg(ap, long);
            else if (lmod == 4 || lmod == 5) v = va_arg(ap, long long);
            else v = va_arg(ap, int);
            if (lmod == 1) v = (signed char)v; else if (lmod == 2) v = (short)v;
            fmt_num(&o, v < 0 ? (unsigned long long)(-(v + 1)) + 1 : (unsigned long long)v, v < 0,
                    10, 0, width, prec, left, zero, plus, space, 0);
            break;
        }
        case 'u': case 'o': case 'x': case 'X': {
            unsigned long long v;
            if (lmod == 3) v = va_arg(ap, unsigned long);
            else if (lmod == 4 || lmod == 5) v = va_arg(ap, unsigned long long);
            else v = va_arg(ap, unsigned);
            if (lmod == 1) v = (unsigned char)v; else if (lmod == 2) v = (unsigned short)v;
            fmt_num(&o, v, 0, *f == 'o' ? 8 : *f == 'u' ? 10 : 16, *f == 'X',
                    width, prec, left, zero, 0, 0, alt);
            break;
        }
        case 'p': {
            void *p = va_arg(ap, void *);
            fmt_num(&o, (unsigned long long)(unsigned long)p, 0, 16, 0, width, -1, left, 0, 0, 0, 1);
            break;
        }
        case 'c': {
            int c = va_arg(ap, int);
            if (!left) put_pad(&o, ' ', width - 1);
            put(&o, (char)c);
            if (left) put_pad(&o, ' ', width - 1);
            break;
        }
        case 's': {
            const char *str = va_arg(ap, const char *);
            int l;
            if (!str) str = "(null)";
            l = (int)(prec >= 0 ? strnlen(str, (size_t)prec) : strlen(str));
            if (!left) put_pad(&o, ' ', width - l);
            { int i; for (i = 0; i < l; i++) put(&o, str[i]); }
            if (left) put_pad(&o, ' ', width - l);
            break;
        }
        case 'n': {
            int *np = va_arg(ap, int *);
            if (np) *np = (int)o.len;
            break;
        }
        case '%': put(&o, '%'); break;
        case 0:   f--; break;                                 /* el formato termina en '%' */
        case 'f': case 'F': case 'e': case 'E': case 'g': case 'G':
#ifdef __x86_64__
            int (*volatile fmtd)(char *, size_t, va_list, int, int, int, int, int) = libc_fmt_double;   /* por puntero: un call a un debil ausente (=0) seria relativo y cambiaria con la base */
            if (fmtd) {                            /* coma flotante: la formatea libm.o (con SSE) */
                char tmp[352];
                int l = fmtd(tmp, sizeof tmp, ap, *f, prec, plus, space, alt), k = 0;
                if (l < 0) l = 0;
                if (!left && zero && l && (tmp[0] == '-' || tmp[0] == '+' || tmp[0] == ' ')) { put(&o, tmp[0]); k = 1; width--; }
                if (!left) put_pad(&o, zero && tmp[k] >= '0' && tmp[k] <= '9' ? '0' : ' ', width - (l - k));
                for (; k < l; k++) put(&o, tmp[k]);
                if (left) put_pad(&o, ' ', width - l);
                break;
            }
#endif
            /* sin libm.o no se puede leer un double (la libc va sin SSE) */
            __attribute__((fallthrough));
        default:                                              /* cualquier cosa rara: tal cual */
            put(&o, '%'); put(&o, *f);
            break;
        }
    }
    if (n) o.s[o.len < n ? o.len : n - 1] = 0;
    return (int)o.len;
}

int vsprintf(char *s, const char *f, va_list ap) { return vsnprintf(s, (size_t)INT_MAX, f, ap); }

int snprintf(char *s, size_t n, const char *f, ...)
{ va_list ap; int r; va_start(ap, f); r = vsnprintf(s, n, f, ap); va_end(ap); return r; }

int sprintf(char *s, const char *f, ...)
{ va_list ap; int r; va_start(ap, f); r = vsnprintf(s, (size_t)INT_MAX, f, ap); va_end(ap); return r; }

/* ======================================================================== FILE */

#define FOPEN_MAX_ 8
enum { F_FREE, F_FD, F_CON, F_NUL };

struct _bos_file { int kind, fd, eof, err, unget; };

static struct _bos_file std_files[3] = { { F_NUL, -1, 1, 0, -1 }, { F_CON, -1, 0, 0, -1 }, { F_CON, -1, 0, 0, -1 } };
FILE *stdin  = &std_files[0];
FILE *stdout = &std_files[1];
FILE *stderr = &std_files[2];
static struct _bos_file files[FOPEN_MAX_];

static int fd_errno(int r)
{
    switch (r) {
    case FDERR_NOENT: return ENOENT;
    case FDERR_MANY:  return EMFILE;
    case FDERR_NOMEM: return ENOMEM;
    case FDERR_BIG:   return EFBIG;
    case FDERR_IO:    return EIO;
    default:          return EBADF;
    }
}

/* Rutas de Unix: "/X/Y" se busca en la particion raiz (por defecto HD0.1:), asi el codigo portado puede usar rutas sin
 * dispositivo (y NetSurf, que separa sus rutas con ':', puede tener las suyas). Una ruta con ':' se deja como esta. */
static char root_dev[16] = "HD0.1:";
void libc_set_root(const char *dev)
{
    size_t n = strlen(dev);
    if (n >= sizeof root_dev) return;
    memcpy(root_dev, dev, n + 1);
}
const char *libc_root(void) { return root_dev; }

static const char *xpath(const char *p, char *buf, size_t n)
{
    if (!p || p[0] != '/') return p;
    snprintf(buf, n, "%s%s", root_dev, p);
    return buf;
}
/* Archivos en memoria (libc_memfs): un programa puede traer sus recursos dentro del .BIN (NetSurf: Messages, CSS...).
 * Se buscan antes que el disco, solo para leer. Sus descriptores van de MFD_BASE en adelante; el resto pasa al kernel. */
#define MFD_BASE 0x100000
#define MFD_N    16
static const struct libc_mfile *mf_tab;
static int mf_n;
static struct { const struct libc_mfile *m; long pos; } mfd[MFD_N];
void libc_memfs(const struct libc_mfile *t, int n) { mf_tab = t; mf_n = n; }

static int up(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
/* compara rutas sin mayusculas y con // = / ; pre = 1: basta con que a empiece por la carpeta b */
static int path_eq(const char *a, const char *b, int pre)
{
    for (;;) {
        while (a[0] == '/' && a[1] == '/') a++;
        while (b[0] == '/' && b[1] == '/') b++;
        if (!*b) return pre ? (*a == '/' || !*a) : !*a;
        if (up(*a) != up(*b)) return 0;
        a++; b++;
    }
}
static const struct libc_mfile *mf_find(const char *p)
{
    int i;
    if (!p || !mf_n) return 0;
    if (p[0] != '/' && (p = strchr(p, ':')) != 0) p++;        /* "HD0.1:/NETSURF/x" tambien vale */
    if (!p || p[0] != '/') return 0;
    for (i = 0; i < mf_n; i++) if (path_eq(p, mf_tab[i].path, 0)) return &mf_tab[i];
    return 0;
}
static int mf_isdir(const char *p)
{
    int i;
    if (!p || !mf_n) return 0;
    if (p[0] != '/' && (p = strchr(p, ':')) != 0) p++;
    if (!p || p[0] != '/') return 0;
    for (i = 0; i < mf_n; i++) if (path_eq(mf_tab[i].path, p, 1)) return 1;
    return 0;
}
static int kf_open(const char *p, int m)
{
    char b[300];
    const struct libc_mfile *f = (m & (O_WR | O_RDWR | O_NEW | O_APP)) ? 0 : mf_find(p);
    if (f) {
        int i;
        for (i = 0; i < MFD_N; i++) if (!mfd[i].m) { mfd[i].m = f; mfd[i].pos = 0; return MFD_BASE + i; }
        return FDERR_MANY;
    }
    return K->f_open(xpath(p, b, sizeof b), m);
}
#define MF(fd) ((fd) >= MFD_BASE && (fd) < MFD_BASE + MFD_N && mfd[(fd) - MFD_BASE].m)
static int kf_read(int fd, void *buf, int n)
{
    if (MF(fd)) {
        long left = (long)mfd[fd - MFD_BASE].m->len - mfd[fd - MFD_BASE].pos;
        if (n > left) n = left < 0 ? 0 : (int)left;
        memcpy(buf, (const char *)mfd[fd - MFD_BASE].m->data + mfd[fd - MFD_BASE].pos, (size_t)n);
        mfd[fd - MFD_BASE].pos += n;
        return n;
    }
    return K->f_read(fd, buf, n);
}
static int kf_write(int fd, const void *buf, int n) { return MF(fd) ? FDERR_BADF : K->f_write(fd, buf, n); }
static int kf_seek(int fd, int off, int whence)
{
    if (MF(fd)) {
        long p = whence == SEEK_SET ? off : whence == SEEK_CUR ? mfd[fd - MFD_BASE].pos + off
                                                               : (long)mfd[fd - MFD_BASE].m->len + off;
        if (p < 0) return FDERR_BADF;
        mfd[fd - MFD_BASE].pos = p;
        return (int)p;
    }
    return K->f_seek(fd, off, whence);
}
static int kf_close(int fd)
{
    if (MF(fd)) { mfd[fd - MFD_BASE].m = 0; return 0; }
    return K->f_close(fd);
}
static int kdir(const char *p, kapi_dircb cb) { char b[300]; return K->dir(xpath(p, b, sizeof b), cb); }
static int kfsop(int op, const char *p, const void *d, unsigned long long n, const char *p2)
{
    char b[300], b2[300];
    return K->fsop(op, xpath(p, b, sizeof b), d, n, p2 ? xpath(p2, b2, sizeof b2) : 0);
}

FILE *fopen(const char *path, const char *mode)
{
    int i, m, plus = strchr(mode, '+') != 0, fd;
    FILE *f = 0;
    if (!K || K->ver < 11 || !K->f_open) { errno = ENOSYS; return 0; }
    for (i = 0; i < FOPEN_MAX_; i++) if (files[i].kind == F_FREE) { f = &files[i]; break; }
    if (!f) { errno = EMFILE; return 0; }
    if (mode[0] == 'r')      m = plus ? O_RDWR : O_RD;
    else if (mode[0] == 'w') m = (plus ? O_RDWR : O_WR) | O_NEW;
    else if (mode[0] == 'a') m = (plus ? O_RDWR : O_WR) | O_APP;
    else { errno = EINVAL; return 0; }
    fd = kf_open(path, m);
    if (fd < 0) { errno = fd_errno(fd); return 0; }
    f->kind = F_FD; f->fd = fd; f->eof = f->err = 0; f->unget = -1;
    return f;
}

int fclose(FILE *f)
{
    int r = 0;
    if (!f) return EOF;
    if (f->kind == F_FD) { r = kf_close(f->fd) ? EOF : 0; f->kind = F_FREE; }
    return r;
}

static int con_off;
static char *cap_buf;                              /* lo que se escribio con la consola apagada (hasta 2 MB) */
static size_t cap_len;
#define CAP_MAX (2u << 20)
void libc_console(int on) { con_off = !on; }      /* 0 = stdout/stderr no pintan (el programa usa la pantalla) */
const char *libc_captured(unsigned long *len) { *len = cap_len; return cap_buf; }

static void con_write(const char *p, size_t n)
{
    char buf[257];
    if (con_off) {
        if (!cap_buf) cap_buf = malloc(CAP_MAX);
        if (cap_buf && cap_len < CAP_MAX) {
            size_t c = n > CAP_MAX - cap_len ? CAP_MAX - cap_len : n;
            memcpy(cap_buf + cap_len, p, c);
            cap_len += c;
        }
        return;
    }
    while (n) {
        size_t c = n > 256 ? 256 : n;
        memcpy(buf, p, c);
        buf[c] = 0;
        K->print(buf);
        p += c; n -= c;
    }
}

size_t fwrite(const void *p, size_t sz, size_t n, FILE *f)
{
    size_t total = sz * n;
    if (!f || !total) return 0;
    if (f->kind == F_CON) { if (K) con_write((const char *)p, total); return n; }
    if (f->kind == F_NUL) return n;
    if (f->kind == F_FD) {
        int w = kf_write(f->fd, p, (int)total);
        if (w < 0) { f->err = 1; errno = fd_errno(w); return 0; }
        return (size_t)w / sz;
    }
    return 0;
}

size_t fread(void *p, size_t sz, size_t n, FILE *f)
{
    size_t total = sz * n, got = 0;
    unsigned char *d = (unsigned char *)p;
    if (!f || !total) return 0;
    if (f->kind != F_FD) { f->eof = 1; return 0; }
    if (f->unget >= 0) { d[got++] = (unsigned char)f->unget; f->unget = -1; }
    if (got < total) {
        int r = kf_read(f->fd, d + got, (int)(total - got));
        if (r < 0) { f->err = 1; errno = fd_errno(r); return got / sz; }
        if (r == 0) f->eof = 1;
        got += (size_t)r;
    }
    if (got < total) f->eof = 1;
    return got / sz;
}

int fseek(FILE *f, long off, int whence)
{
    if (!f || f->kind != F_FD) { errno = ESPIPE; return -1; }
    if (kf_seek(f->fd, (int)off, whence) < 0) { errno = EINVAL; return -1; }
    f->eof = 0; f->unget = -1;
    return 0;
}

long ftell(FILE *f)
{
    if (!f || f->kind != F_FD) { errno = ESPIPE; return -1; }
    return (long)kf_seek(f->fd, 0, SEEK_CUR) - (f->unget >= 0 ? 1 : 0);
}

void rewind(FILE *f) { fseek(f, 0, SEEK_SET); if (f) f->err = 0; }
int feof(FILE *f) { return f ? f->eof : 1; }
int ferror(FILE *f) { return f ? f->err : 1; }
void clearerr(FILE *f) { if (f) f->eof = f->err = 0; }
int fflush(FILE *f) { (void)f; return 0; }           /* sin buffer propio: todo va directo */

int fgetc(FILE *f) { unsigned char c; return fread(&c, 1, 1, f) == 1 ? c : EOF; }
int getc(FILE *f) { return fgetc(f); }
int getchar(void) { return fgetc(stdin); }
int ungetc(int c, FILE *f) { if (!f || c == EOF) return EOF; f->unget = c & 255; f->eof = 0; return c & 255; }

char *fgets(char *s, int n, FILE *f)
{
    int i = 0, c;
    if (n <= 0) return 0;
    while (i < n - 1 && (c = fgetc(f)) != EOF) {
        s[i++] = (char)c;
        if (c == '\n') break;
    }
    if (!i) return 0;
    s[i] = 0;
    return s;
}

int fputc(int c, FILE *f) { unsigned char b = (unsigned char)c; return fwrite(&b, 1, 1, f) == 1 ? b : EOF; }
int putc(int c, FILE *f) { return fputc(c, f); }
int putchar(int c) { return fputc(c, stdout); }
int fputs(const char *s, FILE *f) { size_t l = strlen(s); return fwrite(s, 1, l, f) == l ? 0 : EOF; }
int puts(const char *s) { if (fputs(s, stdout) == EOF) return EOF; return fputc('\n', stdout) == EOF ? EOF : 0; }

int vfprintf(FILE *f, const char *fmt, va_list ap)
{
    char small[512];
    va_list ap2;
    int n;
    va_copy(ap2, ap);
    n = vsnprintf(small, sizeof small, fmt, ap);
    if (n < (int)sizeof small) fwrite(small, 1, (size_t)n, f);
    else {                                              /* no cupo: se arma en memoria dinamica */
        char *big = (char *)malloc((size_t)n + 1);
        if (big) { vsnprintf(big, (size_t)n + 1, fmt, ap2); fwrite(big, 1, (size_t)n, f); free(big); }
    }
    va_end(ap2);
    return n;
}

int vprintf(const char *fmt, va_list ap) { return vfprintf(stdout, fmt, ap); }

int fprintf(FILE *f, const char *fmt, ...)
{ va_list ap; int r; va_start(ap, fmt); r = vfprintf(f, fmt, ap); va_end(ap); return r; }

int printf(const char *fmt, ...)
{ va_list ap; int r; va_start(ap, fmt); r = vfprintf(stdout, fmt, ap); va_end(ap); return r; }

int remove(const char *path)
{
    if (!K || K->ver < 9 || !K->fsop) { errno = ENOSYS; return -1; }
    return kfsop(FSOP_REMOVE, path, 0, 0, 0) ? (errno = ENOENT, -1) : 0;
}

int rename(const char *from, const char *to)
{
    if (!K || K->ver < 9 || !K->fsop) { errno = ENOSYS; return -1; }
    return kfsop(FSOP_RENAME, from, 0, 0, to) ? (errno = ENOENT, -1) : 0;
}

/* ======================================================================== POSIX minimo (unistd.h, fcntl.h)
 * Descriptores POSIX: 0 = entrada (vacia), 1 y 2 = consola, 3 en adelante = descriptor del kernel + 3. */

#define PX_CREAT  0100
#define PX_EXCL   0200
#define PX_TRUNC  01000
#define PX_APPEND 02000

static int kfd(int fd) { return fd >= 3 ? fd - 3 : -1; }

int open(const char *path, int flags, ...)
{
    int acc = flags & 3, m, fd;
    if (!K || K->ver < 11 || !K->f_open) { errno = ENOSYS; return -1; }
    m = acc == 0 ? O_RD : acc == 1 ? O_WR : O_RDWR;
    if (flags & PX_APPEND) m |= O_APP;
    if (flags & PX_TRUNC) m |= O_NEW;
    fd = kf_open(path, m);
    if (fd >= 0 && (flags & PX_EXCL) && (flags & PX_CREAT)) { kf_close(fd); errno = EEXIST; return -1; }
    if (fd == FDERR_NOENT && (flags & PX_CREAT))
        fd = kf_open(path, m | O_NEW);
    if (fd < 0) { errno = fd_errno(fd); return -1; }
    return fd + 3;
}

int creat(const char *path, unsigned mode) { (void)mode; return open(path, 1 | PX_CREAT | PX_TRUNC); }

ssize_t read(int fd, void *buf, size_t n)
{
    int r;
    if (fd == 0) return 0;
    if (kfd(fd) < 0 || !K) { errno = EBADF; return -1; }
    r = kf_read(kfd(fd), buf, n > INT_MAX ? INT_MAX : (int)n);
    if (r < 0) { errno = fd_errno(r); return -1; }
    return r;
}

ssize_t write(int fd, const void *buf, size_t n)
{
    int r;
    if (fd == 1 || fd == 2) { con_write((const char *)buf, n); return (ssize_t)n; }
    if (kfd(fd) < 0 || !K) { errno = EBADF; return -1; }
    r = kf_write(kfd(fd), buf, n > INT_MAX ? INT_MAX : (int)n);
    if (r < 0) { errno = fd_errno(r); return -1; }
    return r;
}

off_t lseek(int fd, off_t off, int whence)
{
    int r;
    if (kfd(fd) < 0 || !K) { errno = fd < 3 && fd >= 0 ? ESPIPE : EBADF; return -1; }
    r = kf_seek(kfd(fd), (int)off, whence);
    if (r < 0) { errno = EINVAL; return -1; }
    return r;
}

int close(int fd)
{
    if (fd >= 0 && fd < 3) return 0;
    if (kfd(fd) < 0 || !K) { errno = EBADF; return -1; }
    if (kf_close(kfd(fd))) { errno = EIO; return -1; }
    return 0;
}

ssize_t pread(int fd, void *buf, size_t n, off_t off)
{
    off_t old = lseek(fd, 0, SEEK_CUR);
    ssize_t r;
    if (old < 0 || lseek(fd, off, SEEK_SET) < 0) return -1;
    r = read(fd, buf, n);
    lseek(fd, old, SEEK_SET);
    return r;
}

ssize_t pwrite(int fd, const void *buf, size_t n, off_t off)
{
    off_t old = lseek(fd, 0, SEEK_CUR);
    ssize_t r;
    if (old < 0 || lseek(fd, off, SEEK_SET) < 0) return -1;
    r = write(fd, buf, n);
    lseek(fd, old, SEEK_SET);
    return r;
}

int unlink(const char *path) { return remove(path); }
int rmdir(const char *path) { return remove(path); }

int access(const char *path, int mode)
{
    int fd;
    (void)mode;
    if (!K || K->ver < 11 || !K->f_open) { errno = ENOSYS; return -1; }
    fd = kf_open(path, O_RD);
    if (fd < 0) { errno = fd_errno(fd); return -1; }
    kf_close(fd);
    return 0;
}

int ftruncate(int fd, off_t len) { (void)fd; (void)len; errno = ENOSYS; return -1; }
unsigned sleep(unsigned sec) { if (K) K->sleep((int)(sec * 1000)); return 0; }
int usleep(unsigned usec) { if (K) K->sleep((int)((usec + 999) / 1000)); return 0; }
pid_t getpid(void) { return 1; }
int isatty(int fd) { return fd >= 0 && fd < 3; }
char *getcwd(char *buf, size_t n) { if (!buf || n < 2) { errno = ERANGE; return 0; } buf[0] = '/'; buf[1] = 0; return buf; }

void perror(const char *s)
{
    if (s && *s) fprintf(stderr, "%s: ", s);
    fprintf(stderr, "%s\n", strerror(errno));
}

/* relojes: milisegundos del kernel desde el arranque */
int clock_gettime(int id, struct timespec *ts)
{
    unsigned ms = K ? K->ms() : 0;
    (void)id;
    if (!ts) { errno = EINVAL; return -1; }
    ts->tv_sec = ms / 1000;
    ts->tv_nsec = (long)(ms % 1000) * 1000000L;
    return 0;
}

int gettimeofday(struct timeval *tv, void *tz)
{
    unsigned ms = K ? K->ms() : 0;
    (void)tz;
    if (tv) { tv->tv_sec = ms / 1000; tv->tv_usec = (long)(ms % 1000) * 1000L; }
    return 0;
}

int nanosleep(const struct timespec *req, struct timespec *rem)
{
    if (!req) { errno = EINVAL; return -1; }
    if (K) K->sleep((int)(req->tv_sec * 1000 + (req->tv_nsec + 999999) / 1000000));
    if (rem) rem->tv_sec = rem->tv_nsec = 0;
    return 0;
}

/* ======================================================================== stat, carpetas, uname, locale, getopt */

static unsigned dir_cnt;
static int dir_is_dir;
static void dir_probe(const char *name, unsigned size, int isdir) { (void)name; (void)size; (void)isdir; dir_cnt++; }

int stat(const char *path, struct stat *st)
{
    int fd;
    if (!K || K->ver < 11 || !K->f_open) { errno = ENOSYS; return -1; }
    memset(st, 0, sizeof *st);
    st->st_nlink = 1;
    st->st_blksize = 512;
    fd = kf_open(path, O_RD);
    if (fd >= 0) {
        int n = kf_seek(fd, 0, SEEK_END);
        kf_close(fd);
        st->st_mode = S_IFREG | 0644;
        st->st_size = n < 0 ? 0 : n;
        st->st_blocks = (st->st_size + 511) / 512;
        return 0;
    }
    dir_cnt = 0;
    if (mf_isdir(path) || (K->dir && kdir(path, dir_probe) >= 0)) {   /* se pudo listar: es carpeta */
        st->st_mode = S_IFDIR | 0755;
        return 0;
    }
    (void)dir_is_dir;
    errno = ENOENT;
    return -1;
}

int lstat(const char *path, struct stat *st) { return stat(path, st); }

int fstat(int fd, struct stat *st)
{
    off_t old, end;
    memset(st, 0, sizeof *st);
    if (fd >= 0 && fd < 3) { st->st_mode = 0020000; return 0; }      /* consola: dispositivo de caracteres */
    old = lseek(fd, 0, SEEK_CUR);
    if (old < 0) return -1;
    end = lseek(fd, 0, SEEK_END);
    lseek(fd, old, SEEK_SET);
    st->st_mode = S_IFREG | 0644;
    st->st_size = end;
    st->st_nlink = 1;
    return 0;
}

int mkdir(const char *path, unsigned mode)
{
    (void)mode;
    if (!K || K->ver < 9 || !K->fsop) { errno = ENOSYS; return -1; }
    return kfsop(FSOP_MKDIR, path, 0, 0, 0) ? (errno = EEXIST, -1) : 0;
}

/* carpetas: K->dir llama a una funcion por entrada; se guardan todas al abrir */
struct _bos_dir { int n, pos; struct dirent *e; };
static struct _bos_dir *dir_fill;
static void dir_add(const char *name, unsigned size, int isdir)
{
    struct _bos_dir *d = dir_fill;
    struct dirent *ne;
    (void)size;
    if (!d) return;
    ne = realloc(d->e, (size_t)(d->n + 1) * sizeof *ne);
    if (!ne) return;
    d->e = ne;
    memset(&ne[d->n], 0, sizeof *ne);
    strncpy(ne[d->n].d_name, name, sizeof ne[d->n].d_name - 1);
    ne[d->n].d_type = isdir ? DT_DIR : DT_REG;
    ne[d->n].d_ino = (ino_t)(d->n + 1);
    d->n++;
}

DIR *opendir(const char *path)
{
    struct _bos_dir *d;
    if (!K || !K->dir) { errno = ENOSYS; return 0; }
    d = calloc(1, sizeof *d);
    if (!d) { errno = ENOMEM; return 0; }
    dir_fill = d;
    if (kdir(path, dir_add) < 0) { dir_fill = 0; free(d->e); free(d); errno = ENOENT; return 0; }
    dir_fill = 0;
    return d;
}

struct dirent *readdir(DIR *d) { return d && d->pos < d->n ? &d->e[d->pos++] : 0; }
void rewinddir(DIR *d) { if (d) d->pos = 0; }
int closedir(DIR *d) { if (!d) return -1; free(d->e); free(d); return 0; }

int uname(struct utsname *u)
{
    memset(u, 0, sizeof *u);
    strcpy(u->sysname, "BASIC-OS");
    strcpy(u->nodename, "basic-os");
    strcpy(u->release, "1.3");
    strcpy(u->version, "PC BASIC");
    strcpy(u->machine, sizeof(void *) == 8 ? "x86_64" : "i686");
    return 0;
}

char *realpath(const char *path, char *out)
{
    size_t n = strlen(path);
    if (!out) out = malloc(n + 1);
    if (!out) { errno = ENOMEM; return 0; }
    memcpy(out, path, n + 1);
    return out;
}

static char c_locale[] = "C";
static struct lconv c_lconv = { ".", "", "" };
char *setlocale(int cat, const char *loc) { (void)cat; return (!loc || !*loc || !strcmp(loc, "C") || !strcmp(loc, "POSIX")) ? c_locale : 0; }
struct lconv *localeconv(void) { return &c_lconv; }

int select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *t)
{
    (void)n;
    if (r) FD_ZERO(r);
    if (w) FD_ZERO(w);
    if (e) FD_ZERO(e);
    if (t && K) K->sleep((int)(t->tv_sec * 1000 + t->tv_usec / 1000));
    return 0;
}

char *strcasestr(const char *h, const char *n)
{
    size_t l = strlen(n);
    for (; *h; h++)
        if (!strncasecmp(h, n, l)) return (char *)h;
    return l ? 0 : (char *)h;
}

char *strchrnul(const char *s, int c)
{
    while (*s && *s != (char)c) s++;
    return (char *)s;
}

/* getopt / getopt_long (sin permutar argumentos) */
char *optarg;
int optind = 1, opterr = 1, optopt;
static int opt_pos;

int getopt_long(int argc, char *const argv[], const char *opts, const struct option *lo, int *idx)
{
    const char *a, *p;
    optarg = 0;
    if (optind >= argc || !(a = argv[optind]) || a[0] != '-' || !a[1]) return -1;
    if (!strcmp(a, "--")) { optind++; return -1; }
    if (a[1] == '-' && lo) {
        const char *name = a + 2, *eq = strchr(name, '=');
        size_t nl = eq ? (size_t)(eq - name) : strlen(name);
        int i;
        optind++;
        for (i = 0; lo[i].name; i++)
            if (strlen(lo[i].name) == nl && !strncmp(lo[i].name, name, nl)) {
                if (idx) *idx = i;
                if (lo[i].has_arg != no_argument) {
                    if (eq) optarg = (char *)eq + 1;
                    else if (lo[i].has_arg == required_argument) {
                        if (optind >= argc) return '?';
                        optarg = argv[optind++];
                    }
                }
                if (lo[i].flag) { *lo[i].flag = lo[i].val; return 0; }
                return lo[i].val;
            }
        return '?';
    }
    if (!opt_pos) opt_pos = 1;
    optopt = a[opt_pos];
    p = strchr(opts, optopt);
    if (!p || optopt == ':') {
        if (!a[++opt_pos]) { optind++; opt_pos = 0; }
        return '?';
    }
    if (p[1] == ':') {
        if (a[opt_pos + 1]) optarg = (char *)a + opt_pos + 1;
        else if (optind + 1 < argc) optarg = argv[++optind];
        else { optind++; opt_pos = 0; return p[2] == ':' ? optopt : '?'; }
        optind++; opt_pos = 0;
        return optopt;
    }
    if (!a[++opt_pos]) { optind++; opt_pos = 0; }
    return optopt;
}

int getopt(int argc, char *const argv[], const char *opts) { return getopt_long(argc, argv, opts, 0, 0); }

/* iconv minimo: UTF-8, ASCII, LATIN1 (ISO-8859-1; WINDOWS-1252 se trata igual) y UCS-4/UTF-32 (orden de la maquina) */
enum { CS_BAD, CS_UTF8, CS_ASCII, CS_LATIN1, CS_UCS4 };
static int cs_kind(const char *n)
{
    char b[24];
    int i, j = 0;
    for (i = 0; n[i] && j < 23; i++) {
        char c = (char)toupper((unsigned char)n[i]);
        if (c == '/') break;                 /* //TRANSLIT, //IGNORE */
        if (c != '-' && c != '_') b[j++] = c;
    }
    b[j] = 0;
    if (!strcmp(b, "UTF8")) return CS_UTF8;
    if (!strcmp(b, "ASCII") || !strcmp(b, "USASCII") || !strcmp(b, "ANSIX3.41968")) return CS_ASCII;
    if (!strcmp(b, "ISO88591") || !strcmp(b, "LATIN1") || !strcmp(b, "WINDOWS1252") || !strcmp(b, "CP1252")) return CS_LATIN1;
    if (!strcmp(b, "UCS4") || !strcmp(b, "UTF32") || !strcmp(b, "UCS4LE") || !strcmp(b, "UTF32LE") || !strcmp(b, "UCS4INTERNAL")) return CS_UCS4;
    return CS_BAD;
}

iconv_t iconv_open(const char *to, const char *from)
{
    int t = cs_kind(to), f = cs_kind(from);
    if (t == CS_BAD || f == CS_BAD) { errno = EINVAL; return (iconv_t)-1; }
    return (iconv_t)(unsigned long)(t * 8 + f);
}

int iconv_close(iconv_t cd) { (void)cd; return 0; }

static int dec_utf8(const unsigned char *p, size_t n, unsigned *cp)
{
    unsigned c = p[0];
    int len, i;
    if (c < 0x80) { *cp = c; return 1; }
    len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : -1;
    if (len < 0) return -1;
    if ((size_t)len > n) return 0;
    c &= 0x3F >> (len - 1);
    for (i = 1; i < len; i++) {
        if ((p[i] & 0xC0) != 0x80) return -1;
        c = (c << 6) | (p[i] & 0x3F);
    }
    *cp = c;
    return len;
}

size_t iconv(iconv_t cd, char **in, size_t *inleft, char **out, size_t *outleft)
{
    int t = (int)((unsigned long)cd / 8), f = (int)((unsigned long)cd % 8);
    size_t done = 0;
    if (!in || !*in) return 0;               /* reiniciar estado: no hay estado */
    while (*inleft) {
        unsigned cp;
        int used, w;
        unsigned char o[4];
        const unsigned char *p = (const unsigned char *)*in;
        if (f == CS_UTF8) {
            used = dec_utf8(p, *inleft, &cp);
            if (used == 0) { errno = EINVAL; return (size_t)-1; }
            if (used < 0) { errno = EILSEQ; return (size_t)-1; }
        } else if (f == CS_UCS4) {
            if (*inleft < 4) { errno = EINVAL; return (size_t)-1; }
            memcpy(&cp, p, 4); used = 4;
        } else { cp = p[0]; used = 1; if (f == CS_ASCII && cp > 127) { errno = EILSEQ; return (size_t)-1; } }
        if (t == CS_UTF8) {
            if (cp < 0x80) { o[0] = (unsigned char)cp; w = 1; }
            else if (cp < 0x800) { o[0] = (unsigned char)(0xC0 | cp >> 6); o[1] = (unsigned char)(0x80 | (cp & 63)); w = 2; }
            else if (cp < 0x10000) { o[0] = (unsigned char)(0xE0 | cp >> 12); o[1] = (unsigned char)(0x80 | ((cp >> 6) & 63)); o[2] = (unsigned char)(0x80 | (cp & 63)); w = 3; }
            else { o[0] = (unsigned char)(0xF0 | cp >> 18); o[1] = (unsigned char)(0x80 | ((cp >> 12) & 63)); o[2] = (unsigned char)(0x80 | ((cp >> 6) & 63)); o[3] = (unsigned char)(0x80 | (cp & 63)); w = 4; }
        } else if (t == CS_UCS4) { memcpy(o, &cp, 4); w = 4; }
        else {
            unsigned lim = t == CS_ASCII ? 127 : 255;
            o[0] = (unsigned char)(cp > lim ? '?' : cp); w = 1;
            if (cp > lim) done++;
        }
        if (*outleft < (size_t)w) { errno = E2BIG; return (size_t)-1; }
        memcpy(*out, o, (size_t)w);
        *out += w; *outleft -= (size_t)w;
        *in += used; *inleft -= (size_t)used;
    }
    return done;
}

sighandler_t signal(int sig, sighandler_t h) { (void)sig; (void)h; return SIG_DFL; }
int raise(int sig) { (void)sig; return 0; }

/* ======================================================================== dup, fdopen, setbuf, ctime, strftime */
int dup(int fd) { if (fd >= 0 && fd < 3) return fd; errno = ENOSYS; return -1; }

FILE *fdopen(int fd, const char *mode)
{
    int i;
    (void)mode;
    if (fd == 1) return stdout;
    if (fd == 2) return stderr;
    if (fd == 0) return stdin;
    if (fd < 3) { errno = EBADF; return 0; }
    for (i = 0; i < FOPEN_MAX_; i++)
        if (files[i].kind == F_FREE) {
            files[i].kind = F_FD; files[i].fd = fd - 3; files[i].eof = files[i].err = 0; files[i].unget = -1;
            return &files[i];
        }
    errno = EMFILE;
    return 0;
}

void setbuf(FILE *f, char *buf) { (void)f; (void)buf; }
int setvbuf(FILE *f, char *buf, int mode, size_t size) { (void)f; (void)buf; (void)mode; (void)size; return 0; }

static const char *const wday_s[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
static const char *const wday_l[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char *const mon_s[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
static const char *const mon_l[12] = { "January", "February", "March", "April", "May", "June", "July", "August",
                                       "September", "October", "November", "December" };

size_t strftime(char *out, size_t max, const char *fmt, const struct tm *t)
{
    size_t n = 0;
    char tmp[64];
    if (!max) return 0;
    for (; *fmt; fmt++) {
        const char *add = tmp;
        if (*fmt != '%') { tmp[0] = *fmt; tmp[1] = 0; }
        else {
            fmt++;
            if (*fmt == 'E' || *fmt == 'O') fmt++;
            switch (*fmt) {
            case 'a': add = wday_s[(unsigned)t->tm_wday % 7]; break;
            case 'A': add = wday_l[(unsigned)t->tm_wday % 7]; break;
            case 'b': case 'h': add = mon_s[(unsigned)t->tm_mon % 12]; break;
            case 'B': add = mon_l[(unsigned)t->tm_mon % 12]; break;
            case 'd': snprintf(tmp, sizeof tmp, "%02d", t->tm_mday); break;
            case 'e': snprintf(tmp, sizeof tmp, "%2d", t->tm_mday); break;
            case 'H': snprintf(tmp, sizeof tmp, "%02d", t->tm_hour); break;
            case 'I': snprintf(tmp, sizeof tmp, "%02d", t->tm_hour % 12 ? t->tm_hour % 12 : 12); break;
            case 'j': snprintf(tmp, sizeof tmp, "%03d", t->tm_yday + 1); break;
            case 'm': snprintf(tmp, sizeof tmp, "%02d", t->tm_mon + 1); break;
            case 'M': snprintf(tmp, sizeof tmp, "%02d", t->tm_min); break;
            case 'p': add = t->tm_hour < 12 ? "AM" : "PM"; break;
            case 'S': snprintf(tmp, sizeof tmp, "%02d", t->tm_sec); break;
            case 'y': snprintf(tmp, sizeof tmp, "%02d", (t->tm_year + 1900) % 100); break;
            case 'Y': snprintf(tmp, sizeof tmp, "%d", t->tm_year + 1900); break;
            case 'Z': add = "GMT"; break;
            case 'z': add = "+0000"; break;
            case 's': snprintf(tmp, sizeof tmp, "%ld", (long)mktime((struct tm *)t)); break;
            case 'T': snprintf(tmp, sizeof tmp, "%02d:%02d:%02d", t->tm_hour, t->tm_min, t->tm_sec); break;
            case 'R': snprintf(tmp, sizeof tmp, "%02d:%02d", t->tm_hour, t->tm_min); break;
            case 'D': case 'x': snprintf(tmp, sizeof tmp, "%02d/%02d/%02d", t->tm_mon + 1, t->tm_mday, (t->tm_year + 1900) % 100); break;
            case 'F': snprintf(tmp, sizeof tmp, "%d-%02d-%02d", t->tm_year + 1900, t->tm_mon + 1, t->tm_mday); break;
            case 'X': snprintf(tmp, sizeof tmp, "%02d:%02d:%02d", t->tm_hour, t->tm_min, t->tm_sec); break;
            case 'c': snprintf(tmp, sizeof tmp, "%s %s %2d %02d:%02d:%02d %d", wday_s[(unsigned)t->tm_wday % 7],
                               mon_s[(unsigned)t->tm_mon % 12], t->tm_mday, t->tm_hour, t->tm_min, t->tm_sec, t->tm_year + 1900); break;
            case 'n': add = "\n"; break;
            case 't': add = "\t"; break;
            case '%': add = "%"; break;
            default: tmp[0] = '%'; tmp[1] = *fmt; tmp[2] = 0; if (!*fmt) fmt--; break;
            }
        }
        while (*add) { if (n + 1 >= max) return 0; out[n++] = *add++; }
    }
    out[n] = 0;
    return n;
}

char *asctime(const struct tm *t)
{
    static char buf[32];
    strftime(buf, sizeof buf, "%c\n", t);
    return buf;
}
char *ctime(const time_t *t) { return asctime(localtime(t)); }

/* ======================================================================== sscanf (enteros y cadenas; sin coma flotante) */
int vsscanf(const char *str, const char *fmt, va_list ap)
{
    const char *s = str;
    int count = 0;
    while (*fmt) {
        int skip = 0, width = 0, size = 0;  /* size: -2 hh, -1 h, 0 int, 1 l, 2 ll */
        if (isspace((unsigned char)*fmt)) { while (isspace((unsigned char)*s)) s++; fmt++; continue; }
        if (*fmt != '%') { if (*s != *fmt) break; s++; fmt++; continue; }
        fmt++;
        if (*fmt == '%') { if (*s != '%') break; s++; fmt++; continue; }
        if (*fmt == '*') { skip = 1; fmt++; }
        while (isdigit((unsigned char)*fmt)) width = width * 10 + (*fmt++ - '0');
        for (;;) {
            if (*fmt == 'h') { size--; fmt++; }
            else if (*fmt == 'l') { size++; fmt++; }
            else if (*fmt == 'z' || *fmt == 'j' || *fmt == 't') { size = 1; fmt++; }
            else break;
        }
        if (*fmt == 'n') { if (!skip) *va_arg(ap, int *) = (int)(s - str); fmt++; continue; }
        if (!*s) return count ? count : -1;
        if (*fmt == 'c') {
            int n = width ? width : 1, i;
            char *d = skip ? 0 : va_arg(ap, char *);
            for (i = 0; i < n; i++) { if (!s[i]) return count; if (d) d[i] = s[i]; }
            s += n; fmt++; if (!skip) count++;
            continue;
        }
        if (*fmt == 's' || *fmt == '[') {
            char set[256];
            int neg = 0, i, n = 0;
            char *d;
            memset(set, 0, sizeof set);
            if (*fmt == 's') {
                while (isspace((unsigned char)*s)) s++;
                for (i = 1; i < 256; i++) set[i] = !isspace(i);
                fmt++;
            } else {
                fmt++;
                if (*fmt == '^') { neg = 1; fmt++; }
                if (*fmt == ']') { set[']'] = 1; fmt++; }
                while (*fmt && *fmt != ']') {
                    if (fmt[1] == '-' && fmt[2] && fmt[2] != ']') { for (i = (unsigned char)fmt[0]; i <= (unsigned char)fmt[2]; i++) set[i] = 1; fmt += 3; }
                    else set[(unsigned char)*fmt++] = 1;
                }
                if (*fmt == ']') fmt++;
                if (neg) for (i = 1; i < 256; i++) set[i] = !set[i];
                set[0] = 0;
            }
            d = skip ? 0 : va_arg(ap, char *);
            while (*s && set[(unsigned char)*s] && (!width || n < width)) { if (d) d[n] = *s; n++; s++; }
            if (!n) break;
            if (d) { d[n] = 0; count++; }
            continue;
        }
        {   /* enteros */
            int base = 10, neg = 0, any = 0, isp = 0;
            unsigned long long v = 0;
            char c = *fmt++;
            const char *start;
            if (c == 'x' || c == 'X') base = 16;
            else if (c == 'o') base = 8;
            else if (c == 'i') base = 0;
            else if (c == 'p') { base = 16; isp = 1; }
            else if (c != 'd' && c != 'u') break;
            while (isspace((unsigned char)*s)) s++;
            start = s;
            if (*s == '-' || *s == '+') { neg = *s == '-'; s++; }
            if ((base == 16 || base == 0) && s[0] == '0' && (s[1] == 'x' || s[1] == 'X') && isxdigit((unsigned char)s[2])) { s += 2; base = 16; }
            else if (base == 0) base = s[0] == '0' ? 8 : 10;
            for (;;) {
                int dv = digit_val(*s);
                if (dv < 0 || dv >= base || (width && s - start >= width)) break;
                v = v * (unsigned)base + (unsigned)dv; s++; any = 1;
            }
            if (!any) break;
            if (neg) v = (unsigned long long)(-(long long)v);
            if (!skip) {
                if (isp) *va_arg(ap, void **) = (void *)(unsigned long)v;
                else if (size <= -2) *va_arg(ap, char *) = (char)v;
                else if (size == -1) *va_arg(ap, short *) = (short)v;
                else if (size == 0) *va_arg(ap, int *) = (int)v;
                else if (size == 1) *va_arg(ap, long *) = (long)v;
                else *va_arg(ap, long long *) = (long long)v;
                count++;
            }
        }
    }
    return count;
}

int sscanf(const char *s, const char *fmt, ...) { va_list ap; int r; va_start(ap, fmt); r = vsscanf(s, fmt, ap); va_end(ap); return r; }

/* ======================================================================== tiempo
 * Todavia no hay reloj de calendario: time() = segundos desde el arranque (cuenta desde 1970). */

time_t time(time_t *t) { time_t v = K ? (time_t)(K->ms() / 1000) : 0; if (t) *t = v; return v; }
clock_t clock(void) { return K ? (clock_t)K->ms() : 0; }

struct tm *gmtime(const time_t *t)
{
    static struct tm r;
    long s = (long)*t, days = s / 86400, rem = s % 86400;
    long z, era, doe, yoe, y, doy, mp, d, m;
    if (rem < 0) { rem += 86400; days--; }
    r.tm_hour = (int)(rem / 3600); r.tm_min = (int)(rem % 3600 / 60); r.tm_sec = (int)(rem % 60);
    r.tm_wday = (int)((days + 4) % 7); if (r.tm_wday < 0) r.tm_wday += 7;
    /* fecha civil a partir de los dias (algoritmo de Howard Hinnant, solo enteros) */
    z = days + 719468;
    era = (z >= 0 ? z : z - 146096) / 146097;
    doe = z - era * 146097;
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = yoe + era * 400;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y += m <= 2;
    r.tm_mday = (int)d; r.tm_mon = (int)m - 1; r.tm_year = (int)y - 1900;
    r.tm_yday = (int)(doy >= 306 ? doy - 306 : doy + 59 + ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0));
    r.tm_isdst = 0;
    return &r;
}

struct tm *localtime(const time_t *t) { return gmtime(t); }

time_t mktime(struct tm *tm)
{
    long y = tm->tm_year + 1900, m = tm->tm_mon + 1, era, yoe, doy, doe, days;
    y -= m <= 2;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = y - era * 400;
    doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + tm->tm_mday - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    days = era * 146097 + doe - 719468;
    return (time_t)(days * 86400 + tm->tm_hour * 3600 + tm->tm_min * 60 + tm->tm_sec);
}

/* ======================================================================== arranque y salida (crt0) */

#define ATEXIT_MAX 16
static void (*atexit_fns[ATEXIT_MAX])(void);
static int natexit;
static void *exit_jb[5];                            /* para __builtin_setjmp / __builtin_longjmp */
static int exit_code, in_main;

int atexit(void (*fn)(void))
{
    if (natexit >= ATEXIT_MAX) return -1;
    atexit_fns[natexit++] = fn;
    return 0;
}

void libc_init(const struct kapi *k)
{
    int i;
    K = k;
    errno = 0;
    memset(bins, 0, sizeof bins);
    used_home = 0;
    natexit = 0;
    for (i = 0; i < FOPEN_MAX_; i++) files[i].kind = F_FREE;
}

const struct kapi *libc_kapi(void) { return K; }

void libc_fini(void)
{
    int i;
    while (natexit > 0) atexit_fns[--natexit]();
    for (i = 0; i < FOPEN_MAX_; i++) if (files[i].kind == F_FD) fclose(&files[i]);
    if (K && K->ver >= 7 && K->ram)                     /* toda la memoria de malloc (solo la nuestra) */
        while (narenas > 0) K->ram(RAM_FREE, (unsigned long long)arenas[--narenas], 0, 0);
    narenas = 0;
    memset(bins, 0, sizeof bins);
    used_home = 0;
    memset(mfd, 0, sizeof mfd);
    mf_n = 0;
    cap_buf = 0; cap_len = 0; con_off = 0;             /* el registro vivia en un banco que ya se devolvio */
}

void exit(int code)
{
    exit_code = code;
    if (in_main) __builtin_longjmp(exit_jb, 1);
    for (;;) if (K) K->sleep(1000);                /* exit sin libc_start: no hay a donde volver */
}

void abort(void)
{
    if (K) K->print("\nabort()\n");
    exit(134);
}

void __bos_assert(const char *expr, const char *file, int line, const char *fn)
{
    fprintf(stderr, "\nassert fallo: %s\n  en %s:%d (%s)\n", expr, file, line, fn);
    abort();
}

/* argv sale de K->args (lo que se escribio tras el comando), partido por espacios.
 * argv[0] = "programa"; las comillas agrupan palabras. */
#define ARGV_MAX 32
static char argbuf[256];
static char *argvv[ARGV_MAX + 1];

static int split_args(void)
{
    int argc = 0, i = 0, j = 0;
    const char *a = (K && K->args) ? K->args : "";
    argvv[argc++] = "programa";
    while (a[i] && j < (int)sizeof argbuf - 1 && argc < ARGV_MAX) {
        int q = 0;
        while (a[i] == ' ') i++;
        if (!a[i]) break;
        argvv[argc++] = &argbuf[j];
        if (a[i] == '"') { q = 1; i++; }
        while (a[i] && (q ? a[i] != '"' : a[i] != ' ') && j < (int)sizeof argbuf - 1) argbuf[j++] = a[i++];
        if (q && a[i] == '"') i++;
        argbuf[j++] = 0;
    }
    argvv[argc] = 0;
    return argc;
}

/* enciende SSE (los kernels nuevos ya lo dejan encendido; esto es por si el programa corre en uno viejo) */
static void sse_on(void)
{
    unsigned long c;
    unsigned mx = 0x1F80;
    __asm__ volatile("mov %%cr0, %0" : "=r"(c));
    c &= ~((1ul << 2) | (1ul << 3));
    c |= 1ul << 1;
    __asm__ volatile("mov %0, %%cr0" : : "r"(c) : "memory");
    __asm__ volatile("mov %%cr4, %0" : "=r"(c));
    c |= (1ul << 9) | (1ul << 10);
    __asm__ volatile("mov %0, %%cr4" : : "r"(c) : "memory");
    __asm__ volatile("ldmxcsr %0" : : "m"(mx));
}

extern void (*__init_array_start[])(void) __attribute__((weak));
extern void (*__init_array_end[])(void) __attribute__((weak));

/* arranque en dos partes, para programas que siguen vivos despues de mod_main (una ventana con su propia tarea):
 *   libc_boot()       SSE, libc y constructores
 *   libc_call_main()  llama a main con exit() funcionando (en la pila de quien la llame: puede ser otra tarea)
 *   libc_fini()       al final: cierra archivos y devuelve toda la memoria */
void libc_boot(const struct kapi *k)
{
    sse_on();
    libc_init(k);
    if (__init_array_start && __init_array_end) {      /* constructores de C, como cualquier libc */
        void (**f)(void);
        for (f = __init_array_start; f < __init_array_end; f++)
            if (*f && *f != (void (*)(void))-1) (*f)();
    }
}

int libc_call_main(int (*main_fn)(int, char **), int argc, char **argv)
{
    int r;
    if (!argv) { argc = split_args(); argv = argvv; }
    in_main = 1;
    if (__builtin_setjmp(exit_jb) == 0)
        r = main_fn(argc, argv);
    else
        r = exit_code;
    in_main = 0;
    return r;
}

int libc_start(const struct kapi *k, int (*main_fn)(int, char **))
{
    int r;
    libc_boot(k);
    r = libc_call_main(main_fn, 0, 0);
    libc_fini();
    return r;
}

/* versiones reentrantes: no hay zonas horarias, local = UTC */
struct tm *gmtime_r(const time_t *t, struct tm *out) { *out = *gmtime(t); return out; }
struct tm *localtime_r(const time_t *t, struct tm *out) { *out = *localtime(t); return out; }

/* setjmp/longjmp (setjmp.h): jmp_buf = rbx, rbp, r12, r13, r14, r15, rsp de despues de volver, direccion de vuelta.
 * longjmp(b, 0) devuelve 1, como pide C. */
__asm__(
    ".pushsection .text\n"
    ".globl setjmp\n.globl _setjmp\n.type setjmp,@function\n.type _setjmp,@function\n"
    "setjmp:\n_setjmp:\n"
    "    movq %rbx, 0(%rdi)\n    movq %rbp, 8(%rdi)\n    movq %r12, 16(%rdi)\n    movq %r13, 24(%rdi)\n"
    "    movq %r14, 32(%rdi)\n    movq %r15, 40(%rdi)\n"
    "    leaq 8(%rsp), %rdx\n    movq %rdx, 48(%rdi)\n"
    "    movq (%rsp), %rdx\n    movq %rdx, 56(%rdi)\n"
    "    xorl %eax, %eax\n    ret\n"
    ".globl longjmp\n.globl _longjmp\n.type longjmp,@function\n.type _longjmp,@function\n"
    "longjmp:\n_longjmp:\n"
    "    movl %esi, %eax\n    testl %eax, %eax\n    jnz 1f\n    incl %eax\n1:\n"
    "    movq 0(%rdi), %rbx\n    movq 8(%rdi), %rbp\n    movq 16(%rdi), %r12\n    movq 24(%rdi), %r13\n"
    "    movq 32(%rdi), %r14\n    movq 40(%rdi), %r15\n    movq 48(%rdi), %rsp\n"
    "    jmpq *56(%rdi)\n"
    ".popsection\n"
);
