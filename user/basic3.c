/* basic3.c - el MISMO interprete de BASIC (basic.c) corriendo en RING 3: lo lanza el comando SUDO
 * ("Super Usuario Destinado Orientado"). Aqui basic.c no toca el hardware: la pantalla son secuencias ANSI de la
 * terminal de ring 3, el teclado se lee tecla por tecla (ESC corta un programa como siempre), los archivos van por
 * syscalls (open/read/getdents64...) y SAVE/LOAD a un disco virtual (/HOME/BOS/BASIC3.DSK; el de root en /ETC). Si un programa hace algo prohibido
 * muere este BASIC, no el sistema. EXIT (o SALIR) vuelve al BASIC de siempre.
 *
 * Se compila con musl:  musl-gcc -static-pie -Os -I. user/basic3.c basic.c store.c -o user/bin/BASIC3.ELF
 * (Makefile: make user/bin/BASIC3.ELF) */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <poll.h>
#include <termios.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <errno.h>
#include <strings.h>
#include "basic.h"
#include "store.h"
#include "fs.h"

static int column, dsk = -1;
static int cur_fg = 1;                  /* la tinta de ahora: PLOT con color -1 la usa */

/* graficos (la explicacion larga esta mas abajo, donde se usan) */
static unsigned char *gbuf;
static int gw, gh, gtried;
static int dx0, dy0, dx1 = -1, dy1 = -1;
static int gcount;
static void gflush(void);
static struct termios t_old;
static char outb_[4096];
static int outn;

static void flush_(void) { if (outn) { write(1, outb_, (size_t)outn); outn = 0; } }
static void out(const char *s, int n) { while (n-- > 0) { if (outn == (int)sizeof outb_) flush_(); outb_[outn++] = *s++; } }
static void outs(const char *s) { out(s, (int)strlen(s)); }

/* ---- pantalla ---- */
void plat_putc(char c)
{
    unsigned char u = (unsigned char)c;
    if (c == '\n') { out("\n", 1); column = 0; flush_(); return; }
    if (c == '\b') { if (column) column--; out("\b \b", 3); return; }
    if (u == 147) { plat_clear(); return; }                   /* los codigos de control de PETSCII que usa BASIC */
    if (u == 18) { outs("\x1b[7m"); return; }
    if (u == 146) { outs("\x1b[27m"); return; }
    if (u >= 0xA0) {                                          /* CP437 (n con tilde, acentos) -> UTF-8 */
        static const unsigned short m[][2] = { {160,0xE1},{161,0xED},{162,0xF3},{163,0xFA},{164,0xF1},{165,0xD1},{168,0xBF},{173,0xA1} };
        unsigned i;
        for (i = 0; i < sizeof m / sizeof m[0]; i++)
            if (m[i][0] == u) { char b[2] = { (char)(0xC0 | (m[i][1] >> 6)), (char)(0x80 | (m[i][1] & 0x3F)) }; out(b, 2); column++; return; }
        out("?", 1); column++; return;
    }
    if (u < 32 && c != '\r' && c != '\t') return;
    out(&c, 1);
    column = c == '\r' ? 0 : column + 1;
}
int  plat_col(void)                 { return column; }
void plat_run3_inline(void) { }
/* La bandera la dibuja el kernel en el framebuffer; desde anillo 3 no se llega ahi, asi que EEGS
 * en la terminal de usuario dice que hay que pedirlo desde la consola del sistema. */
int  plat_eegs(void) { return -1; }
const char *plat_eegs_msg(int i) { (void)i; return 0; }
int  plat_capa(int op, int r, int c, int g) { (void)op;(void)r;(void)c;(void)g; return -1; }      /* en anillo 3 no hay consolas que cambiar */

int plat_tema(int n, char *nombre, int max)
{
    return (int)syscall(414, (long)n, (long)nombre, (long)max);
}

void plat_clear(void)               { outs("\x1b[2J\x1b[H"); column = 0; flush_();
                                      if (gbuf) { syscall(405, 3, 0, 0, 0); dx1 = dy1 = -1; } }
void plat_color(int fg, int bg)
{
    char b[48];
    cur_fg = fg & 15;
    snprintf(b, sizeof b, "\x1b[38;5;%d;48;5;%dm", fg & 15, bg & 15);   /* la terminal de ring 3 los toma como la paleta */
    outs(b);
}
void plat_locate(int c, int r)      { char b[24]; snprintf(b, sizeof b, "\x1b[%d;%dH", r + 1, c + 1); outs(b); column = c; }

