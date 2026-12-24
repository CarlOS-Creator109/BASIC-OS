/* vga.c - consola de texto de PC BASIC
 *
 * Dos motores con la misma interfaz:
 *   - grafico: framebuffer lineal VBE (la resolucion mas alta que soporte el monitor) dibujando la fuente VGA
 *     8x16 que stage2 copio de la BIOS. Borde de 16 px alrededor del area de texto.
 *   - texto: VGA 80x25 si la BIOS no ofrece un modo VBE usable.
 *
 * Los colores son los 16 del C64 (por defecto: texto blanco, fondo azul, borde azul
 * claro). Entiende los codigos de control de PETSCII mas usados (CHR$(147) = limpiar,
 * colores, cursor, reverso).
 *
 * La pantalla se guarda en `cells` (RAM) y solo se redibujan las celdas que cambian:
 * leer el framebuffer es muy lento, escribirlo (write-combining) es rapido.
 */
#include "version.h"
#include "kernel.h"

#define FONT     ((const u8 *)0x6800)
#include "utf8.h"
/* ---- fuentes cargadas de /SYS/FONT.BIN --------------------------------------------------
 * Los glifos que no son de la BIOS viven en un archivo, no dentro del kernel: son datos, pesaban
 * ~18 KB de binario y dejaban la build de 32 bits sin margen. Los carga vga_font_set() al
 * arrancar. Si el archivo falta, la consola se queda con CP437 y no pasa nada mas.
 *
 * Indice de glifo: 0x000-0x0FF la BIOS, 0x100-0x1FF la fuente del logo, 0x200 en adelante
 * cirilico, kanas y texturas (ver tools/genext.py).
 */
#define FONT_MAX 0x600                       /* hasta donde llega la tabla de punteros */
static const u8 *font_tab[FONT_MAX];         /* NULL = ese glifo no existe */
static u8 font_dat[24576];                   /* los glifos tal cual vienen del archivo */

/* Carga FONT.BIN. Devuelve cuantos glifos entraron, o <0 si el archivo no vale. */
int vga_font_set(const u8 *d, int n)
{
    int p = 6, nb, i, puestos = 0, usado = 0;
    if (n < 6 || d[0] != 'B' || d[1] != 'O' || d[2] != 'S' || d[3] != 'F')
        return -1;
    nb = d[4] | (d[5] << 8);
    for (i = 0; i < FONT_MAX; i++) font_tab[i] = 0;
    while (nb-- > 0 && p + 4 <= n) {
        int lo = d[p] | (d[p+1] << 8), cnt = d[p+2] | (d[p+3] << 8), k;
        p += 4;
        for (k = 0; k < cnt && p + 16 <= n; k++, p += 16) {
            if (lo + k >= FONT_MAX || usado + 16 > (int)sizeof font_dat) continue;
            { int j; for (j = 0; j < 16; j++) font_dat[usado + j] = d[p + j]; }
            font_tab[lo + k] = font_dat + usado;
            usado += 16;
            puestos++;
        }
    }
    return puestos;
}

/* ---- formato de celda de consola -------------------------------------------------------------
 * Antes era un u16: 8 bits de caracter, 4 de tinta y 4 de fondo. Eso topaba en 256 glifos (CP437
 * entero, ni uno libre) y en 16 colores, aunque la paleta ya es de 256. Ahora:
 *
 *     bits  0-15  indice de glifo   0-255 la fuente de la BIOS, 256-511 la del logo (font_bos)
 *     bits 16-23  tinta             indice de la paleta de 256
 *     bits 24-31  fondo             idem
 *
 * Cuesta el doble de memoria (400 -> 800 KB para las cuatro consolas), que cabe de sobra en la
 * ventana de bss del kernel (0x100000..0x300000). Las capas de texto, si llegan, no caben ahi y
 * habra que mover los bufferes a un banco de RAM.
 */
#define GF_BOS   0x100                       /* bit que elige la fuente del logo */
#define CELL(g, f, b)  ((u32)(unsigned)(g) | ((u32)(u8)(f) << 16) | ((u32)(u8)(b) << 24))
#define CELL_G(v)      ((unsigned)((v) & 0xFFFF))
#define CELL_F(v)      ((u8)(((v) >> 16) & 0xFF))
#define CELL_B(v)      ((u8)(((v) >> 24) & 0xFF))

/* Los 16 bytes de un glifo. Si no esta en la tabla cargada, se cae al de la BIOS: asi una fuente
 * incompleta o ausente nunca deja huecos negros. */
static const u8 *glifo(unsigned g)
{
    if (g < FONT_MAX && font_tab[g])
        return font_tab[g];
    return FONT + (g & 0xFF) * 16;
}
#define VGA_TEXT ((volatile u16 *)0xB8000)
#define MAXC     256
#define MAXR     100
#define BORDER   16

/* color del C64 (0-15) -> color de texto VGA (solo para el modo de texto) */
static const u8 c64vga[16] = { 0, 15, 4, 3, 5, 2, 1, 14, 6, 6, 12, 8, 7, 10, 9, 7 };

/* paleta del C64 en RGB */
static const u8 c64rgb[16][3] = {
    { 0x00, 0x00, 0x00 }, { 0xFF, 0xFF, 0xFF }, { 0x68, 0x37, 0x2B }, { 0x70, 0xA4, 0xB2 },
    { 0x6F, 0x3D, 0x86 }, { 0x58, 0x8D, 0x43 }, { 0x35, 0x28, 0x79 }, { 0xB8, 0xC7, 0x6F },
    { 0x6F, 0x4F, 0x25 }, { 0x43, 0x39, 0x00 }, { 0x9A, 0x67, 0x59 }, { 0x44, 0x44, 0x44 },
    { 0x6C, 0x6C, 0x6C }, { 0x9A, 0xD2, 0x84 }, { 0x6C, 0x5E, 0xB5 }, { 0x95, 0x95, 0x95 }
};

static int gfx;                          /* 1 = framebuffer, 0 = texto 80x25 */
static int x0, y0;                       /* origen de la cuadricula en pixeles */
static u32 scr_w, scr_h, pitch, bpp;
static int scale = 1;                    /* tamano de pixel logico (2 en pantallas >= 1600) */
static int gdirty;                       /* hay pixeles de PLOT/LINE sobre las celdas */
static volatile u8 *fb;
static u32 pal[256];        /* 0-15 C64, 16-254 tema, 255 transparente */
static u32 upal[256];       /* v20: 67-254 que puso pal_set */
static u8 upal_on[256];
static u8 rs, rp, gs, gp, bs, bp;

/* Una consola = cuadricula de texto + color + cursor. La 0 es la del kernel; las 1 y 2 son las
 * de las ventanas de terminal del escritorio; la 3 es la del BASIC de anillo 3 (consola virtual, se
 * cambia con F1/F2). Con ptxt != NULL la consola dibuja en buffers de indices de color (modo
 * escritorio) en vez de escribir directo en el framebuffer; la 0 y la 3 escriben directo. */
struct con {
    u32 ccells[MAXR * MAXC];             /* ver CELL() arriba: glifo | tinta << 16 | fondo << 24 */
    u32 cshown[MAXR * MAXC];             /* lo que hay dibujado ahora (ya compuesto) */
    u32 *cover;                          /* capa de encima, o NULL si esta consola no la usa */
    int ncol, nrow;                      /* tamano de la cuadricula de texto */
    int crow, ccol;                      /* ccol == ncol: salto de linea pendiente */
    int cfg, cbg, crev;
    u8 *ptxt, *pgfx;                     /* plano de texto y plano de PLOT */
    int stride;
    con_dirty_fn dirty;
    void *user;
    int used;
};
#define NCON 4
#define VC3  3                           /* consola virtual del BASIC de anillo 3 */
static struct con con_all[NCON];
static struct con *C = &con_all[0];
#define cells (C->ccells)
#define shown (C->cshown)
#define cols  (C->ncol)
#define rows  (C->nrow)
#define row   (C->crow)
#define col   (C->ccol)
#define fg_c  (C->cfg)
#define bg_c  (C->cbg)
#define rev   (C->crev)

static void mouse_hide(void);
static void sel_clear(void);
static int mx, my, mbtn, mshow, mr, mc, mused;
static int gui;                          /* 1 = escritorio: el cursor lo dibuja el modulo */
static int sel_on, sel_a, sel_b, hl_lo = -1, hl_hi = -1;
static u8 clip[1024];
static int clip_n;

#define BORDE_TEMA 16                    /* border_c: el color lo pone el tema (o el fondo del escritorio); 0-15 = POKE 53280 */
static int border_c = BORDE_TEMA;
static u32 borde_rgb = 0xFFFFFFFFu;      /* 0008: el que pidio el fondo del escritorio (0xRRGGBB), o todo unos = el del tema */

/* ---- pixeles ---- */

static u32 rgb(u8 r, u8 g, u8 b)
{
    return ((u32)(r >> (8 - rs)) << rp) | ((u32)(g >> (8 - gs)) << gp) |
           ((u32)(b >> (8 - bs)) << bp);
}

/* ---- temas de color (indices 16-254) -----------------------------------------------------
 * 0-15   los 16 del C64: no se tocan, el BASIC y todo lo de antes siguen igual
 * 16-31  rampa de grises del chrome, de oscuro a claro
 * 32-47  rampa del color de acento
 * 48-63  degradado de la barra de titulo activa
 * 64-254 libres
 * 255    transparente
 *
 * Un tema son solo seis colores: los dos extremos de cada rampa. Lo de en medio se interpola.
 * Para agregar un tema se agrega una linea en temas[] y ya; no hay que tocar ningun programa.
 */
struct tema {
    const char *nombre;
    u8 gris0[3], gris1[3];                /* rampa 16-31: oscuro -> claro */
    u8 ac0[3],   ac1[3];                  /* rampa 32-47: acento */
    u8 tit0[3],  tit1[3];                 /* rampa 48-63: degradado del titulo */
    u8 txt[3],   txt2[3];                 /* 64 texto normal, 65 texto apagado */
    u8 papel[3];                          /* 66: fondo de listas y cajas de texto */
    u8 fondo;                             /* indice para el fondo del escritorio */
    u8 borde[3];                          /* 0008: el anillo alrededor de la pantalla */
};

