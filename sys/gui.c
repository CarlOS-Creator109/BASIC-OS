/* gui.c - escritorio y gestor de ventanas de PC BASIC (modulo /SYS/GUI.SYS)
 *
 * Las ventanas se ponen ENCIMA de lo que ya hay en pantalla (la terminal del kernel sigue
 * debajo, en la capa FB0). Cada ventana tiene su propia superficie; el escritorio las mezcla en
 * el plano del escritorio y el kernel compone todas las capas:
 *
 *   FB0 terminal  <  FB1 dibujo de programas  <  plano del escritorio  <  FB2  <  FB3
 *
 * Funciones: ventanas que se mueven, se agrandan, se maximizan y se cierran; terminal BASIC
 * en ventana (con su propio plano de PLOT); apps de ventana (.APP con struct wapp); fondos
 * animados; barra de tareas con reloj. El kernel llama a wm_hook() ~60 veces por segundo desde
 * cualquier espera, asi las ventanas siguen vivas aunque un programa BASIC este corriendo.
 */
#include "version.h"
#include "ui.h"
#include "mod_head.h"
#include "binwin.h"
#include "tienda.h"
#include "binicon.h"

#define MAXW   10
#define BD     3                        /* borde de la ventana */
#define TH     20                       /* barra de titulo */
#define TBAR   28                       /* barra de tareas */
#define ICON_W 96
#define ICON_H 84
#define NBG    15
enum { BG_CUBO = 6, BG_B3D, BG_MAR, BG_COMP, BG_IMG, BG_GAL, BG_AUR, BG_TUN, BG_W98 };   /* 0007: los nuevos van despues de
                                                                               * IMAGEN, para no cambiar el FONDO= guardado */
#define BG_ESFX(m) (((m) >= BG_B3D && (m) <= BG_COMP) || ((m) >= BG_GAL && (m) <= BG_TUN))   /* los de gui_fx.h / FONDOFX.ELF */
#define BG_FXM(m)  ((m) >= BG_GAL ? (m) - BG_GAL + 3 : (m) - BG_B3D)

/* ---- estado ---- */
static int SW, SH;
static u8 *desk;
static u8 *pool;
static unsigned slot_sz;
static int nslots;
static u8 slot_used[2 * MAXW + 2];

struct win {
    int used;
    int x, y, w, h;                     /* rectangulo exterior */
    int minw, minh;                     /* minimo de la zona interior */
    int resizable, maxed, rx, ry, rw, rh;
    u8 *surf, *gfx;
    char title[32], appname[16];
    const struct wapp *app;
    struct wctx ctx;
    int term;                           /* 0 = app; 1 o 2 = consola del kernel */
    int rawkeys;                        /* el programa pidio scancodes (K->wm_keys): juegos, emuladores */
    char line[128], last[128];
    int ln, busy, closing, cur_on;
    unsigned cur_t;
};
static struct win wins[MAXW];
static int zord[MAXW], nz;
static int focus_w = -1;

/* recorte de dibujo */
static int cl_x0, cl_y0, cl_x1, cl_y1;
/* zona sucia del escritorio */
static int dm_x0, dm_y0, dm_x1, dm_y1;

static int mx, my, mb, pmb;
static int mode, mwin, gx, gy, gw0, gh0, rs_part;
enum { M_NONE, M_MOVE, M_RESIZE, M_CAPTURE, M_ICON };
enum { P_NONE, P_CLIENT, P_TITLE, P_CLOSE, P_MAX, P_RR, P_RB, P_RC };

static int fx_drawn;                    /* el fondo de gui_fx ya se pinto entero una vez */
static int bgmode = BG_B3D;             /* 0 = liso, 1 = azul... 6 = cubo, 7 = B 3D... 10 = imagen (siempre opacos) */
static unsigned bg_t, bg_last, borde_t;
static int es98, fondo_antes = -1;       /* 0008: tema 98BOS2 puesto, y el fondo que habia antes de el (-1 = no esta puesto) */
static int borde_fondo = 1;               /* 0008: el anillo de la pantalla lo pone el fondo (0 = siempre el del tema) */
static unsigned bg_cost;                  /* ms que costo (suavizado) el ultimo cuadro animado completo: fija el ritmo del fondo */
static int bg_ticked;
static int hover_icon = -1;
static int quit;
static char pend[128];
static int pend_set;
static unsigned last_service;
static int in_service;
/* ventana cuya funcion (frame/key/mouse/resize) se esta ejecutando ahora. Si esa funcion tarda (COSMOS bajando una
 * pagina con iPXE, por ejemplo) y llama a K->poll(), el kernel vuelve a llamar a service(): entonces se hace un
 * servicio "anidado" que mueve el raton y pinta las demas ventanas, pero a esa no le manda nada ni la deja cerrar,
 * y no se abren programas nuevos hasta que termine (podrian pisar su memoria o la de NET). */
static int cb_win = -1, nested;
static int last_sec = -1;

static const char *const bgname[NBG] = { "LISO", "AZUL", "PLASMA", "ESTRELLAS", "BARRAS", "FUEGO", "CUBO",
                                         "B 3D", "MAR", "COMPUTADORA", "IMAGEN", "GALAXIA", "AURORA", "TUNEL",
                                         "W98" };

struct item { const char *label, *icon, *app; char key; };
static const struct item items[] = {
    { "TERMINAL",    "TERM.ICB",  0,           'T' },
    { "PONG",        "PONG.ICB",  "PONG.APP",  'P' },
    { "CALCULADORA", "CALC.ICB",  "CALC.APP",  'C' },
    { "ARCHIVOS",    "FILES.ICB", "FILES.APP", 'F' },
    { "DOOM",        "DOOM.ICB",  "DOOM.APP",  'D' },
    { "COSMOS",      "COSMOS.ICB","COSMOS.APP",'N' },
    { "EDITOR",      "EDITOR.ICB","EDITOR.APP",'E' },
    { "MEZCLA",      "MEZCLA.ICB","MEZCLA.APP",'M' },
    { "C64",         "C64.ICB",   "C64.APP",   'K' },
    { "CONFIG",      "CONFIG.ICB","CONFIG.APP",'O' },
    { "MIDI",        "MIDI.ICB",  "MIDI.APP",  'I' },
};
#define NITEMS ((int)(sizeof items / sizeof items[0]))
static struct icon icons[NITEMS];

/* programas de la tienda con icono (los .BIN de la carpeta APPS que traen un bloque BICN, ver binicon.h) */
#define MAXX 20
struct xitem { char label[16]; char spec[48]; };
static struct xitem xitems[MAXX];
static struct icon xicons[MAXX];
static int nx;
#define NALL (NITEMS + nx)

/* lo que hay en ~/DESKTOP (carpetas y archivos) sale en el escritorio, despues de los programas. No va en los menus:
 * NALL son los programas, NDESK todo lo que se dibuja. Se vuelve a leer cada 2 segundos (scan_desk). */
#define MAXD 16
struct ditem { char label[16]; char spec[64]; char dir; };
static struct ditem ditems[MAXD];
static int nd;
static struct icon ic_ddir, ic_dfile, ic_dbas;
#define NDESK (NALL + nd)
static int ends_bas(const char *n)
{
    int l = 0;
    while (n[l]) l++;
    return l > 4 && n[l - 4] == '.' && (n[l - 3] & 0xDF) == 'B' && (n[l - 2] & 0xDF) == 'A' && (n[l - 1] & 0xDF) == 'S';
}
static const struct icon *icon_of(int i)
{
    if (i < NITEMS) return &icons[i];
    if (i < NALL) return &xicons[i - NITEMS];
    i -= NALL;
    return ditems[i].dir ? &ic_ddir : ends_bas(ditems[i].label) ? &ic_dbas : &ic_dfile;
}
static const char *label_of(int i)
{
    return i < NITEMS ? items[i].label : i < NALL ? xitems[i - NITEMS].label : ditems[i - NALL].label;
}

/* ---- zona sucia ---- */

static void desk_dirty(int x, int y, int w, int h)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SW) w = SW - x;
    if (y + h > SH) h = SH - y;
    if (w <= 0 || h <= 0)
        return;
    if (dm_x1 <= dm_x0) {
        dm_x0 = x; dm_y0 = y; dm_x1 = x + w; dm_y1 = y + h;
        return;
    }
    if (x < dm_x0) dm_x0 = x;
    if (y < dm_y0) dm_y0 = y;
    if (x + w > dm_x1) dm_x1 = x + w;
    if (y + h > dm_y1) dm_y1 = y + h;
}

/* ---- superficies (reparto de la memoria que cede el kernel) ---- */

static u8 *slot_alloc(void)
{
    int i;
    for (i = 0; i < nslots; i++)
        if (!slot_used[i]) {
            slot_used[i] = 1;
            return pool + (unsigned)i * slot_sz;
        }
    return 0;
}

static void slot_free(u8 *p)
{
    if (p)
        slot_used[(unsigned)(p - pool) / slot_sz] = 0;
}

/* ---- dibujo en el plano del escritorio, con recorte ---- */

static void d_rect(int x, int y, int w, int h, int c)
{
    int j, i, x1 = x + w, y1 = y + h;
    if (x < cl_x0) x = cl_x0;
    if (y < cl_y0) y = cl_y0;
    if (x1 > cl_x1) x1 = cl_x1;
    if (y1 > cl_y1) y1 = cl_y1;
    if (x1 <= x || y1 <= y)
        return;
    for (j = y; j < y1; j++) {
        u8 *d = desk + j * SW + x;
        for (i = 0; i < x1 - x; i++)
            d[i] = (u8)c;
    }
}

static void d_glyph(int x, int y, int ch, int fg, int bg)
{
    const u8 *g = FONT + (ch & 255) * 16;
    int i, j;
    if (x >= cl_x1 || x + 8 <= cl_x0 || y >= cl_y1 || y + 16 <= cl_y0)
        return;
    for (i = 0; i < 16; i++) {
        int yy = y + i;
        if (yy < cl_y0 || yy >= cl_y1)
            continue;
        for (j = 0; j < 8; j++) {
            int xx = x + j;
            if (xx < cl_x0 || xx >= cl_x1)
                continue;
            if (g[i] & (0x80 >> j))
                desk[yy * SW + xx] = (u8)fg;
            else if (bg >= 0)
                desk[yy * SW + xx] = (u8)bg;
        }
    }
}

static void d_text(int x, int y, const char *s, int fg, int bg)
{
    for (; *s; s++, x += 8)
        d_glyph(x, y, (u8)*s, fg, bg);
}

static void d_bevel(int x, int y, int w, int h, int bg, int down)
{
    d_rect(x, y, w, h, C_T_SOMBRA);
    d_rect(x, y, w - 1, h - 1, down ? C_T_SOMBRA : C_T_RESALTE2);
    d_rect(x + 1, y + 1, w - 2, h - 2, down ? C_T_SOMBRA : C_T_CARA);
    d_rect(x + 2, y + 2, w - 4, h - 4, bg);
}

/* ---- fondos animados ---- */

static int isin(int a)                   /* seno de 256 pasos por vuelta, -127..127 */
{
    int s;
    a &= 255;
    if (a < 128) {
        s = a * (128 - a);
        return s * 127 / 4096;
    }
    a -= 128;
    s = a * (128 - a);
    return -(s * 127 / 4096);
}

static unsigned rng = 12345;
static unsigned rnd(void)
{
    rng = rng * 1103515245u + 12345u;
    return (rng >> 16) & 0x7FFF;
}

#include "gui_fx.h"
#include "gui_plug.h"
#include "gui_wall.h"

static const u8 ramp[16] = { 6, 14, 3, 13, 7, 1, 7, 8, 10, 2, 4, 6, 14, 3, 13, 5 };

#define NSTAR 260
struct star { int x, y, z; };
static struct star stars[NSTAR];
#define FWMAX 400
#define FHMAX 300
static u8 fire[FHMAX][FWMAX];
static int fw, fh;
static const u8 heat[16] = { 0, 0, 9, 9, 2, 2, 10, 8, 8, 7, 7, 15, 1, 1, 1, 1 };

static void star_reset(struct star *s, int first)
{
    s->x = (int)(rnd() % 2001) - 1000;
    s->y = (int)(rnd() % 1201) - 600;
    s->z = first ? (int)(rnd() % 1000) + 1 : 1000;
}

static void bg_init(void)
{
    int i;
    for (i = 0; i < NSTAR; i++)
        star_reset(&stars[i], 1);
    fw = SW / 4 + 1;
    fh = SH / 4 + 1;
    if (fw > FWMAX) fw = FWMAX;
    if (fh > FHMAX) fh = FHMAX;
    for (i = 0; i < FHMAX * FWMAX; i++)
        ((u8 *)fire)[i] = 0;
}

static void bg_step(void)                /* avanza la animacion un cuadro */
{
    int i, x, y;
    if (bgmode == 3 || bgmode == BG_B3D) {
        for (i = 0; i < NSTAR; i++) {
            stars[i].z -= 14;
            if (stars[i].z < 4)
                star_reset(&stars[i], 0);
        }
    } else if (bgmode == 5) {
        for (x = 0; x < fw; x++)
            fire[fh - 1][x] = (u8)((rnd() & 3) ? 255 : (rnd() & 127));
        for (y = fh - 2; y >= 0; y--)                    /* de abajo hacia arriba: la llama sube entera */
            for (x = 0; x < fw; x++) {
                int a = fire[y + 1][x], b = fire[y + 1][x > 0 ? x - 1 : x],
                    c = fire[y + 1][x + 1 < fw ? x + 1 : x], d = y + 2 < fh ? fire[y + 2][x] : a;
                int v = ((a + b + c + d) >> 2) - (int)(rnd() % 7);
                fire[y][x] = (u8)(v < 0 ? 0 : v);
            }
    }
}

static void cube_draw(void);

static void bg_draw(void)
{
    int x, y, bx0 = cl_x0 & ~3, by0 = cl_y0 & ~3;
    int t = (int)bg_t;
    switch (bgmode) {
    case 0:
        d_rect(cl_x0, cl_y0, cl_x1 - cl_x0, cl_y1 - cl_y0, C_DGREY);  /* liso: la terminal de abajo nunca se ve */
        break;
    case 1:
        d_rect(cl_x0, cl_y0, cl_x1 - cl_x0, cl_y1 - cl_y0, C_BLUE);
        break;
    case 2:
        for (y = by0; y < cl_y1; y += 4)
            for (x = bx0; x < cl_x1; x += 4) {
                int bx = x >> 2, by = y >> 2;
                int v = isin(bx * 3 + t) + isin(by * 5 + t * 2) + isin((bx + by) * 2 + t * 3) +
                        isin(((bx * bx + by * by) >> 5) + t);
                d_rect(x, y, 4, 4, ramp[((v + 508) * 16 / 1017) & 15]);
            }
        break;
    case 3: {
        int i;
        d_rect(cl_x0, cl_y0, cl_x1 - cl_x0, cl_y1 - cl_y0, C_BLACK);
        for (i = 0; i < NSTAR; i++) {
            int sx = SW / 2 + stars[i].x * 160 / stars[i].z, sy = SH / 2 + stars[i].y * 160 / stars[i].z;
            int sz = stars[i].z < 250 ? 4 : (stars[i].z < 600 ? 3 : 2);
            int c = stars[i].z < 250 ? C_WHITE : (stars[i].z < 600 ? C_LGREY : C_GREY);
            d_rect(sx, sy, sz, sz, c);
        }
        break;
    }
    case BG_B3D:
        fx_draw(FXM_B3D);
        break;
    case BG_MAR:
        fx_draw(FXM_MAR);
        break;
    case BG_COMP:
        fx_draw(FXM_COMP);
        break;
    case BG_IMG:
        wall_draw();
        break;
    case BG_GAL: case BG_AUR: case BG_TUN:              /* 0007 */
        fx_draw(BG_FXM(bgmode));
        break;
    case BG_W98:                                        /* 0008: liso, verde azulado */
        d_rect(cl_x0, cl_y0, cl_x1 - cl_x0, cl_y1 - cl_y0, pal_ok ? SP_BEIGE1 : C_CYAN);
        break;
    case 4:
        for (y = cl_y0; y < cl_y1; y++) {
            int p = (y + (isin(y * 2 + t * 3) >> 2) + isin(t) / 2) & 63;
            int c;
            if (p < 6)       c = C_BLUE;
            else if (p < 12) c = C_LBLUE;
            else if (p < 18) c = C_CYAN;
            else if (p < 24) c = C_WHITE;
            else if (p < 30) c = C_CYAN;
            else if (p < 36) c = C_LBLUE;
            else if (p < 42) c = C_BLUE;
            else             c = C_BLACK;
            d_rect(cl_x0, y, cl_x1 - cl_x0, 1, c);
        }
        break;
    case 6:
        cube_draw();
        break;
    default:
        for (y = by0; y < cl_y1; y += 4)
            for (x = bx0; x < cl_x1; x += 4) {
                int gx2 = x >> 2, gy2 = y >> 2;
                if (gx2 < fw && gy2 < fh)
                    d_rect(x, y, 4, 4, heat[fire[gy2][gx2] >> 4]);
                else
                    d_rect(x, y, 4, 4, C_BLACK);
            }
        break;
    }
}

