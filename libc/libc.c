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
 * Primer hueco que sirva, con fusion al liberar. Las arenas son bancos de 32 MB del asignador del
 * sistema (dueno "LIBC"); si se acaban, se pide otro. Un bloque mas grande que un banco pide varios
 * bancos seguidos. Todo se devuelve junto en libc_fini con RAM_FREEALL. */

#define ARENA   0x2000000ull                    /* 32 MB = un banco */
#define HDR     32u                             /* cabecera de 32 bytes: el dato queda alineado a 16 */

struct blk { size_t size; struct blk *next; size_t free; size_t pad; };
static struct blk *heap;                        /* lista de todos los bloques, de todas las arenas */
static int used_home;                           /* ya usamos el hueco del propio banco TIENDA */

/* Los programas de la tienda viven en el banco 0 (TIENDA, 0x9000000-0xB000000), que ya es suyo entero.
 * Igual que hace BCC, el primer heap es lo que sobra de ese banco tras el programa: asi un programa
 * normal no gasta otro banco (en una maquina de 256 MB solo hay 3 y se acaban rapido). */
#define HOME_LO 0x9000000ul
#define HOME_HI 0xB000000ul
extern char __mod_end[] __attribute__((weak));  /* lo define mod.ld; si no existe vale 0 */

static void link_arena(struct blk *b)
{
    if (!heap) heap = b;
    else { struct blk *t = heap; while (t->next) t = t->next; t->next = b; }
}

static struct blk *home_arena(size_t need)
{
    unsigned long lo = ((unsigned long)__mod_end + 15) & ~15ul;
    struct blk *b;
    if (used_home) return 0;
    used_home = 1;
    if (!__mod_end || lo < HOME_LO || lo >= HOME_HI) return 0;   /* no somos de la tienda */
    if (HOME_HI - lo < need + HDR + 16) return 0;
    b = (struct blk *)lo;
    b->size = (size_t)(HOME_HI - lo) - HDR;
    b->free = 1;
    b->next = 0;
    link_arena(b);
    return b;
}

static struct blk *new_arena(size_t need)
{
    unsigned long long a;
    size_t bytes = need + HDR, nb = (size_t)((bytes + ARENA - 1) / ARENA);
    struct blk *b;
    if ((b = home_arena(need)) != 0) return b;
    if (!K || K->ver < 7 || !K->ram) return 0;
    a = K->ram(RAM_ALLOC, 0, (unsigned)nb, "LIBC");
    if (!a) return 0;
    b = (struct blk *)(unsigned long)a;
    b->size = (size_t)(nb * ARENA) - HDR;
    b->free = 1;
    b->next = 0;
    link_arena(b);
    return b;
}

static int adjacent(const struct blk *a, const struct blk *b)
{
    return (const char *)a + HDR + a->size == (const char *)b;
}

void *malloc(size_t n)
{
    struct blk *b;
    if (!n) n = 1;
    n = (n + 15) & ~(size_t)15;
    for (;;) {
        for (b = heap; b; b = b->next) {
            if (!b->free || b->size < n) continue;
            if (b->size >= n + HDR + 16) {              /* partir: lo que sobra queda libre */
                struct blk *r = (struct blk *)((char *)b + HDR + n);
                r->size = b->size - n - HDR;
                r->free = 1;
                r->next = b->next;
                b->size = n;
                b->next = r;
            }
            b->free = 0;
            return (char *)b + HDR;
        }
        if (!new_arena(n)) { errno = ENOMEM; return 0; }
    }
}

void free(void *p)
{
    struct blk *b, *q;
    if (!p) return;
    b = (struct blk *)((char *)p - HDR);
    b->free = 1;
    for (q = heap; q; q = q->next)                      /* fusionar huecos vecinos de la misma arena */
        while (q->free && q->next && q->next->free && adjacent(q, q->next)) {
            q->size += HDR + q->next->size;
            q->next = q->next->next;
        }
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
    struct blk *b;
    void *q;
    if (!p) return malloc(n);
    if (!n) { free(p); return 0; }
    b = (struct blk *)((char *)p - HDR);
    if (b->size >= n) return p;                         /* ya cabe */
    if (b->next && b->next->free && adjacent(b, b->next) &&
        b->size + HDR + b->next->size >= ((n + 15) & ~(size_t)15)) {   /* crecer hacia el vecino libre */
        b->size += HDR + b->next->size;
        b->next = b->next->next;
        return p;
    }
    q = malloc(n);
    if (!q) return 0;
    memcpy(q, p, b->size);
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
        default:                                              /* %f y cualquier cosa rara: tal cual */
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
    fd = K->f_open(path, m);
    if (fd < 0) { errno = fd_errno(fd); return 0; }
    f->kind = F_FD; f->fd = fd; f->eof = f->err = 0; f->unget = -1;
    return f;
}

