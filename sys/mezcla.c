/* mezcla.c - MEZCLA.APP: el gestor de audio de BASIC-OS, al estilo de pavucontrol.
 *
 * Una fila por proceso con sonido. Cada uno lleva su IPA (Identificacion de Proceso de Audio):
 *   00000  el sistema: lo que mezcla el propio kernel (BEEP, SOUND, las pistas del CD, los .BVC de PLAY)
 *   00001+ los programas que abren un flujo en vivo (MPLAY, DOOM, NETSURF, COSMOS...), por orden de llegada
 *
 * De cada fila se ve el nombre, el IPA, a que frecuencia va el flujo, un medidor con el pico de lo que esta
 * sonando ahora mismo y una barra de volumen de 0 a 16 que se puede arrastrar con el raton. El 0 es mudo.
 * Nada de esto para ni reinicia el flujo: solo cambia la ganancia con la que el kernel lo mezcla.
 *
 * Todo pasa por K->stream (ver kapi.h, version 15): op 7 lee la fila n, op 8 cambia la ganancia de un IPA.
 * El gestor NO abre flujo propio, asi que el no sale en su propia lista.
 *
 * Raton: arrastrar sobre la barra pone el volumen; el boton de la izquierda silencia y devuelve.
 * Teclado: arriba/abajo cambia de fila, izquierda/derecha el volumen, M silencia, 0-9 pone un volumen fijo.
 */
#include "ui.h"
#include "mod_head.h"

#define MAXF    8                       /* filas que caben de sobra (el kernel mezcla menos) */
#define FILA_H  34
#define TOP     22
#define MARGEN  8
#define VOL_MAX 16

static struct audio_ipa fil[MAXF];
static int nf, sel, arrastra = -1;
static int antes[MAXF];                 /* volumen de antes de silenciar, por fila */
static unsigned ipa_antes[MAXF];
static int W, H;
static unsigned t_ultimo;

static int bar_x(void) { return MARGEN + 150; }
static int bar_w(void) { int w = W - bar_x() - MARGEN - 46; return w < 40 ? 40 : w; }

/* el volumen de antes de silenciar, guardado por IPA (las filas se mueven cuando entra o sale un programa) */
static int *antes_de(unsigned ipa)
{
    int i;
    for (i = 0; i < MAXF; i++)
        if (ipa_antes[i] == ipa) return &antes[i];
    for (i = 0; i < MAXF; i++)
        if (!ipa_antes[i]) { ipa_antes[i] = ipa; antes[i] = VOL_MAX; return &antes[i]; }
    ipa_antes[0] = ipa; antes[0] = VOL_MAX;
    return &antes[0];
}

static void leer(void)
{
    nf = 0;
    while (nf < MAXF && K->stream(7, &fil[nf], (unsigned)nf))
        nf++;
    if (sel >= nf) sel = nf ? nf - 1 : 0;
}

static void poner(unsigned ipa, int v)
{
    unsigned par[2];
    if (v < 0) v = 0;
    if (v > VOL_MAX) v = VOL_MAX;
    par[0] = ipa;
    par[1] = (unsigned)v;
    K->stream(8, par, 0);
}

/* "00000" con los ceros delante, como lo pidio Carlos */
static void ipa_txt(unsigned v, char *o)
{
    int i;
    for (i = 4; i >= 0; i--) { o[i] = (char)('0' + v % 10); v /= 10; }
    o[5] = 0;
}

/* Ojo con el fondo del texto: s_glyph pinta el fondo salvo si bg es NEGATIVO. Pasarle C_NONE (255) no es
 * "no pintes el fondo", es "pintalo con el indice transparente", y entonces cada letra agujerea la ventana
 * y se ve lo que haya debajo. Aqui siempre va -1. */