/* ---- fondo CUBO: un cubo 3D con los colores de la terminal (caras azules, aristas blancas como las letras) que gira
 *      sobre su eje vertical y se inclina hacia donde esta el raton. Todo con enteros. ---- */
#define CB_S 1024                               /* medio lado del cubo */
#define CB_D 3300                               /* distancia de la camara al centro */
static int cb_yaw, cb_pitch, cb_spin;           /* angulos en 1/4096 de vuelta */
#define CB_TILT 360                             /* inclinacion de base (~32 grados): siempre se ve la cara de arriba */
static int cb_x[8], cb_y[8];                    /* vertices proyectados (coordenadas del escritorio) */
static int cb_fc[6];                            /* color de cada cara visible, -1 = de espaldas */
static int cb_x0, cb_y0, cb_x1, cb_y1;          /* rectangulo que ocupa el cubo en este cuadro */
static int cb_ready;
static const signed char cb_v[8][3] = {
    { -1, -1, -1 }, { 1, -1, -1 }, { 1, 1, -1 }, { -1, 1, -1 },
    { -1, -1, 1 }, { 1, -1, 1 }, { 1, 1, 1 }, { -1, 1, 1 } };
static const u8 cb_face[6][4] = {               /* vistas desde fuera: sentido antihorario en el espacio */
    { 4, 5, 6, 7 }, { 1, 0, 3, 2 }, { 5, 1, 2, 6 }, { 0, 4, 7, 3 }, { 7, 6, 2, 3 }, { 0, 1, 5, 4 } };
static const signed char cb_n[6][3] = { { 0, 0, 1 }, { 0, 0, -1 }, { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 } };
#define CB_DITHER 100                           /* "color" de cara oscura: azul y negro alternados */

static int fsin(int a)                          /* seno de 4096 pasos por vuelta, -127..127 (interpola isin) */
{
    int i = a >> 4, f = a & 15, s0 = isin(i), s1 = isin(i + 1);
    return s0 + (s1 - s0) * f / 16;
}

static void cb_rot(int x, int y, int z, int *ox, int *oy, int *oz)
{
    int ss = fsin(cb_spin), cs = fsin(cb_spin + 1024), sy = fsin(cb_yaw), cy = fsin(cb_yaw + 1024);
    int sp = fsin(CB_TILT + cb_pitch), cp = fsin(CB_TILT + cb_pitch + 1024);
    int x1 = (x * cs + z * ss) / 127, z1 = (z * cs - x * ss) / 127;        /* gira sobre su eje vertical */
    int y2 = (y * cp - z1 * sp) / 127, z2 = (y * sp + z1 * cp) / 127;      /* se inclina arriba/abajo */
    *ox = (x1 * cy + z2 * sy) / 127;                                       /* y voltea a izquierda/derecha */
    *oy = y2;
    *oz = (z2 * cy - x1 * sy) / 127;
}

static void cube_step(void)
{
    int i, ty, tp, cx = SW / 2, cy = (SH - TBAR) / 2, k = (SW < SH - TBAR ? SW : SH - TBAR) * 5 / 8;
    ty = (mx - cx) * 640 / (SW / 2 ? SW / 2 : 1);                          /* hasta ~56 grados hacia el raton */
    tp = (my - cy) * 480 / ((SH - TBAR) / 2 ? (SH - TBAR) / 2 : 1);      /* raton arriba = mira hacia arriba */
    if (ty > 700) ty = 700;
    if (ty < -700) ty = -700;
    if (tp > 560) tp = 560;
    if (tp < -560) tp = -560;
    cb_yaw += (ty - cb_yaw) / 6;
    cb_pitch += (tp - cb_pitch) / 6;
    cb_spin = (cb_spin + 12) & 4095;
    cb_x0 = SW; cb_y0 = SH; cb_x1 = cb_y1 = 0;
    for (i = 0; i < 8; i++) {
        int x, y, z, d;
        cb_rot(cb_v[i][0] * CB_S, cb_v[i][1] * CB_S, cb_v[i][2] * CB_S, &x, &y, &z);
        d = CB_D - z;
        cb_x[i] = cx + x * k / d;
        cb_y[i] = cy - y * k / d;
        if (cb_x[i] < cb_x0) cb_x0 = cb_x[i];
        if (cb_y[i] < cb_y0) cb_y0 = cb_y[i];
        if (cb_x[i] > cb_x1) cb_x1 = cb_x[i];
        if (cb_y[i] > cb_y1) cb_y1 = cb_y[i];
    }
    for (i = 0; i < 6; i++) {
        const u8 *f = cb_face[i];
        int ax = cb_x[f[1]] - cb_x[f[0]], ay = cb_y[f[1]] - cb_y[f[0]];
        int bx = cb_x[f[2]] - cb_x[f[0]], by = cb_y[f[2]] - cb_y[f[0]];
        int nx, ny, nz, light;
        if (ax * by - ay * bx >= 0) {           /* de espaldas (la y de pantalla va hacia abajo) */
            cb_fc[i] = -1;
            continue;
        }
        cb_rot(cb_n[i][0] * 127, cb_n[i][1] * 127, cb_n[i][2] * 127, &nx, &ny, &nz);
        light = (nz * 6 + ny * 4 - nx * 3) / 10;                            /* luz de enfrente, arriba a la izquierda */
        cb_fc[i] = light > 70 ? C_LBLUE : (light > 25 ? C_BLUE : CB_DITHER);
    }
    cb_x0 -= 2; cb_y0 -= 2; cb_x1 += 3; cb_y1 += 3;
    cb_ready = 1;
}

static void cb_span(int xa, int xb, int y, int c)
{
    int x;
    if (y < cl_y0 || y >= cl_y1)
        return;
    if (xa < cl_x0) xa = cl_x0;
    if (xb > cl_x1 - 1) xb = cl_x1 - 1;
    for (x = xa; x <= xb; x++)
        desk[y * SW + x] = (u8)(c == CB_DITHER ? (((x ^ y) & 1) ? C_BLUE : C_BLACK) : c);
}

static void cb_fill(const u8 *f, int c)         /* cuadrilatero convexo por lineas horizontales */
{
    int y, ya = SH, yb = -1, e;
    for (e = 0; e < 4; e++) {
        if (cb_y[f[e]] < ya) ya = cb_y[f[e]];
        if (cb_y[f[e]] > yb) yb = cb_y[f[e]];
    }
    if (ya < cl_y0) ya = cl_y0;
    if (yb > cl_y1 - 1) yb = cl_y1 - 1;
    for (y = ya; y <= yb; y++) {
        int xl = 1 << 30, xr = -(1 << 30);
        for (e = 0; e < 4; e++) {
            int x0 = cb_x[f[e]], y0 = cb_y[f[e]], x1 = cb_x[f[(e + 1) & 3]], y1 = cb_y[f[(e + 1) & 3]], x;
            if (y0 == y1) {
                if (y == y0) {
                    if (x0 < xl) xl = x0;
                    if (x1 < xl) xl = x1;
                    if (x0 > xr) xr = x0;
                    if (x1 > xr) xr = x1;
                }
                continue;
            }
            if ((y < y0 && y < y1) || (y > y0 && y > y1))
                continue;
            x = x0 + (x1 - x0) * (y - y0) / (y1 - y0);
            if (x < xl) xl = x;
            if (x > xr) xr = x;
        }
        if (xl <= xr)
            cb_span(xl, xr, y, c);
    }
}

static void cb_line(int x0, int y0, int x1, int y1, int c)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0;
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        int e2 = 2 * err;
        d_rect(x0, y0, 2, 2, c);
        if (x0 == x1 && y0 == y1)
            break;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void cube_draw(void)
{
    int i, e;
    d_rect(cl_x0, cl_y0, cl_x1 - cl_x0, cl_y1 - cl_y0, C_BLACK);
    if (!cb_ready)
        cube_step();
    if (cl_x1 <= cb_x0 || cl_x0 >= cb_x1 || cl_y1 <= cb_y0 || cl_y0 >= cb_y1)
        return;
    for (i = 0; i < 6; i++)
        if (cb_fc[i] >= 0)
            cb_fill(cb_face[i], cb_fc[i]);
    for (i = 0; i < 6; i++)                     /* aristas blancas, como las letras de la terminal */
        if (cb_fc[i] >= 0)
            for (e = 0; e < 4; e++)
                cb_line(cb_x[cb_face[i][e]], cb_y[cb_face[i][e]], cb_x[cb_face[i][(e + 1) & 3]], cb_y[cb_face[i][(e + 1) & 3]], C_WHITE);
}

/* ---- configuracion del escritorio (DESK.CFG): fondo, imagen, programas anclados y donde quedo cada icono ----
 *   FONDO=7                  IMAGEN=HD0.1:/FONDOS/PLAYA.JPG
 *   ANCLA=TERMINAL           ICONO=PONG,120,64
 * Se guarda en el primer disco que lo tenga (o en HD0.1:) cada vez que cambia algo. */
static const char *const cfg_paths[] = { "HD0.1:/DESK.CFG", "HD1.1:/DESK.CFG", "HD2.1:/DESK.CFG", "HD3.1:/DESK.CFG",
                                         "HD0:/DESK.CFG", "USB0.1:/DESK.CFG", 0 };
static const char *cfg_path = "HD0.1:/DESK.CFG";
#define MAXPIN 10
static char pinlab[MAXPIN][16];
static int npin;
#define MAXIPOS 24
struct ipos { char label[16]; short x, y; };
static struct ipos ipos[MAXIPOS];
static int nipos;

static void launch(const char *name);
static void compose(int rx, int ry, int rw, int rh);
static void fx_compose_rect(int x, int y, int w, int h);
static void launch_bin(const char *spec);

static int seq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static void cfg_save(void)
{
    static char buf[2048];
    int n = 0, i;
#define PUT(str) do { const char *q_ = (str); while (*q_ && n < (int)sizeof buf - 2) buf[n++] = *q_++; } while (0)
#define PUTN(v) do { char t_[12]; int k_ = 0, v_ = (v); if (v_ < 0) { buf[n++] = '-'; v_ = -v_; } \
                     do { t_[k_++] = (char)('0' + v_ % 10); v_ /= 10; } while (v_); while (k_) buf[n++] = t_[--k_]; } while (0)
    PUT("FONDO="); PUTN(bgmode); PUT("\n");
    if (!borde_fondo) PUT("BORDE=0\n");
    if (fondo_antes >= 0) { PUT("ANTES98="); PUTN(fondo_antes); PUT("\n"); }
    if (wall_spec[0]) { PUT("IMAGEN="); PUT(wall_spec); PUT("\n"); }
    for (i = 0; i < npin; i++) { PUT("ANCLA="); PUT(pinlab[i]); PUT("\n"); }
    for (i = 0; i < nipos && n < (int)sizeof buf - 40; i++) {
        PUT("ICONO="); PUT(ipos[i].label); PUT(","); PUTN(ipos[i].x); PUT(","); PUTN(ipos[i].y); PUT("\n");
    }
#undef PUT
#undef PUTN
    if (K->ver >= 9 && K->fsop)
        K->fsop(FSOP_WRITE, cfg_path, buf, (unsigned long long)n, 0);
}

static int pnum(const char **p)
{
    int v = 0, neg = 0;
    if (**p == '-') { neg = 1; (*p)++; }
    while (**p >= '0' && **p <= '9') v = v * 10 + *(*p)++ - '0';
    return neg ? -v : v;
}

static int wall_load(const char *spec);
static void cfg_load(void)
{
    static char buf[2048];
    unsigned total = 0;
    int i, n = -1, k;
    for (i = 0; cfg_paths[i]; i++) {
        n = K->read(cfg_paths[i], buf, (int)sizeof buf - 1, &total);
        if (n > 0) { cfg_path = cfg_paths[i]; break; }
    }
    if (n <= 0) {                                    /* primera vez: unos anclados de fabrica */
        static const char *const def[] = { "TERMINAL", "ARCHIVOS", "COSMOS" };
        for (npin = 0; npin < 3; npin++) scopy(pinlab[npin], def[npin], 16);
        return;
    }
    buf[n] = 0;
    for (i = 0; i < n; ) {
        char *l = buf + i;
        const char *p;
        while (i < n && buf[i] != '\n') i++;
        if (i > 0 && buf[i - 1] == '\r') buf[i - 1] = 0;
        buf[i++] = 0;
        if (l[0] == 'F' && l[1] == 'O' && l[2] == 'N' && l[3] == 'D' && l[4] == 'O' && l[5] == '=') {
            p = l + 6; k = pnum(&p);
            if (k >= 0 && k < NBG) bgmode = k;
        } else if (l[0] == 'B' && l[1] == 'O' && l[2] == 'R' && l[3] == 'D' && l[4] == 'E' && l[5] == '=') {
            borde_fondo = l[6] != '0';
        } else if (l[0] == 'A' && l[1] == 'N' && l[2] == 'T' && l[5] == '9' && l[6] == '8' && l[7] == '=') {
            p = l + 8; k = pnum(&p);
            if (k >= 0 && k < NBG) fondo_antes = k;
        } else if (l[0] == 'I' && l[1] == 'M' && l[2] == 'A' && l[3] == 'G' && l[4] == 'E' && l[5] == 'N' && l[6] == '=') {
            scopy(wall_spec, l + 7, (int)sizeof wall_spec);
        } else if (l[0] == 'A' && l[1] == 'N' && l[2] == 'C' && l[3] == 'L' && l[4] == 'A' && l[5] == '=' && npin < MAXPIN) {
            scopy(pinlab[npin++], l + 6, 16);
        } else if (l[0] == 'I' && l[1] == 'C' && l[2] == 'O' && l[3] == 'N' && l[4] == 'O' && l[5] == '=' && nipos < MAXIPOS) {
            struct ipos *q = &ipos[nipos];
            int j = 0;
            p = l + 6;
            while (*p && *p != ',' && j < 15) q->label[j++] = *p++;
            q->label[j] = 0;
            if (*p == ',') { p++; q->x = (short)pnum(&p); }
            if (*p == ',') { p++; q->y = (short)pnum(&p); nipos++; }
        }
    }
    if (wall_spec[0]) {
        char sp[64];
        scopy(sp, wall_spec, (int)sizeof sp);
        if (wall_load(sp) < 0) wall_spec[0] = 0;
    }
    if (bgmode == BG_IMG && !wall_n) bgmode = BG_B3D;
}

/* ---- iconos (se pueden mover: su lugar va en DESK.CFG) ---- */

static int prog_find(const char *label)
{
    int i;
    for (i = 0; i < NALL; i++)
        if (seq(label_of(i), label))
            return i;
    return -1;
}

static void prog_open(int i)
{
    if (i >= NALL && i < NDESK) {                       /* de ~/DESKTOP: carpeta o archivo, con ARCHIVOS (o el C64) */
        const struct ditem *d = &ditems[i - NALL];
        const char *nm = d->label;
        char ln[96];
        int l = 0, k = 0, c64;
        while (nm[l]) l++;
        c64 = !d->dir && l > 4 && nm[l - 4] == '.' &&
              (((nm[l - 3] & 0xDF) == 'S' && (nm[l - 2] & 0xDF) == 'I') || ((nm[l - 3] & 0xDF) == 'P' && (nm[l - 2] & 0xDF) == 'R'));
        scopy(ln, c64 ? "C64.APP " : "FILES.APP ", 20);
        while (ln[k]) k++;
        scopy(ln + k, d->spec, (int)sizeof ln - k);
        launch(ln);
        return;
    }
    if (i >= NITEMS && i < NALL)
        launch_bin(xitems[i - NITEMS].spec);
    else if (i >= 0 && i < NITEMS)
        launch(items[i].app ? items[i].app : "TERMINAL");
}

