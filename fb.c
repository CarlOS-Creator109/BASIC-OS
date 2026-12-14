/* fb.c - capas de framebuffer y compositor (solo se usan con el escritorio)
 *
 * Cada capa es un buffer de indices de color del C64 (0-15; 255 = transparente), del tamano
 * del area logica de la pantalla (la misma que usa PLOT). De abajo hacia arriba:
 *
 *   capa 0  FB0  terminal por defecto (el texto de la consola del kernel)
 *   capa 1  FB1  area de dibujo de los programas encima del kernel (PLOT, LINE, apps)
 *   capa 2       plano del escritorio (ventanas; lo maneja GUI.SYS)
 *   capa 3  FB2  libre: los programas dibujan encima de si mismos y de las ventanas
 *   capa 4  FB3  libre, la mas alta (HUD, efectos)
 *
 * fb_present() mezcla las capas en el framebuffer real (con el factor de escala de la
 * pantalla) y dibuja encima el cursor del raton. Los cambios se avisan con fb_dirty() y se
 * pintan juntos con fb_flush().
 */
#include "kernel.h"
#include "kapi.h"

#define NL 5
#define POOL_BASE 0x1000000u            /* 16 MB: sobre los modulos y el bss del kernel.
                                         * El pool llega hasta FB_POOL_TOP (ver el mapa en kernel.h). */

static u8 *lay[NL];
static u8 on[NL];
static int lw, lh, opened;
static struct vgeom g;
static int dx0, dy0, dx1, dy1;          /* union de lo cambiado; dx1 <= dx0 = nada */
static int cur_x, cur_y, cur_on;
static int hx0, hy0, hx1, hy1;          /* hueco de video (coordenadas logicas): el compositor no pinta ahi; hx1 <= hx0 = no hay */
static u32 pool_ptr, pool_end;
static u32 rowbuf[3200 * 3 + 16];       /* una fila de pantalla en pixeles reales */

#define CUR_W 11
#define CUR_H 16
static const char *const cur_img[CUR_H] = {
    "X..........", "XX.........", "X#X........", "X##X.......",
    "X###X......", "X####X.....", "X#####X....", "X######X...",
    "X#######X..", "X########X.", "X#####XXXXX", "X##X##X....",
    "X#X.X##X...", "XX..X##X...", "X....X##X..", ".....XXXX.."
};

/* Punteros para redimensionar ventanas (mismo recuadro 11x16; cada uno con su "punto caliente" en el centro) */
static const char *const spr_h[CUR_H] = {         /* <-> borde derecho */
    "...........", "...........", "...X...X...", "..XX...XX..",
    ".X#X...X#X.", "X##XXXXX##X", "X#########X", "X##XXXXX##X",
    ".X#X...X#X.", "..XX...XX..", "...X...X...", "...........",
    "...........", "...........", "...........", "..........."
};
static const char *const spr_v[CUR_H] = {         /* ^ v borde de abajo */
    ".....X.....", "....X#X....", "...X###X...", "..X#####X..",
    ".XXXX#XXXX.", "....X#X....", "....X#X....", "....X#X....",
    "....X#X....", "....X#X....", ".XXXX#XXXX.", "..X#####X..",
    "...X###X...", "....X#X....", ".....X.....", "..........."
};
static char diag_buf[CUR_H][CUR_W + 1];           /* esquina: se arma una vez (diagonal con dos puntas en L) */
static const char *diag_rows[CUR_H];
static const char *const *cur_spr = cur_img;
static int cur_hx, cur_hy, cur_shape;             /* punto caliente dentro del recuadro; 0 flecha 1 <-> 2 ^v 3 esquina */
#define ORGX (cur_x - cur_hx)
#define ORGY (cur_y - cur_hy)

