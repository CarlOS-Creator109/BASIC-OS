/* ulibc.h - mini libc para programas de RING 3 de BASIC-OS (los habla con el kernel por SYSCALL, ver user.c) */
#ifndef ULIBC_H
#define ULIBC_H
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>

typedef long ssize_t;
typedef struct ufile { int fd, eof; } FILE;
extern FILE _ustd[3];
#define stdin  (&_ustd[0])
#define stdout (&_ustd[1])
#define stderr (&_ustd[2])
#define EOF (-1)
#define NULL ((void *)0)
#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR   2
#define O_CREAT  0x40
#define O_TRUNC  0x200
#define O_APPEND 0x400
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

long   syscall(long nr, long a, long b, long c, long d, long e, long f);
ssize_t read(int fd, void *buf, size_t n);
ssize_t write(int fd, const void *buf, size_t n);
int    open(const char *path, int flags, ...);
int    close(int fd);
long   lseek(int fd, long off, int whence);
int    getpid(void);       /* el NPA */
int    getppid(void);
unsigned sleep(unsigned s);
int    usleep(unsigned us);
unsigned long clock_ms(void);
void   exit(int code) __attribute__((noreturn));
void  *sbrk(long inc);
int    fork(void);                                   /* hijo: 0, padre: NPA del hijo */
int    execv(const char *path, char *const argv[]);
int    execve(const char *path, char *const argv[], char *const envp[]);
int    waitpid(int npa, int *status, int options);   /* npa -1 = cualquier hijo; WNOHANG */
int    wait(int *status);
int    kill(int npa, int sig);
int    sched_yield(void);
int    pipe(int fds[2]);
int    dup(int fd);
int    dup2(int fd, int to);
int    npa_line(int i, char *buf96);                 /* propio de BASIC-OS: linea i de la tabla de procesos */
#define WNOHANG 1
#define WIFEXITED(s)   (((s) & 0x7F) == 0)
#define WEXITSTATUS(s) (((s) >> 8) & 0xFF)
#define WTERMSIG(s)    ((s) & 0x7F)
#define SIGKILL 9
#define SIGTERM 15

void  *malloc(size_t n);
void  *calloc(size_t a, size_t b);
void  *realloc(void *p, size_t n);
void   free(void *p);
int    atoi(const char *s);
long   strtol(const char *s, char **end, int base);
int    abs(int v);
int    rand(void);
void   srand(unsigned s);

void  *memcpy(void *d, const void *s, size_t n);
void  *memmove(void *d, const void *s, size_t n);
void  *memset(void *d, int c, size_t n);
int    memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
int    strcmp(const char *a, const char *b);
int    strncmp(const char *a, const char *b, size_t n);
char  *strcpy(char *d, const char *s);
char  *strncpy(char *d, const char *s, size_t n);
char  *strcat(char *d, const char *s);
char  *strchr(const char *s, int c);
char  *strstr(const char *h, const char *n);

int    vsnprintf(char *o, size_t n, const char *fmt, va_list ap);
int    snprintf(char *o, size_t n, const char *fmt, ...);
int    sprintf(char *o, const char *fmt, ...);
int    printf(const char *fmt, ...);
int    fprintf(FILE *f, const char *fmt, ...);
int    puts(const char *s);
int    putchar(int c);
int    fputs(const char *s, FILE *f);
int    fputc(int c, FILE *f);
int    getchar(void);
int    fgetc(FILE *f);
char  *fgets(char *buf, int n, FILE *f);
FILE  *fopen(const char *path, const char *mode);
int    fclose(FILE *f);
size_t fread(void *p, size_t sz, size_t n, FILE *f);
size_t fwrite(const void *p, size_t sz, size_t n, FILE *f);
#endif
