/* bos_surface.c - superficie "bos" de libnsfb: NetSurf en BASIC-OS.
 *
 * Dos maneras de correr:
 *  - Pantalla completa (RUNBIN desde la consola): se dibuja en un buffer en RAM (XRGB8888) y update() copia al
 *    framebuffer solo el rectangulo que cambio, convirtiendo al formato real (16, 24 o 32 bits, segun la bootinfo).
 *    Teclado y raton en crudo con K->rawin, como DOOM. Al terminar se devuelve la pantalla como estaba. F10 o Ctrl+Q.
 *  - Ventana del escritorio (icono, bos_win_*): NetSurf corre en su propia tarea y dibuja en el mismo buffer; las
 *    funciones de la ventana (que llama el escritorio) solo meten teclas y raton en la cola y copian lo que cambio:
 *    con la ventana activa, a todo color directo al framebuffer (el "hueco" de K->overlay, como MPLAY); sin foco, con
 *    los 16 colores del escritorio. */
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include <bos.h>
#include "libnsfb.h"
#include "libnsfb_event.h"
#include "libnsfb_plot.h"
#include "libnsfb_plot_util.h"
#include "nsfb.h"
#include "surface.h"
#include "plot.h"
#include "cursor.h"

struct bootinfo {
    uint32_t magic;
    uint16_t w, h, pitch;
    uint8_t  bpp, gfx;
    uint32_t fb;
    uint8_t  rs, rp, gs, gp, bs, bp;
    uint16_t e820n;
    uint16_t extkb;
} __attribute__((packed));
#define BI ((const struct bootinfo *)0x6000)

#define BARRIER() __asm__ volatile("" ::: "memory")

static const struct kapi *K;
static uint8_t *saved;                     /* pantalla de antes */
static int mx, my, mbtn;                   /* raton (absoluto, lo llevamos nosotros) */
static int e0, ctrl, quit_req;

/* ventana: lo comparten la tarea de NetSurf y el escritorio */
int bos_win;                               /* 1 = corre en una ventana del escritorio */
static int wsc = 1;                        /* pixeles reales por pixel del escritorio (2 en pantallas grandes) */
static uint32_t *volatile wbuf;            /* el buffer de NetSurf (XRGB8888) */
static volatile int wbw, wbh;              /* su tamano */
static volatile int wbusy;                 /* cambiando de tamano: no leer el buffer */
static volatile int dx0, dy0, dx1, dy1;    /* lo que cambio desde la ultima copia */
static int pg_puesto;                      /* el aviso de descarga esta pintado ahora (ver bos_prog) */

/* cola de eventos. En ventana: la llena el escritorio y la vacia la tarea de NetSurf (un productor, un consumidor) */
#define QN 128
static nsfb_event_t q[QN];
static volatile int qh, qt;
static void push(enum nsfb_event_type_e t, int code, int x, int y)
{
    int n = (qt + 1) % QN;
    if (n == qh) return;
    q[qt].type = t;
    if (t == NSFB_EVENT_MOVE_ABSOLUTE) { q[qt].value.vector.x = x; q[qt].value.vector.y = y; q[qt].value.vector.z = 0; }
    else if (t == NSFB_EVENT_RESIZE) { q[qt].value.resize.w = x; q[qt].value.resize.h = y; }
    else if (t == NSFB_EVENT_CONTROL) q[qt].value.controlcode = code;
    else q[qt].value.keycode = code;
    BARRIER();
    qt = n;
}

