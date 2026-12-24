/* gui_fx.h - paleta de color del escritorio, un motor 3D chiquito (enteros) y los fondos nuevos:
 *   B 3D         el cubo de siempre, pero con la B del sistema en las caras y las estrellas detras
 *   MAR          atardecer en el mar con un barquito que flota
 *   COMPUTADORA  una computadora de los 80 que gira, se prende y corre cosas en su pantalla
 * Se incluye desde gui.c (y desde tools/deskart/fxtest.c para probar en Linux). Necesita de fuera:
 * desk, SW, SH, C->x0..C->y1, FONT, icons[]/NITEMS y K (solo para pal_set).
 *
 * Paleta (kapi v20, K->pal_set): 0-15 los de la C64, 16-66 los del tema, 67-246 un cubo de color de 6x6x5
 * (6 rojos, 6 verdes, 5 azules) para fotos y degradados, 247-254 colores fijos (logo y la computadora). */

#include "deskart.h"

struct fxclip { int x0, y0, x1, y1; };        /* lo que se puede pintar (una franja, en paralelo) */

#define CUBE0    67
#define SP_DARK  247                    /* fondo del logo */
#define SP_B     248                    /* la B */
#define SP_EDGE  249                    /* letras del logo */
#define SP_BEIGE1 250                   /* la caja de la computadora: claro, medio, oscuro */
#define SP_BEIGE2 251
#define SP_BEIGE3 252
#define SP_KEY   253                    /* teclas */
#define SP_SLATE 254

static const unsigned char sp_rgb[8][3] = {
    {53,40,121},{166,149,250},{108,94,181},{214,204,170},{180,170,138},{140,130,104},{90,80,70},{30,30,40}
};

/* color mas cercano del cubo (sin tramado) */
static int crgb(int r, int g, int b)
{
    if (r < 0) r = 0;
    if (r > 255) r = 255;
    if (g < 0) g = 0;
    if (g > 255) g = 255;
    if (b < 0) b = 0;
    if (b > 255) b = 255;
    return CUBE0 + ((r * 5 + 127) / 255) * 30 + ((g * 5 + 127) / 255) * 5 + (b * 4 + 127) / 255;
}

/* tramado ordenado 4x4: el color del cubo para el pixel (x,y) que mejor imita r,g,b */
static const u8 bayer4[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
static int crgb_d(int r, int g, int b, int x, int y)
{
    int t = bayer4[((y & 3) << 2) | (x & 3)], v, qr, qg, qb;
    if (r < 0) r = 0;
    if (r > 255) r = 255;
    if (g < 0) g = 0;
    if (g > 255) g = 255;
    if (b < 0) b = 0;
    if (b > 255) b = 255;
    v = r * 5; qr = v / 255; if ((v % 255) * 16 / 255 > t) qr++;
    v = g * 5; qg = v / 255; if ((v % 255) * 16 / 255 > t) qg++;
    v = b * 4; qb = v / 255; if ((v % 255) * 16 / 255 > t) qb++;
    if (qr > 5) qr = 5;
    if (qg > 5) qg = 5;
    if (qb > 4) qb = 4;
    return CUBE0 + qr * 30 + qg * 5 + qb;
}

static int pal_ok;                      /* el kernel acepto el cubo de color (v20) */
static void pal_init(void)
{
    static unsigned v[188];
    int r, g, b, n = 0, i;
    for (r = 0; r < 6; r++)
        for (g = 0; g < 6; g++)
            for (b = 0; b < 5; b++)
                v[n++] = (unsigned)((r * 255 / 5) << 16 | (g * 255 / 5) << 8 | (b * 255 / 4));
    for (i = 0; i < 8; i++)
        v[n++] = (unsigned)(sp_rgb[i][0] << 16 | sp_rgb[i][1] << 8 | sp_rgb[i][2]);
    pal_ok = K->ver >= 20 && K->pal_set && K->pal_set(CUBE0, n, v) == n;
}

/* ---- trigonometria con enteros: 4096 pasos por vuelta, resultado en 1/16384 ---- */
static int fxsin(int a)
{
    int s = 1, x;
    a &= 4095;
    if (a >= 2048) { a -= 2048; s = -1; }
    x = a * (2048 - a);                                  /* Bhaskara: 16x / (5H^2 - 4x), H = media vuelta */
    return s * (16 * x / ((5 * 2048 * 2048 - 4 * x) >> 14));
}
static int fxcos(int a) { return fxsin(a + 1024); }

/* ---- dibujo directo en el plano del escritorio (con el recorte de compose) ---- */
static inline void fx_px(const struct fxclip *C, int x, int y, int c)
{
    if (x >= C->x0 && x < C->x1 && y >= C->y0 && y < C->y1)
        desk[y * SW + x] = (u8)c;
}

static void fx_hline(const struct fxclip *C, int x0, int x1, int y, int c)      /* [x0, x1) */
{
    u8 *d;
    if (y < C->y0 || y >= C->y1) return;
    if (x0 < C->x0) x0 = C->x0;
    if (x1 > C->x1) x1 = C->x1;
    if (x1 <= x0) return;
    d = desk + y * SW;
    for (; x0 < x1; x0++) d[x0] = (u8)c;
}

/* fila tramada de un color: 4 colores que se repiten */
static void fx_hline_rgb(const struct fxclip *C, int x0, int x1, int y, int r, int g, int b)
{
    u8 c4[4], *d;
    int i;
    if (y < C->y0 || y >= C->y1) return;
    if (x0 < C->x0) x0 = C->x0;
    if (x1 > C->x1) x1 = C->x1;
    if (x1 <= x0) return;
    for (i = 0; i < 4; i++) c4[i] = (u8)crgb_d(r, g, b, i, y);
    d = desk + y * SW;
    for (; x0 < x1; x0++) d[x0] = c4[x0 & 3];
}

static void fx_line(const struct fxclip *C, int x0, int y0, int x1, int y1, int c, int thick)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx - dy, n = 0;
    for (;;) {
        int a, b;
        for (a = 0; a < thick; a++)
            for (b = 0; b < thick; b++)
                fx_px(C, x0 + a, y0 + b, c);
        if ((x0 == x1 && y0 == y1) || ++n > 8000) break;
        { int e2 = 2 * e;
          if (e2 > -dy) { e -= dy; x0 += sx; }
          if (e2 < dx)  { e += dx; y0 += sy; } }
    }
}

/* poligono convexo relleno (puntos en orden, hasta 8) */
static void fx_poly(const struct fxclip *C, int n, const int *xs, const int *ys, int c)
{
    int y, y0 = ys[0], y1 = ys[0], i;
    for (i = 1; i < n; i++) { if (ys[i] < y0) y0 = ys[i]; if (ys[i] > y1) y1 = ys[i]; }
    if (y0 < C->y0) y0 = C->y0;
    if (y1 > C->y1 - 1) y1 = C->y1 - 1;
    for (y = y0; y <= y1; y++) {
        int xa = 1 << 30, xb = -(1 << 30);
        for (i = 0; i < n; i++) {
            int j = (i + 1) % n, ya = ys[i], yb = ys[j];
            if (ya == yb) {
                if (y == ya) {
                    if (xs[i] < xa) xa = xs[i];
                    if (xs[i] > xb) xb = xs[i];
                    if (xs[j] < xa) xa = xs[j];
                    if (xs[j] > xb) xb = xs[j];
                }
                continue;
            }
            if ((y >= ya && y <= yb) || (y >= yb && y <= ya)) {
                int x = xs[i] + (y - ya) * (xs[j] - xs[i]) / (yb - ya);
                if (x < xa) xa = x;
                if (x > xb) xb = x;
            }
        }
        if (xb >= xa)
            fx_hline(C, xa, xb + 1, y, c);
    }
}