static void build_diag(void)
{
    char fill[CUR_H][CUR_W];
    int i, j, a, b;
    for (j = 0; j < CUR_H; j++)
        for (i = 0; i < CUR_W; i++)
            fill[j][i] = 0;
    for (i = 3; i <= 7; i++) fill[i][i] = 1;                       /* cuerpo */
    for (i = 1; i <= 4; i++) { fill[1][i] = 1; fill[i][1] = 1; }   /* punta arriba-izquierda */
    for (i = 6; i <= 9; i++) { fill[9][i] = 1; fill[i][9] = 1; }   /* punta abajo-derecha */
    for (j = 0; j < CUR_H; j++) {
        for (i = 0; i < CUR_W; i++) {
            char c = '.';
            if (fill[j][i]) c = '#';
            else
                for (b = -1; b <= 1; b++)
                    for (a = -1; a <= 1; a++) {
                        int x = i + a, y = j + b;
                        if (x >= 0 && x < CUR_W && y >= 0 && y < CUR_H && fill[y][x]) c = 'X';
                    }
            diag_buf[j][i] = c;
        }
        diag_buf[j][CUR_W] = 0;
        diag_rows[j] = diag_buf[j];
    }
}

static u64 usable_end(void)
{
    const struct bootinfo *bi = BOOTINFO;
    u64 end = 0;
    int i;
    if (bi->e820n) {
        for (i = 0; i < bi->e820n; i++) {
            const struct e820 *e = &E820_TABLE[i];
            if (e->type == 1 && e->base <= POOL_BASE && e->base + e->len > POOL_BASE)
                end = e->base + e->len;
        }
    } else {
        end = ((u64)bi->extkb + 1024) * 1024;
    }
    if (end > 0x40000000ull)
        end = 0x40000000ull;            /* la memoria mapeada con identidad llega a 1 GB */
    if (end > FB_POOL_TOP)
        end = FB_POOL_TOP;              /* de aqui para arriba no es nuestro: ver el mapa en kernel.h */
    return end;
}

/* Vuelve a leer la paleta (el tema cambio). El resto de la geometria no se mueve. */
void fb_repal(void)
{
    struct vgeom n;
    int i;
    vga_geom(&n);
    for (i = 0; i < 256; i++)
        g.pal[i] = n.pal[i];
}

/* Reserva las capas. 0 = bien, <0 = no hay memoria suficiente */
int fb_open(void)
{
    u32 size, i;
    u64 end;

    vga_geom(&g);
    lw = g.w;
    lh = g.h;
    if (lw <= 0 || lh <= 0 || lw > 2048)         /* 2048 = MAXC * 8: hasta 1920 con LETRA 1 (virtio-gpu) */
        return -1;
    size = (u32)(lw * lh);
    end = usable_end();
    if (end < (u64)POOL_BASE + 5ull * size + 3ull * size)
        return -1;                      /* ni las capas ni tres ventanas caben */
    for (i = 0; i < NL; i++) {
        lay[i] = (u8 *)(u64)(POOL_BASE + i * size);
        memset(lay[i], i == 0 ? 6 : 255, size);
        on[i] = (i <= 1);
    }
    pool_ptr = (POOL_BASE + NL * size + 4095u) & ~4095u;
    pool_end = (u32)end;
    dx0 = dy0 = dx1 = dy1 = 0;
    cur_on = 0;
    opened = 1;
    return 0;
}

void fb_close(void)
{
    hx0 = hy0 = hx1 = hy1 = 0;
    opened = 0;
    cur_on = 0;
}

/* Capa n (0-4); los programas obtienen asi su buffer y quedan activos */
u8 *fb_layer(int n)
{
    if (!opened || n < 0 || n >= NL)
        return NULL;
    on[n] = 1;
    return lay[n];
}

/* Memoria libre detras de las capas (superficies de ventanas) */
void *fb_pool(unsigned int *bytes)
{
    if (!opened) {
        *bytes = 0;
        return NULL;
    }
    *bytes = pool_end - pool_ptr;
    return (void *)(u64)pool_ptr;
}

/* Lo que habia debajo del cursor DENTRO del hueco de video: ahi el compositor no repinta, asi que al mover el cursor
 * hay que devolverlo a mano (si no, una app que no repinta cada cuadro, como NetSurf, queda con rastros de flechas) */
static u32 under[CUR_H * 3 * CUR_W * 3];
static int under_ok, ux, uy;

static int in_hole(int x, int y) { return hx1 > hx0 && x >= hx0 && x < hx1 && y >= hy0 && y < hy1; }

static u32 px_get(volatile const u8 *p)
{
    if (g.bpp == 32) return *(volatile const u32 *)p;
    if (g.bpp == 24) return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16;
    return *(volatile const u16 *)p;
}