/* scancodes del juego 1 -> teclas de libnsfb (distribucion US; el frontend aplica Shift) */
static const uint16_t sc1[0x59] = {
    [0x01] = NSFB_KEY_ESCAPE, [0x02] = '1', [0x03] = '2', [0x04] = '3', [0x05] = '4', [0x06] = '5', [0x07] = '6',
    [0x08] = '7', [0x09] = '8', [0x0A] = '9', [0x0B] = '0', [0x0C] = '-', [0x0D] = '=', [0x0E] = NSFB_KEY_BACKSPACE,
    [0x0F] = NSFB_KEY_TAB, [0x10] = 'q', [0x11] = 'w', [0x12] = 'e', [0x13] = 'r', [0x14] = 't', [0x15] = 'y',
    [0x16] = 'u', [0x17] = 'i', [0x18] = 'o', [0x19] = 'p', [0x1A] = '[', [0x1B] = ']', [0x1C] = NSFB_KEY_RETURN,
    [0x1D] = NSFB_KEY_LCTRL, [0x1E] = 'a', [0x1F] = 's', [0x20] = 'd', [0x21] = 'f', [0x22] = 'g', [0x23] = 'h',
    [0x24] = 'j', [0x25] = 'k', [0x26] = 'l', [0x27] = ';', [0x28] = '\'', [0x29] = '`', [0x2A] = NSFB_KEY_LSHIFT,
    [0x2B] = '\\', [0x2C] = 'z', [0x2D] = 'x', [0x2E] = 'c', [0x2F] = 'v', [0x30] = 'b', [0x31] = 'n', [0x32] = 'm',
    [0x33] = ',', [0x34] = '.', [0x35] = '/', [0x36] = NSFB_KEY_RSHIFT, [0x38] = NSFB_KEY_LALT, [0x39] = ' ',
    [0x3B] = NSFB_KEY_F1, [0x3C] = NSFB_KEY_F1 + 1, [0x3D] = NSFB_KEY_F1 + 2, [0x3E] = NSFB_KEY_F1 + 3,
    [0x3F] = NSFB_KEY_F1 + 4, [0x40] = NSFB_KEY_F1 + 5, [0x41] = NSFB_KEY_F1 + 6, [0x42] = NSFB_KEY_F1 + 7,
    [0x43] = NSFB_KEY_F1 + 8, [0x44] = NSFB_KEY_F1 + 9, [0x57] = NSFB_KEY_F11, [0x58] = NSFB_KEY_F12,
};

static int ext_key(int sc)
{
    switch (sc) {
    case 0x48: return NSFB_KEY_UP;     case 0x50: return NSFB_KEY_DOWN;
    case 0x4B: return NSFB_KEY_LEFT;   case 0x4D: return NSFB_KEY_RIGHT;
    case 0x47: return NSFB_KEY_HOME;   case 0x4F: return NSFB_KEY_END;
    case 0x49: return NSFB_KEY_PAGEUP; case 0x51: return NSFB_KEY_PAGEDOWN;
    case 0x52: return NSFB_KEY_INSERT; case 0x53: return NSFB_KEY_DELETE;
    case 0x1C: return NSFB_KEY_RETURN; case 0x1D: return NSFB_KEY_RCTRL;
    case 0x35: return '/';
    default:   return 0;
    }
}

static void pump(void)
{
    int sc, dx = 0, dy = 0, b;
    while ((sc = K->rawin(2, 0, 0)) >= 0) {
        int up, code;
        if (sc == 0xE0) { e0 = 1; continue; }
        if (sc == 0xE1) continue;
        up = sc & 0x80;
        sc &= 0x7F;
        code = e0 ? ext_key(sc) : (sc < 0x59 ? sc1[sc] : 0);
        e0 = 0;
        if (!code) continue;
        if (code == NSFB_KEY_LCTRL || code == NSFB_KEY_RCTRL) ctrl = !up;
        if (!up && (code == NSFB_KEY_F1 + 9 || (ctrl && code == 'q'))) { quit_req = 1; push(NSFB_EVENT_CONTROL, NSFB_CONTROL_QUIT, 0, 0); continue; }
        push(up ? NSFB_EVENT_KEY_UP : NSFB_EVENT_KEY_DOWN, code, 0, 0);
    }
    b = K->rawin(3, &dx, &dy);
    if (dx || dy) {
        mx += dx; my += dy;
        if (mx < 0) mx = 0;
        if (my < 0) my = 0;
        if (mx >= BI->w) mx = BI->w - 1;
        if (my >= BI->h) my = BI->h - 1;
        push(NSFB_EVENT_MOVE_ABSOLUTE, 0, mx, my);
    }
    if (b != mbtn) {
        static const int bit[3] = { 1, 2, 4 }, key[3] = { NSFB_KEY_MOUSE_1, NSFB_KEY_MOUSE_3, NSFB_KEY_MOUSE_2 };
        int i;
        for (i = 0; i < 3; i++)
            if ((b ^ mbtn) & bit[i])
                push((b & bit[i]) ? NSFB_EVENT_KEY_DOWN : NSFB_EVENT_KEY_UP, key[i], 0, 0);
        mbtn = b;
    }
}