static struct ipos *ipos_of(const char *label)
{
    int i;
    for (i = 0; i < nipos; i++)
        if (seq(ipos[i].label, label))
            return &ipos[i];
    return 0;
}

static void icon_grid(int i, int *x, int *y)
{
    int rows = (SH - TBAR - 10) / (ICON_H + 6);      /* si no caben en una columna, pasan a la siguiente */
    if (rows < 1)
        rows = 1;
    *x = 10 + (i / rows) * (ICON_W + 6);
    *y = 10 + (i % rows) * (ICON_H + 6);
}

static void icon_pos(int i, int *x, int *y)
{
    const struct ipos *q = ipos_of(label_of(i));
    if (q) { *x = q->x; *y = q->y; return; }
    icon_grid(i, x, y);
}

static void icon_set(int i, int x, int y)
{
    struct ipos *q = ipos_of(label_of(i));
    if (!q) {
        if (nipos >= MAXIPOS) return;
        q = &ipos[nipos++];
        scopy(q->label, label_of(i), 16);
    }
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x > SW - ICON_W) x = SW - ICON_W;
    if (y > SH - TBAR - ICON_H) y = SH - TBAR - ICON_H;
    q->x = (short)x; q->y = (short)y;
}

/* OJO: NALL usa la variable global nx (programas de /APPS), y la funcion del raton tiene su propia nx (la x nueva
 * del raton) que la tapa. Ahi se usan estas dos. */
static int n_all(void) { return NALL; }
static int n_desk(void) { return NDESK; }

/* la carpeta de ~/DESKTOP bajo el raton que no sea el icono k (el que se esta arrastrando), o -1 */
static int carpeta_bajo(int k)
{
    int i, x, y;
    for (i = NDESK - 1; i >= NALL; i--) {
        if (i == k || !ditems[i - NALL].dir) continue;
        icon_pos(i, &x, &y);
        if (inside(mx, my, x, y, ICON_W, ICON_H)) return i;
    }
    return -1;
}

static int icon_at(int px, int py)                   /* el de mas arriba (el ultimo que se dibuja) */
{
    int k, x, y;
    for (k = NDESK - 1; k >= 0; k--) {
        icon_pos(k, &x, &y);
        if (inside(px, py, x, y, ICON_W, ICON_H))
            return k;
    }
    return -1;
}

static void d_icon(const struct icon *ic, int x, int y, int sc)
{
    int a, b;
    if (!ic->ok) {
        d_rect(x, y, 16 * sc, 16 * sc, C_T_CARA);
        return;
    }
    for (b = 0; b < ic->h; b++)
        for (a = 0; a < ic->w; a++) {
            u8 v = ic->px[b * ICB_MAX + a];
            if (v != C_NONE)
                d_rect(x + a * sc, y + b * sc, sc, sc, v);
        }
}

static void d_art(const u8 *px, int w, int h, int x, int y)
{
    int a, b;
    for (b = 0; b < h; b++)
        for (a = 0; a < w; a++)
            if (px[b * w + a] != 255)
                d_rect(x + a, y + b, 1, 1, px[b * w + a]);
}

static int drag_icon = -1, drag_moved, drag_sx, drag_sy;

/* ---- 0007: cambiar el nombre de un icono de ~/DESKTOP ahi mismo (clic derecho > RENOMBRAR, o al crear una carpeta).
 * Se escribe sobre la etiqueta; Enter lo guarda, Esc o un clic en otro lado lo deja como estaba. */
