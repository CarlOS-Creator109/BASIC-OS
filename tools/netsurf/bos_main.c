/* bos_main.c - arranque de NetSurf en BASIC-OS (NETSURF.BIN).
 *
 * Un solo archivo: los recursos (Messages, default.css, welcome.html...) van comprimidos dentro del .BIN y la libc los
 * sirve como si estuvieran en /NETSURF/ (libc_memfs). Asi se puede bajar con PKG y abrir desde su icono.
 *
 *   Desde el escritorio (icono de la carpeta APPS): se abre en una ventana; NetSurf corre en su propia tarea.
 *   Desde la consola, a pantalla completa (F10 o Ctrl+Q para salir):
 *     RUNBIN "HD0.1:/NETSURF.BIN"                          pagina de bienvenida
 *     RUNBIN "HD0.1:/NETSURF.BIN","http://example.com/"    esa direccion
 *     RUNBIN "HD0.1:/NETSURF.BIN","URL -v"                 con registro detallado en /NSLOG.TXT */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>
#include <bos.h>
#include "mod_head.h"
#include "sys/binicon.h"

BIN_ICON("NETSURF",
         "ICB\n"
         "................\n"
         ".....666666.....\n"
         "...6633333366...\n"
         "..663311113366..\n"
         ".66333111113336.\n"
         ".63333111113336.\n"
         "6333331111133336\n"
         "6355533111333336\n"
         "6355555113333336\n"
         "6355555553333336\n"
         ".63555555533336.\n"
         ".66355555333366.\n"
         "..663355533366..\n"
         "...6633333366...\n"
         ".....666666.....\n"
         "................\n");

int  ns_main(int argc, char **argv);            /* main() de frontends/framebuffer/gui.c, renombrado */
void bos_surface_register(const struct kapi *k);
void bos_fetch_close(void);
void bos_win_setup(const struct kapi *k);
int  bos_win_scale(void);
void bos_win_paint(struct wctx *c);
const char *bos_note_get(void);                /* bos_surface.c: aviso para la barra de titulo (0 = ninguno) */
void bos_win_lost(void);
void bos_win_mouse(int x, int y, int btn, int prev);
void bos_win_resize(int w, int h);
void bos_win_key(int k);
int  bos_play_pending(void);
int  bos_play_prepare(void);
extern int bos_win_mode;

struct bootinfo_wh { unsigned magic; unsigned short w, h; } __attribute__((packed));

/* ---- recursos: tools/netsurf/build.sh los junta (nombre, tamano, datos) y los comprime con gzip ---- */
extern const unsigned char _binary_nsres_gz_start[], _binary_nsres_gz_end[];
#define MAXRES 32
static struct libc_mfile res[MAXRES];
static char res_name[MAXRES][48];

static int load_res(void)
{
    unsigned char *d = 0;
    size_t n = 0, p = 0;
    int k = 0;
    if (bos_inflate(_binary_nsres_gz_start, (size_t)(_binary_nsres_gz_end - _binary_nsres_gz_start), 2, &d, &n))
        return -1;
    while (p + 6 <= n && k < MAXRES) {          /* u16 largo del nombre, nombre, u32 largo, datos */
        unsigned nl = d[p] | d[p + 1] << 8;
        unsigned long len;
        p += 2;
        if (nl >= sizeof res_name[0] || p + nl + 4 > n) break;
        memcpy(res_name[k], d + p, nl);
        res_name[k][nl] = 0;
        p += nl;
        len = (unsigned long)d[p] | (unsigned long)d[p + 1] << 8 | (unsigned long)d[p + 2] << 16 | (unsigned long)d[p + 3] << 24;
        p += 4;
        if (p + len > n) break;
        res[k].path = res_name[k];
        res[k].data = d + p;
        res[k].len = len;
        p += len;
        k++;
    }
    libc_memfs(res, k);                         /* d se queda: es la memoria de los archivos */
    return k;
}

static int run_ns(int w, int h, int verbose, const char *url)
{
    static char ws[12], hs[12];
    char *av[14];
    int n = 0;
    bos_surface_register(libc_kapi());
    snprintf(ws, sizeof ws, "%d", w);
    snprintf(hs, sizeof hs, "%d", h);
    av[n++] = "netsurf";
    if (verbose) av[n++] = "-v";
    av[n++] = "-f"; av[n++] = "bos";
    av[n++] = "-w"; av[n++] = ws;
    av[n++] = "-h"; av[n++] = hs;
    av[n++] = "-b"; av[n++] = "32";
    av[n++] = (char *)(url ? url : "file:///NETSURF/welcome.html");
    av[n] = 0;
    return ns_main(n, av);
}

/* ---- pantalla completa (consola) ---- */
static int bos_netsurf(int argc, char **argv)
{
    const struct bootinfo_wh *bi = (const void *)0x6000;
    load_res();
    return run_ns(bi->w, bi->h, argc > 2 && !strcasecmp(argv[2], "-v"), argc > 1 ? argv[1] : 0);
}