/* ---- copiar al framebuffer real: el pixel (x,y) del buffer va a (ox+x, oy+y) de la pantalla ---- */
static void blit_to(const uint32_t *buf, int bw, int bh, int x0, int y0, int x1, int y1, int ox, int oy)
{
    const struct bootinfo *bi = BI;
    uint8_t *fb = (uint8_t *)(unsigned long)bi->fb;
    int bypp = (bi->bpp + 7) / 8, x, y;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > bw) x1 = bw;
    if (y1 > bh) y1 = bh;
    if (ox + x0 < 0) x0 = -ox;
    if (oy + y0 < 0) y0 = -oy;
    if (ox + x1 > bi->w) x1 = bi->w - ox;
    if (oy + y1 > bi->h) y1 = bi->h - oy;
    for (y = y0; y < y1; y++) {
        const uint32_t *src = buf + (size_t)y * bw + x0;
        uint8_t *dst = fb + (unsigned)(oy + y) * bi->pitch + (unsigned)(ox + x0) * bypp;
        if (bi->bpp == 32 && bi->rp == 16 && bi->gp == 8 && bi->bp == 0) {
            memcpy(dst, src, (size_t)(x1 - x0) * 4);
            continue;
        }
        for (x = x0; x < x1; x++, src++, dst += bypp) {
            uint32_t p = *src, r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255, v;
            v = ((r >> (8 - bi->rs)) << bi->rp) | ((g >> (8 - bi->gs)) << bi->gp) | ((b >> (8 - bi->bs)) << bi->bp);
            if (bypp == 4) *(uint32_t *)dst = v;
            else if (bypp == 3) { dst[0] = (uint8_t)v; dst[1] = (uint8_t)(v >> 8); dst[2] = (uint8_t)(v >> 16); }
            else *(uint16_t *)dst = (uint16_t)v;
        }
    }
}

static void blit(nsfb_t *nsfb, int x0, int y0, int x1, int y1)
{
    blit_to((const uint32_t *)nsfb->ptr, nsfb->width, nsfb->height, x0, y0, x1, y1, 0, 0);
}

static void win_dirty(int x0, int y0, int x1, int y1)
{
    if (x1 <= x0 || y1 <= y0) return;
    if (dx1 <= dx0) { dx0 = x0; dy0 = y0; dx1 = x1; dy1 = y1; return; }
    if (x0 < dx0) dx0 = x0;
    if (y0 < dy0) dy0 = y0;
    if (x1 > dx1) dx1 = x1;
    if (y1 > dy1) dy1 = y1;
}

static int bos_defaults(nsfb_t *nsfb)
{
    nsfb->width = BI->w;
    nsfb->height = BI->h;
    nsfb->format = NSFB_FMT_XRGB8888;
    select_plotters(nsfb);
    return 0;
}

static int bos_geometry(nsfb_t *nsfb, int w, int h, enum nsfb_format_e fmt)
{
    int ow = nsfb->width, oh = nsfb->height;
    if (w > 0) nsfb->width = w > BI->w ? BI->w : w;
    if (h > 0) nsfb->height = h > BI->h ? BI->h : h;
    nsfb->format = NSFB_FMT_XRGB8888;                /* solo dibujamos a 32 bits; blit convierte */
    select_plotters(nsfb);
    nsfb->linelen = nsfb->width * 4;
    if (nsfb->ptr && (ow != nsfb->width || oh != nsfb->height)) {   /* la ventana cambio de tamano */
        uint8_t *n = calloc((size_t)nsfb->linelen, (size_t)nsfb->height);
        if (!n) { nsfb->width = ow; nsfb->height = oh; nsfb->linelen = ow * 4; return -1; }
        wbusy = 1;
        BARRIER();
        free(nsfb->ptr);
        nsfb->ptr = n;
        wbuf = (uint32_t *)n; wbw = nsfb->width; wbh = nsfb->height;
        pg_puesto = 0;                      /* el aviso guardado era de la ventana vieja */
        dx0 = dy0 = dx1 = dy1 = 0;
        BARRIER();
        wbusy = 0;
    }
    return 0;
}

static int bos_init(nsfb_t *nsfb)
{
    const struct bootinfo *bi = BI;
    size_t sz = (size_t)bi->pitch * bi->h;
    if (!bi->gfx || !bi->fb || (bi->bpp != 16 && bi->bpp != 24 && bi->bpp != 32)) return -1;
    nsfb->linelen = nsfb->width * 4;
    nsfb->ptr = calloc((size_t)nsfb->linelen, (size_t)nsfb->height);
    if (!nsfb->ptr) return -1;
    libc_console(0);                       /* los mensajes de NetSurf no deben pintarse encima de la pagina */
    wbw = nsfb->width; wbh = nsfb->height;
    BARRIER();
    wbuf = (uint32_t *)nsfb->ptr;          /* tambien a pantalla completa: lo usa el aviso de descarga */
    if (bos_win)
        return 0;
    saved = malloc(sz);
    if (saved) memcpy(saved, (void *)(unsigned long)bi->fb, sz);
    mx = nsfb->width / 2; my = nsfb->height / 2;
    K->rawin(0, 0, 0);
    return 0;
}