/* ---- teclado: tecla por tecla ---- */
static int key_raw(int wait_ms)
{
    struct pollfd p = { 0, POLLIN, 0 };
    unsigned char c, s[4];
    flush_();
    if (poll(&p, 1, wait_ms) <= 0 || read(0, &c, 1) != 1) return 0;
    if (c == 0x1B) {                                          /* ESC solo, o una flecha (ESC [ A) */
        if (poll(&p, 1, 30) > 0 && read(0, s, 1) == 1 && s[0] == '[' && read(0, s + 1, 1) == 1) {
            switch (s[1]) {
            case 'A': return 145; case 'B': return 17; case 'C': return 29; case 'D': return 157;
            case 'H': return 19;
            }
            if (s[1] >= '0' && s[1] <= '9') { read(0, s + 2, 1); return 0; }
            return 0;
        }
        return 27;
    }
    if (c == 0x7F) return '\b';
    if (c >= 'a' && c <= 'z') return c - 32;                  /* como el BASIC de siempre: MAYUSCULAS */
    if (c >= 'A' && c <= 'Z') return c + 32;
    return c;
}

int plat_readline(char *buf, int max)
{
    gflush();
    int n = 0;
    for (;;) {
        int c = key_raw(-1);
        if (c == '\n' || c == '\r') { buf[n] = 0; plat_putc('\n'); return n; }
        if (c == '\b') { if (n) { n--; plat_putc('\b'); flush_(); } continue; }
        if (c == 27 || c == 3) continue;
        if (((c >= 32 && c < 127) || c >= 160) && n < max - 1) { buf[n++] = (char)c; plat_putc((char)c); flush_(); }
    }
}
static int brk_;
int  plat_break(void)
{
    int c, r;
    if (gbuf && ++gcount >= 64)         /* en un bucle largo, ensenar lo dibujado de vez en cuando */
        gflush();
    c = key_raw(0);
    if (c == 27 || c == 3) brk_ = 1;
    r = brk_; brk_ = 0;
    return r;
}
int  plat_inkey(void)               { gflush(); return key_raw(0); }
int  plat_keydown(int k)            { return (int)syscall(408, 3, k); }


/* ---- graficos: PLOT y LINE sin un syscall por pixel ------------------------------------------------
 * El framebuffer es del kernel y un proceso de anillo 3 no lo puede tocar. Lo que hace el kernel es
 * prestarnos una superficie de UN BYTE POR PIXEL (indice de color, 255 = transparente) y MAPEARLA aqui
 * (syscall 405 op 1): a partir de ahi escribimos los pixeles como en anillo 0, sin pasar por el kernel.
 * Solo se le pide volcar a la pantalla el rectangulo que cambio, y no en cada punto sino cuando BASIC
 * hace una pausa, asi un  FOR X=0 TO 1000: PLOT X,100,1: NEXT  va a la misma velocidad que en anillo 0.
 */
static void gfx_open(void)
{
    int wh[2] = { 0, 0 };
    long p;
    if (gtried)
        return;
    gtried = 1;
    if (syscall(405, 0, wh, 0, 0) != 1)         /* el kernel no esta en modo grafico */
        return;
    p = syscall(405, 1, 0, 0, 0);               /* mapear */
    if (p <= 0)
        return;
    gbuf = (unsigned char *)p;
    gw = wh[0];
    gh = wh[1];
    dx0 = dy0 = 1 << 28;
    dx1 = dy1 = -1;
}

static void gmark(int x, int y, int w, int h)
{
    if (x < dx0) dx0 = x;
    if (y < dy0) dy0 = y;
    if (x + w > dx1) dx1 = x + w;
    if (y + h > dy1) dy1 = y + h;
}

static void gflush(void)
{
    if (!gbuf || dx1 < 0)
        return;
    syscall(405, 2, dx0, dy0, dx1 - dx0, dy1 - dy0);
    dx0 = dy0 = 1 << 28;
    dx1 = dy1 = -1;
    gcount = 0;
}

int plat_gfx_w(void) { gfx_open(); return gbuf ? gw : 0; }
int plat_gfx_h(void) { gfx_open(); return gbuf ? gh : 0; }

void plat_plot(int x, int y, int c)
{
    gfx_open();
    if (!gbuf || x < 0 || y < 0 || x >= gw || y >= gh)
        return;
    gbuf[(long)y * gw + x] = (unsigned char)(c < 0 ? cur_fg : c & 15);
    gmark(x, y, 1, 1);
}