static void fx_disc(const struct fxclip *C, int cx, int cy, int r, int c, int ymax)
{
    int y;
    for (y = -r; y <= r; y++) {
        int w = 0;
        while ((w + 1) * (w + 1) + y * y <= r * r) w++;
        if (cy + y < ymax)
            fx_hline(C, cx - w, cx + w + 1, cy + y, c);
    }
}

/* triangulo con textura (mapeo afin). u,v en texeles. 255 en la textura = no pinta. */
static void fx_tri_tex(const struct fxclip *C, const int *x, const int *y, const int *u, const int *v, const u8 *tex, int tw, int th)
{
    int minx = x[0], maxx = x[0], miny = y[0], maxy = y[0], i, px, py, area;
    for (i = 1; i < 3; i++) {
        if (x[i] < minx) minx = x[i];
        if (x[i] > maxx) maxx = x[i];
        if (y[i] < miny) miny = y[i];
        if (y[i] > maxy) maxy = y[i];
    }
    if (minx < C->x0) minx = C->x0;
    if (miny < C->y0) miny = C->y0;
    if (maxx > C->x1 - 1) maxx = C->x1 - 1;
    if (maxy > C->y1 - 1) maxy = C->y1 - 1;
    if (minx > maxx || miny > maxy) return;
    area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    if (area == 0) return;
    for (py = miny; py <= maxy; py++) {
        u8 *d = desk + py * SW;
        /* funciones de borde en la columna minx; avanzan de a uno por x */
        int w0 = (x[2] - x[1]) * (py - y[1]) - (y[2] - y[1]) * (minx - x[1]);
        int w1 = (x[0] - x[2]) * (py - y[2]) - (y[0] - y[2]) * (minx - x[2]);
        int w2 = (x[1] - x[0]) * (py - y[0]) - (y[1] - y[0]) * (minx - x[0]);
        int d0 = -(y[2] - y[1]), d1 = -(y[0] - y[2]), d2 = -(y[1] - y[0]);
        /* u y v en punto fijo (1/4096): se dividen una vez por fila y luego solo se suman */
        long long U = ((long long)(w0 * u[0] + w1 * u[1] + w2 * u[2]) << 12) / area;
        long long V = ((long long)(w0 * v[0] + w1 * v[1] + w2 * v[2]) << 12) / area;
        int dU = (int)(((long long)(d0 * u[0] + d1 * u[1] + d2 * u[2]) << 12) / area);
        int dV = (int)(((long long)(d0 * v[0] + d1 * v[1] + d2 * v[2]) << 12) / area);
        int uu = (int)U, vv = (int)V;
        for (px = minx; px <= maxx; px++, w0 += d0, w1 += d1, w2 += d2, uu += dU, vv += dV) {
            if (area > 0 ? (w0 < 0 || w1 < 0 || w2 < 0) : (w0 > 0 || w1 > 0 || w2 > 0))
                continue;
            {
                int tu = uu >> 12, tv = vv >> 12;
                u8 c;
                if (tu < 0) tu = 0;
                if (tu >= tw) tu = tw - 1;
                if (tv < 0) tv = 0;
                if (tv >= th) tv = th - 1;
                c = tex[tv * tw + tu];
                if (c != 255) d[px] = c;
            }
        }
    }
}

/* ---- motor 3D: vertices, caras de 4 lados (color con luz, o textura) ---- */
#define FX_MAXV 48
#define FX_MAXF 40
struct fx_face {
    u8 v[4];
    short mat;                          /* >= 0: material (3 tonos); -1: textura */
    const u8 *tex; short tw, th;
};
struct fx_obj {
    int nv, nf;
    int vx[FX_MAXV], vy[FX_MAXV], vz[FX_MAXV];
    struct fx_face f[FX_MAXF];
};
/* tonos de cada material: oscuro, medio, claro */
static const u8 fx_mat[][3] = {
    { SP_BEIGE3, SP_BEIGE2, SP_BEIGE1 },        /* 0: caja */
    { SP_KEY, SP_SLATE, SP_KEY },               /* 1: oscuro */
    { 6, 14, 3 },                               /* 2: azul */
};
static int fx_sx[FX_MAXV], fx_sy[FX_MAXV], fx_vz[FX_MAXV], fx_wx[FX_MAXV], fx_wy[FX_MAXV];
static int fx_proj_cx, fx_proj_cy, fx_proj_f;

/* gira (yaw alrededor de Y, luego pitch alrededor de X), aleja D y proyecta con focal F hacia (cx, cy) */
static void fx_project(const struct fx_obj *o, int yaw, int pitch, int D, int F, int cx, int cy)
{
    int cy_ = fxcos(yaw), sy_ = fxsin(yaw), cp = fxcos(pitch), sp = fxsin(pitch), i;
    fx_proj_cx = cx; fx_proj_cy = cy; fx_proj_f = F;
    for (i = 0; i < o->nv; i++) {
        int x = (o->vx[i] * cy_ - o->vz[i] * sy_) >> 14;
        int z = (o->vx[i] * sy_ + o->vz[i] * cy_) >> 14;
        int y = (o->vy[i] * cp - z * sp) >> 14;
        z = ((o->vy[i] * sp + z * cp) >> 14) + D;
        if (z < 50) z = 50;
        fx_wx[i] = x; fx_wy[i] = y; fx_vz[i] = z;
        fx_sx[i] = cx + x * F / z;
        fx_sy[i] = cy - y * F / z;
    }
}