static int bos_fini(nsfb_t *nsfb)
{
    const struct bootinfo *bi = BI;
    if (bos_win) {
        wbusy = 1;
        BARRIER();
        wbuf = 0;
        free(nsfb->ptr);
        nsfb->ptr = 0;
        return 0;
    }
    wbuf = 0;                              /* nadie debe seguir pintando en un buffer que vamos a liberar */
    K->rawin(1, 0, 0);
    libc_console(1);
    {   unsigned long n;                       /* el registro de NetSurf (con -v) queda en /NSLOG.TXT */
        const char *log = libc_captured(&n);
        if (log && n) {
            FILE *f = fopen("/NSLOG.TXT", "w");
            if (f) { fwrite(log, 1, n, f); fclose(f); }
            else { char m[80]; snprintf(m, sizeof m, "NETSURF: no pude guardar el registro (errno %d, %lu bytes)\n", errno, n); K->print(m); }
        }
    }
    if (saved) { memcpy((void *)(unsigned long)bi->fb, saved, (size_t)bi->pitch * bi->h); free(saved); saved = 0; }
    free(nsfb->ptr);
    nsfb->ptr = 0;
    return 0;
}

int  bos_play_prepare(void);                           /* bos_download.c: un video .BVC bajado, listo para PLAY */
static void blit(nsfb_t *nsfb, int x0, int y0, int x1, int y1);

static bool bos_input(nsfb_t *nsfb, nsfb_event_t *ev, int timeout)
{
    if (!bos_win && bos_play_prepare()) {              /* pantalla completa: PLAY aqui mismo y luego repintar todo */
        K->exec("PLAY.APP");
        blit(nsfb, 0, 0, nsfb->width, nsfb->height);
    }
    unsigned end = K->ms() + (unsigned)(timeout < 0 ? 0 : timeout);
    (void)nsfb;
    for (;;) {
        if (!bos_win) pump();
        if (qh != qt) { BARRIER(); *ev = q[qh]; BARRIER(); qh = (qh + 1) % QN; return true; }
        if (timeout == 0 || (timeout > 0 && (int)(K->ms() - end) >= 0)) break;
        K->sleep(5);                                   /* deja correr el escritorio, audio, tareas... */
    }
    ev->type = NSFB_EVENT_CONTROL;
    ev->value.controlcode = NSFB_CONTROL_TIMEOUT;
    return true;
}

static int bos_claim(nsfb_t *nsfb, nsfb_bbox_t *box)
{
    struct nsfb_cursor_s *c = nsfb->cursor;
    if (c && c->plotted && nsfb_plot_bbox_intersect(box, &c->loc))
        nsfb_cursor_clear(nsfb, c);
    return 0;
}

static int bos_update(nsfb_t *nsfb, nsfb_bbox_t *box)
{
    struct nsfb_cursor_s *c = nsfb->cursor;
    if (bos_win) {                                     /* el escritorio pone su propia flecha */
        win_dirty(box->x0, box->y0, box->x1, box->y1);
        return 0;
    }
    if (c && !c->plotted) nsfb_cursor_plot(nsfb, c);
    blit(nsfb, box->x0, box->y0, box->x1, box->y1);
    if (c) blit(nsfb, c->loc.x0 - c->hotspot_x, c->loc.y0 - c->hotspot_y, c->loc.x1, c->loc.y1);
    return 0;
}

static int bos_cursor(nsfb_t *nsfb, struct nsfb_cursor_s *c)
{
    nsfb_bbox_t redraw, shift;
    if (bos_win || !c || !c->plotted) return 0;
    shift = c->loc;
    shift.x0 -= c->hotspot_x; shift.y0 -= c->hotspot_y;
    shift.x1 -= c->hotspot_x; shift.y1 -= c->hotspot_y;
    nsfb_plot_add_rect(&c->savloc, &shift, &redraw);
    nsfb_cursor_clear(nsfb, c);
    nsfb_cursor_plot(nsfb, c);
    blit(nsfb, redraw.x0, redraw.y0, redraw.x1, redraw.y1);
    return 0;
}

static const nsfb_surface_rtns_t bos_rtns = {
    .defaults = bos_defaults,
    .initialise = bos_init,
    .finalise = bos_fini,
    .geometry = bos_geometry,
    .input = bos_input,
    .claim = bos_claim,
    .update = bos_update,
    .cursor = bos_cursor,
};

void bos_surface_register(const struct kapi *k)
{
    K = k;
    _nsfb_register_surface(NSFB_SURFACE_LINUX, &bos_rtns, "bos");
}