static char desk_dir[20];                            /* la ~/DESKTOP que se encontro (ver scan_desk) */
static int ren_icon = -1, ren_n, ren_sel;          /* ren_sel: el nombre entero esta marcado (lo primero lo reemplaza) */
static char ren_buf[16];
static void toast_set(const char *a, const char *b);
static void scan_desk(void);
static void ren_dirty(void)
{
    int x, y;
    if (ren_icon < 0) return;
    icon_pos(ren_icon, &x, &y);
    desk_dirty(x - 32, y, ICON_W + 64, ICON_H + 8);
}
static void ren_start(int i)
{
    ren_dirty();
    ren_icon = i;
    scopy(ren_buf, label_of(i), (int)sizeof ren_buf);
    for (ren_n = 0; ren_buf[ren_n]; ren_n++)
        ;
    ren_sel = 1;
    ren_dirty();
}
static void ren_stop(void) { ren_dirty(); ren_icon = -1; }
static void ipos_quita(const char *label)            /* el icono ya no esta: que no ocupe un lugar de ipos[] */
{
    struct ipos *q = ipos_of(label);
    if (q) { *q = ipos[--nipos]; cfg_save(); }
}
/* ruta de ~/DESKTOP + nombre */
static void desk_spec(char *o, int max, const char *dir, const char *name)
{
    int k;
    scopy(o, dir, max);
    for (k = 0; o[k]; k++)
        ;
    if (k < max - 1) o[k++] = '/';
    scopy(o + k, name, max - k);
}
static void ren_commit(void)
{
    char nuevo[96], viejo[64], dir[64];
    const struct ditem *d;
    struct ipos *q;
    int k;
    if (ren_icon < NALL || ren_icon >= NDESK || !ren_n) { ren_stop(); return; }
    d = &ditems[ren_icon - NALL];
    if (seq(ren_buf, d->label)) { ren_stop(); return; }
    scopy(viejo, d->spec, (int)sizeof viejo);
    scopy(dir, viejo, (int)sizeof dir);
    for (k = 0; dir[k]; k++)
        ;
    while (k > 0 && dir[k - 1] != '/') k--;
    if (k > 0) dir[k - 1] = 0;
    desk_spec(nuevo, (int)sizeof nuevo, dir, ren_buf);
    q = ipos_of(d->label);
    if (K->fsop(FSOP_RENAME, viejo, 0, 0, nuevo) != 0) {
        toast_set("NO SE PUDO RENOMBRAR: ", d->label);
        ren_stop();
        return;
    }
    if (q) scopy(q->label, ren_buf, 16);            /* el icono se queda donde estaba */
    ren_stop();
    scan_desk();
    cfg_save();
}
static int ren_key(int k)                            /* 1 = la tecla era del nombre */
{
    if (ren_icon < 0) return 0;
    if (k == '\n' || k == '\r') ren_commit();
    else if (k == 8 || k == 127) { if (ren_sel) ren_n = 0; else if (ren_n) ren_n--; ren_buf[ren_n] = 0; ren_sel = 0; }
    else if (k == KEY_LEFT || k == KEY_RIGHT || k == KEY_END || k == KEY_HOME) ren_sel = 0;   /* quitar la marca */
    else {
        char c = (char)((k >= 'a' && k <= 'z') ? k - 32 : k);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_') {
            if (ren_sel) { ren_n = 0; ren_sel = 0; }
        }
        if (((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_') &&
            ren_n < (int)sizeof ren_buf - 1) {
            ren_buf[ren_n++] = c;
            ren_buf[ren_n] = 0;
        }
    }
    ren_dirty();
    return 1;
}

static void icons_draw(void)
{
    int i, x, y;
    for (i = 0; i < NDESK; i++) {
        int hot = i == hover_icon || i == drag_icon, len = 0;
        icon_pos(i, &x, &y);
        if (x >= cl_x1 || x + ICON_W <= cl_x0 || y >= cl_y1 || y + ICON_H <= cl_y0)
            continue;
        if (hot && !es98) {                          /* solo el que esta bajo el raton lleva caja: los demas flotan */
            d_rect(x, y, ICON_W, ICON_H, C_T_ACENTO_OS);
            d_rect(x, y, ICON_W, 1, C_T_RESALTE);
            d_rect(x, y, 1, ICON_H, C_T_RESALTE);
        }
        d_icon(icon_of(i), x + (ICON_W - 16 * 3) / 2, y + 6, 3);
        while (label_of(i)[len])
            len++;
        if (i == ren_icon) {                         /* escribiendo el nombre nuevo */
            int n = ren_n + 1, tx = x + ICON_W / 2 - n * 4, ty = y + 6 + 48 + 6;
            d_rect(tx - 3, ty - 2, n * 8 + 6, 20, C_BLACK);
            d_rect(tx - 2, ty - 1, n * 8 + 4, 18, C_WHITE);
            if (ren_sel) d_rect(tx, ty, ren_n * 8, 16, C_T_ACENTO_OS);
            d_text(tx, ty, ren_buf, ren_sel ? C_WHITE : C_BLACK, -1);
            d_rect(tx + ren_n * 8, ty + 13, 8, 2, C_BLACK);
            continue;
        }
        {   /* etiqueta con sombra para que se lea sobre cualquier fondo */
            int tx = x + ICON_W / 2 - len * 4, ty = y + 6 + 48 + 6;
            /* 98BOS2: el nombre va sobre el color del escritorio (con W98 no se nota la caja) y se pone azul con el raton */
            if (!hot || es98)
                d_rect(tx - 3, ty - 1, len * 8 + 6, 18, !es98 || hot || !pal_ok ? C_T_ACENTO_OS :
                       bgmode == BG_W98 ? SP_BEIGE1 : CUBE0 + 2 * 5 + 2);
            d_text(tx, ty, label_of(i), C_WHITE, -1);
        }
    }
}

static int rtc_read(int reg)
{
    __asm__ volatile("outb %0, $0x70" : : "a"((u8)reg));
    u8 v;
    __asm__ volatile("inb $0x71, %0" : "=a"(v));
    return v;
}

static void clock_text(char *t)
{
    int b = rtc_read(0x0B), h = rtc_read(4), m = rtc_read(2);
    int pm = !(b & 2) && (h & 0x80);
    h &= 0x7F;
    if (!(b & 4)) {
        h = (h & 15) + (h >> 4) * 10;
        m = (m & 15) + (m >> 4) * 10;
    }
    if (!(b & 2)) h = h % 12 + (pm ? 12 : 0);           /* reloj de 12 horas */
    if (K->ver >= 25 && !K->net_state(9, 0)) {          /* 0008: el reloj esta en UTC: sumarle la zona (ZONA, CONFIG) */
        m = (h * 60 + m + K->net_state(7, 0) + 1440) % 1440;
        h = m / 60; m %= 60;
    }
    t[0] = (char)('0' + h / 10 % 10);
    t[1] = (char)('0' + h % 10);
    t[2] = ':';
    t[3] = (char)('0' + m / 10 % 10);
    t[4] = (char)('0' + m % 10);
    t[5] = 0;
}

static char toast[48];                  /* aviso corto en la barra (p. ej. por que no se pudo poner una imagen) */
static unsigned toast_t;
static void toast_set(const char *a, const char *b)
{
    int n = 0;
    while (*a && n < 46) toast[n++] = *a++;
    while (b && *b && n < 46) toast[n++] = *b++;
    toast[n] = 0;
    toast_t = K->ms();
    desk_dirty(0, SH - TBAR, SW, TBAR);
}

/* ---- menus emergentes: inicio, clic derecho en la barra, en un icono o en el escritorio ---- */
#define MI_H   22
#define MAXMI  40
#define MSTRIP 22                       /* franja del menu de inicio con "BASIC-OS" de arriba abajo */
enum { MA_NONE, MA_APP, MA_SUB_FONDO, MA_FONDO, MA_IMAGEN, MA_SALIR, MA_PIN, MA_ORDENAR, MA_TITLE,
       MA_NUEVA, MA_RENOMBRAR, MA_BORRAR, MA_BORRAR_SI, MA_CERRAR };
static void carpeta_nueva(int px, int py);
struct mitem { char label[32]; short act, arg, icon, check; };
struct menu { int open, x, y, w, h, n, hover, strip, from; struct mitem it[MAXMI]; };
static struct menu menus[2];            /* 0 = el menu, 1 = su submenu */
static char imgs[20][48];
static unsigned sub_close_t;            /* el submenu espera un poco antes de cerrarse: se puede llegar en diagonal */
static int nimgs;

static void menu_dirty(const struct menu *m)
{
    if (m->open)
        desk_dirty(m->x, m->y, m->w, m->h);
}

static void menu_close(int lvl)
{
    int i;
    for (i = 1; i >= lvl; i--) {
        menu_dirty(&menus[i]);
        menus[i].open = 0;
    }
    if (lvl == 0)
        desk_dirty(0, SH - TBAR, 100, TBAR);     /* el boton de inicio vuelve a salir */
}

static struct mitem *menu_add(struct menu *m, const char *label, int act, int arg, int icon, int check)
{
    struct mitem *it;
    if (m->n >= MAXMI) return 0;
    it = &m->it[m->n++];
    scopy(it->label, label, (int)sizeof it->label);
    it->act = (short)act; it->arg = (short)arg; it->icon = (short)icon; it->check = (short)check;
    return it;
}

static void menu_begin(struct menu *m, int strip)
{
    menu_close(m == &menus[0] ? 0 : 1);
    m->n = 0; m->hover = -1; m->strip = strip; m->from = -1;
}

static int mi_height(const struct mitem *it) { return it->act == MA_NONE && !it->label[0] ? 7 : MI_H; }

static void menu_place(struct menu *m, int x, int y, int up)
{
    int i, w = 0, h = 4;
    for (i = 0; i < m->n; i++) {
        int l = 0;
        while (m->it[i].label[l]) l++;
        if (l > w) w = l;
        h += mi_height(&m->it[i]);
    }
    m->w = w * 8 + 32 + 26 + m->strip;
    if (m->w < 150) m->w = 150;
    m->h = h;
    m->x = x;
    m->y = up ? y - h : y;
    if (m->x + m->w > SW) m->x = SW - m->w;
    if (m->x < 0) m->x = 0;
    if (m->y + m->h > SH - TBAR) m->y = SH - TBAR - m->h;
    if (m->y < 0) m->y = 0;
    m->open = 1;
    menu_dirty(m);
}

static int menu_item_at(const struct menu *m, int px, int py)
{
    int i, y = m->y + 2;
    if (!m->open || !inside(px, py, m->x, m->y, m->w, m->h))
        return -1;
    for (i = 0; i < m->n; i++) {
        int h = mi_height(&m->it[i]);
        if (py >= y && py < y + h)
            return (m->it[i].act == MA_NONE || m->it[i].act == MA_TITLE) ? -1 : i;
        y += h;
    }
    return -1;
}

static void menu_draw(const struct menu *m)
{
    int i, y = m->y + 2, x0 = m->x + m->strip;
    if (!m->open || m->x >= cl_x1 || m->x + m->w <= cl_x0 || m->y >= cl_y1 || m->y + m->h <= cl_y0)
        return;
    d_bevel(m->x, m->y, m->w, m->h, C_T_CARA, 0);
    if (m->strip) {                                  /* franja con BASIC-OS en vertical, como en el logo */
        static const char t[] = "BASIC-OS";
        int k, ty = m->y + m->h - 4 - 8 * 14;
        d_rect(m->x + 2, m->y + 2, m->strip, m->h - 4, SP_DARK);
        for (k = 0; k < 8; k++)
            d_glyph(m->x + 2 + (m->strip - 8) / 2, ty + k * 14 - 2, t[k], SP_B, -1);
    }
    for (i = 0; i < m->n; i++) {
        const struct mitem *it = &m->it[i];
        int h = mi_height(it), hot = i == m->hover;
        if (it->act == MA_NONE && !it->label[0]) {
            d_rect(x0 + 6, y + 3, m->w - m->strip - 12, 1, C_T_SOMBRA);
            d_rect(x0 + 6, y + 4, m->w - m->strip - 12, 1, C_T_RESALTE2);
        } else {
            int fg = it->act == MA_TITLE ? C_T_TEXTO_DIS : (hot ? C_WHITE : C_T_TEXTO);
            if (hot)
                d_rect(x0 + 2, y, m->w - m->strip - 6, h, C_T_ACENTO);
            if (it->icon >= 0 && it->icon < NALL) {
                const struct icon *ic = icon_of(it->icon);
                d_icon(ic, x0 + 6 + (16 - (ic->w < 16 ? ic->w : 16)) / 2, y + 3, 1);
            } else if (it->icon == -2) {
                d_art(art_bstart, ART_BSTART_W, ART_BSTART_H, x0 + 5, y + 2);
            }
            if (it->check >= 0) {                    /* casilla */
                d_rect(x0 + 6, y + 5, 12, 12, C_T_SOMBRA);
                d_rect(x0 + 7, y + 6, 10, 10, C_T_PAPEL);
                if (it->check) d_rect(x0 + 9, y + 8, 6, 6, C_T_ACENTO_OS);
            }
            d_text(x0 + 26, y + 3, it->label, fg, -1);
            if (it->act == MA_SUB_FONDO)
                d_glyph(m->x + m->w - 16, y + 3, 16, fg, -1);   /* flechita (CP437 16) */
        }
        y += h;
    }
}

static void menus_draw(void)
{
    menu_draw(&menus[0]);
    menu_draw(&menus[1]);
}

static const char *base_name(const char *s);
static int wall_dirs_cb_n;
static char wall_dir_now[24];
static void wall_dir_cb(const char *name, unsigned size, int isdir)
{
    int n = 0, k = 0;
    const char *e;
    (void)size;
    if (isdir || nimgs >= 20) return;
    while (name[n]) n++;
    if (n < 5) return;
    e = name + n - 4;
    if (!((e[0] == '.') && (((e[1] | 32) == 'p' && (e[2] | 32) == 'n' && (e[3] | 32) == 'g') ||
                            ((e[1] | 32) == 'j' && (e[2] | 32) == 'p' && (e[3] | 32) == 'g') ||
                            ((e[1] | 32) == 'g' && (e[2] | 32) == 'i' && (e[3] | 32) == 'f') ||
                            ((e[1] | 32) == 'b' && (e[2] | 32) == 'm' && (e[3] | 32) == 'p') ||
                            ((e[0] | 32) == 'j' && (e[1] | 32) == 'p' && (e[2] | 32) == 'e' && (e[3] | 32) == 'g'))) &&
        !(n > 5 && name[n - 5] == '.' && (name[n - 4] | 32) == 'j' && (name[n - 3] | 32) == 'p' && (name[n - 2] | 32) == 'e' && (name[n - 1] | 32) == 'g'))
        return;
    for (k = 0; k < nimgs; k++)                     /* el mismo disco puede verse por dos nombres (HD0: y HD0.1:) */
        if (seq(base_name(imgs[k]), name))
            return;
    k = 0;
    while (wall_dir_now[k] && k < 40) { imgs[nimgs][k] = wall_dir_now[k]; k++; }
    imgs[nimgs][k++] = '/';
    for (n = 0; name[n] && k < 47; n++) imgs[nimgs][k++] = name[n];
    imgs[nimgs][k] = 0;
    nimgs++;
    wall_dirs_cb_n++;
}

static void wall_scan(void)
{
    static const char *const dirs[] = { "HD0.1:/FONDOS", "HD1.1:/FONDOS", "HD2.1:/FONDOS", "HD3.1:/FONDOS",
                                        "HD0:/FONDOS", "USB0.1:/FONDOS", 0 };
    int d;
    nimgs = 0;
    for (d = 0; dirs[d]; d++) {
        scopy(wall_dir_now, dirs[d], (int)sizeof wall_dir_now);
        K->dir(wall_dir_now, wall_dir_cb);
    }
}

static const char *base_name(const char *s)
{
    const char *b = s;
    for (; *s; s++)
        if (*s == '/' || *s == ':')
            b = s + 1;
    return b;
}

static void submenu_fondo(int from)
{
    struct menu *m = &menus[1], *p = &menus[0];
    int i, y = p->y + 2;
    menu_begin(m, 0);
    m->from = from;
    {   /* en el titulo: si los animados van con FONDOFX.ELF y en cuantos nucleos */
        char t[32] = "ANIMADOS Y LISOS";
        if (fx_from_elf || fx_ncpu > 1) {
            int k = 0;
            const char *q = fx_from_elf ? "ANIMADOS (ELF, " : "ANIMADOS (";
            while (*q) t[k++] = *q++;
            if (fx_ncpu > 9) t[k++] = (char)('0' + fx_ncpu / 10);
            t[k++] = (char)('0' + fx_ncpu % 10);
            q = fx_ncpu > 1 ? " NUCLEOS)" : " NUCLEO)";
            while (*q) t[k++] = *q++;
            t[k] = 0;
        }
        menu_add(m, t, MA_TITLE, 0, -1, -1);
    }
    for (i = 0; i < NBG; i++)
        if (i != BG_IMG)
            menu_add(m, bgname[i], MA_FONDO, i, -1, bgmode == i);
    wall_scan();
    menu_add(m, "", MA_NONE, 0, -1, -1);
    menu_add(m, nimgs ? "IMAGENES (CARPETA FONDOS)" : "SIN IMAGENES EN /FONDOS", MA_TITLE, 0, -1, -1);
    for (i = 0; i < nimgs && m->n < MAXMI; i++)
        menu_add(m, base_name(imgs[i]), MA_IMAGEN, i, -1, bgmode == BG_IMG && seq(wall_spec, imgs[i]));
    for (i = 0; i < from; i++)
        y += mi_height(&p->it[i]);
    menu_place(m, p->x + p->w - 4, y - 2, 0);
}

static void menu_inicio(void)
{
    struct menu *m = &menus[0];
    int i;
    menu_begin(m, MSTRIP);
    for (i = 0; i < NALL; i++)
        menu_add(m, label_of(i), MA_APP, i, i, -1);
    menu_add(m, "", MA_NONE, 0, -1, -1);
    menu_add(m, "FONDO DE PANTALLA", MA_SUB_FONDO, 0, -1, -1);
    menu_add(m, "ORDENAR ICONOS", MA_ORDENAR, 0, -1, -1);
    menu_add(m, "", MA_NONE, 0, -1, -1);
    menu_add(m, "SALIR DEL ESCRITORIO", MA_SALIR, 0, -2, -1);
    menu_place(m, 0, SH - TBAR, 1);
    desk_dirty(0, SH - TBAR, 100, TBAR);
}

static int pin_index(const char *label)
{
    int i;
    for (i = 0; i < npin; i++)
        if (seq(pinlab[i], label))
            return i;
    return -1;
}

static void pin_toggle(int prog)
{
    int k = pin_index(label_of(prog));
    if (k >= 0) {
        for (; k < npin - 1; k++) scopy(pinlab[k], pinlab[k + 1], 16);
        npin--;
    } else if (npin < MAXPIN) {
        scopy(pinlab[npin++], label_of(prog), 16);
    }
    desk_dirty(0, SH - TBAR, SW, TBAR);
    cfg_save();
}

static void menu_barra(int px)                       /* clic derecho en la barra: anclar o quitar programas */
{
    struct menu *m = &menus[0];
    int i;
    menu_begin(m, 0);
    menu_add(m, "ANCLAR A LA BARRA:", MA_TITLE, 0, -1, -1);
    for (i = 0; i < NALL; i++)
        menu_add(m, label_of(i), MA_PIN, i, -1, pin_index(label_of(i)) >= 0);
    menu_place(m, px - 20, SH - TBAR, 1);
}

static void menu_icono(int prog, int px, int py)
{
    struct menu *m = &menus[0];
    menu_begin(m, 0);
    menu_add(m, "ABRIR", MA_APP, prog, prog, -1);
    menu_add(m, pin_index(label_of(prog)) >= 0 ? "QUITAR DE LA BARRA" : "ANCLAR A LA BARRA", MA_PIN, prog, -1, -1);
    menu_place(m, px, py, 0);
}

static int menu_px, menu_py;                  /* donde se abrio: ahi va la carpeta nueva */
static void menu_archivo(int ic, int px, int py)     /* 0007: clic derecho en algo de ~/DESKTOP */
{
    struct menu *m = &menus[0];
    menu_begin(m, 0);
    menu_add(m, "ABRIR", MA_APP, ic, ic, -1);
    menu_add(m, "RENOMBRAR", MA_RENOMBRAR, ic, -1, -1);
    menu_add(m, "BORRAR", MA_BORRAR, ic, -1, -1);
    menu_place(m, px, py, 0);
}

static void menu_escritorio(int px, int py)
{
    struct menu *m = &menus[0];
    menu_begin(m, 0);
    menu_px = px; menu_py = py;
    if (desk_dir[0] && K->ver >= 9 && K->fsop)
        menu_add(m, "NUEVA CARPETA", MA_NUEVA, 0, -1, -1);
    menu_add(m, "FONDO DE PANTALLA", MA_SUB_FONDO, 0, -1, -1);
    menu_add(m, "ORDENAR ICONOS", MA_ORDENAR, 0, -1, -1);
    menu_add(m, "TERMINAL", MA_APP, 0, 0, -1);
    menu_place(m, px, py, 0);
}

/* el color de W98 (#008080) no esta en la paleta: se le presta el indice SP_BEIGE1, que solo usa la computadora del
 * fondo COMPUTADORA, y al cambiar de fondo se le devuelve el suyo */
static void w98_pal(int on)
{
    static const unsigned teal = 0x008080;
    unsigned beige = (unsigned)(sp_rgb[SP_BEIGE1 - 247][0] << 16 | sp_rgb[SP_BEIGE1 - 247][1] << 8 | sp_rgb[SP_BEIGE1 - 247][2]);
    if (pal_ok) K->pal_set(SP_BEIGE1, 1, on ? &teal : &beige);
}

/* 0008: el anillo de la pantalla acompana al fondo (K->net_state op 12). Con BORDE=0 en DESK.CFG se queda el del tema. */
#define BORDE_TEMA 0xFFFFFFFFu
static unsigned mezcla(unsigned a, unsigned b, int k)          /* de a (k = 0) a b (k = 64) */
{
    int s, r = 0;
    for (s = 16; s >= 0; s -= 8) {
        int x = (int)(a >> s & 255), y = (int)(b >> s & 255);
        r |= (x + (y - x) * k / 64) << s;
    }
    return (unsigned)r;
}
static unsigned borde_imagen(void)                             /* el promedio de la orilla de la imagen */
{
    const u8 *p = wall_n ? wall_fr[wall_cur] : 0;
    unsigned r = 0, g = 0, b = 0, n = 0;
    int i, m = 2 * (SW + SH);
    if (!p) return BORDE_TEMA;
    for (i = 0; i < m; i += 3) {
        int x = i < SW ? i : i < 2 * SW ? i - SW : i < 2 * SW + SH ? 0 : SW - 1;
        int y = i < SW ? 0 : i < 2 * SW ? SH - TBAR - 1 : i < 2 * SW + SH ? i - 2 * SW : i - 2 * SW - SH;
        int c = p[y * SW + x];
        if (c >= CUBE0 && c < CUBE0 + 180) {
            c -= CUBE0;
            r += (unsigned)(c / 30 * 51); g += (unsigned)(c / 5 % 6 * 51); b += (unsigned)(c % 5 * 255 / 4);
        } else if (c >= 247 && c < 255) { r += sp_rgb[c - 247][0]; g += sp_rgb[c - 247][1]; b += sp_rgb[c - 247][2]; }
        else continue;
        n++;
    }
    return n ? r / n << 16 | g / n << 8 | b / n : BORDE_TEMA;
}
static void borde_pon(unsigned now)
{
    static const unsigned char arco[6][3] = { {150,40,120}, {60,50,170}, {30,120,170}, {40,140,80}, {170,130,40}, {170,60,40} };
    unsigned c = BORDE_TEMA, a, b;
    int k = (int)(now / 40 & 127);
    if (k > 64) k = 128 - k;                                   /* va y viene, unos 5 s */
    if (borde_fondo && !es98)                                  /* en 98BOS2 el anillo es siempre el del tema */
        switch (bgmode) {
        case 1: c = 0x352879; break;                           /* AZUL: el mismo del fondo, sin orilla a la vista */
        case 2:                                                /* PLASMA: da la vuelta al arco iris */
            a = now / 3000 % 6; b = (a + 1) % 6;
            c = mezcla((unsigned)(arco[a][0] << 16 | arco[a][1] << 8 | arco[a][2]),
                       (unsigned)(arco[b][0] << 16 | arco[b][1] << 8 | arco[b][2]), (int)(now % 3000 * 64 / 3000));
            break;
        case 3: c = 0x000000; break;                           /* ESTRELLAS: el espacio sigue */
        case 5: c = mezcla(0x7A2408, 0xC85A10, (int)(rnd() & 63)); break;      /* FUEGO: parpadea */
        case BG_MAR: c = 0xB0583A; break;                      /* el atardecer */
        case BG_COMP: c = 0x3A0E5C; break;
        case BG_IMG: c = borde_imagen(); break;
        case BG_GAL: c = mezcla(0x0C0820, 0x2A1450, k); break;
        case BG_AUR: c = mezcla(0x0C3A3A, 0x1E7A4A, k); break;
        case BG_TUN: c = mezcla(0x10204A, 0x3A1E7A, k); break;
        case BG_W98: c = 0x008080; break;
        }                                                      /* LISO, BARRAS, CUBO y B 3D: el del tema */
    if (K->ver >= 20 && K->net_state) K->net_state(12, c);
}

static void bg_set(int mode)
{
    if (mode == BG_W98 || bgmode == BG_W98) w98_pal(mode == BG_W98);
    bgmode = mode;
    fx_drawn = 0;
    cb_ready = 0;
    desk_dirty(0, 0, SW, SH);
    borde_pon(K->ms());
}

/* 0008: el tema 98BOS2 cambia tambien el fondo (W98), el anillo y los nombres de los iconos. El tema lo pueden cambiar CONFIG
 * o TEMA de BASIC, tambien con el escritorio cerrado: se mira por su nombre. Al quitarlo regresa el fondo que habia, salvo
 * que ya se haya puesto otro a mano. */
static void tema_mira(void)
{
    char nom[16];
    int si;
    if (K->ver < 23 || !K->tema) return;
    nom[0] = 0;
    K->tema(-1, nom, (int)sizeof nom);
    si = seq(nom, "98BOS2");
    if (si == es98 && si == (fondo_antes >= 0)) return;
    es98 = si;
    if (si && fondo_antes < 0) {
        fondo_antes = bgmode;
        bg_set(BG_W98);
        cfg_save();
    } else if (!si && fondo_antes >= 0) {
        int f = fondo_antes;
        fondo_antes = -1;
        bg_set(bgmode != BG_W98 ? bgmode : f == BG_IMG && !wall_n ? BG_B3D : f);
        cfg_save();
    } else bg_set(bgmode);                      /* ya estaba puesto al abrir el escritorio */
}

static void menu_do(struct menu *m, int i)
{
    struct mitem it = m->it[i];
    if (it.act == MA_SUB_FONDO) {
        if (!(menus[1].open && menus[1].from == i))
            submenu_fondo(i);
        return;
    }
    menu_close(0);
    switch (it.act) {
    case MA_APP:     prog_open(it.arg); break;
    case MA_PIN:     pin_toggle(it.arg); break;
    case MA_FONDO:   bg_set(it.arg); cfg_save(); break;
    case MA_IMAGEN:
        if (it.arg < nimgs) {
            toast_set("CARGANDO ", base_name(imgs[it.arg]));
            compose(0, SH - TBAR, SW, TBAR);
            K->flush();
            if (wall_load(imgs[it.arg]) == 0) {
                toast[0] = 0;
                bg_set(BG_IMG);
                cfg_save();
            } else
                toast_set("NO SE PUDO: ", wall_err);
        }
        break;
    case MA_ORDENAR: nipos = 0; desk_dirty(0, 0, SW, SH); cfg_save(); break;
    case MA_NUEVA:    carpeta_nueva(menu_px, menu_py); break;
    case MA_RENOMBRAR: if (it.arg >= NALL && it.arg < NDESK) ren_start(it.arg); break;
    case MA_BORRAR:                                  /* se pregunta antes: no hay papelera */
        if (it.arg >= NALL && it.arg < NDESK) {
            struct menu *q = &menus[0];
            char t[32];
            scopy(t, "BORRAR ", 8);
            scopy(t + 7, label_of(it.arg), 20);
            menu_begin(q, 0);
            menu_add(q, t, MA_TITLE, 0, -1, -1);
            menu_add(q, "SI, BORRAR", MA_BORRAR_SI, it.arg, -1, -1);
            menu_add(q, "NO", MA_CERRAR, 0, -1, -1);
            menu_place(q, q->x, q->y, 0);
        }
        break;
    case MA_BORRAR_SI:
        if (it.arg >= NALL && it.arg < NDESK) {
            const struct ditem *d = &ditems[it.arg - NALL];
            if (K->fsop(FSOP_REMOVE, d->spec, 0, 0, 0) != 0)
                toast_set(d->dir ? "LA CARPETA NO ESTA VACIA: " : "NO SE PUDO BORRAR: ", d->label);
            else
                ipos_quita(d->label);
            scan_desk();
        }
        break;
    case MA_SALIR:   quit = 1; break;
    }
}

/* ---- barra de tareas: [B INICIO] [anclados] [ventanas ...]        [red  12:34] ---- */
#define TB_BTN_W   120
#define TB_START_W 92
#define TB_PIN_W   28
static int tb_tray_x(void) { return SW - 92; }
static int tb_pins_x(void) { return 4 + TB_START_W + 6; }
static int tb_wins_x(void) { return tb_pins_x() + npin * TB_PIN_W + (npin ? 8 : 0); }
static int net_now = -1;

static void net_icon(int x, int y, int st)
{
    /* dos pantallitas unidas: verde = con IP, amarillo = tarjeta sin IP, gris con X roja = sin tarjeta */
    int c = (st & 2) ? C_LGREEN : (st & 1) ? C_YELLOW : C_GREY;
    d_rect(x + 6, y, 10, 8, C_T_SOMBRA2);
    d_rect(x + 7, y + 1, 8, 6, c);
    d_rect(x, y + 7, 10, 8, C_T_SOMBRA2);
    d_rect(x + 1, y + 8, 8, 6, c);
    d_rect(x + 3, y + 15, 4, 1, C_T_SOMBRA2);
    d_rect(x + 9, y + 8, 3, 1, C_T_SOMBRA2);
    d_rect(x + 11, y + 8, 1, 3, C_T_SOMBRA2);
    if (!(st & 1)) {
        int k;
        for (k = 0; k < 7; k++) {
            d_rect(x + 9 + k, y + 9 + k, 2, 1, C_LRED);
            d_rect(x + 15 - k, y + 9 + k, 2, 1, C_LRED);
        }
    }
}

static void taskbar_draw(void)
{
    int y = SH - TBAR, i, x;
    char t[8], lab[32];
    if (y >= cl_y1)
        return;
    d_rect(0, y, SW, TBAR, C_T_CARA);
    d_rect(0, y, SW, 1, C_T_RESALTE2);
    d_rect(0, y + 1, SW, 1, C_T_RESALTE);
    /* inicio */
    d_bevel(4, y + 3, TB_START_W, TBAR - 5, menus[0].open && menus[0].strip ? C_T_SOMBRA : C_T_CARA,
            menus[0].open && menus[0].strip);
    d_rect(8, y + 5, 20, 20, SP_EDGE);                  /* el borde de la pantalla, como en el logo */
    d_art(art_bstart, ART_BSTART_W, ART_BSTART_H, 9, y + 6);
    d_text(34, y + 6, "INICIO", C_T_TEXTO, -1);
    /* anclados */
    for (i = 0; i < npin; i++) {
        int p = prog_find(pinlab[i]), px = tb_pins_x() + i * TB_PIN_W;
        d_bevel(px, y + 3, TB_PIN_W - 2, TBAR - 5, C_T_CARA, 0);
        if (p >= 0) {
            const struct icon *ic = icon_of(p);
            int w = ic->w > 0 && ic->w <= 22 ? ic->w : 16, h = ic->h > 0 && ic->h <= 20 ? ic->h : 16;
            d_icon(ic, px + (TB_PIN_W - 2 - w) / 2, y + 3 + (TBAR - 5 - h) / 2, 1);
        } else
            d_text(px + 9, y + 6, "?", C_T_TEXTO_DIS, -1);
    }
    if (npin)
        d_rect(tb_wins_x() - 5, y + 4, 1, TBAR - 7, C_T_SOMBRA);
    /* ventanas */
    x = tb_wins_x();
    for (i = 0; i < nz; i++) {
        struct win *w = &wins[zord[i]];
        int n = 0;
        while (w->title[n] && n < 13) { lab[n] = w->title[n]; n++; }
        lab[n] = 0;
        if (x + TB_BTN_W > tb_tray_x() - 4)
            break;
        d_bevel(x, y + 3, TB_BTN_W, TBAR - 5, zord[i] == focus_w ? C_T_SOMBRA : C_T_CARA, zord[i] == focus_w);
        d_text(x + 6, y + 6, lab, zord[i] == focus_w ? C_T_RESALTE2 : C_T_TEXTO, -1);
        x += TB_BTN_W + 4;
    }
    if (toast[0]) {
        int l = 0;
        while (toast[l]) l++;
        d_text(tb_tray_x() - 8 - l * 8, y + 6, toast, C_RED, -1);
    }
    /* bandeja: red y hora */
    d_bevel(tb_tray_x(), y + 3, SW - tb_tray_x() - 4, TBAR - 5, C_T_CARA, 1);
    net_icon(tb_tray_x() + 6, y + 6, net_now < 0 ? 0 : net_now);
    clock_text(t);
    d_text(tb_tray_x() + 32, y + 6, t, C_T_TEXTO, -1);
}

/* ---- ventanas ---- */

static int win_at(int px, int py)
{
    int i;
    for (i = nz - 1; i >= 0; i--) {
        struct win *w = &wins[zord[i]];
        if (inside(px, py, w->x, w->y, w->w, w->h))
            return zord[i];
    }
    return -1;
}

static void win_damage_all(const struct win *w)
{
    desk_dirty(w->x, w->y, w->w, w->h);
}

static void set_focus(int i);
static void focus_raise(int i);
static void raise_win(int i);
static void keys_consume(int i);
static void keys_tap_sync(void);
static void keys_pump(void);

static void win_draw(struct win *w, int foc)
{
    int x = w->x, y = w->y, ww = w->w, hh = w->h, ox = x + BD, oy = y + BD + TH;
    int j, i, n, x0, x1, y0, y1;
    if (x >= cl_x1 || x + ww <= cl_x0 || y >= cl_y1 || y + hh <= cl_y0)
        return;
    d_rect(x, y, ww, hh, C_T_SOMBRA2);
    d_rect(x + 1, y + 1, ww - 2, hh - 2, C_T_CARA);
    if (foc) {                                  /* barra de titulo con degradado (paleta del tema) */
        int r;
        for (r = 0; r < TH; r++)
            d_rect(x + BD, y + BD + r, ww - 2 * BD, 1, C_T_TITULO(15 - r * 16 / TH));
    } else
        d_rect(x + BD, y + BD, ww - 2 * BD, TH, C_T_TIT_INA);
    {   /* titulo recortado para que no pise los botones */
        int maxc = (ww - 2 * BD - 12 - (w->resizable ? 40 : 22)) / 8, k;
        char t[32];
        for (k = 0; k < maxc && k < 31 && w->title[k]; k++)
            t[k] = w->title[k];
        t[k] = 0;
        d_text(x + BD + 6, y + BD + 2, t, foc ? C_T_TIT_TXT : C_T_RESALTE, -1);   /* 0008: antes C_T_TEXTO_DIS, gris sobre gris */
    }
    d_bevel(x + ww - BD - 18, y + BD + 2, 16, 16, C_LRED, 0);
    d_text(x + ww - BD - 18 + 4, y + BD + 2, "X", C_WHITE, -1);
    if (w->resizable) {
        d_bevel(x + ww - BD - 36, y + BD + 2, 16, 16, C_T_CARA, 0);
        d_rect(x + ww - BD - 36 + 4, y + BD + 2 + 4, 8, 8, C_T_TEXTO);
        d_rect(x + ww - BD - 36 + 5, y + BD + 2 + 6, 6, 5, C_T_CARA);
    }
    /* zona interior */
    x0 = ox > cl_x0 ? ox : cl_x0;
    x1 = ox + w->ctx.w < cl_x1 ? ox + w->ctx.w : cl_x1;
    y0 = oy > cl_y0 ? oy : cl_y0;
    y1 = oy + w->ctx.h < cl_y1 ? oy + w->ctx.h : cl_y1;
    if (x1 > x0)
        for (j = y0; j < y1; j++) {
            u8 *d = desk + j * SW + x0;
            const u8 *s = w->surf + (j - oy) * SW + (x0 - ox);
            n = x1 - x0;
            if (w->gfx) {
                const u8 *g = w->gfx + (j - oy) * SW + (x0 - ox);
                for (i = 0; i < n; i++)
                    d[i] = g[i] != C_NONE ? g[i] : s[i];
            } else {
                for (i = 0; i < n; i++)
                    d[i] = s[i];
            }
        }
    if (w->resizable) {                  /* esquina para agrandar */
        int cx = x + ww - 4, cy = y + hh - 4;
        for (i = 0; i < 3; i++)
            for (j = 0; j <= i * 3 + 2; j++) {
                d_rect(cx - 3 - i * 3 + j, cy - j, 1, 1, C_T_SOMBRA);
            }
    }
}

static void compose(int rx, int ry, int rw, int rh)
{
    int i;
    cl_x0 = rx < 0 ? 0 : rx;
    cl_y0 = ry < 0 ? 0 : ry;
    cl_x1 = rx + rw > SW ? SW : rx + rw;
    cl_y1 = ry + rh > SH ? SH : ry + rh;
    if (cl_x1 <= cl_x0 || cl_y1 <= cl_y0)
        return;
    bg_draw();
    icons_draw();
    for (i = 0; i < nz; i++)
        win_draw(&wins[zord[i]], zord[i] == focus_w);
    taskbar_draw();
    menus_draw();
    K->dirty(cl_x0, cl_y0, cl_x1 - cl_x0, cl_y1 - cl_y0);
}

/* ---- servicios para las apps ---- */

static void c_damage(struct wctx *c, int x, int y, int w, int h)
{
    struct win *wn = (struct win *)c->wm;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > c->w) w = c->w - x;
    if (y + h > c->h) h = c->h - y;
    if (w > 0 && h > 0)
        desk_dirty(wn->x + BD + x, wn->y + BD + TH + y, w, h);
}