void plat_hline(int x1, int x2, int y, int c)
{
    int t;
    gfx_open();
    if (!gbuf || y < 0 || y >= gh)
        return;
    if (x1 > x2) { t = x1; x1 = x2; x2 = t; }
    if (x1 < 0) x1 = 0;
    if (x2 >= gw) x2 = gw - 1;
    if (x1 > x2)
        return;
    memset(gbuf + (long)y * gw + x1, (unsigned char)(c < 0 ? cur_fg : c & 15), (size_t)(x2 - x1 + 1));
    gmark(x1, y, x2 - x1 + 1, 1);
}

/* ---- lo que en ring 3 no se puede (o no hace falta) ---- */
void plat_reboot(void)              { flush_(); tcsetattr(0, TCSANOW, &t_old); exit(0); }
int  plat_peek(unsigned int a)      { (void)a; return 0; }               /* la memoria del kernel esta protegida */
void plat_poke(unsigned int a, int v)
{
    if (a == 53281) plat_color(14, v);                        /* los POKE de colores del C64 si funcionan */
    else if (a == 646) plat_color(v, 6);
}
unsigned int plat_seed(void)        { return (unsigned)time(0) ^ (unsigned)getpid() * 2654435761u; }
int  plat_pci_line(int i, char *o)  { return (int)syscall(409, 0, i, o); }
int  plat_ram_line(int i, char *o)  { return (int)syscall(409, 1, i, o); }
int  plat_task_line(int i, char *o) { return (int)syscall(400, i, o); }   /* TAREAS = la tabla de NPA */
int  npa_line(int i, char *o)       { return (int)syscall(400, i, o); }
int  plat_nucleos(const char *a)                             /* NUCLEOS: en ring 3 solo se cuenta */
{
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    (void)a;
    printf("NUCLEOS QUE VE ESTE PROCESO: %ld (EL MODO SE CAMBIA DESDE EL BASIC DEL KERNEL)\n", n);
    return 0;
}
int  plat_drive_line(int i, char *o){ return (int)syscall(409, 2, i, o); }
int  plat_perfil_on(void)           { return -1; }
int  plat_cache(int op, char *o)    { (void)op; o[0] = 0; return -1; }
int  plat_crash(int n)              { (void)n; puts("CRASH: SOLO EN EL BASIC DEL KERNEL"); return 0; }
int  plat_zona(const char *a)       { (void)a; puts("ZONA: SE CAMBIA DESDE EL BASIC DEL KERNEL O EN CONFIG"); return 0; }
void plat_disco(int op, char *o)    { (void)op; o[0] = 0; }
unsigned int plat_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}
int  plat_medir(int p, const char *a, char *o)
{
    const char *m = p ? "" : "MEDIR: DISCO Y MEMORIA SOLO EN EL BASIC DEL KERNEL";
    int k;
    (void)a;
    for (k = 0; m[k]; k++) o[k] = m[k];
    o[k] = 0;
    return 0;
}               /* PERFIL: solo en el BASIC del kernel */
int  plat_perfil_line(int i, int t, char *o)
{
    const char *m = "PERFIL: SOLO EN EL BASIC DEL KERNEL";
    int k;
    (void)t;
    if (i) return 0;
    for (k = 0; m[k]; k++) o[k] = m[k];
    o[k] = 0;
    return 1;
}
const char *plat_audio_info(void)   { return "AUDIO: POR EL KERNEL (SYSCALL)"; }
int  plat_mouse(int w)              { return (int)syscall(408, w, 0); }
void plat_beep(int ms, int hz)      { syscall(406, 0, hz, 0, ms); }
void plat_sleep(int ms)             { gflush(); flush_(); usleep((unsigned)ms * 1000); }
void plat_stall(int s)              { flush_(); sleep((unsigned)s); }
int  plat_sound(int k, int h, int a, int m) { return (int)syscall(406, k, h, a, m); }
void plat_sndwait(void)             { gflush(); syscall(407); }
int  plat_cd_toc(int i, char *o)    { return (int)syscall(411, 0, i, o); }
int  plat_cd_play(int t)            { return (int)syscall(411, 1, t, 0); }
void plat_cd_stop(void)             { syscall(411, 2, 0, 0); }
int  plat_cd_eject(void)            { return (int)syscall(411, 3, 0, 0); }
int  plat_cd_status(int *t, int *s) { int v[2] = { 0, 0 }; int r = (int)syscall(411, 4, 0, v); *t = v[0]; *s = v[1]; return r; }
int  plat_bmg(int op, int a, int b, int c, const char *s) { return (int)syscall(412, op, a, b, c, s); }