static void px_set(volatile u8 *p, u32 v)
{
    if (g.bpp == 32)
        *(volatile u32 *)p = v;
    else if (g.bpp == 24) {
        p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16);
    } else
        *(volatile u16 *)p = (u16)v;
}

static void restore_under(void)
{
    int i, j, k, l, sc = g.scale, row = CUR_W * g.scale;
    u32 bytes = g.bpp / 8;
    if (!under_ok)
        return;
    under_ok = 0;
    vgpu_dirty(g.x0 + ux * sc, g.y0 + uy * sc, CUR_W * sc, CUR_H * sc);
    for (j = 0; j < CUR_H; j++)
        for (i = 0; i < CUR_W; i++) {
            int x = ux + i, y = uy + j;
            if (cur_spr[j][i] == '.' || x < 0 || x >= lw || y < 0 || y >= lh || !in_hole(x, y))
                continue;
            for (l = 0; l < sc; l++) {
                volatile u8 *p = g.fb + (u32)(g.y0 + y * sc + l) * g.pitch + (u32)(g.x0 + x * sc) * bytes;
                for (k = 0; k < sc; k++, p += bytes)
                    px_set(p, under[(j * sc + l) * row + i * sc + k]);
            }
        }
}

static void draw_cursor(void)
{
    int i, j, k, l, sc = g.scale, row = CUR_W * g.scale, any = 0;
    int fresh = !under_ok || ux != ORGX || uy != ORGY;
    u32 bytes = g.bpp / 8, mask = g.bpp == 32 ? 0xFFFFFFFFu : g.bpp == 24 ? 0xFFFFFFu : 0xFFFFu;
    vgpu_dirty(g.x0 + ORGX * sc, g.y0 + ORGY * sc, CUR_W * sc, CUR_H * sc);
    for (j = 0; j < CUR_H; j++) {
        int y = ORGY + j;
        if (y < 0 || y >= lh)
            continue;
        for (i = 0; i < CUR_W; i++) {
            int x = ORGX + i, hole;
            char ch = cur_spr[j][i];
            u32 v;
            if (x < 0 || x >= lw)
                continue;
            hole = in_hole(x, y);
            if (ch == '.' && !hole)
                continue;
            v = g.pal[ch == 'X' ? 0 : 1] & mask;
            for (l = 0; l < sc; l++) {
                volatile u8 *p = g.fb + (u32)(g.y0 + y * sc + l) * g.pitch + (u32)(g.x0 + x * sc) * bytes;
                for (k = 0; k < sc; k++, p += bytes) {
                    if (hole) {                 /* guardar lo de abajo (lo que la app pinto desde la ultima vez) */
                        u32 *u = &under[(j * sc + l) * row + i * sc + k], f = px_get(p);
                        if (fresh || ch == '.' || f != v)
                            *u = f;
                        any = 1;
                    }
                    if (ch != '.')
                        px_set(p, v);
                }
            }
        }
    }
    under_ok = any;
    ux = ORGX;
    uy = ORGY;
}

/* una fila de fb_present: mezcla las capas, pasa por la paleta y la escribe. rb = bufer de la fila (uno por franja) */
static void fb_row(int j, int x, int w, const u8 *const *act, int nact, u32 *rb)
{
    int i, k, l, sc = g.scale;
    u32 bytes = g.bpp / 8;
    u32 *o = rb;
    u32 off = (u32)(j * lw + x);
    for (i = 0; i < w; i++, off++) {
        u8 c = 255;
        for (k = nact - 1; k >= 0; k--) {
            c = act[k][off];
            if (c != 255)                       /* 255 = transparente; todo lo demas tapa */
                break;
        }
        {
            u32 v = g.pal[c];
            for (l = 0; l < sc; l++)
                *o++ = v;
        }
    }
    {   /* si la fila cruza el hueco de video, se escriben solo los trozos de los lados */
        int seg0[2], seg1[2] = { 0, 0 }, ns = 1, s;
        seg0[0] = x; seg0[1] = x + w;
        if (hx1 > hx0 && j >= hy0 && j < hy1 && x < hx1 && x + w > hx0) {
            ns = 0;
            if (x < hx0) { seg0[0] = x; seg0[1] = hx0; ns = 1; }
            if (x + w > hx1) { if (ns) { seg1[0] = hx1; seg1[1] = x + w; ns = 2; } else { seg0[0] = hx1; seg0[1] = x + w; ns = 1; } }
        }
        for (s = 0; s < ns; s++) {
            int a = s ? seg1[0] : seg0[0], b = s ? seg1[1] : seg0[1];
            const u32 *src = rb + (a - x) * sc;
            for (l = 0; l < sc; l++) {
                volatile u8 *p = g.fb + (u32)(g.y0 + j * sc + l) * g.pitch + (u32)(g.x0 + a * sc) * bytes;
                int n = (b - a) * sc;
                if (g.bpp == 32) {
                    memcpy((void *)p, src, (size_t)n * 4);
                } else if (g.bpp == 24) {
                    for (k = 0; k < n; k++, p += 3) {
                        p[0] = (u8)src[k];
                        p[1] = (u8)(src[k] >> 8);
                        p[2] = (u8)(src[k] >> 16);
                    }
                } else {
                    for (k = 0; k < n; k++, p += 2)
                        *(volatile u16 *)p = (u16)src[k];
                }
            }
        }
    }
}