static void c_close(struct wctx *c)
{
    ((struct win *)c->wm)->closing = 1;
}

static void c_title(struct wctx *c, const char *t)
{
    struct win *w = (struct win *)c->wm;
    scopy(w->title, t, (int)sizeof w->title);
    desk_dirty(w->x, w->y, w->w, BD + TH);
}

static struct win *term_win(void);
static void term_hide_cursor(struct win *w);
static void c_launch(const char *app) { launch(app); }
static void c_run_basic(const char *line)
{
    if (K->basic_busy() || pend_set)
        return;
    scopy(pend, line, (int)sizeof pend);
    pend_set = 1;
}

static void win_dirty_cb(void *user, int x, int y, int w, int h)
{
    struct win *wn = (struct win *)user;
    desk_dirty(wn->x + BD + x, wn->y + BD + TH + y, w, h);
}

static void zorder_remove(int i)
{
    int k, j = -1;
    for (k = 0; k < nz; k++)
        if (zord[k] == i)
            j = k;
    if (j < 0)
        return;
    for (k = j; k < nz - 1; k++)
        zord[k] = zord[k + 1];
    nz--;
}

/* El foco y el orden de apilado son dos cosas distintas desde la 0654: el raton da el FOCO a la ventana
 * sobre la que esta (como en los escritorios de toda la vida de Unix), y el CLIC la trae al frente. Asi se
 * puede escribir en una ventana de atras sin taparla, que es justo lo que se quiere con un juego o un
 * reproductor abierto al lado. */
static void raise_win(int i)
{
    if (i < 0 || !wins[i].used)
        return;
    if (nz > 0 && zord[nz - 1] == i)
        return;                          /* ya estaba arriba del todo */
    zorder_remove(i);
    zord[nz++] = i;
    win_damage_all(&wins[i]);
    desk_dirty(0, 0, SW, SH);            /* las de abajo pueden quedar descubiertas */
}

static void set_focus(int i)
{
    if (i == focus_w)
        return;
    if (focus_w >= 0) {
        wins[focus_w].ctx.focus = 0;
        win_damage_all(&wins[focus_w]);
    }
    focus_w = i;
    if (i >= 0) {
        struct win *w = &wins[i];
        w->ctx.focus = 1;
        win_damage_all(w);
    }
    desk_dirty(0, SH - TBAR, SW, TBAR);
}

/* foco + al frente: lo de siempre cuando se abre una ventana o se hace clic en ella */
static void focus_raise(int i)
{
    raise_win(i);
    set_focus(i);
}

static void term_fill(struct win *w)     /* fondo del terminal: todo el interior azul */
{
    int j;
    for (j = 0; j < w->ctx.h; j++)
        memset(w->surf + j * SW, C_BLUE, (size_t)w->ctx.w);
    if (w->gfx)
        for (j = 0; j < w->ctx.h; j++)
            memset(w->gfx + j * SW, 255, (size_t)w->ctx.w);
}

static void win_apply_size(struct win *w)
{
    int cw = w->w - 2 * BD, ch = w->h - 2 * BD - TH;
    w->ctx.w = cw;
    w->ctx.h = ch;
    w->ctx.sx = w->x + BD;
    w->ctx.sy = w->y + BD + TH;
    if (w->term) {
        term_fill(w);
        K->con_resize(w->term, cw / 8, ch / 16);
    } else if (w->app && w->app->resize) {
        int sv = cb_win;
        if (!nested) cb_win = (int)(w - wins);
        w->app->resize(&w->ctx);
        cb_win = sv;
    }
}

static void win_close(int i)
{
    struct win *w = &wins[i];
    if (!w->used)
        return;
    if (w->busy)
        return;                          /* corriendo BASIC: se cierra cuando termine */
    desk_dirty(w->x, w->y, w->w, w->h);
    if (w->term) {
        K->con_detach(w->term);
        K->con_select(0);
    } else if (w->app && w->app->stop) {
        w->app->stop(&w->ctx);
    }
    slot_free(w->surf);
    slot_free(w->gfx);
    w->used = 0;
    zorder_remove(i);
    if (focus_w == i) {
        focus_w = -1;
        if (nz > 0)
            set_focus(zord[nz - 1]);
    }
    desk_dirty(0, SH - TBAR, SW, TBAR);
}

static int win_new(int term, const struct wapp *app, const char *appname)
{
    int i, cw, ch;
    struct win *w;
    for (i = 0; i < MAXW && wins[i].used; i++)
        ;
    if (i >= MAXW)
        return -1;
    w = &wins[i];
    memset(w, 0, sizeof *w);
    w->surf = slot_alloc();
    if (!w->surf)
        return -1;
    if (term) {
        w->gfx = slot_alloc();
        if (!w->gfx) {
            slot_free(w->surf);
            return -1;
        }
        cw = 80 * 8;
        ch = 24 * 16;
        w->minw = 160; w->minh = 64;
        w->resizable = 1;
    } else {
        cw = app->w; ch = app->h;
        w->minw = app->minw; w->minh = app->minh;
        w->resizable = app->resizable;
    }
    if (cw > SW - 2 * BD - 8) cw = SW - 2 * BD - 8;
    if (ch > SH - TBAR - 2 * BD - TH - 8) ch = SH - TBAR - 2 * BD - TH - 8;
    w->used = 1;
    w->w = cw + 2 * BD;
    w->h = ch + 2 * BD + TH;
    w->x = 120 + (nz % 6) * 30;
    w->y = 30 + (nz % 6) * 26;
    if (w->x + w->w > SW) w->x = SW - w->w;
    if (w->y + w->h > SH - TBAR) w->y = SH - TBAR - w->h;
    if (w->x < 0) w->x = 0;
    if (w->y < 0) w->y = 0;
    w->app = app;
    scopy(w->appname, appname, (int)sizeof w->appname);
    w->ctx.pix = w->surf;
    w->ctx.stride = SW;
    w->ctx.w = cw;
    w->ctx.h = ch;
    w->ctx.sx = w->x + BD;
    w->ctx.sy = w->y + BD + TH;
    w->ctx.wm = w;
    w->ctx.damage = c_damage;
    w->ctx.close = c_close;
    w->ctx.title = c_title;
    w->ctx.launch = c_launch;
    w->ctx.run_basic = c_run_basic;
    zord[nz++] = i;
    if (term) {
        int id = 1, k;
        for (k = 0; k < MAXW; k++)
            if (wins[k].used && wins[k].term == 1)
                id = 2;
        w->term = id;
        scopy(w->title, id == 1 ? "TERMINAL 1" : "TERMINAL 2", (int)sizeof w->title);
        term_fill(w);
        if (K->con_attach(id, w->surf, w->gfx, SW, cw / 8, ch / 16, win_dirty_cb, w) < 0) {
            win_close(i);
            return -1;
        }
        K->con_putc(id, 147);
        {   /* como la consola del sistema (es el mismo interprete, con la misma carpeta actual): su prompt */
            const char *b = id == 1 ? "PC BASIC " PCB_NOMBRE_TERM "  -  TTY1\n\n" : "PC BASIC " PCB_NOMBRE_TERM "  -  TTY2\n\n";
            while (*b)
                K->con_putc(id, *b++);
            if (!K->basic_busy()) {
                K->con_select(id);
                K->basic_run("REM");
                K->con_select(0);
            } else {
                b = "READY.\n";
                while (*b)
                    K->con_putc(id, *b++);
            }
        }
    } else {
        scopy(w->title, app->title, (int)sizeof w->title);
        {
            int j;
            for (j = 0; j < ch; j++)
                memset(w->surf + j * SW, C_T_CARA, (size_t)cw);
        }
        if (app->start)
            app->start(&w->ctx);
        keys_consume(i);                 /* por si pidio scancodes en su start() */
    }
    focus_raise(i);
    win_damage_all(w);
    return i;
}