static void fx_render(const struct fxclip *C, const struct fx_obj *o, int edges)
{
    int order[FX_MAXF], depth[FX_MAXF], n = 0, i, j;
    for (i = 0; i < o->nf; i++) {
        const struct fx_face *f = &o->f[i];
        int a = (fx_sx[f->v[1]] - fx_sx[f->v[0]]) * (fx_sy[f->v[2]] - fx_sy[f->v[0]]) -
                (fx_sx[f->v[2]] - fx_sx[f->v[0]]) * (fx_sy[f->v[1]] - fx_sy[f->v[0]]);
        if (a <= 0)
            continue;                                   /* de espaldas */
        order[n] = i;
        depth[n] = fx_vz[f->v[0]] + fx_vz[f->v[1]] + fx_vz[f->v[2]] + fx_vz[f->v[3]];
        n++;
    }
    for (i = 1; i < n; i++)                             /* del mas lejano al mas cercano */
        for (j = i; j > 0 && depth[j] > depth[j - 1]; j--) {
            int t = depth[j]; depth[j] = depth[j - 1]; depth[j - 1] = t;
            t = order[j]; order[j] = order[j - 1]; order[j - 1] = t;
        }
    for (i = 0; i < n; i++) {
        const struct fx_face *f = &o->f[order[i]];
        int xs[4], ys[4], k;
        for (k = 0; k < 4; k++) { xs[k] = fx_sx[f->v[k]]; ys[k] = fx_sy[f->v[k]]; }
        if (f->mat >= 0) {
            /* luz: la normal en espacio de vista (producto cruz), comparada con una luz arriba a la izquierda */
            int ax = fx_wx[f->v[1]] - fx_wx[f->v[0]], ay = fx_wy[f->v[1]] - fx_wy[f->v[0]], az = fx_vz[f->v[1]] - fx_vz[f->v[0]];
            int bx = fx_wx[f->v[2]] - fx_wx[f->v[0]], by = fx_wy[f->v[2]] - fx_wy[f->v[0]], bz = fx_vz[f->v[2]] - fx_vz[f->v[0]];
            long long nx = (long long)ay * bz - (long long)az * by, ny = (long long)az * bx - (long long)ax * bz,
                      nz = (long long)ax * by - (long long)ay * bx;
            long long dot = -nx * 4 + ny * 6 - nz * 5;   /* luz (-4, 6, -5): arriba, izquierda, hacia la camara */
            long long len = (nx < 0 ? -nx : nx) + (ny < 0 ? -ny : ny) + (nz < 0 ? -nz : nz);
            int t = dot < -len ? 0 : (dot > len * 2 ? 2 : 1);
            fx_poly(C, 4, xs, ys, fx_mat[f->mat][t]);
        } else {
            /* textura: la cara se parte en 4x4 trocitos (interpolados en 3D y proyectados uno por uno), asi casi no
             * se nota que el mapeo de cada triangulo es afin */
            int a, b, k2, gx_[5][5], gy_[5][5];
            int ox = fx_proj_cx, oy = fx_proj_cy, Fp = fx_proj_f;
            for (b = 0; b <= 4; b++)
                for (a = 0; a <= 4; a++) {
                    /* bilineal entre las 4 esquinas en espacio de vista */
                    int w00 = (4 - a) * (4 - b), w10 = a * (4 - b), w11 = a * b, w01 = (4 - a) * b;
                    int X = (fx_wx[f->v[0]] * w00 + fx_wx[f->v[1]] * w10 + fx_wx[f->v[2]] * w11 + fx_wx[f->v[3]] * w01) / 16;
                    int Y = (fx_wy[f->v[0]] * w00 + fx_wy[f->v[1]] * w10 + fx_wy[f->v[2]] * w11 + fx_wy[f->v[3]] * w01) / 16;
                    int Z = (fx_vz[f->v[0]] * w00 + fx_vz[f->v[1]] * w10 + fx_vz[f->v[2]] * w11 + fx_vz[f->v[3]] * w01) / 16;
                    if (Z < 50) Z = 50;
                    gx_[b][a] = ox + X * Fp / Z;
                    gy_[b][a] = oy - Y * Fp / Z;
                }
            for (b = 0; b < 4; b++)
                for (a = 0; a < 4; a++) {
                    int qx[4] = { gx_[b][a], gx_[b][a + 1], gx_[b + 1][a + 1], gx_[b + 1][a] };
                    int qy[4] = { gy_[b][a], gy_[b][a + 1], gy_[b + 1][a + 1], gy_[b + 1][a] };
                    int u0 = a * (f->tw - 1) / 4, u1 = (a + 1) * (f->tw - 1) / 4;
                    int v0 = b * (f->th - 1) / 4, v1 = (b + 1) * (f->th - 1) / 4;
                    int qu[4] = { u0, u1, u1, u0 }, qv[4] = { v0, v0, v1, v1 };
                    static const int tri[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
                    int t, tx[3], ty[3], tu[3], tv[3];
                    for (t = 0; t < 2; t++) {
                        for (k2 = 0; k2 < 3; k2++) {
                            tx[k2] = qx[tri[t][k2]]; ty[k2] = qy[tri[t][k2]];
                            tu[k2] = qu[tri[t][k2]]; tv[k2] = qv[tri[t][k2]];
                        }
                        fx_tri_tex(C, tx, ty, tu, tv, f->tex, f->tw, f->th);
                    }
                }
        }
        if (edges)
            for (k = 0; k < 4; k++)
                fx_line(C, xs[k], ys[k], xs[(k + 1) & 3], ys[(k + 1) & 3], edges, 2);
    }
}

/* una caja: 8 vertices y 6 caras (en orden: cada cara se ve de frente en sentido horario) */
static void fx_box(struct fx_obj *o, int x0, int y0, int z0, int x1, int y1, int z1, int ytop_front, int mat)
{
    int b = o->nv, i;
    /* 0..3 abajo, 4..7 arriba; z0 = frente (hacia la camara), z1 = atras. ytop_front: alto del frente arriba (cuna) */
    int xs[8] = { x0, x1, x1, x0, x0, x1, x1, x0 };
    int ys[8] = { y0, y0, y0, y0, ytop_front, ytop_front, y1, y1 };
    int zs[8] = { z0, z0, z1, z1, z0, z0, z1, z1 };
    static const u8 fc[6][4] = {
        { 4, 5, 1, 0 },     /* frente */
        { 6, 7, 3, 2 },     /* atras */
        { 7, 6, 5, 4 },     /* arriba */
        { 0, 1, 2, 3 },     /* abajo */
        { 7, 4, 0, 3 },     /* izquierda */
        { 5, 6, 2, 1 },     /* derecha */
    };
    for (i = 0; i < 8; i++) { o->vx[b + i] = xs[i]; o->vy[b + i] = ys[i]; o->vz[b + i] = zs[i]; }
    o->nv += 8;
    for (i = 0; i < 6; i++) {
        struct fx_face *f = &o->f[o->nf++];
        int k;
        for (k = 0; k < 4; k++) f->v[k] = (u8)(b + fc[i][k]);
        f->mat = (short)mat; f->tex = 0;
    }
}

static void fx_face_tex(struct fx_obj *o, int face, const u8 *tex, int tw, int th)
{
    o->f[face].mat = -1; o->f[face].tex = tex; o->f[face].tw = (short)tw; o->f[face].th = (short)th;
}

/* ---- texto en una textura (letra 8x16 del sistema) ---- */
static void tex_text(u8 *t, int tw, int th, int x, int y, const char *s, int fg)
{
    for (; *s; s++, x += 8) {
        const u8 *g = FONT + ((u8)*s) * 16;
        int i, j;
        for (i = 0; i < 16; i++)
            for (j = 0; j < 8; j++)
                if ((g[i] & (0x80 >> j)) && x + j >= 0 && x + j < tw && y + i >= 0 && y + i < th)
                    t[(y + i) * tw + x + j] = (u8)fg;
    }
}

static void tex_rect(u8 *t, int tw, int th, int x, int y, int w, int h, int c)
{
    int i, j;
    for (j = y; j < y + h; j++)
        for (i = x; i < x + w; i++)
            if (i >= 0 && i < tw && j >= 0 && j < th)
                t[j * tw + i] = (u8)c;
}

static void tex_blit(u8 *t, int tw, int th, int x, int y, const u8 *s, int sw, int sh, int scale)
{
    int i, j;
    for (j = 0; j < sh * scale; j++)
        for (i = 0; i < sw * scale; i++) {
            u8 c = s[(j / scale) * sw + i / scale];
            if (c != 255 && x + i >= 0 && x + i < tw && y + j >= 0 && y + j < th)
                t[(y + j) * tw + x + i] = c;
        }
}

/* ======================= fondo 7: B 3D ======================= */
static struct fx_obj bcube;
static void bcube_init(void)
{
    int i;
    bcube.nv = bcube.nf = 0;
    fx_box(&bcube, -560, -560, -560, 560, 560, 560, 560, 0);
    for (i = 0; i < 6; i++)
        fx_face_tex(&bcube, i, art_logo, ART_LOGO_W, ART_LOGO_H);
}

/* estrellas sin estado: cada una sale de un numero (su "semilla") y del tiempo, asi cada franja las dibuja sola */
#define FX_NSTAR 140
static unsigned fx_hash(unsigned v) { v ^= v >> 16; v *= 0x7feb352du; v ^= v >> 15; v *= 0x846ca68bu; v ^= v >> 16; return v; }
static void fx_stars(const struct fxclip *C, int t)
{
    int i, a, b;
    for (i = 0; i < FX_NSTAR; i++) {
        unsigned h = fx_hash((unsigned)i * 2654435761u + 1);
        int x = (int)(h & 1023) - 512, y = (int)((h >> 10) & 1023) - 512;
        int z = 1000 - (int)(((h >> 20) + (unsigned)t * 4) % 980u);   /* se acercan */
        int sx = SW / 2 + x * 160 / z, sy = SH / 2 + y * 160 / z;
        int sz = z < 250 ? 4 : (z < 600 ? 3 : 2), c = z < 250 ? C_WHITE : (z < 600 ? C_LGREY : C_GREY);
        if (sy + sz <= C->y0 || sy >= C->y1)
            continue;
        for (b = 0; b < sz; b++)
            for (a = 0; a < sz; a++)
                fx_px(C, sx + a, sy + b, c);
    }
}

static void fx_bcube_prep(int t, int tilt)
{
    fx_project(&bcube, t * 6, -380 + tilt, 3600, SH * 11 / 10, SW / 2, SH / 2 - 10);
}

static void fx_bcube_draw(const struct fxclip *C, int t, int tilt)
{
    int y;
    (void)tilt;
    for (y = C->y0; y < C->y1; y++)
        fx_hline(C, C->x0, C->x1, y, C_BLACK);
    fx_stars(C, t);
    fx_render(C, &bcube, C_WHITE);
}

/* ======================= fondo 8: MAR ======================= */
static int sea_hy(void) { return SH * 56 / 100; }

static void fx_sea_draw(const struct fxclip *C, int t)
{
    int hy = sea_hy(), y, x, sunx = SW * 66 / 100, suny = hy - SH * 7 / 100, sunr = SH * 8 / 100;
    /* cielo: de azul noche arriba a naranja en el horizonte */
    for (y = C->y0; y < C->y1 && y < hy; y++) {
        int k = y * 256 / hy;                           /* 0 arriba, 256 en el horizonte */
        int r = 20 + (k * k >> 8) * 235 / 256, g = 24 + (k * k >> 8) * 130 / 256, b = 80 + k * 10 / 256;
        if (k > 200) { b -= (k - 200); }
        fx_hline_rgb(C, C->x0, C->x1, y, r, g, b);
    }
    /* sol (medio escondido en el horizonte) y nubes */
    fx_disc(C, sunx, suny, sunr + 6, crgb(255, 170, 90), hy);
    fx_disc(C, sunx, suny, sunr, crgb(255, 230, 130), hy);
    {
        static const int cl[4][4] = { { 15, 20, 160, 10 }, { 55, 12, 240, 8 }, { 80, 30, 120, 7 }, { 35, 40, 200, 9 } };
        int i;
        for (i = 0; i < 4; i++) {
            int cxx = (cl[i][0] * SW / 100 + t / (2 + i)) % (SW + 400) - 200, cyy = cl[i][1] * hy / 100;
            int w = cl[i][2] * SW / 1024, h = cl[i][3] * SH / 768, j;
            for (j = -h; j <= h; j++) {
                int ww = w - (j * j * w) / (h * h + 1);
                fx_hline_rgb(C, cxx - ww, cxx + ww, cyy + j, 150 + cyy * 60 / hy, 90 + cyy * 40 / hy, 140 - cyy * 20 / hy);
            }
        }
    }
    /* agua: cada fila mas cerca tiene olas mas grandes; brillos del sol en una franja */
    for (y = hy > C->y0 ? hy : C->y0; y < C->y1; y++) {
        int k = y - hy;                                 /* 0 en el horizonte */
        int depth = k * 256 / (SH - hy + 1);
        int br = 90 - depth * 70 / 256, bg = 70 - depth * 30 / 256, bb = 140 - depth * 60 / 256;
        int fr = 2048 / (k + 6) + 2, sp = t * (3 + (k & 1)), half = sunr * 2 / 3 + k / 3;
        u8 base[4], hi[4], sun[4];
        u8 *d = desk + y * SW;
        int i;
        for (i = 0; i < 4; i++) {
            base[i] = (u8)crgb_d(br, bg, bb, i, y);
            hi[i] = (u8)crgb_d(br + 60, bg + 60, bb + 70, i, y);
            sun[i] = (u8)crgb_d(255, 200 - depth / 3, 120 - depth / 3, i, y);
        }
        int i1 = (64 << 8) / fr, i2 = (23 << 8) / fr;  /* fase en 1/256: sin dividir en cada pixel */
        int a1 = C->x0 * i1 + ((sp + k * 37) << 8), a2 = C->x0 * i2 + ((k * 11 - sp * 2) << 8);
        for (x = C->x0; x < C->x1; x++, a1 += i1, a2 += i2) {
            int w = isin((a1 >> 8) & 255) + isin((a2 >> 8) & 255) / 2;
            int ins = x > sunx - half && x < sunx + half;
            if (ins && w > 40 - (half - (x > sunx ? x - sunx : sunx - x)) * 60 / (half + 1))
                d[x] = sun[x & 3];
            else if (w > 150)
                d[x] = hi[x & 3];
            else
                d[x] = base[x & 3];
        }
    }
    /* el barquito: sube y baja con las olas y se ladea un poco */
    {
        int L = SH * 9 / 100, bx = SW * 36 / 100 + isin(t / 3 & 255) * SW / 2400;
        int by = hy + SH * 22 / 100 + isin(t * 2 & 255) * SH / 3000;
        int ang = isin((t * 3 + 64) & 255) * 70 / 127;  /* +-70 de 4096: unos 6 grados */
        int ca = fxcos(ang), sa = fxsin(ang);
        static const int hull[4][2] = { { -100, -20 }, { 115, -32 }, { 75, 22 }, { -78, 22 } };
        static const int sail[3][2] = { { 6, -40 }, { 6, -210 }, { 92, -48 } };
        static const int sail2[3][2] = { { -6, -50 }, { -6, -180 }, { -72, -52 } };
        static const int flag[4][2] = { { 6, -232 }, { 40, -226 }, { 40, -212 }, { 6, -212 } };
        int xs[4], ys[4], i;
#define BOATPT(p) do { int px_ = (p)[0] * L / 100, py_ = (p)[1] * L / 100; \
        xs[i] = bx + ((px_ * ca - py_ * sa) >> 14); ys[i] = by + ((px_ * sa + py_ * ca) >> 14); } while (0)
        /* reflejo oscuro */
        for (i = 0; i < 6; i++)
            fx_hline(C, bx - L + i * 3 + isin((t * 5 + i * 40) & 255) / 40, bx + L - i * 4, by + L / 4 + i * 3, crgb(20, 30, 70));
        for (i = 0; i < 4; i++) BOATPT(hull[i]);
        fx_poly(C, 4, xs, ys, crgb(110, 50, 30));
        fx_line(C, xs[0], ys[0], xs[1], ys[1], crgb(240, 200, 120), 2);
        for (i = 0; i < 3; i++) BOATPT(sail[i]);
        fx_poly(C, 3, xs, ys, crgb(250, 245, 230));
        for (i = 0; i < 3; i++) BOATPT(sail2[i]);
        fx_poly(C, 3, xs, ys, crgb(220, 210, 200));
        for (i = 0; i < 4; i++) BOATPT(flag[i]);
        fx_poly(C, 4, xs, ys, SP_B);
        { int m0[2] = { 0, -30 }, m1[2] = { 0, -235 };
          i = 0; BOATPT(m0); i = 1; BOATPT(m1);
          fx_line(C, xs[0], ys[0], xs[1], ys[1], crgb(60, 30, 20), 2); }
#undef BOATPT
    }
    /* dos gaviotas */
    {
        int i;
        for (i = 0; i < 2; i++) {
            int gx_ = (t * (2 + i) + i * 500) % (SW + 100) - 50, gy_ = hy / 3 + i * 40 + isin((t * 4 + i * 90) & 255) / 12;
            int wing = isin((t * 20 + i * 60) & 255) / 30;
            fx_line(C, gx_ - 10, gy_ - 4 + wing, gx_, gy_, crgb(30, 20, 40), 2);
            fx_line(C, gx_, gy_, gx_ + 10, gy_ - 4 + wing, crgb(30, 20, 40), 2);
        }
    }
}