/* ======================= aviso de transferencia con barra =======================
 * La peticion a BN bloquea la tarea de NetSurf de principio a fin: ni la pagina ni la barra de estado de
 * fbtk se repintan mientras baja. El titulo si (lo dibuja el escritorio), pero eso solo sirve corriendo en
 * una ventana; a pantalla completa no hay titulo donde mirar y la pantalla se queda congelada sin mas.
 *
 * Asi que la barra se pinta a mano en el buffer de NetSurf (XRGB8888, el mismo en los dos modos) y se manda
 * a la pantalla sin pasar por NetSurf:
 *   - a pantalla completa, con blit_to(), que es lo que usa el propio NetSurf
 *   - en ventana, marcando el rectangulo sucio para que el escritorio lo copie en su siguiente cuadro
 * Antes de pintar se guarda lo que habia debajo y al terminar se devuelve, para no depender de que NetSurf
 * repinte justo ese trozo (bajando una imagen de la pagina puede que no lo haga).
 *
 * Lo llama bos_prog() desde la tarea de NetSurf, dentro del callback de avance de BN. El escritorio NO. */
#define PGW 304
#define PGH 62
static uint32_t *pg_save;                  /* lo que habia debajo del aviso */
static int pg_x, pg_y;

static void pg_fill(int x, int y, int w, int h, uint32_t c)
{
    int i, j;
    for (j = 0; j < h; j++) {
        uint32_t *p;
        if (y + j < 0 || y + j >= wbh) continue;
        p = wbuf + (size_t)(y + j) * wbw;
        for (i = 0; i < w; i++)
            if (x + i >= 0 && x + i < wbw) p[x + i] = c;
    }
}
static void pg_glyph(int x, int y, int ch, uint32_t c)
{
    const uint8_t *g = (const uint8_t *)0x6800 + (ch & 255) * 16;   /* la 8x16 del BIOS, como vga.c */
    int i, j;
    for (i = 0; i < 16; i++) {
        unsigned bits = g[i];
        if (!bits) continue;
        for (j = 0; j < 8; j++)
            if (bits & (0x80u >> j)) pg_fill(x + j, y + i, 1, 1, c);
    }
}
static void pg_text(int x, int y, const char *s, uint32_t c)
{
    for (; *s; s++, x += 8) {
        if (x + 8 > pg_x + PGW - 6) return;          /* no dejar que un nombre largo se salga de la caja */
        pg_glyph(x, y, (unsigned char)*s, c);
    }
}
static void pg_push(void)
{
    if (bos_win) win_dirty(pg_x, pg_y, pg_x + PGW, pg_y + PGH);
    else blit_to(wbuf, wbw, wbh, pg_x, pg_y, pg_x + PGW, pg_y + PGH, 0, 0);
}
/* on=0: quita el aviso y devuelve lo que habia debajo. on=1: lo pinta/actualiza. */
void bos_prog(int on, int sube, unsigned done, unsigned total, const char *que)
{
    char l[48];
    int iw, fill, j;
    if (!wbuf || wbusy || wbw < PGW + 8 || wbh < PGH + 8) return;
    if (!on) {
        if (pg_puesto && pg_save) {
            for (j = 0; j < PGH; j++)
                memcpy(wbuf + (size_t)(pg_y + j) * wbw + pg_x, pg_save + (size_t)j * PGW, PGW * 4);
            pg_push();
        }
        pg_puesto = 0;
        return;
    }
    if (!pg_puesto) {
        pg_x = (wbw - PGW) / 2; pg_y = (wbh - PGH) / 2;
        if (!pg_save) pg_save = malloc((size_t)PGW * PGH * 4);
        if (pg_save)
            for (j = 0; j < PGH; j++)
                memcpy(pg_save + (size_t)j * PGW, wbuf + (size_t)(pg_y + j) * wbw + pg_x, PGW * 4);
        pg_puesto = 1;
    }
    pg_fill(pg_x, pg_y, PGW, PGH, 0x00303088);                      /* caja */
    pg_fill(pg_x, pg_y, PGW, 1, 0x00FFFFFF); pg_fill(pg_x, pg_y + PGH - 1, PGW, 1, 0x00FFFFFF);
    pg_fill(pg_x, pg_y, 1, PGH, 0x00FFFFFF); pg_fill(pg_x + PGW - 1, pg_y, 1, PGH, 0x00FFFFFF);
    snprintf(l, sizeof l, "%s %s", sube ? "Subiendo" : "Bajando", que && *que ? que : "de la red...");
    pg_text(pg_x + 6, pg_y + 4, l, 0x00FFFFFF);
    iw = PGW - 16;
    pg_fill(pg_x + 8, pg_y + 24, iw, 10, 0x00181818);
    pg_fill(pg_x + 8, pg_y + 24, iw, 1, 0x00909090); pg_fill(pg_x + 8, pg_y + 33, iw, 1, 0x00909090);
    if (total) {
        fill = (int)((unsigned long long)done * (unsigned)(iw - 2) / total);
        if (fill > iw - 2) fill = iw - 2;
        pg_fill(pg_x + 9, pg_y + 25, fill, 8, 0x0055DD55);
    } else {                                                        /* sin Content-Length: un bloque que va y viene */
        int t = (int)((done >> 14) % (unsigned)(2 * (iw - 24) + 2));
        if (t > iw - 24) t = 2 * (iw - 24) - t;
        pg_fill(pg_x + 9 + t, pg_y + 25, 22, 8, 0x0055DD55);
    }
    if (total)
        snprintf(l, sizeof l, "%u / %u KB  (%u%%)", done >> 10, total >> 10,
                 (unsigned)((unsigned long long)done * 100 / total));
    else
        snprintf(l, sizeof l, "%u KB (el servidor no dijo cuanto)", done >> 10);
    pg_text(pg_x + 6, pg_y + 40, l, 0x00FFFFFF);
    pg_push();
}

