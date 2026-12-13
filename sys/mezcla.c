/* mezcla.c - MEZCLA.APP: el gestor de audio de BASIC-OS, al estilo de pavucontrol. Hecho con WTK.
 *
 * Una fila por proceso con sonido. Cada uno lleva su IPA (Identificacion de Proceso de Audio):
 *   00000  el sistema: lo que mezcla el propio kernel (BEEP, SOUND, las pistas del CD, los .BVC de PLAY)
 *   00001+ los programas que abren un flujo en vivo (MPLAY, DOOM, NETSURF, COSMOS...), por orden de llegada
 *
 * De cada fila se ve el nombre, el IPA, a que frecuencia va el flujo, un medidor con el pico de lo que esta
 * sonando ahora mismo y un deslizador de volumen de 0 a 16. El 0 es mudo.
 * Nada de esto para ni reinicia el flujo: solo cambia la ganancia con la que el kernel lo mezcla.
 *
 * Todo pasa por K->stream (ver kapi.h, version 15): op 7 lee la fila n, op 8 cambia la ganancia de un IPA.
 * El gestor NO abre flujo propio, asi que el no sale en su propia lista.
 *
 * Raton: arrastrar el deslizador pone el volumen; el boton de la derecha silencia y devuelve.
 * Teclado: Tab cambia de control, flechas mueven el volumen, Espacio pulsa el boton de silencio.
 */
#include "sys/wtk.h"
#include "mod_head.h"

#define MAXF    8                       /* filas que caben de sobra (el kernel mezcla menos) */
#define FILA_H  34
#define TOP     22
#define MARGEN  8
#define VOL_MAX 16

static struct audio_ipa fil[MAXF];
static int nf;
static int antes[MAXF];                 /* volumen de antes de silenciar, por IPA */
static unsigned ipa_antes[MAXF];
static unsigned t_ultimo;

/* los controles de cada fila */
static int vol[MAXF], pico[MAXF];
static char t_nom[MAXF][16], t_ipa[MAXF][8], t_hz[MAXF][16], t_vol[MAXF][4];
static int c_nom[MAXF], c_ipa[MAXF], c_hz[MAXF], c_sl[MAXF], c_pk[MAXF], c_vol[MAXF], c_mute[MAXF];
static int c_vacio, c_cab;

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

static int fila_de(int id, const int *ids)
{
    int i;
    for (i = 0; i < MAXF; i++) if (ids[i] == id) return i;
    return -1;
}

/* relee lo que mezcla el kernel y lo pasa a los controles */
static void leer(void)
{
    int i;
    nf = 0;
    while (nf < MAXF && K->stream(7, &fil[nf], (unsigned)nf))
        nf++;
    for (i = 0; i < MAXF; i++) {
        int on = i < nf;
        wt_show(c_nom[i], on); wt_show(c_ipa[i], on); wt_show(c_hz[i], on); wt_show(c_sl[i], on);
        wt_show(c_pk[i], on); wt_show(c_vol[i], on); wt_show(c_mute[i], on);
        if (!on) continue;
        scopy(t_nom[i], fil[i].nom, (int)sizeof t_nom[i]);
        wt_text(c_nom[i], t_nom[i]);
        ipa_txt(fil[i].ipa, t_ipa[i]);
        wt_text(c_ipa[i], t_ipa[i]);
        wt_color(c_ipa[i], fil[i].ipa ? C_T_TEXTO : C_T_ACENTO, -1);
        { char *o = utoa(t_hz[i], fil[i].rate); scopy(o, " Hz", 4); }
        wt_text(c_hz[i], t_hz[i]);
        vol[i] = fil[i].gain;
        pico[i] = (int)(fil[i].pico > 32767u ? 32767u : fil[i].pico);
        utoa(t_vol[i], (unsigned)fil[i].gain);
        wt_text(c_vol[i], t_vol[i]);
        wt_text(c_mute[i], fil[i].gain ? "\x0e" : "X");          /* nota musical / mudo */
        wt_color(c_mute[i], C_T_TEXTO, fil[i].gain ? -1 : C_LRED);
    }
    wt_show(c_vacio, nf == 0);
    wt_redraw();
}

static void on_slider(int id)
{
    int i = fila_de(id, c_sl);
    if (i < 0 || i >= nf) return;
    poner(fil[i].ipa, vol[i]);
    leer();
}

static void on_mute(int id)
{
    int i = fila_de(id, c_mute), *g;
    if (i < 0 || i >= nf) return;
    g = antes_de(fil[i].ipa);
    if (fil[i].gain) { *g = fil[i].gain; poner(fil[i].ipa, 0); }
    else             { poner(fil[i].ipa, *g > 0 ? *g : VOL_MAX); }
    leer();
}

static void tick(void)
{
    unsigned now = K->ms();
    if (now - t_ultimo < 150)                   /* seis veces por segundo basta y no roba tiempo */
        return;
    t_ultimo = now;
    leer();
}

/* el deslizador y el medidor se estiran con la ventana; el numero y el boton van pegados a la derecha */
static void place(int W, int H)
{
    int i, bx = MARGEN + 150, bw = W - bx - MARGEN - 46;
    (void)H;
    if (bw < 40) bw = 40;
    for (i = 0; i < MAXF; i++) {
        int y = TOP + i * FILA_H;
        wt_move(c_sl[i], bx, y, bw, 16);
        wt_move(c_pk[i], bx + 6, y + 18, bw - 12, 6);
        wt_move(c_vol[i], bx + bw + 4, y, 16, 16);
        wt_move(c_mute[i], W - MARGEN - 22, y, 22, 20);
    }
}

static void build(void)
{
    int i;
    for (i = 0; i < MAXF; i++) { ipa_antes[i] = 0; antes[i] = VOL_MAX; }
    c_cab = wt_label(MARGEN, 4, "PROCESO        IPA     VOLUMEN");
    for (i = 0; i < MAXF; i++) {
        int y = TOP + i * FILA_H;
        c_nom[i] = wt_label(MARGEN, y + 2, "");
        c_ipa[i] = wt_label(MARGEN + 96, y + 2, "");
        c_hz[i] = wt_label(MARGEN, y + 18, "");
        wt_color(c_hz[i], C_T_TEXTO_DIS, -1);
        c_sl[i] = wt_slider(0, 0, 10, 16, &vol[i], VOL_MAX, on_slider);
        c_pk[i] = wt_progress(0, 0, 10, 6, &pico[i], 32767);
        wt_color(c_pk[i], C_T_TEXTO, C_LGREEN);
        c_vol[i] = wt_label(0, 0, "");
        c_mute[i] = wt_button(0, 0, 22, 20, "X", on_mute);
    }
    c_vacio = wt_label(MARGEN, TOP + 10, "No hay tarjeta de sonido.");
    wt_color(c_vacio, C_T_TEXTO_DIS, -1);
    wt_anchor(wt_label(MARGEN, 2, "TAB:CAMBIAR FLECHAS:VOL ESPACIO:MUDO"), WT_BOTTOM);
    place(wt_width(), wt_height());
    wt_on_resize(place);
    wt_on_tick(tick);
    leer();
}

int mod_main(const struct kapi *api)
{
    K = api;
    if (api->ver < 15)                          /* sin IPA no hay nada que gestionar */
        return 1;
    return wt_window("MEZCLA DE AUDIO", 340, 200, 1, build);
}