/* ======================= fondo 9: COMPUTADORA ======================= */
#define SCR_TW 320
#define SCR_TH 240
#define SCR_BZ 16                       /* marco de la pantalla */
#define KB_TW  192
#define KB_TH  64
static u8 scr_tex[SCR_TW * SCR_TH];
static u8 kb_tex[KB_TW * KB_TH];
static struct fx_obj comp;
static int comp_kbface, comp_scrface;

static void kb_tex_draw(int led)
{
    int r, c;
    tex_rect(kb_tex, KB_TW, KB_TH, 0, 0, KB_TW, KB_TH, SP_BEIGE1);
    for (r = 0; r < 5; r++) {
        int n = r == 4 ? 1 : 16, kw = r == 4 ? 88 : 9;
        for (c = 0; c < n; c++) {
            int x = (r == 4 ? 46 : 8 + r * 3 + c * 10), y = 8 + r * 10;
            tex_rect(kb_tex, KB_TW, KB_TH, x, y, kw, 8, SP_KEY);
            tex_rect(kb_tex, KB_TW, KB_TH, x, y, kw, 1, SP_SLATE);
        }
    }
    for (r = 0; r < 4; r++)                              /* teclas de funcion, a la derecha */
        tex_rect(kb_tex, KB_TW, KB_TH, 176, 8 + r * 12, 12, 9, SP_BEIGE3);
    tex_rect(kb_tex, KB_TW, KB_TH, 176, 2, 8, 3, led ? C_LRED : SP_BEIGE3);
    tex_rect(kb_tex, KB_TW, KB_TH, 0, 0, KB_TW, 2, SP_BEIGE2);
}