/* ---- ventana del escritorio ---- */
static const struct kapi *K;
static volatile int done;                       /* NetSurf termino (F10, error...): cerrar la ventana */
static int closed, sw, sh;
static void *bigstack;
#define BIGSTACK (8u << 20)                     /* la tarea trae 1 MB de pila; el maquetado de NetSurf pide mas */

void bos_onstack(void *top, void (*fn)(void));
__asm__(".text\n.globl bos_onstack\nbos_onstack:\n"
        "push %rbp\nmov %rsp, %rbp\nmov %rdi, %rsp\ncall *%rsi\nmov %rbp, %rsp\npop %rbp\nret\n");

static int ns_win_main(int argc, char **argv)
{
    (void)argc; (void)argv;
    return run_ns(sw, sh, 0, 0);
}
static char *nav[] = { "netsurf", 0 };
static void ns_body(void) { libc_call_main(ns_win_main, 1, nav); }

static void ns_task(void *arg)
{
    (void)arg;
    bigstack = malloc(BIGSTACK);
    if (bigstack) bos_onstack((char *)bigstack + BIGSTACK, ns_body);
    done = 1;                                   /* la memoria se devuelve en w_stop (desde el escritorio) */
}

static void w_start(struct wctx *c)
{
    sw = c->w * bos_win_scale();
    sh = c->h * bos_win_scale();
    if (K->task(TASK_NEW, ns_task, 0, "NETSURF") < 0) done = 1;
}
static void w_frame(struct wctx *c)
{
    if (done) {
        if (!closed) { closed = 1; c->close(c); }
        return;
    }
    if (bos_play_pending() && bos_play_prepare()) {    /* video .BVC bajado: PLAY a pantalla completa, como COSMOS */
        c->launch("PLAY.APP");
        bos_win_lost();                                 /* el escritorio repinta todo despues */
    }
    {   /* La tarea de NetSurf se queda bloqueada entera mientras BN baja, asi que su barra de estado no se
         * repinta. El titulo si: lo dibuja el escritorio. Ahi van el avance y el "Guardado en ...". */
        static char tit[88];
        const char *n = bos_note_get();
        if (!n || !*n) n = "NETSURF";
        if (strcmp(tit, n)) {
            snprintf(tit, sizeof tit, "%s", n);
            c->title(c, tit);
        }
    }
    bos_win_paint(c);
}
static void w_key(struct wctx *c, int k) { (void)c; bos_win_key(k); }
static void w_mouse(struct wctx *c, int x, int y, int btn, int prev) { (void)c; bos_win_mouse(x, y, btn, prev); }
static void w_resize(struct wctx *c) { bos_win_lost(); bos_win_resize(c->w, c->h); }
static void w_stop(struct wctx *c)
{
    (void)c;
    /* la tarea de NetSurf ya no corre (el escritorio la quita antes de llamar aqui): apagar la red y devolver todo */
    bos_win_lost();
    bos_fetch_close();
    libc_fini();
}

static struct wapp app = { "NETSURF", 480, 300, 160, 110, 1, w_start, w_frame, w_key, w_mouse, w_resize, w_stop };

/* memory_cache_size para gui.c (parche 05): 1/8 de la RAM libre, entre 12 y 96 MB. NetSurf guarda 1/4 para imagenes
 * ya decodificadas; con 4 GB salen 24 MB, ~35 miniaturas de 480x360 o ~100 de 320x180 sin volver a decodificar. */
int bos_cache_size(void)
{
    unsigned long libre = 0, mb;
    if (K && K->ver >= 7 && K->ram) libre = (unsigned long)K->ram(RAM_INFO, 0, 1, 0) * (unsigned long)K->ram(RAM_INFO, 0, 2, 0);   /* n=1 bancos libres, n=2 tamano */
    mb = (libre >> 20) / 8;
    if (mb < 12) mb = 12;
    if (mb > 96) mb = 96;
    return (int)(mb << 20);
}

int mod_main(const struct kapi *k)
{
    K = k;
    if (k->ver >= 8 && k->task && k->wm_publish && k->scr_w && k->scr_w() > 0) {
        int w = k->scr_w(), h = k->scr_h();
        libc_boot(k);
        bos_win_mode = 1;
        if (load_res() <= 0) { libc_fini(); return 1; }
        bos_win_setup(k);
        app.w = w * 3 / 4; app.h = h * 3 / 4;
        if (app.w < 320) app.w = w - 20;
        if (app.h < 200) app.h = h - 40;
        app.minw = (300 + bos_win_scale() - 1) / bos_win_scale();
        app.minh = (200 + bos_win_scale() - 1) / bos_win_scale();
        k->wm_publish(&app);
        return MOD_WINAPP;
    }
    return libc_start(k, bos_netsurf);
}