static int find_app(const char *name)
{
    int i, k;
    for (i = 0; i < MAXW; i++) {
        if (!wins[i].used || wins[i].term)
            continue;
        for (k = 0; wins[i].appname[k] == name[k]; k++)
            if (!name[k])
                return i;
    }
    return -1;
}

static void wm_hook(void);

static void launch(const char *name)
{
    int r, i;
    const struct wapp *a;
    char base[32];
    for (i = 0; name[i] && name[i] != ' ' && i < 31; i++) base[i] = name[i];
    base[i] = 0;
    if (name[i] == ' ') {                       /* "C64.APP HD0.1:/C64/X.SID": abrir ese archivo con la app (kapi 22) */
        if (K->ver >= 22 && K->app_arg) K->app_arg(name + i + 1);
        name = base;
    }
    if (name[0] == '!') {                       /* ordenes del escritorio (CONFIG): "!FONDO 3" */
        if (name[1] == 'F' && K->ver >= 22 && K->app_arg) {
            const char *a = K->app_arg(0);
            int n = 0;
            while (a && *a >= '0' && *a <= '9') n = n * 10 + *a++ - '0';
            if (n >= 0 && n < NBG && (n != BG_IMG || wall_n)) { bg_set(n); cfg_save(); }
        }
        if (name[1] == 'B' && K->ver >= 22 && K->app_arg) {      /* "!BORDE 0": el anillo del tema; 1: el del fondo */
            const char *a = K->app_arg(0);
            borde_fondo = !(a && *a == '0');
            borde_pon(K->ms());
            cfg_save();
        }
        return;
    }
    if (name[0] == 'T' && name[1] == 'E' && name[2] == 'R') {      /* TERMINAL */
        for (i = 0; i < MAXW; i++)
            if (wins[i].used && wins[i].term && !wins[i].busy) {
                if (i != focus_w) {
                    focus_raise(i);
                    return;
                }
            }
        win_new(1, 0, "TERMINAL");
        return;
    }
    i = find_app(name);
    if (i >= 0) {
        focus_raise(i);
        return;
    }
    r = K->exec(name);
    if (r != MOD_WINAPP) {
        /* modulo de pantalla completa (DOOM...): pinto sobre el framebuffer y apago el gancho; al volver
         * se reactiva y se repinta todo el escritorio */
        K->set_tick(wm_hook);
        desk_dirty(0, 0, SW, SH);
        K->esc();
        return;
    }
    a = K->wm_take();
    if (a)
        win_new(0, a, name);
}

/* ---- programas de la tienda (.BIN en 0x9000000) lanzados desde su icono ---- */
#define BIN_BASE 0x9000000u
#define BIN_MAX  0x2000000u
#define BW_ORIG ((struct wapp *)(unsigned long)(BINWIN_ADDR + 24))
#define BW_PUB  ((struct wapp *)(unsigned long)(BINWIN_ADDR + 24 + 128))

/* nombre del candado (RAM_TIENDA) de un programa: sin la extension, hasta 11 letras */
static void own_of(const char *name, char *own)
{
    int i;
    for (i = 0; name[i] && name[i] != '.' && i < 11; i++) own[i] = name[i];
    own[i] = 0;
}
/* un aviso del escritorio: en la terminal (la abre si no hay) */
static struct win *term_win(void);
static void desk_msg(const char *a, const char *b, const char *c)
{
    struct win *w = term_win();
    if (!w) return;
    K->con_select(w->term);
    K->print(a); if (b) K->print(b); if (c) K->print(c);
    K->con_select(0);
    desk_dirty(0, 0, SW, SH);
}
static void bw_stop(struct wctx *c)
{
    char own[12];
    if (K->ver >= 8 && K->task) K->task(TASK_KILLRANGE, (void (*)(void *))0x9000000ul, (void *)0xB000000ul, 0);   /* sus tareas se van con el */
    if (BW_ORIG->stop)
        BW_ORIG->stop(c);
    own_of((const char *)BINWIN->name, own);
    binwin_clear();
    tienda_free(K, own);                            /* la zona fija vuelve a estar libre */
}

/* ---- programas de la tienda REUBICABLES (kapi 13, binload.c): cada uno en sus bancos, varios a la vez ---- */
static int same_name(const char *a, const char *b)
{
    for (; *a && (*a & ~32) == (*b & ~32); a++, b++) ;
    return !*a && !*b;
}

static int is_b2b(const u8 *b, int n);
static u32 b2b_entry;                               /* .BIN de bas2bin cargado, esperando al bucle principal */
static int b2b_running;                             /* ... o ya corriendo */
static char b2b_own[12];                            /* de los de antes: su nombre en el candado de la zona fija */
static int b2b_rel;                                 /* reubicable: esta en sus bancos (b2b_mem), no en la zona fija */
static unsigned long long b2b_mem[3];

/* 1 = era reubicable y ya se atendio; 0 = es de los de antes (seguir con 0x9000000) */
static int launch_rbin(const char *spec, const char *name)
{
    unsigned long long mem[3];
    char own[12];
    int i, r;
    if (K->ver < 13 || !K->binload)
        return 0;
    for (i = 0; i < MAXW; i++)                      /* ya abierto (el doble clic llega 2 veces): al frente */
        if (wins[i].used && !wins[i].term && same_name(wins[i].appname, name)) {
            focus_raise(i);
            return 1;
        }
    for (i = 0; name[i] && name[i] != '.' && i < 11; i++)
        own[i] = name[i];
    own[i] = 0;
    if (b2b_running || b2b_entry)                   /* ya hay un juego de bas2bin en marcha (una sola terminal de juego) */
        return 1;
    r = (int)K->binload(0, spec, 0, 0, own, mem);
    if (r == 1)
        return 0;
    if (r < 0)
        return 1;
    if (is_b2b((const u8 *)(unsigned long)mem[0], 8192)) {
        /* programa BASIC de bas2bin: corre en una terminal desde el bucle principal (run_b2b), no aqui dentro del tic */
        if (K->basic_busy()) { K->binload(1, 0, 0, 0, 0, mem); return 1; }
        b2b_mem[0] = mem[0]; b2b_mem[1] = mem[1]; b2b_mem[2] = mem[2];
        b2b_rel = 1;
        b2b_entry = (u32)mem[2];
        return 1;
    }
    r = ((int (*)(const struct kapi *))(unsigned long)mem[2])(K);
    if (r == MOD_WINAPP) {
        const struct wapp *a = K->wm_take();
        const struct wapp *pub = a ? (const struct wapp *)(unsigned long)K->binload(2, 0, a, 0, 0, mem) : 0;
        if (pub) {
            if (win_new(0, pub, name) < 0)          /* no hubo ventana: se cierra como si se cerrara */
                pub->stop(0);
            return 1;
        }
    }
    K->binload(1, 0, 0, 0, 0, mem);                 /* termino (o fue de pantalla completa): todo de vuelta */
    K->set_tick(wm_hook);
    desk_dirty(0, 0, SW, SH);
    K->esc();
    return 1;
}

/* .BIN de bas2bin: su runtime lleva la extension 'B2BP' (empaquetado) o 'B2BN' (nativo) en los primeros 8 KB */
static int is_b2b(const u8 *b, int n)
{
    int i;
    for (i = 16; i + 4 <= n && i < 8192; i += 4) {
        u32 m = (u32)b[i] | (u32)b[i + 1] << 8 | (u32)b[i + 2] << 16 | (u32)b[i + 3] << 24;
        if (m == 0x50423242u || m == 0x4E423242u)
            return 1;
    }
    return 0;
}


/* el juego de bas2bin termino (o no pudo arrancar): devolver su memoria */
static void b2b_done(void)
{
    if (b2b_rel) {
        K->binload(1, 0, 0, 0, 0, b2b_mem);         /* sus tareas y sus bancos */
        b2b_rel = 0;
    } else {
        if (K->ver >= 8 && K->task) K->task(TASK_KILLRANGE, (void (*)(void *))0x9000000ul, (void *)0xB000000ul, 0);
        tienda_free(K, b2b_own);
    }
}
static void run_b2b(void)
{
    struct win *w = term_win();
    u32 e = b2b_entry;
    b2b_entry = 0;
    if (!w || K->basic_busy()) {
        b2b_done();
        return;
    }
    set_focus((int)(w - wins));
    term_hide_cursor(w);
    w->busy = 1;
    b2b_running = 1;
    K->con_select(w->term);
    ((int (*)(const struct kapi *))(unsigned long)e)(K);
    K->con_select(0);
    b2b_running = 0;
    w->busy = 0;
    b2b_done();
    if (w->closing)
        win_close((int)(w - wins));
}

static void launch_bin(const char *spec)
{
    const char *busy = binwin_busy(0x40000000ull);
    struct hdr { u32 magic, end, entry, base; } *h = (struct hdr *)(unsigned long)BIN_BASE;
    char name[16];
    unsigned total = 0;
    int n, i, k = 0, r;
    if (b2b_running || b2b_entry)                   /* un juego de bas2bin ocupa 0x9000000 (el doble clic llega aqui 2 veces) */
        return;
    for (i = 0; spec[i]; i++)                       /* nombre = lo que va despues de la ultima / o : */
        if (spec[i] == '/' || spec[i] == ':')
            k = i + 1;
    for (i = 0; spec[k + i] && i < 15; i++)
        name[i] = spec[k + i];
    name[i] = 0;
    if (launch_rbin(spec, name))                    /* reubicable: a sus propios bancos, sin tocar 0x9000000 */
        return;
    if (busy) {                                     /* ya hay uno abierto: si es el mismo, al frente */
        for (i = 0; i < MAXW; i++)
            if (wins[i].used && wins[i].app == BW_PUB) {
                focus_raise(i);
                return;
            }
        if (!b2b_running && !b2b_entry && !K->basic_busy()) {
            char viejo[12];
            if (K->ver >= 8 && K->task) K->task(TASK_KILLRANGE, (void (*)(void *))0x9000000ul, (void *)0xB000000ul, 0);
            own_of(busy, viejo);
            binwin_clear();                         /* aviso viejo (un programa que se cayo): ya no hay ventana */
            tienda_free(K, viejo);
        } else
            return;
    }
    {   /* de los de antes: la zona fija es de UNO a la vez (kernel, RAM_TIENDA). Si la tiene otro, no se carga encima */
        char own[12];
        own_of(name, own);
        if (!tienda_take(K, own)) {
            desk_msg("\n", name, ": es un programa de los de antes (sin reubicar) y la zona de programas la usa ");
            desk_msg(tienda_owner(K), ". Cierralo y vuelve a abrirlo.\n", 0);
            return;
        }
        n = K->read(spec, (char *)(unsigned long)BIN_BASE, (int)BIN_MAX, &total);
        if (n < 16 || (unsigned)n != total || h->magic != 0x4D424350u || h->base != BIN_BASE ||
            h->end > BIN_BASE + BIN_MAX || h->end < BIN_BASE + (unsigned)n || h->entry < BIN_BASE || h->entry >= BIN_BASE + (unsigned)n) {
            tienda_free(K, own);
            return;
        }
        memset((void *)(unsigned long)(BIN_BASE + (unsigned)n), 0, h->end - (BIN_BASE + (unsigned)n));
        if (is_b2b((const u8 *)(unsigned long)BIN_BASE, n)) {
            /* programa BASIC hecho con bas2bin (un juego con BMG...): corre en una terminal, como si se escribiera RUN.
             * Aqui estamos dentro del tic del escritorio: se arranca desde el bucle principal (run_b2b) */
            if (!K->basic_busy()) {
                b2b_entry = h->entry;
                for (i = 0; own[i]; i++) b2b_own[i] = own[i];
                b2b_own[i] = 0;
            } else
                tienda_free(K, own);
            return;
        }
        r = ((int (*)(const struct kapi *))(unsigned long)h->entry)(K);
        if (r != MOD_WINAPP) {
            if (K->ver >= 8 && K->task) K->task(TASK_KILLRANGE, (void (*)(void *))0x9000000ul, (void *)0xB000000ul, 0);   /* sus tareas se van con el */
            tienda_free(K, own);
        }
    }
    if (r == MOD_WINAPP) {
        const struct wapp *a = K->wm_take();
        if (a) {
            memcpy(BW_ORIG, a, sizeof *a);
            memcpy(BW_PUB, a, sizeof *a);
            BW_PUB->stop = bw_stop;
            for (i = 0; name[i] && i < 15; i++)
                BINWIN->name[i] = name[i];
            BINWIN->name[i] = 0;
            BINWIN->magic = BINWIN_MAGIC;
            BINWIN->check = ~BINWIN_MAGIC;
            win_new(0, BW_PUB, name);
            return;
        }
        {   char own[12];                           /* dijo que abria ventana pero no dio ninguna: se acabo */
            if (K->ver >= 8 && K->task) K->task(TASK_KILLRANGE, (void (*)(void *))0x9000000ul, (void *)0xB000000ul, 0);
            own_of(name, own);
            tienda_free(K, own); }
    }
    K->set_tick(wm_hook);                           /* era de pantalla completa: repintar todo */
    desk_dirty(0, 0, SW, SH);
    K->esc();
}

/* busca los .BIN con icono en la carpeta APPS de los discos (donde los deja PKG) */
static char scan_dir[24];
#define MAXSCAN 64                                   /* .BIN que se miran (no todos traen icono: MRUBY, NSCSS...) */
static char scan_names[MAXSCAN][13];
static int scan_n;
static void scan_cb(const char *nm, unsigned size, int isdir)
{
    int l = slen(nm);
    (void)size;
    if (isdir || scan_n >= MAXSCAN || l < 5 || l > 12)
        return;
    if ((nm[l - 4] == '.') && (nm[l - 3] == 'B' || nm[l - 3] == 'b') && (nm[l - 2] == 'I' || nm[l - 2] == 'i') &&
        (nm[l - 1] == 'N' || nm[l - 1] == 'n'))
        scopy(scan_names[scan_n++], nm, 13);
}

static void scan_apps(void)
{
    static const char *const dirs[] = { "HD0.1:/APPS", "HD1.1:/APPS", "HD2.1:/APPS", "HD3.1:/APPS", "HD0:/APPS", "USB0.1:/APPS", 0 };
    static char buf[BICN_OFF + sizeof(struct bin_icon)];
    int d, i, old = nx;
    nx = 0;
    scan_n = 0;
    for (d = 0; dirs[d] && !scan_n; d++) {
        scopy(scan_dir, dirs[d], (int)sizeof scan_dir);
        K->dir(scan_dir, scan_cb);
    }
    for (i = 0; i < scan_n && nx < MAXX; i++) {
        struct xitem *x = &xitems[nx];
        const struct bin_icon *bi = (const struct bin_icon *)(buf + BICN_OFF);
        unsigned total = 0;
        int k = 0, j;
        for (j = 0; scan_dir[j]; j++) x->spec[k++] = scan_dir[j];
        x->spec[k++] = '/';
        for (j = 0; scan_names[i][j] && k < 47; j++) x->spec[k++] = scan_names[i][j];
        x->spec[k] = 0;
        memset(buf, 0, sizeof buf);
        if (K->read(x->spec, buf, (int)sizeof buf, &total) < (int)sizeof buf || bi->magic != BICN_MAGIC)
            continue;
        for (j = 0; j < 15 && bi->label[j]; j++) x->label[j] = bi->label[j];
        x->label[j] = 0;
        icb_parse(&xicons[nx], bi->icb, slen(bi->icb) < BICN_ICB ? slen(bi->icb) : BICN_ICB);
        nx++;
    }
    if (nx != old || nx)
        desk_dirty(0, 0, SW, SH);
}