static void comp_init(void)
{
    comp.nv = comp.nf = 0;
    /* teclado tipo "panera": frente bajo, atras alto */
    fx_box(&comp, -760, -520, -900, 760, -330, -360, -420, 0);
    comp_kbface = 2;                                    /* la de arriba: teclado */
    fx_face_tex(&comp, comp_kbface, kb_tex, KB_TW, KB_TH);
    /* monitor */
    fx_box(&comp, -560, -520, -160, 560, 330, 560, 330, 0);
    comp_scrface = 6;                                   /* frente del monitor */
    fx_face_tex(&comp, comp_scrface, scr_tex, SCR_TW, SCR_TH);
    kb_tex_draw(0);
}

/* lo que pasa en la pantalla (ciclo de 32 s): apagada, se prende, arranca, teclea, escritorio, la B, Tux, se apaga */
static void scr_clear(int border, int bg)
{
    tex_rect(scr_tex, SCR_TW, SCR_TH, 0, 0, SCR_TW, SCR_TH, SP_BEIGE2);
    tex_rect(scr_tex, SCR_TW, SCR_TH, 4, 4, SCR_TW - 8, SCR_TH - 8, SP_SLATE);
    tex_rect(scr_tex, SCR_TW, SCR_TH, SCR_BZ - 6, SCR_BZ - 6, SCR_TW - 2 * SCR_BZ + 12, SCR_TH - 2 * SCR_BZ + 12, border);
    tex_rect(scr_tex, SCR_TW, SCR_TH, SCR_BZ + 8, SCR_BZ + 8, SCR_TW - 2 * SCR_BZ - 16, SCR_TH - 2 * SCR_BZ - 16, bg);
}

#define SX0 (SCR_BZ + 12)
#define SY0 (SCR_BZ + 10)
static void scr_line(int row, const char *s, int n)
{
    char b[40];
    int i;
    for (i = 0; s[i] && i < n && i < 33; i++) b[i] = s[i];
    b[i] = 0;
    tex_text(scr_tex, SCR_TW, SCR_TH, SX0, SY0 + row * 16, b, C_LBLUE);
}