static void draw(struct wctx *c)
{
    struct surf S = surf_of(c);
    int i;
    W = c->w;
    H = c->h;
    s_rect(&S, 0, 0, W, H, C_T_CARA);
    s_text(&S, MARGEN, 4, "PROCESO        IPA     VOLUMEN", C_T_TEXTO, -1);
    s_rect(&S, MARGEN, TOP - 4, W - MARGEN * 2, 1, C_T_SOMBRA);

    if (!nf) {
        s_text(&S, MARGEN, TOP + 10, "No hay tarjeta de sonido.", C_T_TEXTO_DIS, -1);
        c->damage(c, 0, 0, W, H);
        return;
    }
    for (i = 0; i < nf; i++) {
        int y = TOP + i * FILA_H;
        int bx = bar_x(), bw = bar_w(), lleno, pk;
        char t[16];
        if (y + FILA_H > H)
            break;
        if (i == sel)
            s_rect(&S, MARGEN - 3, y - 2, W - MARGEN * 2 + 6, FILA_H - 2, C_T_RESALTE);
        s_text(&S, MARGEN, y + 2, fil[i].nom, C_T_TEXTO, -1);
        ipa_txt(fil[i].ipa, t);
        s_text(&S, MARGEN + 96, y + 2, t, fil[i].ipa ? C_T_TEXTO : C_T_ACENTO, -1);
        {   /* la frecuencia del flujo, debajo del nombre */
            char f[24];
            int k = 0;
            unsigned hz = fil[i].rate;
            utoa(f, hz);
            for (k = 0; f[k]; k++) ;
            f[k++] = ' '; f[k++] = 'H'; f[k++] = 'z'; f[k] = 0;
            s_text(&S, MARGEN, y + 18, f, C_T_TEXTO_DIS, -1);
        }
        /* barra de volumen */
        s_rect(&S, bx, y + 2, bw, 12, C_T_SOMBRA);
        s_frame(&S, bx, y + 2, bw, 12, C_T_SOMBRA2);
        lleno = fil[i].gain * (bw - 2) / VOL_MAX;
        if (lleno > 0)
            s_rect(&S, bx + 1, y + 3, lleno, 10, fil[i].gain ? C_T_ACENTO : C_T_SOMBRA);
        /* medidor: el pico de lo que suena ahora */
        s_rect(&S, bx, y + 18, bw, 6, C_T_SOMBRA);
        pk = (int)(fil[i].pico > 32767u ? 32767u : fil[i].pico) * (bw - 2) / 32767;
        if (pk > 0)
            s_rect(&S, bx + 1, y + 19, pk, 4, C_LGREEN);
        /* el numero y el boton de silencio */
        utoa(t, (unsigned)fil[i].gain);
        s_text(&S, bx + bw + 6, y + 2, t, C_T_TEXTO, -1);
        s_button(&S, W - MARGEN - 22, y + 2, 22, 20, fil[i].gain ? "\x0e" : "X",   /* nota musical / mudo */
                 fil[i].gain ? C_T_CARA : C_LRED, C_T_TEXTO, 0);
    }
    s_text(&S, MARGEN, H - 14, "FLECHAS: VOLUMEN   M: SILENCIO   0-9: FIJO", C_T_TEXTO_DIS, -1);
    c->damage(c, 0, 0, W, H);
}

static void frame(struct wctx *c)
{
    unsigned now = K->ms();
    if (now - t_ultimo < 150)                   /* seis veces por segundo basta y no roba tiempo */
        return;
    t_ultimo = now;
    leer();
    draw(c);
}

static void start(struct wctx *c)
{
    int i;
    for (i = 0; i < MAXF; i++) { ipa_antes[i] = 0; antes[i] = VOL_MAX; }
    leer();
    draw(c);
}
static void resize(struct wctx *c) { draw(c); }

static void silencio(int i)
{
    int *g = antes_de(fil[i].ipa);
    if (fil[i].gain) { *g = fil[i].gain; poner(fil[i].ipa, 0); }
    else             { poner(fil[i].ipa, *g > 0 ? *g : VOL_MAX); }
}

static void key(struct wctx *c, int k)
{
    if (!nf)
        return;
    if (k == 'A' - 64 || k == 0x48 || k == 'w' || k == 'W') { if (sel > 0) sel--; }          /* arriba */
    else if (k == 0x50 || k == 's' || k == 'S') { if (sel < nf - 1) sel++; }                 /* abajo */
    else if (k == 0x4B || k == 'a' || k == 'A') poner(fil[sel].ipa, fil[sel].gain - 1);      /* izquierda */
    else if (k == 0x4D || k == 'd' || k == 'D') poner(fil[sel].ipa, fil[sel].gain + 1);      /* derecha */
    else if (k == 'm' || k == 'M') silencio(sel);
    else if (k >= '0' && k <= '9') poner(fil[sel].ipa, (k - '0') * VOL_MAX / 9);
    else return;
    leer();
    draw(c);
}

static void mouse(struct wctx *c, int x, int y, int btn, int prev)
{
    int i = (y - TOP) / FILA_H;
    int bx = bar_x(), bw = bar_w();
    if ((btn & 1) && !(prev & 1)) {
        if (i >= 0 && i < nf) {
            sel = i;
            if (x >= W - MARGEN - 22 && x < W - MARGEN) { silencio(i); leer(); draw(c); return; }
            if (x >= bx && x < bx + bw) arrastra = i;
        }
    }
    if (arrastra >= 0 && arrastra < nf && (btn & 1)) {
        int v = (x - bx) * VOL_MAX / (bw > 1 ? bw - 1 : 1);
        poner(fil[arrastra].ipa, v);
        leer();
        draw(c);
        return;
    }
    if (!(btn & 1))
        arrastra = -1;
    if ((btn & 1) && !(prev & 1))
        draw(c);
}

static const struct wapp app = {
    "MEZCLA DE AUDIO", 340, 200, 260, 120, 1, start, frame, key, mouse, resize, 0
};

int mod_main(const struct kapi *api)
{
    K = api;
    if (api->ver < 15)                          /* sin IPA no hay nada que gestionar */
        return 1;
    K->wm_publish(&app);
    return MOD_WINAPP;
}