static const struct tema temas[] = {
    { "MORADO",
      { 0x18,0x18,0x1C }, { 0xE8,0xE8,0xF0 },
      { 0x3A,0x24,0x6E }, { 0xB0,0x92,0xE8 },
      { 0x3A,0x26,0x7C }, { 0x7B,0x5A,0xCA },
      { 0x10,0x10,0x14 }, { 0x78,0x78,0x84 }, { 0xFC,0xFC,0xFF },  33, { 0x6C,0x5E,0xB5 } },
    { "CARBON",
      { 0x10,0x10,0x10 }, { 0xC8,0xC8,0xC8 },
      { 0x20,0x50,0x70 }, { 0x78,0xC0,0xE0 },
      { 0x18,0x2A,0x38 }, { 0x3C,0x6E,0x8E },
      { 0xE0,0xE0,0xE4 }, { 0x80,0x80,0x88 }, { 0x1A,0x1A,0x1E },  17, { 0x26,0x32,0x3C } },
    { "PLATA",
      { 0x30,0x30,0x30 }, { 0xFF,0xFF,0xFF },
      { 0x40,0x50,0x78 }, { 0xA8,0xBC,0xE0 },
      { 0x60,0x68,0x88 }, { 0xB8,0xC0,0xD8 },
      { 0x00,0x00,0x00 }, { 0x70,0x70,0x78 }, { 0xFF,0xFF,0xFF },  28, { 0x9A,0xA2,0xB8 } },
    { "SELVA",
      { 0x14,0x1A,0x14 }, { 0xDC,0xE8,0xDC },
      { 0x1E,0x50,0x2A }, { 0x90,0xD8,0xA0 },
      { 0x1C,0x46,0x28 }, { 0x4E,0x92,0x60 },
      { 0x0C,0x16,0x0E }, { 0x6C,0x80,0x70 }, { 0xF4,0xFA,0xF4 },  33, { 0x2E,0x62,0x3C } },
    { "98BOS",                            /* 0008: gris oscuro 0x42 para que la cara (indice 26) sea justo #C0C0C0 */
      { 0x42,0x42,0x42 }, { 0xFF,0xFF,0xFF },
      { 0x00,0x00,0x80 }, { 0x10,0x84,0xD0 },
      { 0x00,0x00,0x80 }, { 0x10,0x84,0xD0 },
      { 0x00,0x00,0x00 }, { 0x80,0x80,0x80 }, { 0xFF,0xFF,0xFF },  33, { 0xC0,0xC0,0xC0 } },
    { "98BOS2",                           /* los mismos colores; el escritorio lo reconoce por el nombre y cambia tambien el fondo y los nombres (sys/gui.c) */
      { 0x42,0x42,0x42 }, { 0xFF,0xFF,0xFF },
      { 0x00,0x00,0x80 }, { 0x10,0x84,0xD0 },
      { 0x00,0x00,0x80 }, { 0x10,0x84,0xD0 },
      { 0x00,0x00,0x00 }, { 0x80,0x80,0x80 }, { 0xFF,0xFF,0xFF },  33, { 0xC0,0xC0,0xC0 } },
};
#define NTEMAS ((int)(sizeof temas / sizeof temas[0]))
static int tema_n;
static void paint_ring(void);

static void rampa(int base, const u8 a[3], const u8 b[3])
{
    int i, k;
    for (i = 0; i < 16; i++) {
        int c[3];
        for (k = 0; k < 3; k++)
            c[k] = a[k] + (b[k] - a[k]) * i / 15;
        pal[base + i] = rgb((u8)c[0], (u8)c[1], (u8)c[2]);
    }
}

static void pal_tema(void)
{
    const struct tema *t = &temas[tema_n];
    int i;
    rampa(16, t->gris0, t->gris1);
    rampa(32, t->ac0,   t->ac1);
    rampa(48, t->tit0,  t->tit1);
    pal[64] = rgb(t->txt[0],   t->txt[1],   t->txt[2]);
    pal[65] = rgb(t->txt2[0],  t->txt2[1],  t->txt2[2]);
    pal[66] = rgb(t->papel[0], t->papel[1], t->papel[2]);
    for (i = 67; i < 255; i++)
        pal[i] = upal_on[i] ? upal[i] : pal[26];  /* resto: la cara del chrome, o lo que puso pal_set (v20) */
}

/* kapi v20: colores 67-254 (el escritorio pone ahi su cubo de color). Sobreviven a los cambios de tema. */
int vga_pal_set(int first, int n, const unsigned *rgbv)
{
    int i, k = 0;
    for (i = 0; i < n; i++) {
        int c = first + i;
        if (c < 67 || c > 254)
            continue;
        upal[c] = rgb((u8)(rgbv[i] >> 16), (u8)(rgbv[i] >> 8), (u8)rgbv[i]);
        upal_on[c] = 1;
        pal[c] = upal[c];
        k++;
    }
    if (k && gui)
        fb_repal();
    return k;
}

int  vga_temas(void) { return NTEMAS; }
int  vga_tema_n(void) { return tema_n; }
const char *vga_tema_nombre(int n) { return (n >= 0 && n < NTEMAS) ? temas[n].nombre : ""; }
int  vga_tema_fondo(void) { return temas[tema_n].fondo; }

/* Cambia de tema en caliente. El compositor tiene su propia copia de la paleta, asi que hay que
 * avisarle; si el escritorio no esta abierto, no hay nada que avisar. */
int vga_tema(int n)
{
    if (n < 0 || n >= NTEMAS)
        return -1;
    tema_n = n;
    pal_tema();
    border_c = BORDE_TEMA;                /* 0008: el anillo tambien es del tema (quita el de un POKE 53280) */
    paint_ring();
    if (gui) {
        fb_repal();
        fb_dirty(0, 0, 4096, 4096);       /* 0008: toda la pantalla: con un fondo quieto se quedaban los colores viejos */
    }
    return 0;
}

static void px_put(volatile u8 *p, u32 v)
{
    if (bpp == 32) {
        *(volatile u32 *)p = v;
    } else if (bpp == 24) {
        p[0] = (u8)v;
        p[1] = (u8)(v >> 8);
        p[2] = (u8)(v >> 16);
    } else {
        *(volatile u16 *)p = (u16)v;
    }
}

static void fill_rect(u32 x, u32 y, u32 w, u32 h, u32 v)
{
    u32 i, j, bytes = bpp / 8;
    vgpu_dirty((int)x, (int)y, (int)w, (int)h);
    if (bytes == 4) {
        for (j = 0; j < h; j++) {
            volatile u32 *p = (volatile u32 *)(fb + (y + j) * pitch + x * 4);
            for (i = 0; i < w; i++) p[i] = v;
        }
        return;
    }
    for (j = 0; j < h; j++) {
        volatile u8 *p = fb + (y + j) * pitch + x * bytes;
        for (i = 0; i < w; i++, p += bytes)
            px_put(p, v);
    }
}

/* ---- dibujo de celdas ---- */

/* Celda en un plano de indices (modo escritorio): 8x16 pixeles logicos */
static void draw_plane(int r, int c, u32 v)
{
    const u8 *g = glifo(CELL_G(v));
    u8 f = CELL_F(v), b = CELL_B(v);
    u8 *d = C->ptxt + (r * 16) * C->stride + c * 8;
    int i, j;
    for (i = 0; i < 16; i++, d += C->stride)
        for (j = 0; j < 8; j++)
            d[j] = (g[i] & (0x80 >> j)) ? f : b;
    if (C->dirty)
        C->dirty(C->user, c * 8, r * 16, 8, 16);
}

static int splash_on, splash_init;

static void draw_value(int r, int c, u32 v)
{
    const u8 *gl = glifo(CELL_G(v));

    if (splash_on)
        return;
    int f = CELL_F(v), b = CELL_B(v);

    if (C->ptxt) {
        draw_plane(r, c, v);
        return;
    }
    if (!gfx) {
        VGA_TEXT[r * 80 + c] = (u16)((((c64vga[b & 15] << 4) | c64vga[f & 15]) << 8) | (CELL_G(v) & 0xFF));
        return;
    }

    const u8 *g = gl;
    int i;
    volatile u8 *dst;

    vgpu_dirty(x0 + c * 8 * scale, y0 + r * 16 * scale, 8 * scale, 16 * scale);
    if (scale > 1 && bpp == 32) {          /* pantallas grandes (virtio-gpu, 1080p...): una fila ya escalada y se copia */
        u32 line[8 * 4];
        int j, k, dy, n = 8 * scale;
        dst = fb + (u32)(y0 + r * 16 * scale) * pitch + (u32)(x0 + c * 8 * scale) * 4;
        for (i = 0; i < 16; i++) {
            for (j = 0, k = 0; j < 8; j++) {
                u32 pv = (g[i] & (0x80 >> j)) ? pal[f] : pal[b];
                int dx;
                for (dx = 0; dx < scale; dx++) line[k++] = pv;
            }
            for (dy = 0; dy < scale; dy++, dst += pitch) {
                volatile u32 *d = (volatile u32 *)dst;
                for (k = 0; k < n; k++) d[k] = line[k];
            }
        }
        return;
    }
    if (scale > 1) {
        u32 bytes = bpp / 8;
        int j, dy, dx;
        dst = fb + (u32)(y0 + r * 16 * scale) * pitch + (u32)(x0 + c * 8 * scale) * bytes;
        for (i = 0; i < 16; i++) {
            for (dy = 0; dy < scale; dy++, dst += pitch)
                for (j = 0; j < 8; j++) {
                    u32 pv = (g[i] & (0x80 >> j)) ? pal[f] : pal[b];
                    for (dx = 0; dx < scale; dx++)
                        px_put(dst + (u32)(j * scale + dx) * bytes, pv);
                }
        }
        return;
    }
    dst = fb + (u32)(y0 + r * 16) * pitch + (u32)(x0 + c * 8) * (bpp / 8);

    if (bpp == 32) {
        u32 pf = pal[f], pb = pal[b];
        u64 pr[4];
        pr[0] = pb | ((u64)pb << 32);
        pr[1] = pb | ((u64)pf << 32);
        pr[2] = pf | ((u64)pb << 32);
        pr[3] = pf | ((u64)pf << 32);
        for (i = 0; i < 16; i++, dst += pitch) {
            u8 bits = g[i];
            volatile u64 *d = (volatile u64 *)dst;
            d[0] = pr[bits >> 6];
            d[1] = pr[(bits >> 4) & 3];
            d[2] = pr[(bits >> 2) & 3];
            d[3] = pr[bits & 3];
        }
    } else {
        u32 bytes = bpp / 8;
        for (i = 0; i < 16; i++, dst += pitch) {
            u8 bits = g[i];
            int j;
            for (j = 0; j < 8; j++)
                px_put(dst + j * bytes, (bits & (0x80 >> j)) ? pal[f] : pal[b]);
        }
    }
}

/* ---- capa de encima --------------------------------------------------------------------------
 * No es una segunda terminal: no tiene cursor, ni scroll, ni saltos de linea. Es un plano de
 * celdas que se pinta ENCIMA del texto, para que los programas de terminal dibujen sin pelearse
 * con lo que el BASIC esta escribiendo debajo. Una celda con glifo 0 deja ver la de abajo.
 *
 * Por eso cuesta la mitad que una terminal de verdad: solo un buffer por consola, no dos, y se
 * reserva la primera vez que alguien la usa.
 */
static void refresh(void);

#define COVER_VACIA 0u                   /* glifo 0 = transparente, se ve el texto de abajo */

static u32 cover_pool[2][MAXR * MAXC];   /* dos consolas pueden tener capa a la vez */
static int cover_usada[2];

/* La celda que toca pintar en (r,c): la de la capa si hay algo, si no la del texto. */
static u32 cell_vista(int i)
{
    if (C->cover) {
        u32 v = C->cover[i];
        if (CELL_G(v) != COVER_VACIA)
            return v;
    }
    return cells[i];
}