static void comp_screen(unsigned ms)
{
    static const char cmd[] = "LOAD \"ESCRITORIO\",8,1";
    unsigned s = ms % 32000;
    int led = s >= 1200 && s < 31000;
    static int last_led = -1;
    if (led != last_led) { kb_tex_draw(led); last_led = led; }
    if (s < 1200) {
        scr_clear(SP_SLATE, SP_SLATE);
    } else if (s < 1500) {                              /* destello al prender */
        scr_clear(C_WHITE, C_WHITE);
    } else if (s < 13000) {
        unsigned k = s - 1500;
        int n;
        scr_clear(C_LBLUE, C_BLUE);
        scr_line(0, " **** BASIC-OS 64 V0654 ****", 40);
        scr_line(1, " 64K RAM   BASIC LISTO", 40);
        scr_line(3, "READY.", 40);
        n = k < 2200 ? 0 : (int)(k - 2200) / 120;
        scr_line(4, cmd, n);
        if (k >= 2200 && k < 8000 && ((k / 300) & 1))                       /* cursor */
            tex_rect(scr_tex, SCR_TW, SCR_TH, SX0 + 8 * (n < 21 ? n : 21), SY0 + 4 * 16, 8, 16, C_LBLUE);
        if (k > 5200) scr_line(6, "BUSCANDO ESCRITORIO", 40);
        if (k > 6400) scr_line(7, "CARGANDO", 40);
        if (k > 8800) scr_line(8, "READY.", 40);
        if (k > 9400) scr_line(9, "RUN", (int)(k - 9400) / 150);
    } else if (s < 20000) {                             /* el escritorio, en chiquito */
        int i, x0 = SX0, y0 = SY0;
        scr_clear(C_LBLUE, CUBE0 + 1 * 30 + 1 * 5 + 3);
        tex_rect(scr_tex, SCR_TW, SCR_TH, SCR_BZ + 8, SCR_TH - SCR_BZ - 8 - 14, SCR_TW - 2 * SCR_BZ - 16, 14, C_T_CARA);
        tex_blit(scr_tex, SCR_TW, SCR_TH, SCR_BZ + 10, SCR_TH - SCR_BZ - 8 - 13, art_bstart, ART_BSTART_W, ART_BSTART_H, 1);
        for (i = 0; i < NITEMS && i < 8; i++) {
            const struct icon *ic = &icons[i];
            int x = x0 + (i % 4) * 64, y = y0 + (i / 4) * 64, a, b;
            if ((int)(s - 13000) < i * 400)
                break;                                  /* van apareciendo de uno en uno */
            if (!ic->ok) continue;
            for (b = 0; b < ic->h; b++)
                for (a = 0; a < ic->w; a++) {
                    u8 v = ic->px[b * ICB_MAX + a];
                    if (v != C_NONE)
                        tex_rect(scr_tex, SCR_TW, SCR_TH, x + a * 2, y + b * 2, 2, 2, v);
                }
        }
        if (s > 17000) {                                /* el puntero va a un icono */
            int px = SX0 + 20 + (int)(s - 17000) * 90 / 3000, py = SY0 + 80 - (int)(s - 17000) * 40 / 3000;
            tex_text(scr_tex, SCR_TW, SCR_TH, px, py, "\x18", C_WHITE);
        }
    } else if (s < 25000) {                             /* la B */
        unsigned k = s - 20000;
        int sc = k < 600 ? 1 : 2;
        scr_clear(C_LBLUE, SP_DARK);
        tex_blit(scr_tex, SCR_TW, SCR_TH, SCR_TW / 2 - ART_LOGO_W * sc / 2, SCR_TH / 2 - ART_LOGO_H * sc / 2 - 6, art_logo, ART_LOGO_W, ART_LOGO_H, sc);
        if (k > 1200) tex_text(scr_tex, SCR_TW, SCR_TH, SCR_TW / 2 - 4 * 8, SCR_TH - SCR_BZ - 36, "BASIC-OS", SP_EDGE);
    } else if (s < 30000) {                             /* Tux llega caminando */
        unsigned k = s - 25000;
        int x = k < 1500 ? -60 + (int)k * (SCR_TW / 2 - ART_TUX_BIG_W / 2 + 60) / 1500 : SCR_TW / 2 - ART_TUX_BIG_W / 2;
        int hop = k < 1500 ? ((k / 120) & 1) * 3 : 0;
        scr_clear(C_LBLUE, C_BLUE);
        tex_blit(scr_tex, SCR_TW, SCR_TH, x, SCR_TH / 2 - ART_TUX_BIG_H / 2 - 14 - hop, art_tux_big, ART_TUX_BIG_W, ART_TUX_BIG_H, 1);
        if (k > 1800) scr_line(10, "   HOLA DE PARTE DE TUX!", 40);
        if (k > 2800) scr_line(11, "READY.", 40);
    } else if (s < 31000) {                             /* se apaga: la imagen se encoge a una raya */
        unsigned k = s - 30000;
        int h = (int)(SCR_TH - 2 * SCR_BZ) * (1000 - (int)k) / 1000 / 2;
        scr_clear(SP_SLATE, SP_SLATE);
        tex_rect(scr_tex, SCR_TW, SCR_TH, SCR_BZ + 8, SCR_TH / 2 - h / 4, SCR_TW - 2 * SCR_BZ - 16, h / 2 + 1, C_WHITE);
    } else {
        scr_clear(SP_SLATE, SP_SLATE);
        tex_rect(scr_tex, SCR_TW, SCR_TH, SCR_TW / 2 - 2, SCR_TH / 2 - 2, 4, 4, C_GREY);
    }
}

static void fx_comp_draw(const struct fxclip *C, int t, unsigned ms)
{
    int hy = SH * 62 / 100, y, i;
    /* cuarto: degradado morado y un piso de cuadricula que avanza (estilo de los 80) */
    for (y = C->y0; y < C->y1 && y < hy; y++) {
        int k = y * 256 / hy;
        fx_hline_rgb(C, C->x0, C->x1, y, 14 + k * 50 / 256, 8 + k * 14 / 256, 36 + k * 70 / 256);
    }
    for (y = hy > C->y0 ? hy : C->y0; y < C->y1; y++)
        fx_hline_rgb(C, C->x0, C->x1, y, 22, 10, 40);
    fx_hline(C, 0, SW, hy, crgb(255, 80, 200));
    for (i = 0; i < 14; i++) {                          /* lineas horizontales: se acercan */
        int p = ((i * 256 + (t * 8) % 256) * 1);       /* 0 .. 14*256 */
        int yy = hy + (SH - hy) * p / (14 * 256);
        yy = hy + (yy - hy) * (yy - hy) / (SH - hy + 1);
        if (yy > hy) fx_hline(C, 0, SW, yy, crgb(200, 60, 180));
    }
    for (i = -12; i <= 12; i++)                         /* lineas que se van al horizonte */
        fx_line(C, SW / 2 + i * 24, hy, SW / 2 + i * SW / 8, SH - 1, crgb(160, 50, 160), 1);
    (void)ms;
    fx_render(C, &comp, 0);
}

static void fx_comp_prep(int t, unsigned ms)
{
    int yaw = fxsin(t * 5) * 512 >> 14;                  /* +-45 grados, ida y vuelta */
    comp_screen(ms);
    fx_project(&comp, yaw, -420, 3300, SH * 12 / 10, SW / 2, SH / 2 - SH / 12);
}

/* lo que ocupa en pantalla el objeto ya proyectado */
static void fx_bbox(const struct fx_obj *o, int *x0, int *y0, int *x1, int *y1)
{
    int i;
    *x0 = *y0 = 1 << 30;
    *x1 = *y1 = -(1 << 30);
    for (i = 0; i < o->nv; i++) {
        if (fx_sx[i] < *x0) *x0 = fx_sx[i];
        if (fx_sx[i] > *x1) *x1 = fx_sx[i];
        if (fx_sy[i] < *y0) *y0 = fx_sy[i];
        if (fx_sy[i] > *y1) *y1 = fx_sy[i];
    }
}

/* ======================= 0007: GALAXIA, AURORA y TUNEL ======================= */
static int fx_isqrt(int v)
{
    int r = 0, b = 1 << 30;
    if (v <= 0) return 0;
    while (b > v) b >>= 2;
    while (b) {
        if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1;
        b >>= 2;
    }
    return r;
}
static int fx_atan2(int y, int x)                        /* 0..4095 (una vuelta), aproximado */
{
    int ax = x < 0 ? -x : x, ay = y < 0 ? -y : y, z, a;
    if (!ax && !ay) return 0;
    if (ax >= ay) { z = (ay << 10) / ax; a = (z * 512 + 178 * z / 1024 * (1024 - z)) >> 10; }
    else { z = (ax << 10) / ay; a = 1024 - ((z * 512 + 178 * z / 1024 * (1024 - z)) >> 10); }
    if (x < 0) a = 2048 - a;
    if (y < 0) a = 4096 - a;
    return a & 4095;
}