/* ---- ~/DESKTOP: lo que haya en esa carpeta del disco del sistema sale como icono en el escritorio ---- */
static const char *const ddirs[] = { "HD0.1:/DESKTOP", "HD0:/DESKTOP", "HD1.1:/DESKTOP", "HD2.1:/DESKTOP",
                                     "USB0.1:/DESKTOP", 0 };
static struct ditem dnew[MAXD];
static int nnew;

static void dscan_cb(const char *name, unsigned size, int isdir)
{
    struct ditem *d;
    int k;
    (void)size;
    if (nnew >= MAXD || name[0] == '.' || !name[0])
        return;
    d = &dnew[nnew++];
    scopy(d->label, name, 16);
    scopy(d->spec, desk_dir, (int)sizeof d->spec);
    k = slen(d->spec);
    d->spec[k++] = '/';
    scopy(d->spec + k, name, (int)sizeof d->spec - k);
    d->dir = (char)(isdir != 0);
}

static void scan_desk(void)
{
    int d, i, cambio;
    nnew = 0;
    for (d = 0; ddirs[d]; d++) {
        scopy(desk_dir, ddirs[d], (int)sizeof desk_dir);
        nnew = 0;
        if (K->dir(desk_dir, dscan_cb) == 0)
            break;
    }
    if (!ddirs[d]) {                                /* no hay ~/DESKTOP en ningun disco: se crea en el primero que deje */
        nnew = 0;
        for (d = 0; ddirs[d]; d++)
            if (K->ver >= 9 && K->fsop && K->fsop(FSOP_MKDIR, ddirs[d], 0, 0, 0) == 0)
                break;
    }
    cambio = nnew != nd;
    for (i = 0; i < nnew && !cambio; i++)
        cambio = !seq(dnew[i].spec, ditems[i].spec) || dnew[i].dir != ditems[i].dir;
    if (!cambio)
        return;
    for (i = 0; i < nnew; i++)
        ditems[i] = dnew[i];
    nd = nnew;
    if (hover_icon >= NDESK) hover_icon = -1;
    if (drag_icon >= NDESK) drag_icon = -1;
    desk_dirty(0, 0, SW, SH);
}

/* 0007: NUEVA CARPETA en el escritorio: CARPETA, CARPETA2, CARPETA3... donde se hizo clic, y ya con el nombre
 * listo para escribir otro */
static void carpeta_nueva(int px, int py)
{
    char nom[16], spec[96];
    int n, i, libre;
    for (n = 1; n < 100; n++) {
        scopy(nom, "CARPETA", 8);
        if (n > 1) { nom[7] = (char)(n >= 10 ? '0' + n / 10 : '0' + n); nom[8] = n >= 10 ? (char)('0' + n % 10) : 0; nom[9] = 0; }
        for (libre = 1, i = 0; i < nd; i++)
            if (seq(ditems[i].label, nom)) libre = 0;
        if (libre) break;
    }
    desk_spec(spec, (int)sizeof spec, desk_dir, nom);
    if (K->fsop(FSOP_MKDIR, spec, 0, 0, 0) != 0) { toast_set("NO SE PUDO CREAR ", nom); return; }
    scan_desk();
    for (i = 0; i < nd; i++)
        if (seq(ditems[i].label, nom)) {
            icon_set(NALL + i, (px - ICON_W / 2 + 4) / 8 * 8, (py - 24) / 8 * 8);
            cfg_save();
            ren_start(NALL + i);
            break;
        }
    desk_dirty(0, 0, SW, SH);
}

/* ---- terminal en ventana ---- */

static struct win *term_win(void)
{
    int i;
    if (focus_w >= 0 && wins[focus_w].used && wins[focus_w].term)
        return &wins[focus_w];
    for (i = 0; i < MAXW; i++)
        if (wins[i].used && wins[i].term)
            return &wins[i];
    i = win_new(1, 0, "TERMINAL");
    return i >= 0 ? &wins[i] : 0;
}

static void term_hide_cursor(struct win *w)
{
    if (w->cur_on) {
        K->con_cursor(w->term, 0);
        w->cur_on = 0;
    }
}

static void term_run(struct win *w, const char *line)
{
    char buf[128];
    scopy(buf, line, (int)sizeof buf);
    term_hide_cursor(w);
    w->busy = 1;
    K->con_select(w->term);
    K->basic_run(buf);
    K->con_select(0);
    w->busy = 0;
    if (w->closing)
        win_close((int)(w - wins));
    scan_apps();                                    /* PKG pudo haber instalado un programa con icono */
    {   /* lo que corrio en la terminal (PKG con un programa de ventana...) dejo una ventana publicada */
        const struct wapp *a = K->wm_take();
        if (a)
            win_new(0, a, a->title ? a->title : "PROGRAMA");
    }
}

static void term_key(struct win *w, int k)
{
    int id = w->term;
    if (k == '\n' || k == '\r') {
        term_hide_cursor(w);
        K->con_putc(id, '\n');
        w->line[w->ln] = 0;
        if (w->ln)
            scopy(w->last, w->line, (int)sizeof w->last);
        w->ln = 0;
        {
            char buf[128];
            scopy(buf, w->line, (int)sizeof buf);
            term_run(w, buf);
        }
        return;
    }
    term_hide_cursor(w);
    if (k == '\b') {
        if (w->ln > 0) {
            w->ln--;
            K->con_putc(id, '\b');
        }
    } else if (k == KEY_UP) {            /* recuperar la ultima linea */
        int i;
        while (w->ln > 0) {
            w->ln--;
            K->con_putc(id, '\b');
        }
        for (i = 0; w->last[i] && w->ln < 127; i++) {
            w->line[w->ln++] = w->last[i];
            K->con_putc(id, w->last[i]);
        }
    } else if (((k >= 32 && k < 127) || k >= 160) && w->ln < 127) {
        w->line[w->ln++] = (char)k;
        K->con_putc(id, k);
    }
}

/* ---- raton ---- */

static void taskbar_click(int px)
{
    int i, x;
    if (px < 4 + TB_START_W) {
        menu_inicio();
        return;
    }
    for (i = 0; i < npin; i++) {
        int bx = tb_pins_x() + i * TB_PIN_W;
        if (px >= bx && px < bx + TB_PIN_W - 2) {
            prog_open(prog_find(pinlab[i]));
            return;
        }
    }
    x = tb_wins_x();
    for (i = 0; i < nz; i++) {
        if (x + TB_BTN_W > tb_tray_x() - 4)
            break;
        if (px >= x && px < x + TB_BTN_W) {
            focus_raise(zord[i]);
            return;
        }
        x += TB_BTN_W + 4;
    }
}

/* El raton cuando hay un menu abierto: el menu se lo queda todo. Devuelve 1 si lo uso. */
static int menu_mouse(int pressed, int moved)
{
    int k, lv = -1, hit = -1;
    if (!menus[0].open)
        return 0;
    for (k = 1; k >= 0; k--) {
        int h = menu_item_at(&menus[k], mx, my);
        if (menus[k].open && inside(mx, my, menus[k].x, menus[k].y, menus[k].w, menus[k].h)) {
            lv = k; hit = h;
            break;
        }
    }
    if (moved) {
        if (lv >= 0 && menus[lv].hover != hit) {
            menus[lv].hover = hit;
            menu_dirty(&menus[lv]);
        }
        if (lv == 0) {
            const struct mitem *it = hit >= 0 ? &menus[0].it[hit] : 0;
            if (it && it->act == MA_SUB_FONDO) {
                if (!(menus[1].open && menus[1].from == hit))
                    submenu_fondo(hit);
                sub_close_t = 0;
            } else if (it && menus[1].open && !sub_close_t)
                sub_close_t = K->ms() | 1;           /* se cierra si te quedas en otra opcion (ver service) */
        } else if (lv == 1) {
            sub_close_t = 0;                         /* llegaste al submenu: ya no se cierra */
            if (menus[0].hover != menus[1].from) {
                menus[0].hover = menus[1].from;
                menu_dirty(&menus[0]);
            }
        }
    }
    if (pressed) {
        if (lv >= 0) {
            if (hit >= 0)
                menu_do(&menus[lv], hit);
        } else
            menu_close(0);                       /* clic fuera: se cierra (y ese clic no hace nada mas) */
    }
    return 1;
}

static int hit_part(const struct win *w, int px, int py)
{
    int rx = px - w->x, ry = py - w->y;
    if (rx < 0 || ry < 0 || rx >= w->w || ry >= w->h)
        return P_NONE;
    if (inside(rx, ry, w->w - BD - 18, BD + 2, 16, 16))
        return P_CLOSE;
    if (w->resizable && inside(rx, ry, w->w - BD - 36, BD + 2, 16, 16))
        return P_MAX;
    if (w->resizable && !w->maxed) {
        if (rx >= w->w - 14 && ry >= w->h - 14) return P_RC;
        if (rx >= w->w - 6 && ry >= BD + TH) return P_RR;
        if (ry >= w->h - 6) return P_RB;
    }
    if (ry < BD + TH)
        return P_TITLE;
    return P_CLIENT;
}

static void toggle_max(int i)
{
    struct win *w = &wins[i];
    desk_dirty(w->x, w->y, w->w, w->h);
    if (!w->maxed) {
        w->rx = w->x; w->ry = w->y; w->rw = w->w; w->rh = w->h;
        w->x = 0; w->y = 0; w->w = SW; w->h = SH - TBAR;
        w->maxed = 1;
    } else {
        w->x = w->rx; w->y = w->ry; w->w = w->rw; w->h = w->rh;
        w->maxed = 0;
    }
    win_apply_size(w);
    win_damage_all(w);
}

static void client_event(int i, int px, int py, int b, int pb)
{
    struct win *w = &wins[i];
    if (nested && i == cb_win)
        return;                          /* esa ventana esta ocupada (ver cb_win) */
    if (w->app && w->app->mouse) {
        int sv = cb_win;
        if (!nested) cb_win = i;
        w->app->mouse(&w->ctx, px - (w->x + BD), py - (w->y + BD + TH), b, pb);
        cb_win = sv;
    }
}

static void wm_mouse(void)
{
    int nx, ny, nb, pressed, released, rpressed, moved, prevb;
    K->mouse(&nx, &ny, &nb);
    pressed = (nb & 1) && !(mb & 1);
    released = !(nb & 1) && (mb & 1);
    rpressed = (nb & 2) && !(mb & 2);
    moved = nx != mx || ny != my;
    prevb = mb;
    mx = nx; my = ny; mb = nb;
    if ((pressed || rpressed) && ren_icon >= 0) ren_commit();   /* clic en otro lado: se queda el nombre escrito */

    if (!nested && menu_mouse(pressed || rpressed, moved)) {
        pmb = nb;
        return;
    }
    if (rpressed && !nested && win_at(mx, my) < 0 && mode == M_NONE) {   /* clic derecho fuera de las ventanas */
        int ic = my < SH - TBAR ? icon_at(mx, my) : -1;
        if (my >= SH - TBAR)
            menu_barra(mx);
        else if (ic >= 0 && ic < n_all())
            menu_icono(ic, mx, my);
        else if (ic >= n_all() && desk_dir[0] && K->ver >= 9 && K->fsop)
            menu_archivo(ic, mx, my);
        else
            menu_escritorio(mx, my);
        pmb = nb;
        return;
    }

    if (pressed) {
        int i = win_at(mx, my);
        if (nested && i >= 0 && i == cb_win) {
            /* la ventana ocupada no se toca hasta que termine... salvo su X: le manda un BREAK (como ESC) al
             * programa que corre ahi (un juego de bas2bin como COMETAS no termina solo) y se cierra al terminar */
            if (hit_part(&wins[i], mx, my) == P_CLOSE) {
                wins[i].closing = 1;
                if (K->ver >= 12 && K->esc_raise) K->esc_raise();
            }
            mode = M_NONE;
            return;
        }
        if (nested && i < 0)
            return;                      /* ni se abren programas mientras otra ventana trabaja */
        if (i >= 0) {
            int part = hit_part(&wins[i], mx, my);
            focus_raise(i);              /* el clic manda: foco Y al frente */
            if (part == P_CLOSE) {
                if (wins[i].busy || nested) {
                    wins[i].closing = 1;
                    if (wins[i].busy && K->ver >= 12 && K->esc_raise) K->esc_raise();   /* BREAK al programa */
                }
                else
                    win_close(i);
                mode = M_NONE;
                return;
            } else if (part == P_MAX) {
                toggle_max(i);
                mode = M_NONE;
                return;
            } else if (part == P_TITLE) {
                mode = M_MOVE; mwin = i;
                gx = mx - wins[i].x; gy = my - wins[i].y;
            } else if (part >= P_RR) {
                mode = M_RESIZE; mwin = i; rs_part = part;
                gx = mx; gy = my; gw0 = wins[i].w; gh0 = wins[i].h;
            } else {
                mode = M_CAPTURE; mwin = i;
            }
        } else if (my >= SH - TBAR) {
            taskbar_click(mx);
        } else {
            int hit = icon_at(mx, my), x, y;
            if (hit >= 0) {                          /* se abre al soltar; si se arrastra, se mueve */
                mode = M_ICON;
                drag_icon = hit;
                drag_moved = 0;
                drag_sx = mx; drag_sy = my;
                icon_pos(hit, &x, &y);
                gx = mx - x; gy = my - y;
            } else
                set_focus(-1);
        }
    }

    /* El raton da el foco a la ventana que tiene debajo, sin moverla de sitio ni traerla al frente. Solo
     * cuando no se esta arrastrando nada y con el boton suelto: si no, al mover una ventana por encima de
     * otra el foco saltaria solo. Sobre el escritorio o la barra no se quita el foco a nadie, para poder
     * ir al menu sin perder donde escribias. */
    if (moved && mode == M_NONE && !(nb & 1) && !nested) {
        int h = win_at(mx, my);
        if (h >= 0 && h != focus_w && !wins[h].busy)
            set_focus(h);
    }

    if (mode == M_ICON && (nb & 1) && moved) {
        int x, y, d = (mx > drag_sx ? mx - drag_sx : drag_sx - mx) + (my > drag_sy ? my - drag_sy : drag_sy - my);
        if (d > 4)
            drag_moved = 1;
        if (drag_moved) {
            icon_pos(drag_icon, &x, &y);
            desk_dirty(x, y, ICON_W, ICON_H);
            icon_set(drag_icon, mx - gx, my - gy);
            icon_pos(drag_icon, &x, &y);
            desk_dirty(x, y, ICON_W, ICON_H);
        }
    }
    if (mode == M_MOVE && (nb & 1) && moved) {
        struct win *w = &wins[mwin];
        int nx2 = mx - gx, ny2 = my - gy;
        if (w->maxed) {
            w->maxed = 0;                /* arrastrar una ventana maximizada la restaura */
            w->w = w->rw; w->h = w->rh;
            gx = w->w / 2;
            nx2 = mx - gx;
            ny2 = my - gy;
            win_apply_size(w);
            desk_dirty(0, 0, SW, SH);
        }
        if (nx2 < -(w->w - 60)) nx2 = -(w->w - 60);
        if (nx2 > SW - 60) nx2 = SW - 60;
        if (ny2 < 0) ny2 = 0;
        if (ny2 > SH - TBAR - TH) ny2 = SH - TBAR - TH;
        win_damage_all(w);
        w->x = nx2; w->y = ny2;
        w->ctx.sx = w->x + BD;
        w->ctx.sy = w->y + BD + TH;
        win_damage_all(w);
    } else if (mode == M_RESIZE && (nb & 1) && moved) {
        struct win *w = &wins[mwin];
        int nw = gw0, nh = gh0;
        if (rs_part == P_RR || rs_part == P_RC) nw = gw0 + (mx - gx);
        if (rs_part == P_RB || rs_part == P_RC) nh = gh0 + (my - gy);
        if (nw < w->minw + 2 * BD) nw = w->minw + 2 * BD;
        if (nh < w->minh + 2 * BD + TH) nh = w->minh + 2 * BD + TH;
        if (w->x + nw > SW) nw = SW - w->x;
        if (w->y + nh > SH - TBAR) nh = SH - TBAR - w->y;
        if (nw != w->w || nh != w->h) {
            win_damage_all(w);
            w->w = nw; w->h = nh;
            win_apply_size(w);
            win_damage_all(w);
        }
    }

    /* eventos de raton para las apps: la ventana capturada o la que esta bajo el puntero */
    {
        int target = -1;
        if (mode == M_CAPTURE)
            target = mwin;
        else if (mode == M_NONE) {
            int i = win_at(mx, my);
            if (i >= 0 && hit_part(&wins[i], mx, my) == P_CLIENT)
                target = i;
        }
        if (target >= 0 && wins[target].used && (moved || nb != prevb))
            client_event(target, mx, my, nb, prevb);
    }
    if (released) {
        if (mode == M_ICON) {
            int x, y, k = drag_icon;
            icon_pos(k, &x, &y);
            desk_dirty(x, y, ICON_W, ICON_H);
            drag_icon = -1;
            if (!drag_moved) {
                mode = M_NONE;
                prog_open(k);
            } else if (k >= n_all() && k < n_desk() && carpeta_bajo(k) >= 0) {   /* 0007: soltado sobre una carpeta: adentro */
                const struct ditem *d = &ditems[k - n_all()], *c = &ditems[carpeta_bajo(k) - n_all()];
                char nuevo[96];
                desk_spec(nuevo, (int)sizeof nuevo, c->spec, d->label);
                if (K->fsop(FSOP_RENAME, d->spec, 0, 0, nuevo) != 0)
                    toast_set("NO SE PUDO MOVER: ", d->label);
                else {
                    toast_set("MOVIDO A ", c->label);
                    ipos_quita(d->label);
                }
                scan_desk();
            } else {
                icon_set(k, (x + 4) / 8 * 8, (y + 4) / 8 * 8);    /* a una rejilla de 8 */
                icon_pos(k, &x, &y);
                desk_dirty(x, y, ICON_W, ICON_H);
                cfg_save();
            }
        }
        mode = M_NONE;
    }

    {   /* resaltar el icono bajo el puntero */
        int hit = -1, x, y;
        if (win_at(mx, my) < 0 && my < SH - TBAR && mode != M_ICON)
            hit = icon_at(mx, my);
        if (hit != hover_icon) {
            int old = hover_icon;
            hover_icon = hit;
            if (old >= 0) { icon_pos(old, &x, &y); desk_dirty(x, y, ICON_W, ICON_H); }
            if (hit >= 0) { icon_pos(hit, &x, &y); desk_dirty(x, y, ICON_W, ICON_H); }
        }
    }
    if (K->ver >= 14 && K->cursor_shape) {      /* puntero de redimensionar sobre bordes y esquina (o mientras se arrastra) */
        static int last_shape;
        int wi = win_at(mx, my);
        int part = (mode == M_RESIZE) ? rs_part : (mode == M_NONE && wi >= 0) ? hit_part(&wins[wi], mx, my) : P_NONE;
        int sh = part == P_RR ? 1 : part == P_RB ? 2 : part == P_RC ? 3 : 0;
        if (sh != last_shape) { last_shape = sh; K->cursor_shape(sh); }
    }
    pmb = nb;
}