/* Enciende la capa de esta consola (o la apaga). 0 = bien, <0 = no hay sitio. */
int vga_capa(int on)
{
    int i;
    if (!on) {
        if (C->cover) {
            for (i = 0; i < 2; i++)
                if (C->cover == cover_pool[i]) cover_usada[i] = 0;
            C->cover = 0;
            refresh();
        }
        return 0;
    }
    if (C->cover)
        return 0;
    for (i = 0; i < 2; i++)
        if (!cover_usada[i]) {
            cover_usada[i] = 1;
            C->cover = cover_pool[i];
            for (int k = 0; k < MAXR * MAXC; k++) C->cover[k] = 0;
            return 0;
        }
    return -1;
}

/* Pone una celda en la capa. glifo 0 = borrar (deja ver el texto). */
int vga_capa_put(int r, int c, unsigned g, int fg, int bg)
{
    if (!C->cover || r < 0 || c < 0 || r >= MAXR || c >= MAXC)
        return -1;
    C->cover[r * MAXC + c] = g ? CELL(g, fg, bg) : 0;
    if (r < rows && c < cols) {
        int i = r * MAXC + c;
        u32 v = cell_vista(i);
        if (shown[i] != v) { draw_value(r, c, v); shown[i] = v; }
    }
    return 0;
}

void vga_capa_limpia(void)
{
    int i;
    if (!C->cover) return;
    for (i = 0; i < MAXR * MAXC; i++) C->cover[i] = 0;
    refresh();
}

static void refresh(void)
{
    int r, c;
    for (r = 0; r < rows; r++)
        for (c = 0; c < cols; c++) {
            int i = r * MAXC + c;
            u32 vis = cell_vista(i);
            if (vis != shown[i]) {
                draw_value(r, c, cells[i]);
                shown[i] = cells[i];
            }
        }
}

static u32 blank_cell(void)
{
    return CELL(' ', fg_c, bg_c);
}

static void put_cell(int r, int c, u32 v)
{
    int i = r * MAXC + c;
    u32 vis;
    cells[i] = v;
    vis = cell_vista(i);                 /* si la capa tapa aqui, no se ve el cambio */
    if (shown[i] != vis) {
        draw_value(r, c, vis);
        shown[i] = vis;
    }
}

/* manda POKE 53280; si no, el fondo del escritorio; si no, el tema */
static u32 borde_col(void)
{
    const u8 *b = temas[tema_n].borde;
    if (border_c != BORDE_TEMA) return pal[border_c];
    if (borde_rgb != 0xFFFFFFFFu) return rgb((u8)(borde_rgb >> 16), (u8)(borde_rgb >> 8), (u8)borde_rgb);
    return rgb(b[0], b[1], b[2]);
}

static void paint_ring(void)             /* solo el anillo, sin tocar lo de dentro */
{
    int tw = con_all[0].ncol * 8 * scale, th = con_all[0].nrow * 16 * scale;
    u32 k = borde_col();
    if (!gfx)
        return;
    fill_rect(0, 0, scr_w, (u32)y0, k);
    fill_rect(0, (u32)(y0 + th), scr_w, scr_h - (u32)(y0 + th), k);
    fill_rect(0, (u32)y0, (u32)x0, (u32)th, k);
    fill_rect((u32)(x0 + tw), (u32)y0, scr_w - (u32)(x0 + tw), (u32)th, k);
}

/* kapi (net_state 12): el fondo del escritorio elige el color del anillo; todo unos = el del tema. Al salir se olvida. */
void vga_borde(u32 c)
{
    if (c != 0xFFFFFFFFu) c &= 0xFFFFFF;
    if (!gui || c == borde_rgb) return;
    borde_rgb = c;
    if (border_c == BORDE_TEMA) paint_ring();
}

static void paint_border(void)
{
    int i;
    if (!gfx)
        return;
    if (gui) {                           /* con el escritorio solo se repinta el marco, no lo de dentro */
        paint_ring();
        return;
    }
    fill_rect(0, 0, scr_w, scr_h, borde_col());
    for (i = 0; i < MAXR * MAXC; i++)
        shown[i] = 0xFFFFFFFFu;       /* valor imposible: fuerza redibujar */
}

static void repaint_all(void)
{
    int i;
    for (i = 0; i < MAXR * MAXC; i++)
        shown[i] = 0xFFFFFFFFu;       /* valor imposible: fuerza redibujar */
    gdirty = 0;
}

static void scroll(void)
{
    int r, c;
    if (gdirty)
        repaint_all();
    for (r = 0; r < rows - 1; r++)
        for (c = 0; c < cols; c++)
            cells[r * MAXC + c] = cells[(r + 1) * MAXC + c];
    for (c = 0; c < cols; c++)
        cells[(rows - 1) * MAXC + c] = blank_cell();
    row = rows - 1;
    refresh();
}

static void plane_clear_gfx(void)
{
    int y, w = cols * 8, h = rows * 16;
    for (y = 0; y < h; y++)
        memset(C->pgfx + y * C->stride, 255, (size_t)w);
    if (C->dirty)
        C->dirty(C->user, 0, 0, w, h);
}

void vga_clear(void)
{
    int r, c;
    if (!C->ptxt) {
        mouse_hide();
        sel_clear();
    } else if (C->pgfx) {
        plane_clear_gfx();
    }
    if (gdirty)
        repaint_all();
    for (r = 0; r < rows; r++)
        for (c = 0; c < cols; c++)
            cells[r * MAXC + c] = blank_cell();
    row = col = 0;
    refresh();
}


/* ---- pantalla de carga "BOS - BASIC OS": el logo de BASIC-OS ondeando como una bandera sobre fondo negro, y debajo
 * los creditos y unos mensajes que van cambiando mientras el sistema arranca ---- */
#include "splash_logo.h"
#define SPL_RAM_ALLOC 0                     /* = RAM_ALLOC / RAM_FREE de kapi.h (no se incluye aqui: choca con los macros de esta unidad) */
#define SPL_RAM_FREE  1

static void sp_rect(int x, int y, int w, int h, int r, int g, int b)
{
    if (w <= 0 || h <= 0)
        return;
    fill_rect((u32)x, (u32)y, (u32)w, (u32)h, rgb((u8)r, (u8)g, (u8)b));
}

static void sp_text(int x, int y, const char *t, int s, int r, int g, int b)
{
    for (; *t; t++, x += 8 * s) {
        const u8 *gl = FONT + (u8)*t * 16;
        int i, j;
        for (i = 0; i < 16; i++)
            for (j = 0; j < 8; j++)
                if (gl[i] & (0x80 >> j))
                    sp_rect(x + j * s, y + i * s, s, s, r, g, b);
    }
}

static int sp_len(const char *t) { int n = 0; while (t[n]) n++; return n; }

#define SPL_MAXD 1400
static u8 *spl_img;                                 /* el logo ya dibujado: un color de spl_pal por pixel, en un banco de RAM */
static int spl_navidad;                             /* 0008: con el gorro rojo (lo decide kernel.c con la fecha) */
static u32 spl_t0, spl_last;
static int spl_x0, spl_y0, spl_d, spl_a, spl_msgy, spl_msgx, spl_bs;
static s16 spl_dy[SPL_MAXD];
/* colores del logo; los dos degradados (titulo y B) se calculan */
enum { LG_NEGRO, LG_ANILLO, LG_BLANCO, LG_CLARO, LG_MARCO, LG_OSCURO, LG_DENTRO, LG_CANTO, LG_SOMBRA, LG_LADRILLO,
       LG_ROJO, LG_ROJO2, LG_PELUCHE, LG_TIT, LG_B = LG_TIT + 8, LG_N = LG_B + 16 };
static u8 spl_pal[LG_N][3] = { {0,0,0}, {0x6C,0x5E,0xB5}, {255,255,255}, {0xE0,0xE0,0xE8}, {0xA2,0xA2,0xA9}, {0x55,0x55,0x5C},
    {0x35,0x28,0x79}, {0x5A,0x45,0xBD}, {0x22,0x19,0x50}, {0x9B,0x67,0x58}, {0xD8,0x1E,0x2C}, {0x9A,0x10,0x20}, {0xF4,0xF4,0xFA} };
#define SPL_LUZ 32                                  /* niveles de luz de la tela */
static u32 spl_luz[SPL_LUZ][LG_N];
static u8 spl_nl[SPL_MAXD];                         /* el nivel de cada columna */

/* mensajes que rotan (cada uno con sus puntos que van creciendo) */
static u8 spl_order[64];                            /* orden al azar de los mensajes (el primero, "Booting", siempre abre) */
static const char *const spl_msgs[] = {
    "Booting",
    "BASIC-OS es un sistema creado en 2 semanas",
    "hay comandos que con HELP no podrias ver",
    "si el sistema fuese un CD, lo seguirias usando?",
    "cuando tu utilizas el sistema tu dispositivo dice \"IMBOS\" en la red",
    "Hey, has escuchado hablar sobre MINIX?, dicen que es donde Linus creo Linux.",
    "Que es un HDD?",
    "Cual es el mejor amigo del programador?, El psicologo y el caf\x82"", XD",
    "BASIC-OS, Sistema Basico segun el nombre, no?, pues bueno, veras mas que solo eso, JAJJAJAJAJAJAJA",
    "Si algo es todo, todo es nada?",
    "Si tu fueses un NPC en una simulacion, Como responderias a eso?",
    "El programador esta viendo desde tus ojos",
    "Un sistema no se puede desarmar, pero si estropear",
    "Cuando formateas o borras algo solo haces como si no existiera",
    "Cientificamente puedo saber que estas sentado en una silla",
    "Teoricamente Nunca has tocado nada, y nunca fuiste una sola pieza",
    "Hola? Ahi alguien real ahi afuer-",
    "Te estamos vigiland-",
    "Ayuda, estoy en -----",
    "????",
    "Hey Hey estoy atras de esto porfavor ayudam-",
    "[####] ----- [####]",
    "Enviaremos la informacion a ----",
    "Privet Moy Tovarish!",
    "Ni Hao!",
    "Konnichiwa!",
    "Ol\xa0""!",
    "Hola!",
    "Hallo!",
    "Arigato Gozaimas-u!",
    "Yo reconosco a Kosovo, y tu?",
    "Nunca e visto a el comunismo prechina funcionar....",
    "Oj Kosove o dje lirie!",
    "Flamurin Kuq e Zi",
    "\xa8""Que es Molossia?",
    "Peru es Clave",
    "Vive la France!",
    "Cual es la capital de Francia?",
    "Cual es el nombre cientifico de la sal?",
    "La capitale e italia e roma",
    "wwwwww!",
    "K",
    "G",
    "B",
    /* easter eggs de COSMOS (cosmos_easter_eggs.txt); la fuente es la de la BIOS: acentos en CP437 */
};
#define SPL_NMSG ((int)(sizeof spl_msgs / sizeof spl_msgs[0]))
#define SPL_MSG_MS 1000                             /* 1 s por mensaje */
#define SPL_MSG_MAX 5                               /* en los 5 s del arranque salen 5: "Booting" y 4 al azar */

