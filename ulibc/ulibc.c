/* ulibc.c - mini libc de ring 3 (ver ulibc.h). Sin dependencias: solo SYSCALL. */
#include <ulibc.h>

/* punto de entrada: el kernel deja en la pila argc, argv, envp, auxv como Linux */
__asm__(".text\n.globl _start\n_start:\n xor %ebp,%ebp\n mov %rsp,%rdi\n and $-16,%rsp\n call _ustart\n");

FILE _ustd[3] = { { 0, 0 }, { 1, 0 }, { 2, 0 } };
extern int main(int argc, char **argv);

void _ustart(long *sp)
{
    exit(main((int)sp[0], (char **)(sp + 1)));
}

long syscall(long nr, long a, long b, long c, long d, long e, long f)
{
    register long r10 __asm__("r10") = d, r8 __asm__("r8") = e, r9 __asm__("r9") = f;
    long ret;
    __asm__ volatile("syscall" : "=a"(ret) : "a"(nr), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9) : "rcx", "r11", "memory");
    return ret;
}
#define SC3(n, a, b, c) syscall(n, (long)(a), (long)(b), (long)(c), 0, 0, 0)

ssize_t read(int fd, void *buf, size_t n)        { return SC3(0, fd, buf, n); }
ssize_t write(int fd, const void *buf, size_t n)  /* hasta escribir todo (un tubo puede aceptar solo una parte) */
{
    size_t done = 0;
    while (done < n) {
        long r = SC3(1, fd, (const char *)buf + done, n - done);
        if (r < 0) return done ? (ssize_t)done : r;
        if (!r) break;
        done += (size_t)r;
    }
    return (ssize_t)done;
}
int open(const char *p, int fl, ...)             { return (int)SC3(2, p, fl, 0); }
int close(int fd)                                { return (int)SC3(3, fd, 0, 0); }
long lseek(int fd, long off, int wh)             { return SC3(8, fd, off, wh); }
int getpid(void)                                 { return (int)SC3(39, 0, 0, 0); }
int getppid(void)                                { return (int)SC3(110, 0, 0, 0); }
void exit(int code)                              { for (;;) SC3(231, code, 0, 0); }
int usleep(unsigned us)                          { long ts[2] = { us / 1000000, (us % 1000000) * 1000 }; return (int)SC3(35, ts, 0, 0); }
unsigned sleep(unsigned s)                       { usleep(s * 1000000u); return 0; }
unsigned long clock_ms(void)                     { long ts[2]; SC3(228, 1, ts, 0); return (unsigned long)ts[0] * 1000 + (unsigned long)ts[1] / 1000000; }
int fork(void)                                   { return (int)SC3(57, 0, 0, 0); }
int execve(const char *p, char *const a[], char *const e[]) { return (int)SC3(59, p, a, e); }
int execv(const char *p, char *const a[])        { return execve(p, a, 0); }
int waitpid(int n, int *st, int o)               { return (int)syscall(61, n, (long)st, o, 0, 0, 0); }
int wait(int *st)                                { return waitpid(-1, st, 0); }
int kill(int n, int s)                           { return (int)SC3(62, n, s, 0); }
int pipe(int f[2])                               { return (int)SC3(22, f, 0, 0); }
int dup(int fd)                                  { return (int)SC3(32, fd, 0, 0); }
int dup2(int fd, int to)                         { return (int)SC3(33, fd, to, 0); }
int sched_yield(void)                            { return (int)SC3(24, 0, 0, 0); }
int npa_line(int i, char *b)                     { return (int)SC3(400, i, b, 0); }
void *sbrk(long inc)
{
    long cur = SC3(12, 0, 0, 0), want;
    if (!inc) return (void *)cur;
    want = SC3(12, cur + inc, 0, 0);
    return want == cur ? (void *)-1 : (void *)cur;
}