/* ======================= ventana del escritorio (esto corre en la tarea del escritorio) ======================= */

static const uint8_t c64[16][3] = {
    { 0x00, 0x00, 0x00 }, { 0xFF, 0xFF, 0xFF }, { 0x68, 0x37, 0x2B }, { 0x70, 0xA4, 0xB2 },
    { 0x6F, 0x3D, 0x86 }, { 0x58, 0x8D, 0x43 }, { 0x35, 0x28, 0x79 }, { 0xB8, 0xC7, 0x6F },
    { 0x6F, 0x4F, 0x25 }, { 0x43, 0x39, 0x00 }, { 0x9A, 0x67, 0x59 }, { 0x44, 0x44, 0x44 },
    { 0x6C, 0x6C, 0x6C }, { 0x9A, 0xD2, 0x84 }, { 0x6C, 0x5E, 0xB5 }, { 0x95, 0x95, 0x95 }
};
static uint8_t lut[32768];                 /* RGB555 -> color del C64 mas cercano */
static int ov_on, ov_rect[4], ov_real[4], have_ov, last_mode = -1;

void bos_win_setup(const struct kapi *k)
{
    int i, kk;
    K = k;
    bos_win = 1;
    wsc = k->scr_w() > 0 ? BI->w / k->scr_w() : 1;
    if (wsc < 1) wsc = 1;
    have_ov = k->ver >= 6 && k->overlay && BI->gfx && BI->fb && (BI->bpp == 16 || BI->bpp == 24 || BI->bpp == 32);
    for (i = 0; i < 32768; i++) {
        int r = ((i >> 10) & 31) * 255 / 31, g = ((i >> 5) & 31) * 255 / 31, b = (i & 31) * 255 / 31, best = 0;
        long bd = -1;
        for (kk = 0; kk < 16; kk++) {
            long dr = r - c64[kk][0], dg = g - c64[kk][1], db = b - c64[kk][2];
            long d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
            if (bd < 0 || d < bd) { bd = d; best = kk; }
        }
        lut[i] = (uint8_t)best;
    }
}
int bos_win_scale(void) { return wsc; }

/* ---- avisos en la barra de titulo ----
 * La peticion a BN bloquea la tarea de NetSurf de principio a fin, asi que su barra de estado (un widget de
 * fbtk) no se repinta hasta que termine: mientras baja, la ventana se queda igual y no hay manera de saber si
 * esta pasando algo. El titulo, en cambio, lo dibuja el escritorio, que no se para nunca. Asi que el avance y
 * el "Guardado en ..." van ahi (lo escribe la tarea de NetSurf, lo lee el escritorio). */
static volatile char note[88];
static volatile unsigned note_ms;
void bos_note(const char *s)
{
    int i;
    for (i = 0; i < (int)sizeof note - 2 && s[i]; i++) note[i] = s[i];
    note[i] = 0;
    note_ms = K ? K->ms() : 0;
}
/* lo lee bos_main en w_frame (ya en el escritorio). 0 = nada que mostrar; el ultimo aviso dura 8 segundos */
const char *bos_note_get(void)
{
    if (!note[0]) return 0;
    if (K && note_ms && K->ms() - note_ms > 8000u) { note[0] = 0; return 0; }
    return (const char *)note;
}

static void ov_off(void)
{
    if (ov_on) { K->overlay(1, 0); ov_on = 0; }
}