static int spl_sin(int a)                           /* a en 0..255 = una vuelta; devuelve -127..127 */
{
    int i = a & 63, q = (a >> 6) & 3;
    int v = (q & 1) ? spl_sinq[64 - i] : spl_sinq[i];
    return q >= 2 ? -v : v;
}

static void spl_wrap(const char *t, int x, int y, int ncols, int s)
{
    int n = sp_len(t), pos = 0;
    while (pos < n) {
        int len = n - pos > ncols ? ncols : n - pos, k;
        if (pos + len < n) {                        /* cortar en un espacio */
            for (k = len; k > 0 && t[pos + k] != ' '; k--)
                ;
            if (k > 0) len = k;
        }
        {
            char line[200];
            int i;
            for (i = 0; i < len && i < 199; i++) line[i] = t[pos + i];
            line[i] = 0;
            sp_text(x, y, line, s, 108, 86, 214);
        }
        pos += len;
        while (pos < n && t[pos] == ' ') pos++;
        y += 16 * s;
    }
}

static void lg_rect(int x, int y, int w, int h, int c)
{
    int i, j;
    for (j = y; j < y + h; j++)
        for (i = x; i < x + w; i++) spl_img[j * SPL_W + i] = (u8)c;
}
static void lg_bisel(int x, int y, int w, int h, int t, int c)
{
    lg_rect(x, y, w, h, LG_OSCURO);
    lg_rect(x, y, w - t, h - t, LG_CLARO);
    lg_rect(x + t, y + t, w - 2 * t, h - 2 * t, c);
}
/* una pieza de splash_logo.h; tono: 0 = la B en degradado, 1 = el gorro, si no, ese color (solo dentro de la ventana) */
static void lg_pieza(const u8 *p, int n, int x0, int y, int w, int dx, int dy, int tono)
{
    int i, x = 0, y0 = y;
    for (i = 0; i < n; i++) {
        int c = p[i] >> 6, k = p[i] & 63;
        if (c) lg_rect(x0 + x + dx, y + dy, k, 1, tono == 0 ? LG_B + (y - y0) / 15 : tono == 1 ? LG_ROJO + c - 1 : tono);
        x += k;
        if (x >= w) { x = 0; y++; }
    }
}

/* dibuja el logo (docs/logo-bos.svg) en spl_img: la ventana con rectangulos, y la B y el gorro de splash_logo.h */
static void spl_decode(void)
{
    static const u8 bos[3][6] = { {14,9,14,9,9,14}, {6,9,9,9,9,6}, {6,9,4,2,9,6} };
    static const s16 est[7][3] = { {66,25,8}, {117,32,5}, {234,21,5}, {328,26,8}, {94,368,8}, {195,363,5}, {297,368,6} };
    int i, j, k;
    if (spl_img)
        return;
    spl_img = (u8 *)(unsigned long)ram_api(SPL_RAM_ALLOC, 0, 1, "SPLASH");
    if (!spl_img)
        return;
    for (k = 0; k < 3; k++) {
        static const u8 t0[3] = { 0x7B,0x5A,0xCA }, t1[3] = { 0x35,0x28,0x79 }, b0[3] = { 0xC3,0xB6,0xFF }, b1[3] = { 0x8A,0x74,0xF5 };
        for (i = 0; i < 8; i++) spl_pal[LG_TIT + i][k] = (u8)(t0[k] + (t1[k] - t0[k]) * i / 7);
        for (i = 0; i < 16; i++) spl_pal[LG_B + i][k] = (u8)(b0[k] + (b1[k] - b0[k]) * i / 15);
    }
    for (i = 0; i < SPL_LUZ; i++)                   /* de 200/256 a 312/256 de luz */
        for (j = 0; j < LG_N; j++) {
            int c[3];
            for (k = 0; k < 3; k++) { c[k] = spl_pal[j][k] * (200 + i * 112 / (SPL_LUZ - 1)) / 256; if (c[k] > 255) c[k] = 255; }
            spl_luz[i][j] = rgb((u8)c[0], (u8)c[1], (u8)c[2]);
        }
    for (j = 0; j < SPL_H; j++)                     /* el anillo morado, con las esquinas redondas */
        for (i = 0; i < SPL_W; i++) {
            int x = i < 56 ? 56 - i : i > 343 ? i - 343 : 0, y = j < 56 ? 56 - j : j > 343 ? j - 343 : 0, d = x * x + y * y;
            spl_img[j * SPL_W + i] = (u8)(d <= 56 * 56 && (d > 44 * 44 || (!(x && y) && (x > 44 || y > 44))) ? LG_ANILLO : LG_NEGRO);
        }
    for (i = 0; i < 7; i++) lg_rect(est[i][0], est[i][1], est[i][2], est[i][2], LG_BLANCO);
    lg_bisel(28, 44, 344, 312, 3, LG_MARCO);
    for (i = 0; i < 32; i++) lg_rect(36, 52 + i, 328, 1, LG_TIT + i / 4);
    lg_rect(36, 84, 328, 264, LG_DENTRO);
    lg_bisel(319, 58, 20, 20, 2, LG_MARCO);
    lg_rect(324, 63, 10, 10, LG_OSCURO); lg_rect(326, 66, 6, 5, LG_MARCO);
    lg_bisel(341, 58, 20, 20, 2, LG_LADRILLO);
    for (i = 0; i < 10; i++) { lg_rect(345 + i, 63 + i, 2, 2, LG_BLANCO); lg_rect(354 - i, 63 + i, 2, 2, LG_BLANCO); }
    for (k = 0; k < 3; k++)
        for (j = 0; j < 6; j++)
            for (i = 0; i < 4; i++)
                if (bos[k][j] & (8 >> i)) lg_rect(46 + k * 13 + i * 2 + i / 2, 61 + j * 3 - j / 2, 3, 3, LG_BLANCO);
    lg_rect(47, 95, 19, 30, LG_BLANCO);
    lg_pieza(spl_b, SPL_BN, SPL_BX, SPL_BY, SPL_BW, 11, 7, LG_SOMBRA);
    for (i = 12; i > 0; i--) lg_pieza(spl_b, SPL_BN, SPL_BX, SPL_BY, SPL_BW, -i, i / 2, LG_CANTO);
    lg_pieza(spl_b, SPL_BN, SPL_BX, SPL_BY, SPL_BW, 0, 0, 0);
    if (spl_navidad) lg_pieza(spl_g, SPL_GN, SPL_GX, SPL_GY, SPL_GW, 0, 0, 1);
}

/* un cuadro de la bandera: cada columna sube o baja segun una onda que crece desde el asta (a la izquierda) y se
 * oscurece o aclara con la pendiente, como tela */
static void spl_frame(u32 t)
{
    int D = spl_d, A = spl_a, x, yy;
    u32 bytes = bpp / 8, black = rgb(0, 0, 0);
    u32 scale = (u32)(((u64)SPL_H << 16) / (u32)D), xs;
    int phase = (int)((t * 256u / 1800u) & 255u);

    for (x = 0; x < D; x++) {
        int ramp = x * 256 / D;
        int ang = ((x * 320 / D) - phase) & 255;
        int s = spl_sin(ang), sh = spl_sin((ang + 64) & 255), f;
        spl_dy[x] = (s16)(A * ramp / 256 * s / 127);
        f = 256 + 56 * ramp / 256 * sh / 127;
        spl_nl[x] = (u8)((f - 200) * (SPL_LUZ - 1) / 112);
    }
    xs = (u32)(((u64)SPL_W << 16) / (u32)D);
    vgpu_dirty(spl_x0, spl_y0 - A, D, D + 2 * A);
    for (yy = -A; yy < D + A; yy++) {
        u8 *drow = (u8 *)fb + (u32)(spl_y0 + yy) * pitch + (u32)spl_x0 * bytes;
        for (x = 0; x < D; x++) {
            int sy = (int)(((u32)(yy - spl_dy[x]) * scale) >> 16);
            u32 v = black;
            if (yy - spl_dy[x] >= 0 && yy - spl_dy[x] < D && sy < SPL_H)
                v = spl_luz[spl_nl[x]][spl_img[sy * SPL_W + (int)(((u32)x * xs) >> 16)]];
            if (bytes == 4) ((volatile u32 *)drow)[x] = v;
            else px_put((volatile u8 *)drow + x * bytes, v);
        }
    }
}

static int spl_fijo = -1;                           /* EEGS: deja clavado un mensaje; -1 = el ciclo del arranque */

static void spl_msg_line(u32 t)
{
    u32 slot = t / SPL_MSG_MS;
    int idx, dots;
    if (spl_fijo >= 0) {                            /* EEGS: este y solo este, con sus puntos dando vueltas */
        idx = spl_fijo;
        dots = (int)((t % SPL_MSG_MS) * 40 / SPL_MSG_MS);
    } else {
    if (slot >= SPL_MSG_MAX) slot = SPL_MSG_MAX - 1;   /* si el arranque tarda mas, se queda en el quinto */
    idx = spl_order[slot];
    dots = slot == SPL_MSG_MAX - 1 && t >= SPL_MSG_MAX * SPL_MSG_MS ? 40 : (int)((t % SPL_MSG_MS) * 40 / SPL_MSG_MS);
    }
    char line[160];
    int n = 0, i;
    for (i = 0; spl_msgs[idx][i] && n < 100; i++) line[n++] = spl_msgs[idx][i];
    for (i = 0; i < dots && n < 150; i++) line[n++] = '.';
    i = ((int)scr_w - 2 * spl_msgx) / (8 * spl_bs);  /* 0008: que no se salga por la derecha (quedaban puntos sin borrar) */
    if (n > i) n = i;
    line[n] = 0;
    sp_rect(spl_msgx, spl_msgy, scr_w - 2 * spl_msgx, 16 * spl_bs, 0, 0, 0);
    sp_text(spl_msgx, spl_msgy, line, spl_bs, 108, 86, 214);
}

void vga_splash_tick(void)
{
    u32 now = plat_ms_now();
    if (!splash_on || !spl_img)
        return;
    if (now - spl_last < 40)
        return;
    spl_last = now;
    spl_frame(now - spl_t0);
    spl_msg_line(now - spl_t0);
}

void vga_splash_navidad(int si) { spl_navidad = si; }