/* ---- cadenas ---- */
void *memcpy(void *d, const void *s, size_t n) { char *a = d; const char *b = s; while (n--) *a++ = *b++; return d; }
void *memmove(void *d, const void *s, size_t n)
{
    char *a = d; const char *b = s;
    if (a < b) while (n--) *a++ = *b++;
    else { a += n; b += n; while (n--) *--a = *--b; }
    return d;
}
void *memset(void *d, int c, size_t n) { char *a = d; while (n--) *a++ = (char)c; return d; }
int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *x = a, *y = b;
    for (; n; n--, x++, y++) if (*x != *y) return *x - *y;
    return 0;
}
size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
int strcmp(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return (unsigned char)*a - (unsigned char)*b; }
int strncmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) { if (*a != *b) return (unsigned char)*a - (unsigned char)*b; if (!*a) break; }
    return 0;
}
char *strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++)) ; return r; }
char *strncpy(char *d, const char *s, size_t n) { size_t i; for (i = 0; i < n && s[i]; i++) d[i] = s[i]; for (; i < n; i++) d[i] = 0; return d; }
char *strcat(char *d, const char *s) { strcpy(d + strlen(d), s); return d; }
char *strchr(const char *s, int c) { for (; *s; s++) if (*s == (char)c) return (char *)s; return c ? 0 : (char *)s; }
char *strstr(const char *h, const char *n)
{
    size_t l = strlen(n);
    if (!l) return (char *)h;
    for (; *h; h++) if (!strncmp(h, n, l)) return (char *)h;
    return 0;
}

/* ---- malloc: lista de bloques sobre brk, primer ajuste (sin fusionar: para programas pequenos) ---- */
struct mb { size_t sz; int used; struct mb *next; };
static struct mb *mhead, *mtail;
void *malloc(size_t n)
{
    struct mb *b;
    n = (n + 15) & ~15ul;
    if (!n) n = 16;
    for (b = mhead; b; b = b->next)
        if (!b->used && b->sz >= n) { b->used = 1; return b + 1; }
    b = sbrk((long)(sizeof *b + n));
    if (b == (void *)-1) return 0;
    b->sz = n; b->used = 1; b->next = 0;
    if (mtail) mtail->next = b; else mhead = b;
    mtail = b;
    return b + 1;
}
void free(void *p) { if (p) ((struct mb *)p - 1)->used = 0; }
void *calloc(size_t a, size_t b) { void *p = malloc(a * b); if (p) memset(p, 0, a * b); return p; }
void *realloc(void *p, size_t n)
{
    struct mb *b;
    void *q;
    if (!p) return malloc(n);
    b = (struct mb *)p - 1;
    if (b->sz >= n) return p;
    q = malloc(n);
    if (q) { memcpy(q, p, b->sz); free(p); }
    return q;
}