/* ---- servicio periodico (60 Hz desde el kernel y desde el bucle principal) ---- */

static void service(void)
{
    unsigned now;
    int i, was;
    if (in_service && (cb_win < 0 || nested))
        return;
    now = K->ms();
    if (now - last_service < 14u)
        return;
    last_service = now;
    was = in_service;
    if (was)
        nested = 1;
    in_service = 1;

    wm_mouse();

    /* 0007: un programa que corre en una TERMINAL (BASIC ocupado: Ruby con WTK.ventana) publica su ventana y se
     * queda esperando con K->sleep: nadie la va a tomar al volver de un launch(), asi que se toma aqui. */
    if (!was && K->basic_busy()) {
        const struct wapp *a = K->wm_take();
        if (a) win_new(0, a, a->title ? a->title : "PROGRAMA");
    }

    for (i = 0; i < MAXW; i++) {
        struct win *w = &wins[i];
        if (!w->used)
            continue;
        if (w->app && w->app->frame && !w->term) {
            if (nested) {
                if (i != cb_win)
                    w->app->frame(&w->ctx);
            } else {
                cb_win = i;
                w->app->frame(&w->ctx);
                cb_win = -1;
            }
            keys_consume(i);             /* un programa puede pedir o soltar los scancodes en marcha */
        }
        if (w->term && !w->busy) {       /* cursor parpadeante en la terminal inactiva */
            int want = (i == focus_w) && ((now / 500) & 1);
            if (want != w->cur_on) {
                K->con_cursor(w->term, want);
                w->cur_on = want;
            }
        }
    }
    if (!nested)
        for (i = 0; i < MAXW; i++)
            if (wins[i].used && wins[i].closing && !wins[i].busy)
                win_close(i);

    /* El fondo animado no puede comerse mas de ~1/4 del tiempo (equipos lentos), ni competir con una ventana que trabaja
     * (descarga, copia...: service anidado): en esos casos baja su ritmo. */
    bg_ticked = 0;
    if (bgmode == 6 && now - bg_last >= (33u + 2u * bg_cost) * (was ? 2u : 1u)) {       /* cubo: ~30 cuadros/s, solo se repinta donde estaba y donde esta */
        int ox0 = cb_x0, oy0 = cb_y0, ox1 = cb_x1, oy1 = cb_y1, had = cb_ready;
        bg_last = now;
        bg_ticked = 1;
        cube_step();
        if (had) {
            desk_dirty(ox0 < cb_x0 ? ox0 : cb_x0, oy0 < cb_y0 ? oy0 : cb_y0,
                       (ox1 > cb_x1 ? ox1 : cb_x1) - (ox0 < cb_x0 ? ox0 : cb_x0),
                       (oy1 > cb_y1 ? oy1 : cb_y1) - (oy0 < cb_y0 ? oy0 : cb_y0));
        } else
            desk_dirty(0, 0, SW, SH);
    } else if (bgmode == BG_IMG) {
        if (wall_tick(now))                          /* GIF animado */
            desk_dirty(0, 0, SW, SH);
    } else if (BG_ESFX(bgmode) && now - bg_last >= (38u + 3u * bg_cost) * (was ? 2u : 1u)) {
        /* fondos de gui_fx.h (o FONDOFX.ELF): se prepara el cuadro y se repinta solo lo que se mueve, cada
         * rectangulo por su lado (el agua y las gaviotas no se juntan en uno que tape toda la pantalla) */
        int r[16], n, k;
        bg_last = now;
        bg_ticked = 1;
        bg_t += 3;
        fxp->frame(BG_FXM(bgmode), bg_t, now, (my - SH / 2) * 260 / SH);
        n = fxp->dirty(BG_FXM(bgmode), r);
        if (!fx_drawn) {
            fx_drawn = 1;
            desk_dirty(0, 0, SW, SH);
        } else
            for (k = 0; k < n && k < 4; k++)
                if (k == 0)
                    desk_dirty(r[0], r[1], r[2], r[3]);
                else
                    fx_compose_rect(r[k * 4], r[k * 4 + 1], r[k * 4 + 2], r[k * 4 + 3]);
    } else if (bgmode >= 2 && bgmode != BG_W98 && now - bg_last >= (38u + 3u * bg_cost) * (was ? 2u : 1u)) {   /* ~25 cuadros/s si hay tiempo */
        bg_last = now;
        bg_ticked = 1;
        bg_t += 3;
        bg_step();
        desk_dirty(0, 0, SW, SH);
    }
    if (borde_fondo && !es98 && now - borde_t > 200u && (bgmode == 2 || bgmode == 5 || (bgmode >= BG_GAL && bgmode <= BG_TUN))) {
        borde_t = now;                           /* fondos con el anillo en movimiento: 5 veces por segundo */
        borde_pon(now);
    }
    if (sub_close_t && now - sub_close_t > 400u) {
        sub_close_t = 0;
        if (menus[0].open && menus[1].open && menus[0].hover != menus[1].from)
            menu_close(1);
    }
    if (toast[0] && now - toast_t > 6000u) {
        toast[0] = 0;
        desk_dirty(0, SH - TBAR, SW, TBAR);
    }
    if ((int)(now / 1000) != last_sec) {          /* reloj de la barra */
        last_sec = (int)(now / 1000);
        desk_dirty(tb_tray_x(), SH - TBAR, SW - tb_tray_x(), TBAR);
        if (K->ver >= 20 && K->net_state) {
            int st = K->net_state(0, 0);
            if (st != net_now)
                net_now = st;
        }
    }
    if (dm_x1 > dm_x0) {
        int x = dm_x0, y = dm_y0, w = dm_x1 - dm_x0, h = dm_y1 - dm_y0;
        dm_x0 = dm_y0 = dm_x1 = dm_y1 = 0;
        compose(x, y, w, h);
    }
    K->flush();
    if (bg_ticked) {
        unsigned c = K->ms() - now;
        bg_cost = (bg_cost * 3 + (c > 200u ? 200u : c)) / 4;
    }
    if (was)
        nested = 0;
    else
        in_service = 0;
}

/* un rectangulo extra del fondo: se compone ya (recortado a la pantalla) */
static void fx_compose_rect(int x, int y, int w, int h)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SW) w = SW - x;
    if (y + h > SH) h = SH - y;
    if (w > 0 && h > 0)
        compose(x, y, w, h);
}

static void wm_hook(void)
{
    service();
}

/* ---- teclado y bucle principal ---- */

/* ---- teclas crudas (scancodes) para la ventana con el foco ----
 * El callback key() de una ventana solo lleva caracteres, y un caracter no dice cuando SUELTAS la tecla.
 * Un juego necesita las dos cosas. Un programa pide los scancodes con K->wm_keys(1) y el kernel nos lo
 * deja en un buzon de un hueco; aqui se recoge justo despues de llamar a esa ventana, asi se sabe de quien
 * era. Mientras la ventana que los pidio tenga el foco, se enciende el modo espia del teclado (rawin 4):
 * el kernel encola los scancodes y SIGUE interpretando, asi que nadie se queda sin teclado. */
static int tap_on;                       /* el modo espia esta encendido */

static void keys_consume(int i)
{
    int v;
    if (K->ver < 16 || !K->wm_keys)
        return;
    v = K->wm_keys(-1);
    if (v >= 0 && i >= 0 && wins[i].used)
        wins[i].rawkeys = v;
}

static void keys_tap_sync(void)
{
    int want = (focus_w >= 0 && wins[focus_w].used && wins[focus_w].rawkeys);
    if (K->ver < 16 || !K->rawin)
        return;
    if (want == tap_on)
        return;
    K->rawin(want ? 4 : 5, 0, 0);
    tap_on = want;
}

/* reparte lo que haya en la cola de scancodes a la ventana con el foco */
static void keys_pump(void)
{
    static int e0;
    int sc;
    if (!tap_on || focus_w < 0 || !wins[focus_w].used)
        return;
    while ((sc = K->rawin(2, 0, 0)) >= 0) {
        struct win *w = &wins[focus_w];
        int k;
        if (sc == 0xE0) { e0 = 1; continue; }
        if (sc == 0xE1) { e0 = 0; continue; }          /* Pausa: tiene su propia secuencia, se ignora */
        k = WK_RAW | (e0 ? WK_E0 : 0) | ((sc & 0x80) ? WK_UP : 0) | (sc & 0x7F);
        e0 = 0;
        if (w->rawkeys && w->app && w->app->key && !w->term) {
            int sv = cb_win;
            if (!nested) cb_win = focus_w;
            w->app->key(&w->ctx, k);
            cb_win = sv;
            keys_consume(focus_w);
        }
    }
}

static void dispatch_key(int k)
{
    if (ren_key(k)) return;
    if (focus_w >= 0 && wins[focus_w].used) {
        struct win *w = &wins[focus_w];
        if (w->term)
            term_key(w, k);
        else if (w->app && w->app->key) {
            cb_win = focus_w;
            w->app->key(&w->ctx, k);
            cb_win = -1;
            keys_consume(focus_w);
        }
        return;
    }
    {
        int i;
        char u = (char)((k >= 'a' && k <= 'z') ? k - 32 : k);
        if (u == 'B') {
            int n = (bgmode + 1) % NBG;
            if (n == BG_IMG && !wall_n)
                n = 0;
            bg_set(n);
            cfg_save();
            return;
        }
        for (i = 0; i < NITEMS; i++)
            if (u == items[i].key)
                launch(items[i].app ? items[i].app : "TERMINAL");
    }
}

int mod_main(const struct kapi *api)
{
    unsigned bytes = 0;
    int i, k;

    K = api;
    SW = K->scr_w();
    SH = K->scr_h();
    if (SW < 400 || SH < 300)
        return MOD_OK;
    desk = K->layer(4);
    pool = (u8 *)K->pool(&bytes);
    if (!desk || !pool)
        return MOD_OK;
    slot_sz = (unsigned)(SW * SH);
    nslots = (int)(bytes / slot_sz);
    if (nslots > (int)sizeof slot_used)
        nslots = (int)sizeof slot_used;
    memset(desk, 255, slot_sz);
    for (i = 0; i < NITEMS; i++)
        icon_load(&icons[i], items[i].icon);
    scan_apps();
    icon_load(&ic_ddir, "FILES.ICB");                 /* la carpeta grande, como ARCHIVOS */
    icon_load(&ic_dfile, "FILE.ICB");
    icon_load(&ic_dbas, "BAS.ICB");
    nd = 0;
    scan_desk();
    pal_init();
    wall_luts();
    fx_setup();
    cfg_load();
    if (bgmode == BG_W98) w98_pal(1);
    borde_pon(K->ms());
    bg_init();
    K->mouse(&mx, &my, &mb);
    pmb = mb;
    K->esc();
    desk_dirty(0, 0, SW, SH);
    last_service = K->ms() - 100;
    service();
    K->set_tick(wm_hook);
    {   /* un modulo abierto desde la consola que dejo una ventana publicada (programa de la tienda con ventana) */
        const struct wapp *a = K->wm_take();
        if (a)
            win_new(0, a, a->title ? a->title : "PROGRAMA");
    }

    tema_mira();
    while (!quit) {
        static unsigned last_desk, last_tema;
        if (K->ms() - last_tema > 150u) { last_tema = K->ms(); tema_mira(); }
        k = K->poll();
        service();
        if (K->ms() - last_desk > 2000u && !K->basic_busy()) {   /* alguien creo o borro algo en ~/DESKTOP */
            last_desk = K->ms();
            scan_desk();
        }
        if (K->ver >= 23 && K->monitor && K->monitor(0))
            break;                       /* CONFIG pidio otra resolucion: DESKTOP la pone y nos vuelve a abrir */
        keys_tap_sync();                 /* el espia del teclado solo mientras lo quiera quien tiene el foco */
        keys_pump();                     /* scancodes (pulsar y soltar) a esa ventana */
        if (K->esc()) {
            /* Esc cierra el escritorio, salvo si la ventana activa recibe las teclas crudas (C64, Doom...): ahi Esc es
             * una tecla del programa (RUN/STOP, el menu de Doom) y ya le llega por scancode en keys_pump(). */
            if (ren_icon >= 0)
                ren_stop();              /* 0007: Esc mientras se escribe un nombre en el escritorio solo cancela eso */
            else if (!(focus_w >= 0 && wins[focus_w].used && wins[focus_w].rawkeys))
                break;
        }
        if (k)
            dispatch_key(k);
        if (b2b_entry)
            run_b2b();
        if (pend_set) {
            char line[128];
            struct win *w = term_win();
            scopy(line, pend, (int)sizeof line);
            pend_set = 0;
            if (w && !K->basic_busy()) {
                focus_raise((int)(w - wins));
                term_hide_cursor(w);
                for (k = 0; line[k]; k++)
                    K->con_putc(w->term, line[k]);
                K->con_putc(w->term, '\n');
                term_run(w, line);
            }
        }
        K->sleep(1);
    }
    K->set_tick(0);
    if (tap_on && K->ver >= 16 && K->rawin) { K->rawin(5, 0, 0); tap_on = 0; }
    for (i = 0; i < MAXW; i++) {
        wins[i].busy = 0;
        win_close(i);
    }
    wall_free();
    fx_close();
    return MOD_OK;
}
