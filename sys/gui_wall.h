/* gui_wall.h - fondos con imagen: PNG, JPG, BMP y GIF animado (carpeta FONDOS de cualquier disco).
 * La imagen se decodifica con stb_image (guiimg.c) en un banco de RAM prestado, se escala para cubrir la
 * pantalla (recortando lo que sobre), se pasa al cubo de color con tramado y se guarda cuadro por cuadro en
 * bancos de 32 MB que el escritorio suelta al cerrar o al cambiar de fondo. Se incluye desde gui.c. */

unsigned char *guiimg_decode(const unsigned char *data, int len, unsigned char *heap, unsigned long cap,
                             int *w, int *h, int *frames, int **delays);

#define WALL_WHO   "ESCRITORIO"
#define WALL_MAXF  96                   /* cuadros como mucho (un GIF mas largo se salta cuadros) */
#define WALL_MAXB  4                    /* bancos de 32 MB para los cuadros ya convertidos */
static u8 *wall_fr[WALL_MAXF];
static int wall_dl[WALL_MAXF];
static int wall_n, wall_cur;
static unsigned wall_last;
static unsigned long long wall_bank[WALL_MAXB];
static int wall_nb;
static char wall_spec[64];
static const char *wall_err;

static void wall_free(void)
{
    int i;
    for (i = 0; i < wall_nb; i++)
        if (wall_bank[i])
            K->ram(RAM_FREE, wall_bank[i], 0, WALL_WHO);
    wall_nb = 0;
    wall_n = 0;
    wall_cur = 0;
}

/* tablas del tramado: valor (0-255) y umbral (0-15) -> parte del indice del cubo */
static u8 lut_r[256 * 16], lut_g[256 * 16], lut_b[256 * 16];
static void wall_luts(void)
{
    int v, t;
    for (v = 0; v < 256; v++)
        for (t = 0; t < 16; t++) {
            int q = v * 5 / 255 + (((v * 5) % 255) * 16 / 255 > t), qb = v * 4 / 255 + (((v * 4) % 255) * 16 / 255 > t);
            if (q > 5) q = 5;
            if (qb > 4) qb = 4;
            lut_r[v * 16 + t] = (u8)(q * 30);
            lut_g[v * 16 + t] = (u8)(q * 5);
            lut_b[v * 16 + t] = (u8)qb;
        }
}

static int wall_load(const char *spec)
{
    unsigned long long bsz = K->ram(RAM_INFO, 0, 2, 0), dec = 0;
    int nd = 2, len, w, h, frames, *delays, i, fs, per, want, x, y;
    unsigned total = 0;
    u8 *pix, *base;
    static int xs[4096];

    wall_free();
    wall_err = 0;
    if (!bsz || SW > 4096) { wall_err = "sin memoria"; return -1; }
    while (nd > 0 && !(dec = K->ram(RAM_ALLOC, 0, (unsigned)nd, WALL_WHO)))
        nd--;
    if (!dec) { wall_err = "sin memoria"; return -1; }
    base = (u8 *)(unsigned long)dec;
    len = K->read(spec, (char *)base, (int)(bsz / 2), &total);
    if (len <= 0 || total > (unsigned)len) {
        K->ram(RAM_FREE, dec, 0, WALL_WHO);
        wall_err = len <= 0 ? "no se pudo leer" : "imagen muy grande";
        return -1;
    }
    {
        unsigned long off = ((unsigned long)len + 4095) & ~4095ul;
        pix = guiimg_decode(base, len, base + off, (unsigned long)(bsz * (unsigned)nd) - off, &w, &h, &frames, &delays);
    }
    if (!pix || w <= 0 || h <= 0 || frames <= 0) {
        K->ram(RAM_FREE, dec, 0, WALL_WHO);
        wall_err = "formato no soportado o muy grande";
        return -1;
    }
    /* cuantos cuadros caben */
    fs = SW * SH;
    per = (int)(bsz / (unsigned)fs);
    want = frames < WALL_MAXF ? frames : WALL_MAXF;
    if (want > per * WALL_MAXB) want = per * WALL_MAXB;
    while (wall_nb * per < want) {
        unsigned long long b = K->ram(RAM_ALLOC, 0, 1, WALL_WHO);
        if (!b) break;
        wall_bank[wall_nb++] = b;
    }
    if (wall_nb * per < want) want = wall_nb * per;
    if (want <= 0) { K->ram(RAM_FREE, dec, 0, WALL_WHO); wall_free(); wall_err = "sin memoria"; return -1; }
    /* escala para cubrir la pantalla */
    {
        long long sx = (long long)SW * 65536 / w, sy = (long long)SH * 65536 / h, s = sx > sy ? sx : sy;
        int dw = (int)((long long)w * s >> 16), dh = (int)((long long)h * s >> 16), ox = (SW - dw) / 2, oy = (SH - dh) / 2;
        if (dw < 1) dw = 1;
        if (dh < 1) dh = 1;
        for (x = 0; x < SW; x++) {
            int v = (int)((long long)(x - ox) * w / dw);
            xs[x] = v < 0 ? 0 : (v >= w ? w - 1 : v);
        }
        for (i = 0; i < want; i++) {
            int src = (int)((long long)i * frames / want), nxt = (int)((long long)(i + 1) * frames / want), d = 0, k;
            const u8 *fp = pix + (unsigned long)src * w * h * 4;
            u8 *o = (u8 *)(unsigned long)wall_bank[i / per] + (unsigned long)(i % per) * fs;
            for (k = src; k < nxt && delays; k++) d += delays[k] > 0 ? delays[k] : 100;
            wall_fr[i] = o;
            wall_dl[i] = delays ? (d < 20 ? 20 : d) : 0;
            for (y = 0; y < SH; y++) {
                int v = (int)((long long)(y - oy) * h / dh);
                const u8 *row;
                const u8 *by = bayer4 + ((y & 3) << 2);
                if (v < 0) v = 0;
                if (v >= h) v = h - 1;
                row = fp + (unsigned long)v * w * 4;
                for (x = 0; x < SW; x++) {
                    const u8 *p = row + xs[x] * 4;
                    int t = by[x & 3];
                    if (p[3] < 128)
                        o[x] = CUBE0;
                    else
                        o[x] = (u8)(CUBE0 + lut_r[p[0] * 16 + t] + lut_g[p[1] * 16 + t] + lut_b[p[2] * 16 + t]);
                }
                o += SW;
            }
        }
    }
    K->ram(RAM_FREE, dec, 0, WALL_WHO);
    wall_n = want;
    wall_cur = 0;
    wall_last = K->ms();
    {
        int k = 0;
        while (spec[k] && k < (int)sizeof wall_spec - 1) { wall_spec[k] = spec[k]; k++; }
        wall_spec[k] = 0;
    }
    return 0;
}

static void wall_draw(void)
{
    int y;
    if (!wall_n) {
        d_rect(cl_x0, cl_y0, cl_x1 - cl_x0, cl_y1 - cl_y0, SP_DARK);
        return;
    }
    for (y = cl_y0; y < cl_y1; y++)
        memcpy(desk + y * SW + cl_x0, wall_fr[wall_cur] + y * SW + cl_x0, (unsigned)(cl_x1 - cl_x0));
}

/* GIF animado: 1 = cambio de cuadro */
static int wall_tick(unsigned now)
{
    if (wall_n < 2 || now - wall_last < (unsigned)wall_dl[wall_cur])
        return 0;
    wall_last = now;
    wall_cur = (wall_cur + 1) % wall_n;
    return 1;
}