void vga_splash(int pct, const char *msg)
{
    int W = (int)scr_w, H = (int)scr_h;
    int bs = H / 500 < 1 ? 1 : H / 500, ts = H / 190 < 2 ? 2 : H / 190, tw, ccols;
    const char *credits =
        "BASIC OS - Cosmos. Software libre con licencia GPL (ver LICENSES.md), BOS es una recreacion de el sistema de las C64 que por puro accidente "
        "termino siendo esto, agradecemos a: \"Nomura\" - El primer seguidor del proyecto en la comunidad de fcuba.net, "
        "\"Carlos J.\" Creador del proyecto, y al equipo de GNU Public License (GPL) por la licencia del sistema. Muchas Gracias";
    int ptop;

    (void)pct; (void)msg;
    if (!gfx)
        return;
    splash_on = 1;
    if (!splash_init) {
        splash_init = 1;
        spl_decode();
        sp_rect(0, 0, W, H, 0, 0, 0);
        spl_bs = bs;
        spl_d = H * 60 / 100;
        if (spl_d > SPL_MAXD) spl_d = SPL_MAXD;
        spl_a = spl_d / 25;
        spl_x0 = (W - spl_d) / 2;
        spl_y0 = H * 19 / 100;
        tw = sp_len("BOS  - BASIC OS") * 8 * ts;
        sp_text((W - tw) / 2, H * 3 / 100, "BOS  - BASIC OS", ts, 109, 88, 214);
        spl_msgx = 12 * bs;
        ccols = (W - 2 * spl_msgx) / (8 * bs);
        ptop = spl_y0 + spl_d + spl_a + 12 * bs;
        spl_msgy = H - 28 * bs;
        if (ptop + 16 * bs * ((sp_len(credits) / (ccols > 1 ? ccols : 1)) + 2) < spl_msgy)   /* si cabe */
            spl_wrap(credits, spl_msgx, ptop, ccols, bs);
        {   /* mezclar los mensajes (Fisher-Yates con el contador de ciclos como semilla) */
            u32 seed = (u32)(rdtsc() ^ (rdtsc() >> 17));
            int i, j;
            for (i = 0; i < SPL_NMSG; i++) spl_order[i] = (u8)i;
            for (i = SPL_NMSG - 1; i > 1; i--) {
                seed = seed * 1664525u + 1013904223u;
                j = 1 + (int)((seed >> 16) % (u32)i);
                { u8 tmp = spl_order[i]; spl_order[i] = spl_order[j]; spl_order[j] = tmp; }
            }
        }
        spl_t0 = plat_ms_now();
        spl_last = 0;
    }
    if (spl_img)
        vga_splash_tick();
}

/* deja la pantalla de carga al menos min_ms (la bandera ondea y se leen los mensajes); una tecla la salta */
void vga_splash_wait(int min_ms)
{
    if (!splash_on)
        return;
    while (plat_ms_now() - spl_t0 < (u32)min_ms) {
        vga_splash_tick();
        if (kbd_inkey())
            break;
        cpu_idle();                             /* hlt solo con reloj (64 bits); en 32 bits no hay interrupciones */
    }
}

/* mezcla dos pixeles de 32 bits: k = 0..256 (0 = a, 256 = b) */
static u32 spl_mix(u32 a, u32 b, u32 k)
{
    u32 rb = (((a & 0xFF00FFu) * (256 - k) + (b & 0xFF00FFu) * k) >> 8) & 0xFF00FFu;
    u32 g  = (((a & 0x00FF00u) * (256 - k) + (b & 0x00FF00u) * k) >> 8) & 0x00FF00u;
    return rb | g;
}

/* El negro de la pantalla de carga se difumina con el morado de la terminal, barriendo en diagonal desde la esquina
 * inferior derecha hasta la superior izquierda. Hace falta una copia de lo que habia (A) y de lo que va a quedar (T). */
static void spl_wipe(void)
{
    int W = (int)scr_w, H = (int)scr_h, y, x, soft = (W + H) / 6, dmax = W + H - 2;
    u32 bytes = (u32)pitch * (u32)H, nb = (2 * bytes + 0x1FFFFFFu) >> 25;
    u32 *A, *T;
    u32 t0, now, dur = 900;
    int prev = -soft;
    u64 mem;

    if (bpp != 32 || !(pitch & 3))
        if (bpp != 32) return;
    mem = ram_api(SPL_RAM_ALLOC, 0, nb, "SPLASH");
    if (!mem)
        return;
    A = (u32 *)(unsigned long)mem;
    T = A + bytes / 4;
    for (y = 0; y < H; y++) {                                  /* A = lo que se ve ahora */
        volatile u32 *src = (volatile u32 *)(fb + (u32)y * pitch);
        u32 *dst = A + (u32)y * (pitch / 4);
        for (x = 0; x < W; x++) dst[x] = src[x];
    }
    splash_on = 0;
    splash_init = 0;
    paint_border();                                            /* T = lo que va a quedar: la terminal */
    repaint_all();
    refresh();
    for (y = 0; y < H; y++) {
        volatile u32 *src = (volatile u32 *)(fb + (u32)y * pitch);
        u32 *dst = T + (u32)y * (pitch / 4);
        for (x = 0; x < W; x++) dst[x] = src[x];
    }
    for (y = 0; y < H; y++) {                                  /* y volver a poner la pantalla de carga debajo */
        volatile u32 *dst = (volatile u32 *)(fb + (u32)y * pitch);
        u32 *src = A + (u32)y * (pitch / 4);
        for (x = 0; x < W; x++) dst[x] = src[x];
    }
    vgpu_dirty(0, 0, W, H);
    t0 = plat_ms_now();
    for (;;) {
        int pos, dlo, dhi;
        now = plat_ms_now() - t0;
        if (now > dur) now = dur;
        pos = (int)((u64)now * (u32)(dmax + soft) / dur) - soft;      /* hasta donde el morado ya es del todo */
        dlo = prev < 0 ? 0 : prev;
        dhi = pos + soft > dmax ? dmax : pos + soft;
        for (y = 0; y < H; y++) {
            int dr = H - 1 - y, x0 = W - 1 - (dhi - dr), x1 = W - 1 - (dlo - dr);
            volatile u32 *dst = (volatile u32 *)(fb + (u32)y * pitch);
            const u32 *a = A + (u32)y * (pitch / 4), *t = T + (u32)y * (pitch / 4);
            if (x0 < 0) x0 = 0;
            if (x1 > W - 1) x1 = W - 1;
            for (x = x0; x <= x1; x++) {
                int d = (W - 1 - x) + dr;
                int k = d <= pos ? 256 : d >= pos + soft ? 0 : (pos + soft - d) * 256 / soft;
                dst[x] = k >= 256 ? t[x] : k <= 0 ? a[x] : spl_mix(a[x], t[x], (u32)k);
            }
        }
        vgpu_dirty(0, 0, W, H);
        prev = pos;
        if (now >= dur)
            break;
        cpu_idle();
    }
    for (y = 0; y < H; y++) {                                  /* por si algun redondeo dejo un pixel */
        volatile u32 *dst = (volatile u32 *)(fb + (u32)y * pitch);
        const u32 *t = T + (u32)y * (pitch / 4);
        for (x = 0; x < W; x++) dst[x] = t[x];
    }
    ram_api(SPL_RAM_FREE, mem, 0, 0);
}

/* ---- EEGS: los mensajes de la pantalla de carga, todos ----
 * En el arranque la bandera solo da tiempo a cinco ("Booting" y cuatro al azar), asi que de los que hay
 * la mayoria no los lee nadie nunca. EEGS vuelve a poner la B ondeando y los pasa en orden, uno por uno.
 * Cualquier tecla salta al siguiente, ESC se sale. Devuelve cuantos alcanzo a mostrar. */
int vga_eegs_total(void) { return SPL_NMSG; }
const char *vga_eegs_msg(int i) { return (i >= 0 && i < SPL_NMSG) ? spl_msgs[i] : 0; }

int vga_eegs(void)
{
    int i, salir = 0;
    if (!gfx)
        return 0;                                   /* sin graficos no hay bandera: BASIC los lista y ya */
    vga_splash(0, 0);                               /* arma la pantalla igual que en el arranque */
    if (!spl_img) { splash_on = 0; return 0; }
    for (i = 0; i < SPL_NMSG && !salir; i++) {
        u32 t0 = plat_ms_now();
        spl_fijo = i;
        spl_t0 = t0;                                /* la onda de la bandera empieza de nuevo con cada uno */
        spl_last = 0;
        for (;;) {
            vga_splash_tick();
            if (kbd_esc()) { salir = 1; break; }    /* ESC no llega por inkey: el teclado levanta una bandera */
            if (kbd_inkey()) break;                 /* cualquier otra tecla: el siguiente mensaje */
            if (plat_ms_now() - t0 >= 2600)
                break;
            cpu_idle();                             /* igual que vga_splash_wait */
        }
    }
    spl_fijo = -1;
    kbd_esc();                                      /* consumir el ESC de salida: que no le llegue a BASIC como BREAK */
    vga_splash_end();                               /* el barrido en diagonal devuelve la terminal */
    return i;
}

void vga_splash_end(void)
{
    if (!splash_on)
        return;
    if (spl_img)
        spl_wipe();
    splash_on = 0;
    splash_init = 0;
    if (spl_img) {
        ram_api(SPL_RAM_FREE, (u64)(unsigned long)spl_img, 0, 0);
        spl_img = 0;
    }
    paint_border();
    repaint_all();
    refresh();
}

/* modo "video de texto" para modulos de pantalla completa (YAAI):
 * op 0 = preparar (fondo blanco, texto negro) y devuelve cols | filas << 16
 * op 1 = pintar un cuadro de w x h caracteres centrado; op 2 = restaurar */
static int vid_fg, vid_bg, vid_bd;

int vga_vid(int op, const u8 *chars, int w, int h)
{
    int r, c, ox, oy;
    if (gui)
        return -1;
    if (op == 0) {
        vid_fg = fg_c; vid_bg = bg_c; vid_bd = border_c;
        vga_cursor_show(0);
        vga_set_fg(0);
        vga_set_bg(1);
        vga_set_border(1);
        vga_clear();
        return cols | (rows << 16);
    }
    if (op == 2) {
        vga_set_fg(vid_fg);
        vga_set_bg(vid_bg);
        vga_set_border(vid_bd);
        vga_clear();
        vga_cursor_show(1);
        return 0;
    }
    if (w > cols || h > rows)
        return -1;
    ox = (cols - w) / 2;
    oy = (rows - h) / 2;
    for (r = 0; r < h; r++)
        for (c = 0; c < w; c++)
            cells[(oy + r) * MAXC + ox + c] = CELL(chars[r * w + c], 0, 1);
    refresh();
    return 0;
}