/* ---- GALAXIA: una espiral que gira (como Andromeda, inclinada), sobre estrellas quietas ---- */
#define GAL_N 3000
static short gal_r[GAL_N], gal_a[GAL_N];                 /* radio (0..1024) y angulo inicial (0..4095) */
static unsigned char gal_c[GAL_N];
static int gal_cx, gal_cy, gal_R;
static void gal_init(void)
{
    int i;
    for (i = 0; i < GAL_N; i++) {
        unsigned h = fx_hash((unsigned)i * 2246822519u + 7), h2 = fx_hash(h);
        int brazo = (int)(h & 1), r;
        if (i < GAL_N / 5) {                             /* el nucleo: amontonado al centro */
            r = (int)((h >> 8) & 255);
            r = r * r / 256 + 4;
            gal_a[i] = (short)((h2 >> 4) & 4095);
            gal_c[i] = 0;
        } else {                                         /* los brazos: espiral logaritmica con ruido */
            r = 60 + (int)((h >> 8) % 964u);
            gal_a[i] = (short)((brazo * 2048 + r * 7 / 2 + (int)((h2 >> 3) % 560u) - 280) & 4095);
            gal_c[i] = (unsigned char)(1 + ((h2 >> 13) % 3u));
        }
        gal_r[i] = (short)r;
    }
}
static void fx_gal_prep(int t)
{
    (void)t;
    gal_cx = SW / 2; gal_cy = SH / 2; gal_R = SW * 46 / 100;
}
static void fx_gal_draw(const struct fxclip *C, int t)
{
    int y, i, x;
    /* el escritorio puede pintar el fondo recien elegido antes de su primer frame(): entonces se prepara aqui
     * (si lo hacen varios nucleos a la vez escriben lo mismo) */
    if (!gal_R) fx_gal_prep(t);
    for (y = C->y0; y < C->y1; y++)
        fx_hline(C, C->x0, C->x1, y, C_BLACK);
    for (i = 0; i < 260; i++) {                          /* estrellas lejanas que parpadean */
        unsigned h = fx_hash((unsigned)i * 747796405u + 3);
        int sx = (int)(h % (unsigned)SW), sy = (int)((h >> 12) % (unsigned)SH), b = 120 + (int)((h >> 24) & 63);
        if (((h >> 7) & 7) == (unsigned)((t / 9) & 7)) b = 255;
        fx_px(C, sx, sy, crgb(b, b, b + 20));
    }
    /* el brillo del centro: un ovalo con degradado morado-blanco */
    {
        int rx = gal_R / 5, ry = rx * 2 / 5, yy;
        for (yy = -ry; yy <= ry; yy++) {
            int yv = gal_cy + yy;
            if (yv < C->y0 || yv >= C->y1) continue;
            for (x = -rx; x <= rx; x++) {
                int d = (x * x * 256 / (rx * rx)) + (yy * yy * 256 / (ry * ry));
                if (d < 256) {
                    int k = 256 - d, v = k * k / 256;
                    if (gal_cx + x >= C->x0 && gal_cx + x < C->x1)
                        desk[yv * SW + gal_cx + x] = (u8)crgb_d(80 + v * 175 / 256, 30 + v * 200 / 256, 140 + v * 115 / 256, gal_cx + x, yv);
                }
            }
        }
    }
    for (i = 0; i < GAL_N; i++) {
        int r = gal_r[i];
        /* el dibujo de la espiral gira entero (si cada estrella fuera a su velocidad, los brazos se enrollarian
         * hasta volverse anillos); el nucleo va un poco mas rapido */
        int a = (gal_a[i] + t * 2 + (r < 200 ? t * 3 : 0)) & 4095;
        int px = gal_cx + (fxcos(a) * r / 16384) * gal_R / 1024;
        int py = gal_cy + (fxsin(a) * r / 16384) * gal_R * 38 / 100 / 1024;
        int c;
        if (py < C->y0 - 1 || py >= C->y1) continue;
        switch (gal_c[i]) {
        case 0:  c = crgb(255, 210, 255); break;
        case 1:  c = crgb(150, 170, 255); break;
        case 2:  c = crgb(200, 210, 255); break;
        default: c = crgb(170, 90, 230); break;
        }
        fx_px(C, px, py, c);
        if (r > 500 && (i & 3) == 0) fx_px(C, px + 1, py, c);
        if (gal_c[i] == 2 && (i & 7) == 0) { fx_px(C, px, py + 1, c); fx_px(C, px + 1, py + 1, c); }
    }
}

/* ---- AURORA: cortinas verdes y moradas que ondulan sobre montanas, con estrellas ---- */
#define AUR_MAXW 2048
static short aur_y[AUR_MAXW / 2], aur_h[AUR_MAXW / 2];  /* por cada 2 columnas: la orilla de abajo y el alto */
static unsigned char aur_i[AUR_MAXW / 2];               /* brillo de esa columna */
static short mon_y[AUR_MAXW / 2];                       /* la cima de las montanas */
static int aur_listo;
static void fx_aur_prep(int t)
{
    int x, n = (SW + 1) / 2;
    if (n > AUR_MAXW / 2) n = AUR_MAXW / 2;
    for (x = 0; x < n; x++) {
        int X = x * 2, w;
        w = fxsin(X * 3 + t * 9) / 3 + fxsin(X * 7 - t * 13) / 5 + fxsin(X + t * 4) / 2;   /* +-16384 aprox */
        aur_listo = 1;
        aur_y[x] = (short)(SH * 42 / 100 + w * (SH / 9) / 16384);
        aur_h[x] = (short)(SH * 26 / 100 + fxsin(X * 5 + t * 7) * (SH / 12) / 16384);
        w = 150 + fxsin(X * 11 + t * 21) * 70 / 16384 + fxsin(X * 2 - t * 5) * 50 / 16384;
        aur_i[x] = (unsigned char)(w < 0 ? 0 : w > 255 ? 255 : w);
        {   /* montanas: dos capas de picos (con hash), fijas */
            int m1 = SH * 80 / 100 - (fxsin(X * 4) + 16384) * (SH / 9) / 32768 - (fxsin(X * 13 + 700) + 16384) * (SH / 30) / 32768;
            mon_y[x] = (short)m1;
        }
    }
}
static void fx_aur_draw(const struct fxclip *C, int t)
{
    int y, x, n = (SW + 1) / 2;
    if (!aur_listo) fx_aur_prep(t);                      /* ver fx_gal_draw */
    if (n > AUR_MAXW / 2) n = AUR_MAXW / 2;
    for (y = C->y0; y < C->y1; y++) {
        u8 *d = desk + y * SW;
        int k = y * 256 / SH;
        int br = 4 + k * 10 / 256, bg = 8 + k * 22 / 256, bb = 30 + k * 40 / 256;   /* cielo de noche */
        for (x = C->x0 & ~1; x < C->x1; x += 2) {
            int c = x / 2 < n ? x / 2 : n - 1, r = br, g = bg, b = bb;
            if (y >= mon_y[c]) {                         /* montana: casi negra, con nieve en la punta */
                int dd = y - mon_y[c];
                if (dd < 3) { r = 70; g = 80; b = 110; }        /* el filo, apenas iluminado por la aurora */
                else { r = 6; g = 8; b = 18; }
            } else {
                int top = aur_y[c] - aur_h[c];
                if (y <= aur_y[c] && y > top) {          /* la cortina: fuerte abajo, se apaga hacia arriba */
                    int f = (y - top) * 256 / (aur_h[c] + 1), I = aur_i[c];
                    int edge = aur_y[c] - y < 8 ? 256 : 160;
                    int rayo = 170 + fxsin(x * 41 + t * 3) * 60 / 16384 + fxsin(x * 97 - t * 5) * 25 / 16384;   /* rayos verticales */
                    int v = f * f / 256 * I / 256 * edge / 256 * rayo / 255;
                    int mor = 256 - f;                   /* arriba se vuelve morada */
                    r += v * mor / 256 * 3 / 4;
                    g += v * (128 + f / 2) / 256;
                    b += v * (40 + mor / 2) / 256;
                }
            }
            {
                int cc = crgb_d(r, g, b, x, y);
                if (x >= C->x0) d[x] = (u8)cc;
                if (x + 1 < C->x1 && x + 1 >= C->x0) d[x + 1] = (u8)crgb_d(r, g, b, x + 1, y);
            }
        }
    }
    {   /* estrellas encima del cielo (no sobre las montanas ni la aurora fuerte) */
        int i;
        for (i = 0; i < 180; i++) {
            unsigned h = fx_hash((unsigned)i * 2654435761u + 99);
            int sx = (int)(h % (unsigned)SW), sy = (int)((h >> 11) % (unsigned)(SH * 70 / 100));
            int c = sx / 2 < n ? sx / 2 : n - 1;
            if (sy >= mon_y[c] || (sy <= aur_y[c] && sy > aur_y[c] - aur_h[c] / 2)) continue;
            fx_px(C, sx, sy, ((h >> 5) & 7) == (unsigned)((t / 7) & 7) ? C_WHITE : C_LGREY);
        }
    }
}