/* 0 = sin hueco (sin foco...), 1 = el hueco sigue donde estaba, 2 = recien puesto o movido: copiar todo */
static int ov_sync(struct wctx *c)
{
    int r[4];
    if (!have_ov || !c->focus) { ov_off(); return 0; }
    r[0] = c->sx; r[1] = c->sy; r[2] = c->w; r[3] = c->h;
    if (ov_on && !memcmp(r, ov_rect, sizeof r)) return 1;
    memcpy(ov_rect, r, sizeof r);
    if (!K->overlay(0, r)) { ov_on = 0; return 0; }
    memcpy(ov_real, r, sizeof r);
    ov_on = 1;
    return 2;
}

/* sin foco: la pagina en los 16 colores del escritorio (con un poco de tramado) */
static void to_pix(struct wctx *c, const uint32_t *b, int bw, int bh, int x0, int y0, int x1, int y1)
{
    static const int bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    int lx0 = x0 / wsc, ly0 = y0 / wsc, lx1 = (x1 + wsc - 1) / wsc, ly1 = (y1 + wsc - 1) / wsc, x, y;
    if (lx1 > c->w) lx1 = c->w;
    if (ly1 > c->h) ly1 = c->h;
    for (y = ly0; y < ly1; y++) {
        uint8_t *o = c->pix + (size_t)y * c->stride;
        int sy = y * wsc;
        for (x = lx0; x < lx1; x++) {
            int sx = x * wsc, t, r, g, bl;
            uint32_t p;
            if (sx >= bw || sy >= bh) { o[x] = 1; continue; }
            p = b[(size_t)sy * bw + sx];
            t = (bayer[y & 3][x & 3] - 8) * 3;
            r = (int)((p >> 16) & 255) + t; g = (int)((p >> 8) & 255) + t; bl = (int)(p & 255) + t;
            if (r < 0) r = 0; if (r > 255) r = 255;
            if (g < 0) g = 0; if (g > 255) g = 255;
            if (bl < 0) bl = 0; if (bl > 255) bl = 255;
            o[x] = lut[((r >> 3) << 10) | ((g >> 3) << 5) | (bl >> 3)];
        }
    }
    if (lx1 > lx0 && ly1 > ly0) c->damage(c, lx0, ly0, lx1 - lx0, ly1 - ly0);
}

/* lo llama frame() de la ventana unas 60 veces por segundo */
void bos_win_paint(struct wctx *c)
{
    const uint32_t *b;
    int bw, bh, x0, y0, x1, y1, mode;
    if (wbusy || !wbuf) return;
    b = wbuf; bw = wbw; bh = wbh;
    mode = ov_sync(c);
    if (mode == 2 || (mode ? 1 : 0) != last_mode) {   /* cambio de foco o de sitio: todo de nuevo */
        x0 = 0; y0 = 0; x1 = bw; y1 = bh;
        dx0 = dy0 = dx1 = dy1 = 0;
        if (!mode && last_mode != 0) memset(c->pix, 1, (size_t)c->stride * c->h);
    } else {
        if (dx1 <= dx0) return;
        x0 = dx0; y0 = dy0; x1 = dx1; y1 = dy1;
        dx0 = dy0 = dx1 = dy1 = 0;
    }
    last_mode = mode ? 1 : 0;
    if (mode) {
        /* el interior empieza en ov_real; si la ventana se sale por arriba o la izquierda, el hueco viene recortado */
        int ox = ov_real[0] - (c->sx < 0 ? -c->sx * wsc : 0), oy = ov_real[1] - (c->sy < 0 ? -c->sy * wsc : 0);
        int bx = ov_real[0] - ox, by = ov_real[1] - oy;     /* parte del buffer que se ve */
        if (x0 < bx) x0 = bx;
        if (y0 < by) y0 = by;
        if (x1 > bx + ov_real[2]) x1 = bx + ov_real[2];
        if (y1 > by + ov_real[3]) y1 = by + ov_real[3];
        blit_to(b, bw, bh, x0, y0, x1, y1, ox, oy);
        K->overlay(2, 0);
    } else
        to_pix(c, b, bw, bh, x0, y0, x1, y1);
}

void bos_win_lost(void) { ov_off(); last_mode = -1; }   /* al cerrar la ventana */

/* raton del escritorio (coordenadas de la zona interior, en pixeles del escritorio) */
void bos_win_mouse(int x, int y, int btn, int prev)
{
    static const int bit[3] = { 1, 2, 4 }, key[3] = { NSFB_KEY_MOUSE_1, NSFB_KEY_MOUSE_3, NSFB_KEY_MOUSE_2 };
    static int lx = -1, ly = -1;
    int i;
    if (x != lx || y != ly) { push(NSFB_EVENT_MOVE_ABSOLUTE, 0, x * wsc + wsc / 2, y * wsc + wsc / 2); lx = x; ly = y; }
    for (i = 0; i < 3; i++)
        if ((btn ^ prev) & bit[i])
            push((btn & bit[i]) ? NSFB_EVENT_KEY_DOWN : NSFB_EVENT_KEY_UP, key[i], 0, 0);
}