/* ---- numeros ---- */
int abs(int v) { return v < 0 ? -v : v; }
long strtol(const char *s, char **end, int base)
{
    long v = 0; int neg = 0;
    while (*s == ' ') s++;
    if (*s == '-') { neg = 1; s++; } else if (*s == '+') s++;
    if ((!base || base == 16) && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { s += 2; base = 16; }
    if (!base) base = s[0] == '0' ? 8 : 10;
    for (;; s++) {
        int d = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'a' && *s <= 'z' ? *s - 'a' + 10 : *s >= 'A' && *s <= 'Z' ? *s - 'A' + 10 : 99;
        if (d >= base) break;
        v = v * base + d;
    }
    if (end) *end = (char *)s;
    return neg ? -v : v;
}
int atoi(const char *s) { return (int)strtol(s, 0, 10); }
static unsigned rs = 12345;
void srand(unsigned s) { rs = s; }
int rand(void) { rs = rs * 1103515245u + 12345u; return (int)((rs >> 16) & 0x7FFF); }

/* ---- printf ---- */
int vsnprintf(char *o, size_t max, const char *f, va_list ap)
{
    size_t n = 0;
#define PUT(ch) do { if (n + 1 < max) o[n] = (char)(ch); n++; } while (0)
    for (; *f; f++) {
        int left = 0, zero = 0, w = 0, prec = -1, lng = 0;
        char t[24], *s;
        int len, k;
        unsigned long v;
        if (*f != '%') { PUT(*f); continue; }
        f++;
        for (;; f++) { if (*f == '-') left = 1; else if (*f == '0') zero = 1; else break; }
        if (*f == '*') { w = va_arg(ap, int); f++; } else while (*f >= '0' && *f <= '9') w = w * 10 + *f++ - '0';
        if (*f == '.') { f++; prec = 0; if (*f == '*') { prec = va_arg(ap, int); f++; } else while (*f >= '0' && *f <= '9') prec = prec * 10 + *f++ - '0'; }
        while (*f == 'l' || *f == 'z' || *f == 'h') { if (*f != 'h') lng++; f++; }
        switch (*f) {
        case 'd': case 'i': {
            long sv = lng ? va_arg(ap, long) : va_arg(ap, int);
            int neg = sv < 0;
            v = neg ? -(unsigned long)sv : (unsigned long)sv;
            len = 0; do t[len++] = (char)('0' + v % 10); while (v /= 10);
            if (neg) t[len++] = '-';
            s = t; goto num;
        }
        case 'u': case 'x': case 'X': case 'p': {
            unsigned b = *f == 'u' ? 10 : 16;
            const char *dg = *f == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
            v = (*f == 'p' || lng) ? va_arg(ap, unsigned long) : va_arg(ap, unsigned);
            if (*f == 'p') { PUT('0'); PUT('x'); }
            len = 0; do t[len++] = dg[v % b]; while (v /= b);
            s = t;
        num:
            for (k = len; k < w && !left; k++) PUT(zero ? '0' : ' ');
            while (len) PUT(s[--len]);
            if (left) for (k = (int)(s == t ? 0 : 0); k < 0; k++) ;
            break;
        }
        case 'c': PUT(va_arg(ap, int)); break;
        case 's': {
            const char *a = va_arg(ap, const char *);
            if (!a) a = "(null)";
            len = 0; while (a[len] && (prec < 0 || len < prec)) len++;
            for (k = len; k < w && !left; k++) PUT(' ');
            for (k = 0; k < len; k++) PUT(a[k]);
            for (k = len; k < w && left; k++) PUT(' ');
            break;
        }
        case '%': PUT('%'); break;
        default: PUT('%'); PUT(*f); break;
        }
    }
    if (max) o[n < max ? n : max - 1] = 0;
    return (int)n;
}
int snprintf(char *o, size_t n, const char *f, ...) { va_list a; int r; va_start(a, f); r = vsnprintf(o, n, f, a); va_end(a); return r; }
int sprintf(char *o, const char *f, ...) { va_list a; int r; va_start(a, f); r = vsnprintf(o, 4096, f, a); va_end(a); return r; }
int fprintf(FILE *fp, const char *f, ...)
{
    char b[1024]; va_list a; int r;
    va_start(a, f); r = vsnprintf(b, sizeof b, f, a); va_end(a);
    write(fp->fd, b, (size_t)(r < (int)sizeof b ? r : (int)sizeof b - 1));
    return r;
}
int printf(const char *f, ...)
{
    char b[1024]; va_list a; int r;
    va_start(a, f); r = vsnprintf(b, sizeof b, f, a); va_end(a);
    write(1, b, (size_t)(r < (int)sizeof b ? r : (int)sizeof b - 1));
    return r;
}
int fputs(const char *s, FILE *f) { write(f->fd, s, strlen(s)); return 0; }
int puts(const char *s) { fputs(s, stdout); write(1, "\n", 1); return 0; }
int fputc(int c, FILE *f) { char ch = (char)c; write(f->fd, &ch, 1); return c; }
int putchar(int c) { return fputc(c, stdout); }
int fgetc(FILE *f) { unsigned char c; long n = read(f->fd, &c, 1); if (n <= 0) { f->eof = 1; return EOF; } return c; }
int getchar(void) { return fgetc(stdin); }
char *fgets(char *b, int n, FILE *f)
{
    int i = 0, c;
    while (i < n - 1 && (c = fgetc(f)) != EOF) { b[i++] = (char)c; if (c == '\n') break; }
    b[i] = 0;
    return i ? b : 0;
}
static FILE ftab[8];
FILE *fopen(const char *p, const char *m)
{
    int i, fl = m[0] == 'w' ? O_WRONLY | O_CREAT | O_TRUNC : m[0] == 'a' ? O_WRONLY | O_CREAT | O_APPEND : O_RDONLY, fd;
    for (i = 0; i < 8 && ftab[i].fd; i++) ;
    if (i == 8 || (fd = open(p, fl)) < 0) return 0;
    ftab[i].fd = fd; ftab[i].eof = 0;
    return &ftab[i];
}
int fclose(FILE *f) { int r = close(f->fd); f->fd = 0; return r; }
size_t fread(void *p, size_t sz, size_t n, FILE *f) { long r = read(f->fd, p, sz * n); if (r <= 0) { f->eof = 1; return 0; } return sz ? (size_t)r / sz : 0; }
size_t fwrite(const void *p, size_t sz, size_t n, FILE *f) { long r = write(f->fd, p, sz * n); return r > 0 && sz ? (size_t)r / sz : 0; }