void vga_init(void)
{
    const struct bootinfo *bi = BOOTINFO;
    int i;

    C = &con_all[0];
    C->ptxt = C->pgfx = NULL;
    C->used = 1;
    fg_c = 1;                            /* texto blanco */
    bg_c = 6;                            /* fondo azul */
    border_c = BORDE_TEMA;               /* el del tema: en MORADO, el azul claro del C64 */
    rev = 0;
    scale = 1;
    gdirty = 0;
    gfx = bi->gfx && bi->fb && (bi->bpp == 32 || bi->bpp == 24 || bi->bpp == 16);

    if (gfx) {
        scr_w = bi->w;
        scr_h = bi->h;
        pitch = bi->pitch;
        bpp = bi->bpp;
        fb = (volatile u8 *)(u64)bi->fb;
        rs = bi->rs; rp = bi->rp; gs = bi->gs; gp = bi->gp; bs = bi->bs; bp = bi->bp;
        if (!rs && !gs && !bs) {         /* BIOS sin informacion de mascaras */
            if (bpp == 16) { rs = 5; rp = 11; gs = 6; gp = 5; bs = 5; bp = 0; }
            else           { rs = 8; rp = 16; gs = 8; gp = 8; bs = 8; bp = 0; }
        }
        for (i = 0; i < 16; i++)
            pal[i] = rgb(c64rgb[i][0], c64rgb[i][1], c64rgb[i][2]);
        pal_tema();
        scale = scr_w >= 2880 ? 3 : (scr_w >= 1600 ? 2 : 1);
        cols = (int)(scr_w - 2 * BORDER * scale) / (8 * scale);
        rows = (int)(scr_h - 2 * BORDER * scale) / (16 * scale);
        if (cols > MAXC) cols = MAXC;
        if (rows > MAXR) rows = MAXR;
        x0 = (((int)scr_w - cols * 8 * scale) / 2) & ~1;
        y0 = ((int)scr_h - rows * 16 * scale) / 2;
    } else {
        cols = 80;
        rows = 25;
        x0 = y0 = 0;
        outb(0x3D4, 0x0A);               /* ocultar el cursor de hardware */
        outb(0x3D5, 0x20);
    }

    for (i = 0; i < MAXR * MAXC; i++)
        shown[i] = 0xFFFFFFFFu;       /* valor imposible: fuerza redibujar */
    mshow = 0;
    hl_lo = -1;
    sel_on = 0;
    mx = cols * 4;
    my = rows * 8;
    paint_border();
    vga_clear();
}

/* LETRA: tamano de la letra de la consola principal. s = 1..4 (pixeles por pixel de la fuente), 0 = automatico
 * (2 desde 1600 de ancho, 3 desde 2880). Si con ese tamano no caben 40x20 letras, se usa el mas grande que si.
 * Solo con video grafico y sin el escritorio abierto. Devuelve la escala que quedo, o -1 si no se puede. */
int vga_set_scale(int s)
{
    int sc, i;
    if (!gfx || gui || C != &con_all[0])
        return -1;
    sc = s > 0 ? (s > 4 ? 4 : s) : (scr_w >= 2880 ? 3 : (scr_w >= 1600 ? 2 : 1));
    while (sc > 1 && ((int)(scr_w - 2 * BORDER * sc) / (8 * sc) < 40 || (int)(scr_h - 2 * BORDER * sc) / (16 * sc) < 20))
        sc--;
    scale = sc;
    cols = (int)(scr_w - 2 * BORDER * scale) / (8 * scale);
    rows = (int)(scr_h - 2 * BORDER * scale) / (16 * scale);
    if (cols > MAXC) cols = MAXC;
    if (rows > MAXR) rows = MAXR;
    x0 = (((int)scr_w - cols * 8 * scale) / 2) & ~1;
    y0 = ((int)scr_h - rows * 16 * scale) / 2;
    for (i = 0; i < MAXR * MAXC; i++)
        shown[i] = 0xFFFFFFFFu;       /* valor imposible: fuerza redibujar */
    mshow = 0;
    hl_lo = -1;
    sel_on = 0;
    mx = cols * 4;
    my = rows * 8;
    fill_rect(0, 0, scr_w, scr_h, borde_col());    /* lo de afuera de la cuadricula nueva */
    paint_border();
    vga_clear();
    return scale;
}

int vga_cols(void)  { return cols; }
int vga_row(void)   { return row; }
int vga_rows(void)  { return rows; }
int vga_is_gfx(void) { return gfx; }
int vga_width(void)  { return gfx ? (int)scr_w : 0; }
int vga_height(void) { return gfx ? (int)scr_h : 0; }
int vga_bpp(void)    { return gfx ? (int)bpp : 0; }

/* ---- graficos: PLOT / LINE (coordenadas logicas dentro del area de texto) ---- */

int vga_main_w(void) { return gfx ? con_all[0].ncol * 8 : 0; }
int vga_main_h(void) { return gfx ? con_all[0].nrow * 16 : 0; }
int vga_gfx_w(void) { return gfx ? cols * 8 : 0; }
int vga_gfx_h(void) { return gfx ? rows * 16 : 0; }

/* rectangulo en el plano de PLOT de la consola actual (modo escritorio) */
static void plane_rect(int x, int y, int w, int h, int c)
{
    int j, maxx = cols * 8, maxy = rows * 16;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > maxx) w = maxx - x;
    if (y + h > maxy) h = maxy - y;
    if (w <= 0 || h <= 0)
        return;
    for (j = 0; j < h; j++)
        memset(C->pgfx + (y + j) * C->stride + x, c, (size_t)w);
    if (C->dirty)
        C->dirty(C->user, x, y, w, h);
}

void vga_plot(int x, int y, int c)
{
    if (!gfx || x < 0 || y < 0 || x >= cols * 8 || y >= rows * 16)
        return;
    if (C->pgfx) {
        plane_rect(x, y, 1, 1, (c < 0 ? fg_c : c) & 15);
        return;
    }
    fill_rect((u32)(x0 + x * scale), (u32)(y0 + y * scale), (u32)scale, (u32)scale,
              pal[(c < 0 ? fg_c : c) & 255]);
    gdirty = 1;
}

void vga_hline(int x1, int x2, int y, int c)
{
    int t;
    if (!gfx || y < 0 || y >= rows * 16)
        return;
    if (x1 > x2) { t = x1; x1 = x2; x2 = t; }
    if (x1 < 0) x1 = 0;
    if (x2 >= cols * 8) x2 = cols * 8 - 1;
    if (x1 > x2)
        return;
    if (C->pgfx) {
        plane_rect(x1, y, x2 - x1 + 1, 1, (c < 0 ? fg_c : c) & 15);
        return;
    }
    fill_rect((u32)(x0 + x1 * scale), (u32)(y0 + y * scale), (u32)((x2 - x1 + 1) * scale),
              (u32)scale, pal[(c < 0 ? fg_c : c) & 255]);
    gdirty = 1;
}

/* ---- BMG (bmg.c): guardar/restaurar un rectangulo y pintar un sprite, en la consola actual ----
 * En una ventana del escritorio se trabaja sobre el plano de PLOT (un byte por pixel); a pantalla completa, sobre el
 * framebuffer (bytes crudos, con la escala). El rectangulo ya viene recortado a la pantalla. */
int vga_rect_bytes(int w, int h)
{
    if (C->pgfx)
        return w * h;
    return w * h * scale * scale * (int)(bpp / 8);
}

void vga_rect_get(int x, int y, int w, int h, u8 *buf)
{
    int j, s;
    if (!gfx) return;
    if (C->pgfx) {
        for (j = 0; j < h; j++, buf += w)
            memcpy(buf, C->pgfx + (y + j) * C->stride + x, (size_t)w);
        return;
    }
    mouse_hide();
    {
        u32 bytes = bpp / 8, rb = (u32)(w * scale) * bytes;
        for (j = 0; j < h * scale; j++, buf += rb) {
            const volatile u8 *p = fb + (u32)(y0 + y * scale + j) * pitch + (u32)(x0 + x * scale) * bytes;
            for (s = 0; s < (int)rb; s++) buf[s] = p[s];
        }
    }
}

void vga_rect_set(int x, int y, int w, int h, const u8 *buf)
{
    int j, s;
    if (!gfx) return;
    if (C->pgfx) {
        for (j = 0; j < h; j++, buf += w)
            memcpy(C->pgfx + (y + j) * C->stride + x, buf, (size_t)w);
        if (C->dirty) C->dirty(C->user, x, y, w, h);
        return;
    }
    mouse_hide();
    vgpu_dirty(x0 + x * scale, y0 + y * scale, w * scale, h * scale);
    {
        u32 bytes = bpp / 8, rb = (u32)(w * scale) * bytes;
        for (j = 0; j < h * scale; j++, buf += rb) {
            volatile u8 *p = fb + (u32)(y0 + y * scale + j) * pitch + (u32)(x0 + x * scale) * bytes;
            for (s = 0; s < (int)rb; s++) p[s] = buf[s];
        }
    }
    gdirty = 1;
}

/* pix: indices de color 0-15, 255 = transparente; stride = ancho de la fila en pix */
void vga_sprite(int x, int y, int w, int h, const u8 *pix, int stride)
{
    int i, j;
    if (!gfx) return;
    if (C->pgfx) {
        for (j = 0; j < h; j++) {
            u8 *d = C->pgfx + (y + j) * C->stride + x;
            const u8 *sp = pix + j * stride;
            for (i = 0; i < w; i++)
                if (sp[i] != 255) d[i] = sp[i] & 15;
        }
        if (C->dirty) C->dirty(C->user, x, y, w, h);
        return;
    }
    mouse_hide();
    for (j = 0; j < h; j++) {
        const u8 *sp = pix + j * stride;
        for (i = 0; i < w; i++)
            if (sp[i] != 255)
                fill_rect((u32)(x0 + (x + i) * scale), (u32)(y0 + (y + j) * scale), (u32)scale, (u32)scale, pal[sp[i]]);
    }
    gdirty = 1;
}

int vga_gui_active(void) { return gui; }

void vga_geom(struct vgeom *g)
{
    int i;
    g->fb = fb;
    g->pitch = pitch;
    g->bpp = bpp;
    g->x0 = x0;
    g->y0 = y0;
    g->scale = scale;
    g->w = gfx ? con_all[0].ncol * 8 : 0;
    g->h = gfx ? con_all[0].nrow * 16 : 0;
    for (i = 0; i < 256; i++)
        g->pal[i] = pal[i];
}

static void main_dirty(void *u, int x, int y, int w, int h)
{
    (void)u;
    fb_dirty(x, y, w, h);
}

#ifdef __x86_64__
/* Purple Display (0008): deja la consola del kernel sola, en morado y vacia. No pide memoria, no usa las capas del
 * escritorio ni espera a nadie: dibuja directo en el framebuffer, porque cualquiera de esas cosas puede ser la rota. */
void vga_panico(void)
{
    int i;
    splash_on = 0;
    gui = 0;
    mshow = 0;
    C = &con_all[0];
    C->ptxt = C->pgfx = NULL;
    C->cover = NULL;
    fg_c = 1; bg_c = 4; border_c = 4; rev = 0; gdirty = 0;
    sel_on = 0; hl_lo = hl_hi = -1;
    for (i = 0; i < MAXR * MAXC; i++) cells[i] = CELL(' ', 1, 4);
    row = col = 0;
    paint_border();
    refresh();
}
#endif

/* Modo escritorio: la consola del kernel pasa a dibujar en las capas 0 (texto) y 1 (PLOT);
 * lo que habia en pantalla se conserva debajo de las ventanas. Al salir se repinta tal cual. */