/* Cargar codigo de ANILLO 0 (modulos de /SYS y .BIN de la tienda) desde aqui solo lo puede hacer root,
 * como insmod en Linux: ese codigo entra en el kernel con todos los permisos. Con sudo si, sin sudo no. */
static int ring0_load(int kind, const char *name)
{
    long r;
    gflush();
    errno = 0;
    r = syscall(413, kind, name);
    if (r < 0 && errno == EPERM) {
        flush_();
        outs("\nHACE FALTA SER ROOT PARA CARGAR CODIGO DE ANILLO 0 (PRUEBA: SUDO \"basic3\").\n");
        flush_();
        return 0;
    }
    return (int)r;
}
int  plat_ring_state(void)          { return 2; }      /* 2 = este es el BASIC de anillo 3 */
int  plat_ring3(void)               { return 0; }
int  plat_exec(const char *n)       { return ring0_load(0, n); }
int  plat_runbin(const char *s)     { return ring0_load(1, s); }
int  plat_keyb(const char *a)                                 /* KEYB [ES|LA|US]: el teclado del kernel (syscall 404) */
{
    static const char *const nm[3] = { "ES  ESPANOL (ESPANA)", "LA  LATINOAMERICANO", "US  INGLES (ESTADOS UNIDOS)" };
    long l = -1;
    while (a && *a == ' ') a++;
    if (a && *a) {
        if (!strncasecmp(a, "ES", 2)) l = 0; else if (!strncasecmp(a, "LA", 2)) l = 1; else if (!strncasecmp(a, "US", 2)) l = 2;
        else return -1;
    }
    l = syscall(404, l);
    if (l >= 0 && l < 3) { outs("TECLADO: "); outs(nm[l]); outs("\n"); }
    return 0;
}
void plat_lag(void)                 {}
int  plat_monitor(const char *a)    { return (int)syscall(410, 0, a); }
int  plat_desk_monitor(char *o)     { (void)o; return 0; }
int  plat_font(const char *a)       { return (int)syscall(410, 1, a); }

/* RUN3 dentro de este BASIC: fork + exec + wait, como una shell */
int plat_run3(const char *spec, const char *args)
{
    char *av[17], buf[200];
    int n = 0, st, pid;
    if (strstr(spec, "BASIC3")) { outs("YA ERES SUPER USUARIO XD\n"); return 0; }
    av[n++] = (char *)spec;
    snprintf(buf, sizeof buf, "%s", args ? args : "");
    for (char *t = strtok(buf, " "); t && n < 16; t = strtok(0, " ")) av[n++] = t;
    av[n] = 0;
    flush_();
    tcsetattr(0, TCSANOW, &t_old);
    pid = fork();
    if (pid == 0) { execv(spec, av); _exit(127); }
    if (pid < 0) return -5;
    waitpid(pid, &st, 0);
    { struct termios r = t_old; r.c_lflag &= ~(ICANON | ECHO | ISIG); tcsetattr(0, TCSANOW, &r); }
    return WIFEXITED(st) && WEXITSTATUS(st) == 127 ? -1 : 0;
}

/* SAVE/LOAD: los sectores de store.c van a un archivo (se escribe al salir con EXIT) */
int plat_disk_read(unsigned int lba, void *b)
{
    memset(b, 0, 512);
    if (dsk < 0 || lseek(dsk, (off_t)lba * 512, SEEK_SET) < 0) return 0;
    read(dsk, b, 512);
    return 0;
}
int plat_disk_write(unsigned int lba, const void *b)
{
    if (dsk < 0 || lseek(dsk, (off_t)lba * 512, SEEK_SET) < 0) return -1;
    return write(dsk, b, 512) == 512 ? 0 : -1;
}