/* ---- TUNEL: el tunel de las demos, con un tablero que corre hacia adentro (bloques de 4x4) ---- */
static void fx_tun_draw(const struct fxclip *C, int t)
{
    int y, x, cx = SW / 2 + fxsin(t * 5) * (SW / 10) / 16384, cy = SH / 2 + fxcos(t * 7) * (SH / 10) / 16384;
    for (y = C->y0 & ~3; y < C->y1; y += 4)
        for (x = C->x0 & ~3; x < C->x1; x += 4) {
            int dx = x + 2 - cx, dy = y + 2 - cy, d2 = dx * dx + dy * dy, r = fx_isqrt(d2) + 1;
            int u = (fx_atan2(dy, dx) * 16 / 4096 + t / 6) & 15, v = (SH * 24 / r + t / 2) & 31;
            int luz = r * 255 / (SH / 2), cr, cg, cb, yy;
            int cuadro = ((u >> 1) ^ (v >> 3)) & 1;
            if (luz > 255) luz = 255;
            if (cuadro) { cr = 120; cg = 70; cb = 230; } else { cr = 30; cg = 40; cb = 120; }
            if ((v & 7) == 0) { cr += 80; cg += 80; cb += 40; }   /* aros */
            cr = cr * luz / 255; cg = cg * luz / 255; cb = cb * luz / 255;
            for (yy = 0; yy < 4; yy++) {
                int Y = y + yy, X;
                if (Y < C->y0 || Y >= C->y1) continue;
                for (X = x; X < x + 4; X++)
                    if (X >= C->x0 && X < C->x1) desk[Y * SW + X] = (u8)crgb_d(cr, cg, cb, X, Y);
            }
        }
}

static void fx_init(void)
{
    bcube_init();
    comp_init();
    gal_init();
}

/* ======================= la interfaz comun =======================
 * La usan GUI.SYS (con este mismo codigo dentro, para 32 bits o si falta el ELF) y FONDOFX.ELF (sys/fondofx.c,
 * compilado con -O2 y SSE2). Por cuadro: frame() una vez (lo que no se puede repartir: proyectar, la pantallita de
 * la computadora), luego band() por franjas en paralelo (K->cpu CPU_RUN) y dirty() dice que rectangulos cambiaron. */
#define FXM_B3D  0
#define FXM_MAR  1
#define FXM_COMP 2
#define FXM_GAL  3                      /* 0007 */
#define FXM_AUR  4
#define FXM_TUN  5
#define FX_PLUG_VER 2                   /* 2 = con GALAXIA, AURORA y TUNEL */
struct fx_plug {
    unsigned ver;
    void (*init)(void);
    void (*frame)(int m, int t, unsigned ms, int tilt);
    void (*band)(int m, int x0, int y0, int x1, int y1);
    int  (*dirty)(int m, int *r);           /* hasta 4 rectangulos x,y,w,h en r; devuelve cuantos */
};

static int fxs_t, fxs_tilt, fxs_bx0, fxs_by0, fxs_bx1, fxs_by1;
static unsigned fxs_ms;

static void fxi_frame(int m, int t, unsigned ms, int tilt)
{
    int px0 = fxs_bx0, py0 = fxs_by0, px1 = fxs_bx1, py1 = fxs_by1;
    fxs_t = t; fxs_ms = ms; fxs_tilt = tilt;
    if (m == FXM_B3D)
        fx_bcube_prep(t, tilt);
    else if (m == FXM_GAL)
        fx_gal_prep(t);
    else if (m == FXM_AUR)
        fx_aur_prep(t);
    else if (m == FXM_COMP) {
        fx_comp_prep(t, ms);
        fx_bbox(&comp, &fxs_bx0, &fxs_by0, &fxs_bx1, &fxs_by1);
        /* lo que se pinta este cuadro tiene que tapar donde estaba la computadora el anterior */
        if (px1 > px0) {
            if (px0 < fxs_bx0) fxs_bx0 = px0;
            if (py0 < fxs_by0) fxs_by0 = py0;
            if (px1 > fxs_bx1) fxs_bx1 = px1;
            if (py1 > fxs_by1) fxs_by1 = py1;
        }
    }
}

static void fxi_band(int m, int x0, int y0, int x1, int y1)
{
    struct fxclip c;
    c.x0 = x0; c.y0 = y0; c.x1 = x1; c.y1 = y1;
    if (m == FXM_B3D) fx_bcube_draw(&c, fxs_t, fxs_tilt);
    else if (m == FXM_MAR) fx_sea_draw(&c, fxs_t);
    else if (m == FXM_COMP) fx_comp_draw(&c, fxs_t, fxs_ms);
    else if (m == FXM_GAL) fx_gal_draw(&c, fxs_t);
    else if (m == FXM_AUR) fx_aur_draw(&c, fxs_t);
    else if (m == FXM_TUN) fx_tun_draw(&c, fxs_t);
}

static int fxi_dirty(int m, int *r)
{
    int n = 0;
#define RECT(a, b, c, d) do { r[n * 4] = (a); r[n * 4 + 1] = (b); r[n * 4 + 2] = (c); r[n * 4 + 3] = (d); n++; } while (0)
    if (m == FXM_MAR) {
        int hy = sea_hy(), i;
        if ((fxs_t / 3) % 8 == 0)
            RECT(0, 0, SW, hy);              /* cielo (nubes y gaviotas) cada 8 cuadros */
        else
            for (i = 0; i < 2; i++) {        /* las gaviotas: donde estaban y donde estan */
                int gx_ = (fxs_t * (2 + i) + i * 500) % (SW + 100) - 50, gy_ = hy / 3 + i * 40;
                RECT(gx_ - 30 - 3 * (2 + i), gy_ - 30, 60 + 3 * (2 + i), 52);
            }
        RECT(0, hy - SH / 16, SW, SH - hy + SH / 16);   /* el agua y el barquito (el mastil asoma sobre el horizonte) */
    } else if (m == FXM_COMP) {
        int hy = SH * 62 / 100;
        RECT(fxs_bx0 - 4, fxs_by0 - 4, fxs_bx1 - fxs_bx0 + 8, fxs_by1 - fxs_by0 + 8);
        RECT(0, hy, SW, SH - hy);            /* el piso que avanza */
    } else if (m == FXM_AUR) {
        RECT(0, 0, SW, SH * 82 / 100);       /* las montanas de abajo no se mueven */
    } else
        RECT(0, 0, SW, SH);                  /* B 3D: las estrellas van por todos lados */
#undef RECT
    return n;
}

static void fxi_init(void) { fx_init(); }

static const struct fx_plug fx_builtin = { FX_PLUG_VER, fxi_init, fxi_frame, fxi_band, fxi_dirty };

/* lo que GUI.SYS le pasa a FONDOFX.ELF (fx_main) */
struct fx_host {
    unsigned ver;
    const struct kapi *K;
    u8 *desk;
    int sw, sh;
    const struct icon *icons;
    int nicons;
};