int vga_gui(int on)
{
    if (on) {
        int r, c;
        if (!gfx || fb_open() < 0)
            return -1;
        mouse_hide();
        sel_clear();
        vga_cursor_show(0);
        C = &con_all[0];
        C->ptxt = fb_layer(0);
        C->pgfx = fb_layer(1);
        C->stride = C->ncol * 8;
        C->dirty = main_dirty;
        for (r = 0; r < C->nrow; r++)
            for (c = 0; c < C->ncol; c++)
                draw_plane(r, c, C->ccells[r * MAXC + c]);
        gui = 1;
        mused = 1;
        fb_dirty(0, 0, C->ncol * 8, C->nrow * 16);
        fb_flush();
        fb_cursor_move(mx, my);
        fb_cursor_show(1);
    } else {
        fb_cursor_show(0);
        fb_close();
        gui = 0;
        borde_rgb = 0xFFFFFFFFu;            /* el anillo del fondo se va con el escritorio */
        C = &con_all[0];
        C->ptxt = C->pgfx = NULL;
        paint_border();
        repaint_all();
        refresh();
    }
    return 0;
}

/* ---- colores (numeros del C64) ---- */

void vga_set_fg(int c)
{
    fg_c = c & 15;
}

void vga_set_bg(int c)
{
    int r, k, old = bg_c;
    mouse_hide();
    sel_clear();
    bg_c = c & 15;
    for (r = 0; r < rows; r++)
        for (k = 0; k < cols; k++) {
            u32 v = cells[r * MAXC + k];
            if (CELL_B(v) == old)
                cells[r * MAXC + k] = CELL(CELL_G(v), CELL_F(v), bg_c);
        }
    refresh();
}

void vga_set_border(int c)
{
    border_c = c == BORDE_TEMA ? c : c & 15;
    paint_border();
    refresh();
}

int vga_get_fg(void)     { return fg_c; }
int vga_get_bg(void)     { return bg_c; }
int vga_get_border(void) { return border_c == BORDE_TEMA ? 14 : border_c; }

void vga_setcolor(int fg, int bg)
{
    vga_set_fg(fg);
    vga_set_bg(bg);
}

int vga_col(void)
{
    return col;
}

/* ---- cursor: bloque que invierte los colores de la celda ---- */

void vga_cursor_show(int on)
{
    int c = col < cols ? col : cols - 1;
    u32 v = cells[row * MAXC + c];
    if (on)
        v = CELL(CELL_G(v), CELL_B(v), CELL_F(v));          /* inverso: tinta y fondo al reves */
    draw_value(row, c, v);
    shown[row * MAXC + c] = v;
}


/* ---- raton: cursor de bloque, seleccion con arrastre y pegado (estilo consola BSD) ---- */


static u32 swapnib(u32 v)                                   /* intercambia tinta y fondo */
{
    return CELL(CELL_G(v), CELL_B(v), CELL_F(v));
}

static void toggle_range(int lo, int hi)
{
    int i;
    for (i = lo; i <= hi; i++) {
        int k = (i / cols) * MAXC + i % cols;
        cells[k] = swapnib(cells[k]);
    }
}

static void sel_clear(void)
{
    if (hl_lo >= 0) {
        toggle_range(hl_lo, hl_hi);
        hl_lo = -1;
        refresh();
    }
    sel_on = 0;
}

static void sel_update(void)
{
    int lo = sel_a < sel_b ? sel_a : sel_b, hi = sel_a < sel_b ? sel_b : sel_a;
    if (hl_lo >= 0)
        toggle_range(hl_lo, hl_hi);
    toggle_range(lo, hi);
    hl_lo = lo;
    hl_hi = hi;
    refresh();
}

static void mouse_hide(void)
{
    if (mshow) {
        int i = mr * MAXC + mc;
        draw_value(mr, mc, cells[i]);
        shown[i] = cells[i];
        mshow = 0;
    }
}

static void mouse_draw(void)
{
    int i;
    u16 v;
    mr = my / 16;
    mc = mx / 8;
    i = mr * MAXC + mc;
    v = swapnib(cells[i]);
    draw_value(mr, mc, v);
    shown[i] = v;
    mshow = 1;
}

static void sel_copy(void)
{
    int i, n = 0, last = 0;
    clip_n = 0;
    for (i = hl_lo; i <= hl_hi && n < (int)sizeof clip - 2; i++) {
        u8 ch = (u8)(cells[(i / cols) * MAXC + i % cols] & 0xFF);
        if (ch >= 32 && !(ch >= 128 && ch < 160)) {
            clip[n++] = ch;
            if (ch != ' ')
                last = n;
        } else {
            clip[n++] = ' ';
        }
        if (i % cols == cols - 1 && i < hl_hi) {   /* fin de fila: recortar espacios */
            n = last;
            clip[n++] = '\n';
            last = n;
        }
    }
    clip_n = last;
}

/* botones apretados desde la ultima lectura: si un clic entero (apretar y soltar) cae entre dos lecturas -- una
 * ventana lenta como el C64 o DOOM tarda mas que el clic en pintar su cuadro --, la siguiente lectura lo ve apretado
 * y la de despues, suelto. Sin esto la X de esas ventanas "no hacia caso". */
static int mlatch;

void vga_mouse(int dx, int dy, int btn)
{
    int old = mbtn, cell, k;

    mlatch |= btn & ~old;

    if (gui) {                                  /* escritorio: solo seguir posicion y botones */
        mx += dx * 2;
        my += dy * 2;
        if (mx < 0) mx = 0;
        if (my < 0) my = 0;
        if (mx > con_all[0].ncol * 8 - 1) mx = con_all[0].ncol * 8 - 1;     /* tamano de la pantalla, no de la ventana actual */
        if (my > con_all[0].nrow * 16 - 1) my = con_all[0].nrow * 16 - 1;
        mbtn = btn;
        fb_cursor_move(mx, my);
        return;
    }
    mouse_hide();
    mused = 1;
    mx += dx * 2;
    my += dy * 2;
    if (mx < 0) mx = 0;
    if (my < 0) my = 0;
    if (mx > cols * 8 - 1) mx = cols * 8 - 1;
    if (my > rows * 16 - 1) my = rows * 16 - 1;
    mbtn = btn;
    cell = (my / 16) * cols + mx / 8;

    if ((btn & 1) && !(old & 1)) {              /* boton izquierdo: empieza la seleccion */
        sel_clear();
        sel_on = 1;
        sel_a = sel_b = cell;
        sel_update();
    } else if ((btn & 1) && sel_on && cell != sel_b) {
        sel_b = cell;
        sel_update();
    } else if (!(btn & 1) && (old & 1) && sel_on) { /* soltar: copiar */
        sel_on = 0;
        sel_copy();
    }
    if ((btn & 6) && !(old & 6))                /* derecho o central: pegar */
        for (k = 0; k < clip_n; k++)
            kbd_inject(clip[k]);
    mouse_draw();
}

int vga_mouse_get(int what)
{
    if (!mused) {
        if (what == 2)
            return 0;
    }
    if (what == 2) {
        int b = mbtn | mlatch;
        mlatch = 0;
        return b;
    }
    return what == 0 ? mx : my;
}

/* ---- salida ---- */

static void newline(void)
{
    col = 0;
    row++;
    rev = 0;
    if (row >= rows)
        scroll();
}

/* Estado del decodificador de UTF-8: la consola recibe byte a byte, asi que hay que juntar la
 * secuencia (2 a 4 bytes) antes de poder traducirla a un glifo. Si llega algo que no cuadra, se
 * suelta tal cual: asi el texto de 8 bits de toda la vida sigue saliendo igual. */
static unsigned u8_acc, u8_falta, u8_min;

/* Fuente del logo encendida: lo que se escriba a partir de ahora usa font_bos. Se conmuta con
 * Alt+B desde el teclado, o desde el codigo con vga_fuente(). No cambia lo ya escrito. */
static int fuente_bos;

/* Parser de (CHR-nombre). Se va guardando lo que llega mientras parezca uno; si acaba en ')' y
 * el nombre existe, sale el glifo; si no, se suelta todo tal cual y no se pierde texto. */
static char nom_buf[24];
static int  nom_n = -1;                  /* -1 = no estamos dentro de un (CHR- */
static int  nom_off;                     /* 1 = soltando el buffer: no volver a parsear */

static int nom_igual(const char *a, const char *b, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y) return 0;
    }
    return b[n] == 0;
}

int  vga_fuente(int on) { int p = fuente_bos; if (on >= 0) fuente_bos = on ? 1 : 0; return p; }

void vga_putc(char ch)
{
    u8 c = (u8)ch;
    unsigned g_dir = 0;                     /* != 0: indice de glifo completo (mas de 8 bits) */

    /* ---- (CHR-nombre): atajo para los caracteres propios, para no recordar numeros ----
     * Se va guardando mientras la cosa pueda ser un nombre. Al cerrar el parentesis, si el
     * nombre existe sale su glifo; si no, se suelta lo guardado tal cual. Nunca se come texto. */
    if (!nom_off) {
        if (nom_n >= 0) {
            if (nom_n < (int)sizeof nom_buf - 1)
                nom_buf[nom_n++] = (char)c;
            if (c == ')') {
                unsigned i;
                for (i = 0; i < sizeof chr_nom / sizeof chr_nom[0]; i++)
                    if (nom_igual(nom_buf + 5, chr_nom[i].nom, nom_n - 6)) {
                        nom_n = -1;
                        g_dir = chr_nom[i].g;
                        goto pintar;        /* nombre reconocido */
                    }
            }
            /* sigue siendo posible? "(CHR-" y luego letras, digitos o '-' */
            if (nom_n <= 5) {
                static const char pref[] = "(CHR-";
                char a = nom_buf[nom_n - 1], b = pref[nom_n - 1];
                if (a >= 'a' && a <= 'z') a = (char)(a - 32);
                if (a == b) return;
            } else if (c != ')' &&
                       ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                        (c >= '0' && c <= '9') || c == '-')) {
                return;
            }
            {                               /* no cuajo: soltar lo guardado y seguir */
                int i, n = nom_n;
                nom_n = -1;
                nom_off = 1;
                for (i = 0; i < n; i++)
                    vga_putc(nom_buf[i]);
                nom_off = 0;
                return;
            }
        }
        if (c == '(') {                     /* quiza empieza un (CHR-...) */
            nom_buf[0] = '(';
            nom_n = 1;
            return;
        }
    }
