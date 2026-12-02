/* stdlib.h - libc de BASIC-OS (sin coma flotante: los modulos van con -mgeneral-regs-only) */
#ifndef _BOS_STDLIB_H
#define _BOS_STDLIB_H
#include <errno.h>
#include <stddef.h>

#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
#define RAND_MAX     0x7fffffff

typedef struct { int quot, rem; } div_t;
typedef struct { long quot, rem; } ldiv_t;

void  *malloc(size_t n);
void  *calloc(size_t n, size_t sz);
void  *realloc(void *p, size_t n);
void   free(void *p);

int                atoi(const char *s);
long               atol(const char *s);
long long          atoll(const char *s);
long               strtol(const char *s, char **end, int base);
unsigned long      strtoul(const char *s, char **end, int base);
long long          strtoll(const char *s, char **end, int base);
unsigned long long strtoull(const char *s, char **end, int base);

int    abs(int v);
long   labs(long v);
long long llabs(long long v);
div_t  div(int a, int b);
ldiv_t ldiv(long a, long b);

void   qsort(void *base, size_t n, size_t sz, int (*cmp)(const void *, const void *));
void  *bsearch(const void *key, const void *base, size_t n, size_t sz, int (*cmp)(const void *, const void *));

int    rand(void);
void   srand(unsigned seed);

char  *getenv(const char *name);
int    atexit(void (*fn)(void));
void   exit(int code) __attribute__((noreturn));
void   abort(void) __attribute__((noreturn));

/* coma flotante: en libc/libm.o (solo para programas compilados con SSE) */
double strtod(const char *s, char **end);
float  strtof(const char *s, char **end);
double atof(const char *s);

char  *realpath(const char *path, char *resolved);

#endif