void bos_win_resize(int w, int h) { push(NSFB_EVENT_RESIZE, 0, w * wsc, h * wsc); }
void bos_win_quit(void) { push(NSFB_EVENT_CONTROL, NSFB_CONTROL_QUIT, 0, 0); }

/* CP437 (lo que da el teclado de BASIC-OS fuera de ASCII) -> Unicode, de 0x80 a 0xFF */
static const uint16_t cp437[128] = {
    0xC7, 0xFC, 0xE9, 0xE2, 0xE4, 0xE0, 0xE5, 0xE7, 0xEA, 0xEB, 0xE8, 0xEF, 0xEE, 0xEC, 0xC4, 0xC5,
    0xC9, 0xE6, 0xC6, 0xF4, 0xF6, 0xF2, 0xFB, 0xF9, 0xFF, 0xD6, 0xDC, 0xA2, 0xA3, 0xA5, 0x20A7, 0x192,
    0xE1, 0xED, 0xF3, 0xFA, 0xF1, 0xD1, 0xAA, 0xBA, 0xBF, 0x2310, 0xAC, 0xBD, 0xBC, 0xA1, 0xAB, 0xBB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F, 0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x3B1, 0xDF, 0x393, 0x3C0, 0x3A3, 0x3C3, 0xB5, 0x3C4, 0x3A6, 0x398, 0x3A9, 0x3B4, 0x221E, 0x3C6, 0x3B5, 0x2229,
    0x2261, 0xB1, 0x2265, 0x2264, 0x2320, 0x2321, 0xF7, 0x2248, 0xB0, 0x2219, 0xB7, 0x221A, 0x207F, 0xB2, 0x25A0, 0xA0,
};

static void tap(int code) { push(NSFB_EVENT_KEY_DOWN, code, 0, 0); push(NSFB_EVENT_KEY_UP, code, 0, 0); }

/* tecla del escritorio (ASCII/CP437 + KEY_* de kapi.h) */
void bos_win_key(int k)
{
    int code = 0;
    switch (k) {
    case KEY_UP:    code = NSFB_KEY_UP; break;
    case KEY_DOWN:  code = NSFB_KEY_DOWN; break;
    case KEY_LEFT:  code = NSFB_KEY_LEFT; break;
    case KEY_RIGHT: code = NSFB_KEY_RIGHT; break;
    case KEY_HOME:  code = NSFB_KEY_HOME; break;
    case KEY_END:   code = NSFB_KEY_END; break;
    case KEY_PGUP:  code = NSFB_KEY_PAGEUP; break;
    case KEY_PGDN:  code = NSFB_KEY_PAGEDOWN; break;
    case KEY_DEL:   code = NSFB_KEY_DELETE; break;
    case 8:         code = NSFB_KEY_BACKSPACE; break;
    case 9:         code = NSFB_KEY_TAB; break;
    case 10: case 13: code = NSFB_KEY_RETURN; break;
    case 27:        code = NSFB_KEY_ESCAPE; break;
    }
    if (code) { tap(code); return; }
    if (k >= 1 && k <= 26) {                       /* Ctrl+letra: copiar, pegar, borrar linea, seleccionar todo... */
        push(NSFB_EVENT_KEY_DOWN, NSFB_KEY_LCTRL, 0, 0);
        tap('a' + k - 1);
        push(NSFB_EVENT_KEY_UP, NSFB_KEY_LCTRL, 0, 0);
        return;
    }
    /* el teclado de BASIC-OS da MAYUSCULAS por defecto (como la C64) y minusculas con Shift: en un navegador se
     * escribe al reves, como en cualquier PC */
    if (k >= 'A' && k <= 'Z') k += 32;
    else if (k >= 'a' && k <= 'z') k -= 32;
    else if (k == 0xA4 || k == 0xA5) k ^= 1;                 /* Ñ <-> ñ */
    else if (k == 0x80 || k == 0x87) k = k == 0x80 ? 0x87 : 0x80;   /* Ç <-> ç */
    if (k >= 32 && k < 127) { tap(0x10000 + k); return; }   /* el caracter tal cual (parche 04) */
    if (k >= 160 && k < 256) tap(0x10000 + cp437[k - 128]);
}