pintar:

    {
        int ya = 0;                             /* 1 = 'c' ya es un glifo traducido, no un byte crudo */
        if (u8_falta) {                         /* a media secuencia UTF-8 */
            if ((c & 0xC0) == 0x80) {
                u8_acc = (u8_acc << 6) | (c & 0x3F);
                if (--u8_falta)
                    return;
                { unsigned g = u8_acc >= u8_min ? cp437_de(u8_acc) : 0;
                  if (g > 0xFF) { g_dir = g; c = '?'; }   /* banco propio: el indice va entero */
                  else c = (u8)(g ? g : '?'); }           /* sin glifo en ninguna fuente: '?' */
                u8_acc = 0;
                ya = 1;                         /* OJO: sin esto, un glifo como 0xC4 volveria a
                                                 * entrar abajo como "inicio de secuencia" y se
                                                 * comeria a si mismo (las lineas desaparecian). */
            } else {                            /* secuencia rota: se olvida y sigue este byte */
                u8_falta = 0;
                u8_acc = 0;
            }
        }
        if (!ya && c >= 0xC2 && c <= 0xF4) {    /* arranque de secuencia (0xC0 y 0xC1 no valen) */
            if (c < 0xE0)      { u8_acc = c & 0x1F; u8_falta = 1; u8_min = 0x80; }
            else if (c < 0xF0) { u8_acc = c & 0x0F; u8_falta = 2; u8_min = 0x800; }
            else               { u8_acc = c & 0x07; u8_falta = 3; u8_min = 0x10000; }
            return;
        }
    }

    if (!C->ptxt) {
        mouse_hide();
        sel_clear();
    }

    switch (c) {
    case '\n': newline(); break;
    case '\r': col = 0; break;
    case '\b':
        if (col > 0) {
            col--;
            put_cell(row, col, blank_cell());
        } else if (row > 0) {
            row--;
            col = cols - 1;
            put_cell(row, col, blank_cell());
        }
        break;
    case '\t': {
        int n = 8 - (col % 8);
        while (n--)
            vga_putc(' ');
        return;
    }
    case 147: vga_clear(); return;                      /* limpiar pantalla */
    case 19:  row = col = 0; break;                     /* home */
    case 17:  if (row < rows - 1) row++; else scroll(); break;
    case 145: if (row > 0) row--; break;
    case 29:  if (col < cols - 1) col++; break;
    case 157: if (col > 0) col--; break;
    case 18:  rev = 1; break;
    case 146: rev = 0; break;
    case 5:   fg_c = 1;  break;     case 28:  fg_c = 2;  break;
    case 30:  fg_c = 5;  break;     case 31:  fg_c = 6;  break;
    case 144: fg_c = 0;  break;     case 156: fg_c = 4;  break;
    case 158: fg_c = 7;  break;     case 159: fg_c = 3;  break;
    case 129: fg_c = 8;  break;     case 149: fg_c = 9;  break;
    case 150: fg_c = 10; break;     case 151: fg_c = 11; break;
    case 152: fg_c = 12; break;     case 153: fg_c = 13; break;
    case 154: fg_c = 14; break;     case 155: fg_c = 15; break;
    default:
        if (c < 32 || (c >= 128 && c < 160))
            break;                                      /* control sin efecto */
        if (col >= cols) {
            col = 0;
            row++;
            if (row >= rows)
                scroll();
        }
        {
            int f = rev ? bg_c : fg_c, b = rev ? fg_c : bg_c;
            unsigned g = g_dir ? g_dir : (c | (fuente_bos ? GF_BOS : 0));
            put_cell(row, col, CELL(g, f, b));
            col++;
            if (es_ancho(g)) {           /* kana: su mitad derecha va en la celda siguiente */
                if (col >= cols) { col = 0; row++; if (row >= rows) scroll(); }
                put_cell(row, col, CELL(g + 1, f, b));
                col++;
            }
        }
        break;
    }
}

void vga_locate(int c, int r)
{
    if (c < 0) c = 0;
    if (r < 0) r = 0;
    if (c >= cols) c = cols - 1;
    if (r >= rows) r = rows - 1;
    col = c;
    row = r;
}

void vga_puts(const char *s)
{
    while (*s)
        vga_putc(*s++);
}

/* ---- consolas de las ventanas de terminal ---- */

static void con_blank(struct con *k)
{
    int i;
    u32 b = CELL(' ', k->cfg, k->cbg);
    for (i = 0; i < MAXR * MAXC; i++) {
        k->ccells[i] = b;
        k->cshown[i] = 0xFFFFFFFFu;       /* valor imposible: fuerza redibujar */
    }
}

int vga_con_attach(int id, u8 *txt, u8 *gfxp, int stride, int ncols, int nrows, con_dirty_fn cb, void *user)
{
    struct con *k, *save = C;
    if (id < 1 || id >= NCON || !gfx)
        return -1;
    k = &con_all[id];
    k->used = 1;
    k->cfg = 1;
    k->cbg = 6;
    k->crev = 0;
    k->crow = k->ccol = 0;
    k->ncol = ncols > MAXC ? MAXC : ncols;
    k->nrow = nrows > MAXR ? MAXR : nrows;
    k->ptxt = txt;
    k->pgfx = gfxp;
    k->stride = stride;
    k->dirty = cb;
    k->user = user;
    con_blank(k);
    C = k;
    refresh();
    C = save;
    return 0;
}

void vga_con_detach(int id)
{
    if (id < 1 || id >= NCON)
        return;
    con_all[id].used = 0;
    con_all[id].ptxt = con_all[id].pgfx = NULL;
    if (C == &con_all[id])
        C = &con_all[0];
}

void vga_con_select(int id)
{
    if (id >= 0 && id < NCON && con_all[id].used)
        C = &con_all[id];
}

/* ---- consolas virtuales de pantalla completa: F1 = BASIC de anillo 0, F2 = BASIC de anillo 3 ----
 * La 0 es la del kernel y la VC3 la del BASIC de anillo 3. Las dos escriben directo en el framebuffer,
 * cada una con su rejilla de texto, asi que cambiar es seleccionar y repintar. Lo dibujado con PLOT en
 * anillo 0 NO se guarda (el kernel no tiene copia de la pantalla): al volver se repinta el texto. El de
 * anillo 3 si conserva lo suyo, porque dibuja en su propia superficie (abajo) y se vuelve a volcar. */
int vga_vc_open(void)
{
    struct con *k = &con_all[VC3];
    if (!gfx)
        return -1;
    if (!k->used) {
        k->used = 1;
        k->ncol = con_all[0].ncol;
        k->nrow = con_all[0].nrow;
        k->cfg = 1;
        k->cbg = 6;
        k->crev = 0;
        k->crow = k->ccol = 0;
        k->ptxt = k->pgfx = NULL;
        k->stride = 0;
        k->dirty = NULL;
        k->user = NULL;
        con_blank(k);
    }
    return 0;
}

void vga_vc_select(int which)
{
    struct con *k = &con_all[which ? VC3 : 0];
    int i;
    if (!gfx || gui || C == k || !k->used)
        return;
    mouse_hide();
    for (i = 0; i < MAXR * MAXC; i++)
        k->cshown[i] = 0xFFFFFFFFu;       /* valor imposible: fuerza redibujar */
    C = k;
    gdirty = 0;
    refresh();
}

int vga_vc_current(void) { return C == &con_all[VC3]; }
int vga_vc_ready(void)   { return gfx && !gui && con_all[VC3].used; }

/* ---- superficie de graficos del BASIC de anillo 3 ----
 * Un proceso de anillo 3 no puede tocar el framebuffer (es del kernel) y un syscall por pixel haria
 * inservible un bucle de PLOT. Asi que el kernel le presta una superficie de UN BYTE POR PIXEL (indice de
 * color 0-15, 255 = transparente), se la mapea en su espacio y el programa escribe ahi directo, sin pasar
 * por el kernel. Cuando quiere verlo pide un volcado del rectangulo que cambio (syscall 405). */
static u8 *g3buf;
static int g3w, g3h;

int vga_gfx3_setup(u8 *buf, int *w, int *h)
{
    if (!gfx)
        return -1;
    g3w = con_all[0].ncol * 8;
    g3h = con_all[0].nrow * 16;
    if (buf && buf != g3buf)
        memset(buf, 255, (size_t)g3w * (size_t)g3h);     /* solo al prestarla por primera vez */
    g3buf = buf;
    if (w) *w = g3w;
    if (h) *h = g3h;
    return 0;
}

unsigned vga_gfx3_bytes(void)
{
    return (unsigned)(con_all[0].ncol * 8) * (unsigned)(con_all[0].nrow * 16);
}

void vga_gfx3_blit(int x, int y, int w, int h)
{
    int i, j;
    if (!gfx || !g3buf || C != &con_all[VC3])
        return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > g3w) w = g3w - x;
    if (y + h > g3h) h = g3h - y;
    if (w <= 0 || h <= 0)
        return;
    if (scale == 1 && bpp == 32) {                      /* camino rapido: un u32 por pixel */
        vgpu_dirty(x0 + x, y0 + y, w, h);
        for (j = 0; j < h; j++) {
            const u8 *sp = g3buf + (size_t)(y + j) * (size_t)g3w + x;
            volatile u32 *d = (volatile u32 *)(fb + (u32)(y0 + y + j) * pitch + (u32)(x0 + x) * 4);
            for (i = 0; i < w; i++)
                if (sp[i] != 255)
                    d[i] = pal[sp[i]];
        }
        gdirty = 1;
        return;
    }
    for (j = 0; j < h; j++) {
        const u8 *sp = g3buf + (size_t)(y + j) * (size_t)g3w + x;
        for (i = 0; i < w; i++)
            if (sp[i] != 255)
                fill_rect((u32)(x0 + (x + i) * scale), (u32)(y0 + (y + j) * scale),
                          (u32)scale, (u32)scale, pal[sp[i]]);
    }
    gdirty = 1;
}


void vga_con_resize(int id, int ncols, int nrows)
{
    struct con *k, *save = C;
    int r, c, delta;
    if (id < 1 || id >= NCON || !con_all[id].used)
        return;
    k = &con_all[id];
    if (ncols < 4) ncols = 4;
    if (nrows < 2) nrows = 2;
    if (ncols > MAXC) ncols = MAXC;
    if (nrows > MAXR) nrows = MAXR;
    C = k;
    if (k->crow >= nrows) {                       /* el cursor quedaria fuera: subir el texto */
        delta = k->crow - nrows + 1;
        for (r = 0; r + delta < MAXR; r++)
            for (c = 0; c < MAXC; c++)
                k->ccells[r * MAXC + c] = k->ccells[(r + delta) * MAXC + c];
        k->crow -= delta;
    }
    {
        u32 b = CELL(' ', k->cfg, k->cbg);
        for (r = 0; r < MAXR; r++)
            for (c = 0; c < MAXC; c++)
                if (r >= nrows || c >= ncols || r >= k->nrow || c >= k->ncol) {
                    if (r >= k->nrow || c >= k->ncol)
                        k->ccells[r * MAXC + c] = b;      /* lo que aparece nuevo, en blanco */
                }
    }
    k->ncol = ncols;
    k->nrow = nrows;
    if (k->ccol >= ncols)
        k->ccol = ncols - 1;
    for (r = 0; r < MAXR * MAXC; r++)
        k->cshown[r] = 0xFFFFFFFFu;
    refresh();
    C = save;
}

void vga_con_putc(int id, int ch)
{
    struct con *save = C;
    if (id < 0 || id >= NCON || !con_all[id].used)
        return;
    C = &con_all[id];
    vga_putc((char)ch);
    C = save;
}

void vga_con_cursor(int id, int on)
{
    struct con *save = C;
    if (id < 0 || id >= NCON || !con_all[id].used)
        return;
    C = &con_all[id];
    vga_cursor_show(on);
    C = save;
}