#ifdef __x86_64__
/* con varios nucleos (smp.c) las filas se reparten: cada franja con su propio bufer */
#define FB_BANDS 16
u32 *smp_scratch(void);                         /* smp.c: 256 KB del banco de los nucleos (el bss del kernel no da mas) */
struct fb_job { int x, y, w, h, nb, nact; const u8 *act[NL]; };
static void fb_band(void *arg, int i)
{
    const struct fb_job *jb = arg;
    int y0 = jb->y + jb->h * i / jb->nb, y1 = jb->y + jb->h * (i + 1) / jb->nb, j;
    for (j = y0; j < y1; j++)
        fb_row(j, jb->x, jb->w, jb->act, jb->nact, smp_scratch() + i * 4096);
}
#endif

/* Mezcla las capas en el rectangulo (coordenadas logicas) y lo escribe en pantalla */
void fb_present(int x, int y, int w, int h)
{
    const u8 *act[NL];
    int nact = 0, i, j, sc = g.scale;

    if (!opened)
        return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > lw) w = lw - x;
    if (y + h > lh) h = lh - y;
    if (w <= 0 || h <= 0)
        return;
    for (i = 0; i < NL; i++)
        if (on[i])
            act[nact++] = lay[i];
    vgpu_dirty(g.x0 + x * sc, g.y0 + y * sc, w * sc, h * sc);

#ifdef __x86_64__
    if (smp_cpus() > 1 && smp_scratch() && w * h >= 65536 && w * g.scale <= 4096) {
        static struct fb_job jb;                /* de uno a la vez: fb_present corre con el kernel (candado) */
        int nb = smp_cpus() * 2;
        if (nb > FB_BANDS) nb = FB_BANDS;
        jb.x = x; jb.y = y; jb.w = w; jb.h = h; jb.nb = nb; jb.nact = nact;
        for (i = 0; i < nact; i++) jb.act[i] = act[i];
        cpu_api(CPU_RUN, fb_band, &jb, nb);
    } else
#endif
    for (j = y; j < y + h; j++)
        fb_row(j, x, w, act, nact, rowbuf);
    if (cur_on && x < ORGX + CUR_W && x + w > ORGX && y < ORGY + CUR_H && y + h > ORGY)
        draw_cursor();
}

/* hueco de video (K->overlay): una app (MPLAY) pinta ahi directo en el framebuffer a todo color y el compositor no lo toca.
 *   op 0 = poner el hueco r[0..3] = x,y,w,h logicos; devuelve en r los pixeles reales (x,y,w,h) y 1
 *   op 1 = quitarlo (se repinta lo que haya debajo)       op 2 = ya pinte un cuadro: volver a dibujar el cursor encima */