/* ---- archivos (fs.h) por syscalls ---- */
static int ferr(void) { return FS_ENOENT; }
int fs_dir(const char *spec, fs_cb cb)
{
    DIR *d = opendir(spec);
    struct dirent *e;
    char p[300];
    if (!d) return ferr();
    while ((e = readdir(d))) {
        struct stat st;
        snprintf(p, sizeof p, "%s%s%s", spec, spec[strlen(spec) - 1] == '/' || spec[strlen(spec) - 1] == ':' ? "" : "/", e->d_name);
        if (stat(p, &st)) st.st_size = 0, st.st_mode = 0;
        cb(e->d_name, (unsigned)st.st_size, S_ISDIR(st.st_mode));
    }
    closedir(d);
    return 0;
}
int fs_read(const char *spec, char *buf, int max, unsigned int *total)
{
    struct stat st;
    int fd = open(spec, O_RDONLY), n = 0, r;
    if (fd < 0) return ferr();
    if (total) *total = fstat(fd, &st) ? 0 : (unsigned)st.st_size;
    while (n < max && (r = (int)read(fd, buf + n, (size_t)(max - n))) > 0) n += r;
    close(fd);
    return n;
}
int fs_write(const char *spec, const void *data, unsigned int size)
{
    int fd = open(spec, O_WRONLY | O_CREAT | O_TRUNC, 0644), ok;
    if (fd < 0) return FS_EROFS;
    ok = write(fd, data, size) == (ssize_t)size;
    return close(fd) || !ok ? FS_EIO : 0;
}
int fs_mkdir(const char *s)          { return mkdir(s, 0755) ? FS_EEXIST : 0; }
int fs_remove(const char *s)         { return (unlink(s) && rmdir(s)) ? FS_ENOENT : 0; }
int fs_rename(const char *s, const char *t) { return rename(s, t) ? FS_ENOENT : 0; }
int fs_space(const char *s, unsigned long long *f, unsigned long long *t) { (void)s; *f = *t = 0; return FS_ENODEV; }
const char *fs_kind(void)            { return "BOSFS"; }
int fs_format(const char *s, const char *l, int b) { (void)s; (void)l; (void)b; return FS_EROFS; }
const char *fs_aviso(void)           { return ""; }
int fs_attr(int op, const char *s, const char *a, char *b, int n) { (void)op; (void)s; (void)a; (void)b; (void)n; return FS_ENOSUP; }  /* ATTR y FIND: en el BASIC del kernel */
int plat_copy(const char *from, const char *to)
{
    static char b[1 << 20];
    unsigned total = 0;
    int n = fs_read(from, b, sizeof b, &total);
    if (n < 0) return n;
    return fs_write(to, b, (unsigned)n);
}

static void bye(void)
{
    flush_();
    if (dsk >= 0) close(dsk);                                 /* aqui se escriben los SAVE */
    tcsetattr(0, TCSANOW, &t_old);
}

int main(void)
{
    char line[256];
    struct termios r;
    struct utsname un;
    tcgetattr(0, &t_old);
    r = t_old;
    r.c_lflag &= ~(ICANON | ECHO | ISIG);
    tcsetattr(0, TCSANOW, &r);
    atexit(bye);
    uname(&un);
    if (getuid() == 0) {
        outs("\n  SUDO = SUPER USUARIO DESTINADO ORIENTADO\n");
        { char b[120]; snprintf(b, sizeof b, "  ERES ROOT. ESTE BASIC CORRE EN RING 3 (NPA %d): PUEDES CAMBIAR /BIN, /SYS, /APPS Y /ETC,\n", getpid()); outs(b); }
        outs("  PERO LA MEMORIA DEL KERNEL SIGUE PROTEGIDA. EXIT VUELVE AL BASIC DE SIEMPRE.\n\n");
    } else if (strstr(un.version, "BOS Kernel")) {
        char b[160];
        snprintf(b, sizeof b, "\n  BOS KERNEL: ESTE BASIC ES EL INIT (NPA %d, USUARIO BOS). SUDO PARA SER ROOT;\n"
                 "  RUN3 \"/BIN/BUSYBOX.ELF\",\"SH\" PARA UNA SHELL DE UNIX. EXIT LO REINICIA.\n\n", getpid());
        outs(b);
    } else
    { char b[120]; snprintf(b, sizeof b, "\n  BASIC EN RING 3 (NPA %d, USUARIO BOS). EXIT VUELVE AL BASIC DE SIEMPRE.\n\n", getpid()); outs(b); }
    flush_();
    fflush(stdout);
    dsk = open(getuid() ? "/HOME/BOS/BASIC3.DSK" : "/ETC/BASIC3.DSK", O_RDWR | O_CREAT, 0644);
    basic_init();
    basic_banner();
    for (;;) {
        flush_();
        plat_readline(line, sizeof line);
        if (!strcasecmp(line, "EXIT") || !strcasecmp(line, "SALIR")) break;
        if (basic_exec_line(line)) {
            if (column) plat_putc('\n');
            outs("READY.\n");
        }
    }
    return 0;
}