int fclose(FILE *f)
{
    int r = 0;
    if (!f) return EOF;
    if (f->kind == F_FD) { r = K->f_close(f->fd) ? EOF : 0; f->kind = F_FREE; }
    return r;
}

static void con_write(const char *p, size_t n)
{
    char buf[257];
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
        int w = K->f_write(f->fd, p, (int)total);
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
        int r = K->f_read(f->fd, d + got, (int)(total - got));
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
    if (K->f_seek(f->fd, (int)off, whence) < 0) { errno = EINVAL; return -1; }
    f->eof = 0; f->unget = -1;
    return 0;
}

long ftell(FILE *f)
{
    if (!f || f->kind != F_FD) { errno = ESPIPE; return -1; }
    return (long)K->f_seek(f->fd, 0, SEEK_CUR) - (f->unget >= 0 ? 1 : 0);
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
    return K->fsop(FSOP_REMOVE, path, 0, 0, 0) ? (errno = ENOENT, -1) : 0;
}

int rename(const char *from, const char *to)
{
    if (!K || K->ver < 9 || !K->fsop) { errno = ENOSYS; return -1; }
    return K->fsop(FSOP_RENAME, from, 0, 0, to) ? (errno = ENOENT, -1) : 0;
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
    fd = K->f_open(path, m);
    if (fd >= 0 && (flags & PX_EXCL) && (flags & PX_CREAT)) { K->f_close(fd); errno = EEXIST; return -1; }
    if (fd == FDERR_NOENT && (flags & PX_CREAT))
        fd = K->f_open(path, m | O_NEW);
    if (fd < 0) { errno = fd_errno(fd); return -1; }
    return fd + 3;
}

int creat(const char *path, unsigned mode) { (void)mode; return open(path, 1 | PX_CREAT | PX_TRUNC); }

ssize_t read(int fd, void *buf, size_t n)
{
    int r;
    if (fd == 0) return 0;
    if (kfd(fd) < 0 || !K) { errno = EBADF; return -1; }
    r = K->f_read(kfd(fd), buf, n > INT_MAX ? INT_MAX : (int)n);
    if (r < 0) { errno = fd_errno(r); return -1; }
    return r;
}

ssize_t write(int fd, const void *buf, size_t n)
{
    int r;
    if (fd == 1 || fd == 2) { con_write((const char *)buf, n); return (ssize_t)n; }
    if (kfd(fd) < 0 || !K) { errno = EBADF; return -1; }
    r = K->f_write(kfd(fd), buf, n > INT_MAX ? INT_MAX : (int)n);
    if (r < 0) { errno = fd_errno(r); return -1; }
    return r;
}

off_t lseek(int fd, off_t off, int whence)
{
    int r;
    if (kfd(fd) < 0 || !K) { errno = fd < 3 && fd >= 0 ? ESPIPE : EBADF; return -1; }
    r = K->f_seek(kfd(fd), (int)off, whence);
    if (r < 0) { errno = EINVAL; return -1; }
    return r;
}

int close(int fd)
{
    if (fd >= 0 && fd < 3) return 0;
    if (kfd(fd) < 0 || !K) { errno = EBADF; return -1; }
    if (K->f_close(kfd(fd))) { errno = EIO; return -1; }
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
    fd = K->f_open(path, O_RD);
    if (fd < 0) { errno = fd_errno(fd); return -1; }
    K->f_close(fd);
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
    heap = 0;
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
    if (K && K->ver >= 7 && K->ram) K->ram(RAM_FREEALL, 0, 0, "LIBC");   /* toda la memoria de malloc */
    heap = 0;
    used_home = 0;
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

int libc_start(const struct kapi *k, int (*main_fn)(int, char **))
{
    int argc, r;
    libc_init(k);
    argc = split_args();
    in_main = 1;
    if (__builtin_setjmp(exit_jb) == 0)
        r = main_fn(argc, argvv);
    else
        r = exit_code;
    in_main = 0;
    libc_fini();
    return r;
}