int fb_overlay(int op, int *r)
{
    if (!opened)
        return 0;
    if (op == 0) {
        int x = r[0], y = r[1], w = r[2], h = r[3];
        if (x < 0) { w += x; x = 0; }
        if (y < 0) { h += y; y = 0; }
        if (x + w > lw) w = lw - x;
        if (y + h > lh) h = lh - y;
        if (w <= 0 || h <= 0) {
            fb_overlay(1, 0);
            return 0;
        }
        if (hx1 > hx0 && (hx0 != x || hy0 != y || hx1 != x + w || hy1 != y + h)) {
            int ox = hx0, oy = hy0, ow = hx1 - hx0, oh = hy1 - hy0;
            hx0 = hx1 = 0;
            fb_present(ox, oy, ow, oh);          /* lo que deja de estar tapado */
        }
        if (hx0 != x || hy0 != y || hx1 != x + w || hy1 != y + h)
            under_ok = 0;                        /* lo guardado bajo el cursor era del hueco anterior */
        hx0 = x; hy0 = y; hx1 = x + w; hy1 = y + h;
        r[0] = g.x0 + x * g.scale; r[1] = g.y0 + y * g.scale; r[2] = w * g.scale; r[3] = h * g.scale;
        return 1;
    }
    if (op == 1) {
        under_ok = 0;
        if (hx1 > hx0) {
            int ox = hx0, oy = hy0, ow = hx1 - hx0, oh = hy1 - hy0;
            hx0 = hy0 = hx1 = hy1 = 0;
            fb_present(ox, oy, ow, oh);
        }
        return 0;
    }
    if (op == 2) {
        if (hx1 > hx0)                          /* la app pinto en el hueco */
            vgpu_dirty(g.x0 + hx0 * g.scale, g.y0 + hy0 * g.scale, (hx1 - hx0) * g.scale, (hy1 - hy0) * g.scale);
        if (cur_on && hx1 > hx0 && hx0 < ORGX + CUR_W && hx1 > ORGX && hy0 < ORGY + CUR_H && hy1 > ORGY)
            draw_cursor();
        return 0;
    }
    return 0;
}

void fb_dirty(int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0)
        return;
    if (dx1 <= dx0 || dy1 <= dy0) {
        dx0 = x; dy0 = y; dx1 = x + w; dy1 = y + h;
        return;
    }
    if (x < dx0) dx0 = x;
    if (y < dy0) dy0 = y;
    if (x + w > dx1) dx1 = x + w;
    if (y + h > dy1) dy1 = y + h;
}

void fb_flush(void)
{
    int x = dx0, y = dy0, w = dx1 - dx0, h = dy1 - dy0;
    dx0 = dy0 = dx1 = dy1 = 0;
    if (w > 0 && h > 0)
        fb_present(x, y, w, h);
}

void fb_cursor_show(int show)
{
    if (!opened || cur_on == show)
        return;
    cur_on = show;
    if (show)
        draw_cursor();
    else {
        restore_under();
        fb_present(ORGX, ORGY, CUR_W, CUR_H);
    }
}

void fb_cursor_move(int x, int y)
{
    int ox = ORGX, oy = ORGY;
    if (x == cur_x && y == cur_y)
        return;
    cur_x = x;
    cur_y = y;
    if (!opened || !cur_on)
        return;
    {
        int was = cur_on;
        cur_on = 0;                     /* repintar lo que tapaba, sin el cursor viejo */
        restore_under();
        fb_present(ox, oy, CUR_W, CUR_H);
        cur_on = was;
        draw_cursor();
    }
}

/* Forma del puntero: 0 flecha, 1 <-> (borde derecho), 2 ^v (borde de abajo), 3 esquina. Lo pide el escritorio al pasar
 * sobre el borde o la esquina de una ventana que se puede redimensionar. */
void fb_cursor_shape(int shape)
{
    int ox, oy;
    if (shape < 0 || shape > 3) shape = 0;
    if (shape == cur_shape)
        return;
    ox = ORGX; oy = ORGY;
    if (opened && cur_on) {
        restore_under();                    /* quitar el dibujo viejo con su forma vieja */
        fb_present(ox, oy, CUR_W, CUR_H);
    }
    cur_shape = shape;
    if (shape == 3 && !diag_rows[0]) build_diag();
    cur_spr = shape == 1 ? spr_h : shape == 2 ? spr_v : shape == 3 ? (const char *const *)diag_rows : cur_img;
    cur_hx = shape == 0 ? 0 : 5;
    cur_hy = shape == 0 ? 0 : shape == 3 ? 5 : 7;
    if (opened && cur_on)
        draw_cursor();
}
