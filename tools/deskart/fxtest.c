/* Prueba en Linux de los fondos de gui_fx.h: cc -O2 -I. tools/deskart/fxtest.c -o /tmp/fxtest && /tmp/fxtest FUENTE MODO T MS
 * Escribe /tmp/fx.ppm con la paleta del escritorio (aproximada para los colores del tema). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sys/ui.h"
#undef FONT
static u8 fontdata[4096];
#define FONT fontdata
static int SW = 1024, SH = 768;
static u8 *desk;
static int cl_x0, cl_y0, cl_x1, cl_y1;
static struct icon icons[8];
#define NITEMS 8
static unsigned palv[256];
static int fake_pal_set(int first, int n, const unsigned *rgb) { for (int i = 0; i < n; i++) palv[first + i] = rgb[i]; return n; }
static struct kapi fk;
static int isin(int a)
{
    int s;
    a &= 255;
    if (a < 128) { s = a * (128 - a); return s * 127 / 4096; }
    a -= 128; s = a * (128 - a); return -(s * 127 / 4096);
}
#include "sys/gui_fx.h"
static const unsigned c64[16] = { 0x000000,0xFFFFFF,0x883932,0x67B6BD,0x8B3F96,0x55A049,0x40318D,0xBFCE72,
    0x8B5429,0x574200,0xB86962,0x505050,0x787878,0x94E089,0x7869C4,0x9F9F9F };
int main(int argc, char **argv)
{
    const char *icn[8] = { "term", "pong", "calc", "files", "doom", "cosmos", "editor", "mezcla" };
    FILE *f = fopen(argv[1], "rb"); fread(fontdata, 1, 4096, f); fclose(f);
    int mode = atoi(argv[2]), t = atoi(argv[3]); unsigned ms = (unsigned)atoi(argv[4]);
    for (int i = 0; i < 8; i++) {
        char p[64], b[2048]; snprintf(p, 64, "icons/%s.icb", icn[i]);
        FILE *g = fopen(p, "rb"); if (!g) continue; int n = (int)fread(b, 1, sizeof b, g); fclose(g);
        icb_parse(&icons[i], b, n);
    }
    for (int i = 0; i < 16; i++) palv[i] = c64[i];
    for (int i = 16; i < 67; i++) palv[i] = 0xA0A0B0;
    palv[C_T_CARA] = 0xC0C0C8;
    fk.ver = 20; fk.pal_set = fake_pal_set; K = &fk;
    desk = calloc(SW, SH);
    cl_x0 = 0; cl_y0 = 0; cl_x1 = SW; cl_y1 = SH;
    pal_init(); fx_builtin.init();
    memset(desk, 0, SW * SH);
    /* la misma interfaz que usa el escritorio: un frame y luego franjas (aqui 4, una tras otra) */
    if ((mode >= 7 && mode <= 9) || mode >= 11) {
        int m = mode >= 11 ? mode - 11 + 3 : mode - 7, b;
        fx_builtin.frame(m, t, ms, 0);
        for (b = 0; b < 4; b++)
            fx_builtin.band(m, 0, SH * b / 4, SW, SH * (b + 1) / 4);
    }
    FILE *o = fopen("/tmp/fx.ppm", "wb"); fprintf(o, "P6 %d %d 255\n", SW, SH);
    for (int i = 0; i < SW * SH; i++) { unsigned v = palv[desk[i]]; fputc(v >> 16, o); fputc((v >> 8) & 255, o); fputc(v & 255, o); }
    fclose(o);
    return 0;
}
