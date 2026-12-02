/* bos_surface.c - superficie "bos" de libnsfb: NetSurf a pantalla completa en BASIC-OS.
 *
 * Se dibuja en un buffer en RAM (XRGB8888) y update() copia al framebuffer solo el rectangulo que cambio,
 * convirtiendo al formato real (16, 24 o 32 bits, segun la bootinfo). Teclado y raton en crudo con K->rawin,
 * como DOOM. Al terminar se devuelve la pantalla como estaba.
 * Salir: F10 o Ctrl+Q. */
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

static const struct kapi *K;
static uint8_t *saved;                     /* pantalla de antes */
static int mx, my, mbtn;                   /* raton (absoluto, lo llevamos nosotros) */
static int e0, ctrl, quit_req;

/* cola chica de eventos: un scancode o un clic puede dar mas de uno */
#define QN 32
static nsfb_event_t q[QN];
static int qh, qt;
static void push(enum nsfb_event_type_e t, int code, int x, int y)
{
    int n = (qt + 1) % QN;
    if (n == qh) return;
    q[qt].type = t;
    if (t == NSFB_EVENT_MOVE_ABSOLUTE) { q[qt].value.vector.x = x; q[qt].value.vector.y = y; q[qt].value.vector.z = 0; }
    else if (t == NSFB_EVENT_CONTROL) q[qt].value.controlcode = code;
    else q[qt].value.keycode = code;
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

/* ---- copiar al framebuffer real ---- */
static void blit(nsfb_t *nsfb, int x0, int y0, int x1, int y1)
{
    const struct bootinfo *bi = BI;
    uint8_t *fb = (uint8_t *)(unsigned long)bi->fb;
    int bypp = (bi->bpp + 7) / 8, x, y;
    int abgr = nsfb->format == NSFB_FMT_XBGR8888 || nsfb->format == NSFB_FMT_ABGR8888;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > nsfb->width) x1 = nsfb->width;
    if (y1 > nsfb->height) y1 = nsfb->height;
    if (x1 > bi->w) x1 = bi->w;
    if (y1 > bi->h) y1 = bi->h;
    for (y = y0; y < y1; y++) {
        const uint32_t *src = (const uint32_t *)(nsfb->ptr + y * nsfb->linelen) + x0;
        uint8_t *dst = fb + (unsigned)y * bi->pitch + (unsigned)x0 * bypp;
        if (bi->bpp == 32 && !abgr && bi->rp == 16 && bi->gp == 8 && bi->bp == 0) {
            memcpy(dst, src, (size_t)(x1 - x0) * 4);
            continue;
        }
        for (x = x0; x < x1; x++, src++, dst += bypp) {
            uint32_t p = *src, r, g, b, v;
            if (abgr) { r = p & 255; g = (p >> 8) & 255; b = (p >> 16) & 255; }
            else      { r = (p >> 16) & 255; g = (p >> 8) & 255; b = p & 255; }
            v = ((r >> (8 - bi->rs)) << bi->rp) | ((g >> (8 - bi->gs)) << bi->gp) | ((b >> (8 - bi->bs)) << bi->bp);
            if (bypp == 4) *(uint32_t *)dst = v;
            else if (bypp == 3) { dst[0] = (uint8_t)v; dst[1] = (uint8_t)(v >> 8); dst[2] = (uint8_t)(v >> 16); }
            else *(uint16_t *)dst = (uint16_t)v;
        }
    }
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
    if (w > 0) nsfb->width = w > BI->w ? BI->w : w;
    if (h > 0) nsfb->height = h > BI->h ? BI->h : h;
    if (fmt != NSFB_FMT_ANY) nsfb->format = fmt;
    if (nsfb->format != NSFB_FMT_XRGB8888 && nsfb->format != NSFB_FMT_XBGR8888 &&
        nsfb->format != NSFB_FMT_ABGR8888 && nsfb->format != NSFB_FMT_ARGB8888)
        nsfb->format = NSFB_FMT_XRGB8888;            /* solo dibujamos a 32 bits; blit convierte */
    select_plotters(nsfb);
    nsfb->linelen = nsfb->width * 4;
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
    saved = malloc(sz);
    if (saved) memcpy(saved, (void *)(unsigned long)bi->fb, sz);
    mx = nsfb->width / 2; my = nsfb->height / 2;
    K->rawin(0, 0, 0);
    libc_console(0);                       /* los mensajes de NetSurf no deben pintarse encima de la pagina */
    return 0;
}

static int bos_fini(nsfb_t *nsfb)
{
    const struct bootinfo *bi = BI;
    K->rawin(1, 0, 0);
    libc_console(1);
    {   unsigned long n;                       /* el registro de NetSurf (con -v) queda en /NETSURF/LOG.TXT */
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

static bool bos_input(nsfb_t *nsfb, nsfb_event_t *ev, int timeout)
{
    unsigned end = K->ms() + (unsigned)(timeout < 0 ? 0 : timeout);
    (void)nsfb;
    for (;;) {
        pump();
        if (qh != qt) { *ev = q[qh]; qh = (qh + 1) % QN; return true; }
        if (timeout == 0 || (timeout > 0 && (int)(K->ms() - end) >= 0)) break;
        K->sleep(5);                                   /* deja correr audio, tareas, etc. */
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
    if (c && !c->plotted) nsfb_cursor_plot(nsfb, c);
    blit(nsfb, box->x0, box->y0, box->x1, box->y1);
    if (c) blit(nsfb, c->loc.x0 - c->hotspot_x, c->loc.y0 - c->hotspot_y, c->loc.x1, c->loc.y1);
    return 0;
}

static int bos_cursor(nsfb_t *nsfb, struct nsfb_cursor_s *c)
{
    nsfb_bbox_t redraw, shift;
    if (!c || !c->plotted) return 0;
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

/* los modulos de BASIC-OS no corren constructores de C: el arranque llama a esto a mano */
void bos_surface_register(const struct kapi *k)
{
    K = k;
    _nsfb_register_surface(NSFB_SURFACE_LINUX, &bos_rtns, "bos");
}
