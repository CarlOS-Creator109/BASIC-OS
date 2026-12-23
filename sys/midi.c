/* midi.c - MIDI.APP: reproductor de archivos .MID (General MIDI, tipo 0 y 1) en una ventana.
 * El sonido lo hace sys/midisyn.h (sintesis propia, sin bancos de sonido) y sale por el flujo de audio del kernel
 * (en MEZCLA aparece como "MIDI"). Se abre con doble clic en un .MID de ARCHIVOS (kapi 22: K->app_arg), o eligiendo
 * uno de la lista (los .MID de /MUSICA). Espacio = pausa. Hecha con WTK. GPL-3.0-or-later. */
#include "sys/wtk.h"
#include "mod_head.h"
#include "sys/midisyn.h"

#define MAXMID   (4u << 20)                 /* un .MID de hasta 4 MB (los normales pesan decenas de KB) */
#define TROZO    1024
#define MAXLISTA 32

static struct midisyn M;
static ms_u8 *dat;                          /* en un banco de RAM (los 4 MB no caben en la ranura del modulo) */
static unsigned long long banco;
static int abierto, pausa, snd_on, prog_v;
static short pcm[TROZO * 2];
static char ruta[100], nombre[40], tiempo[40], estado[80];
static int c_tiempo, c_estado, c_pausa, c_lista, c_prog;

static char lista_txt[MAXLISTA][16], lista_ruta[MAXLISTA][48];
static const char *lista_items[MAXLISTA];
static int nlista, lista_sel = -1;
static char carpeta[24];

static const char *const carpetas[] = { "HD0.1:/MUSICA", "HD0:/MUSICA", "HD1.1:/MUSICA", "HD2.1:/MUSICA",
                                        "USB0.1:/MUSICA", 0 };

static void avisa(const char *t) { scopy(estado, t, (int)sizeof estado); wt_text(c_estado, estado); }

static int termina_mid(const char *n)
{
    int l = slen(n);
    return l > 4 && n[l - 4] == '.' && (n[l - 3] & 0xDF) == 'M' && (n[l - 2] & 0xDF) == 'I' && (n[l - 1] & 0xDF) == 'D';
}

static void mmss(char *o, unsigned long long muestras)
{
    unsigned s = (unsigned)(muestras / MS_RATE);
    o[0] = (char)('0' + s / 600 % 10); o[1] = (char)('0' + s / 60 % 10); o[2] = ':';
    o[3] = (char)('0' + s % 60 / 10); o[4] = (char)('0' + s % 10); o[5] = 0;
}

static void pon_tiempo(void)
{
    char a[8], b[8];
    mmss(a, M.pos);
    mmss(b, M.total);
    scopy(tiempo, a, 8);
    scopy(tiempo + slen(tiempo), " / ", 4);
    scopy(tiempo + slen(tiempo), b, 8);
    if (pausa) scopy(tiempo + slen(tiempo), "  (PAUSA)", 12);
    wt_text(c_tiempo, tiempo);
    prog_v = M.total ? (int)(M.pos * 1000 / M.total) : 0;
}

static void abrir(const char *p)
{
    unsigned total = 0;
    int n, k;
    if (!dat) { avisa("NO HAY UN BANCO DE RAM LIBRE PARA EL ARCHIVO"); return; }
    abierto = 0;
    n = K->read(p, (char *)dat, (int)MAXMID, &total);
    if (n <= 0) { avisa("NO SE PUDO LEER EL ARCHIVO"); return; }
    if (ms_abre(&M, dat, (ms_u32)n)) { avisa("NO ES UN ARCHIVO MIDI"); return; }
    scopy(ruta, p, (int)sizeof ruta);
    for (k = slen(p); k > 0 && p[k - 1] != '/' && p[k - 1] != ':'; k--) ;
    scopy(nombre, p + k, (int)sizeof nombre);
    {   char t[80];
        scopy(t, "MIDI - ", 80);
        scopy(t + 7, M.titulo[0] ? M.titulo : nombre, 70);
        wt_title(t); }
    abierto = 1;
    pausa = 0;
    wt_text(c_pausa, "PAUSA");
    {   char t[80];
        scopy(t, nombre, 80);
        scopy(t + slen(t), M.titulo[0] ? " - " : "", 4);
        scopy(t + slen(t), M.titulo, 60);
        avisa(t); }
    pon_tiempo();
}

/* la musica: que haya ~170 ms en cola */
static void alimentar(void)
{
    int guard = 8;
    if (!abierto || pausa || M.fin == 2) return;
    while (guard-- > 0 && (!snd_on || K->stream(3, 0, 0) < MS_RATE / 6)) {
        int r = ms_render(&M, pcm, TROZO);
        if (snd_on && r > 0) K->stream(1, pcm, (unsigned)r);
        if (r < TROZO) { avisa("TERMINO. DESDE EL PRINCIPIO PARA OIRLA OTRA VEZ"); break; }
        if (!snd_on) break;                     /* sin tarjeta: igual avanza el reloj, a un trozo por cuadro */
    }
}

static void tick(void)
{
    static int cuadro;
    const char *a;
    if (K->ver >= 22 && K->app_arg && (a = K->app_arg(0)) != 0 && a[0]) {
        abrir(a);
        K->app_arg("");
    }
    alimentar();
    if (++cuadro % 6 == 0) {                    /* el reloj y los niveles, 10 veces por segundo */
        int i;
        if (abierto) pon_tiempo();
        for (i = 0; i < 16; i++) M.canal[i].nivel = M.canal[i].nivel * 3 / 5;
        wt_redraw();
    }
}

/* los 16 canales: instrumento y nivel */
static void dibuja(struct surf *s, int w, int h)
{
    int i;
    s_rect(s, 0, 0, w, h, C_BLACK);
    for (i = 0; i < 16; i++) {
        int y = 2 + i * 14, nv, bw = w - 150;
        const struct ms_canal *c = &M.canal[i];
        char t[20];
        t[0] = (char)('0' + (i + 1) / 10); t[1] = (char)('0' + (i + 1) % 10); t[2] = ' '; t[3] = 0;
        scopy(t + 3, i == 9 ? "BATERIA" : ms_fam_nom[c->prog >> 3], 16);
        s_text(s, 4, y - 1, t, c->nivel > 200 ? C_LGREEN : C_GREY, C_BLACK);
        nv = c->nivel * bw / 9000;
        if (nv > bw) nv = bw;
        s_rect(s, 140, y + 2, bw, 8, C_DGREY);
        if (nv > 0) s_rect(s, 140, y + 2, nv, 8, nv > bw * 3 / 4 ? C_YELLOW : C_LGREEN);
    }
}

static void on_pausa(int id)
{
    (void)id;
    if (!abierto) return;
    pausa = !pausa;
    wt_text(c_pausa, pausa ? "SEGUIR" : "PAUSA");
    pon_tiempo();
}

static void on_inicio(int id)
{
    (void)id;
    if (!abierto) return;
    ms_reinicia(&M);
    pausa = 0;
    wt_text(c_pausa, "PAUSA");
    avisa(nombre);
    pon_tiempo();
}

static void on_lista(int id)
{
    (void)id;
    if (wt_ev == WT_EV_ACTIVATE && lista_sel >= 0 && lista_sel < nlista)
        abrir(lista_ruta[lista_sel]);
}

static int on_tecla(int k)
{
    if (k == ' ') { on_pausa(0); return 1; }
    return 0;
}

static void lista_cb(const char *n, unsigned size, int isdir)
{
    (void)size;
    if (isdir || nlista >= MAXLISTA || !termina_mid(n)) return;
    scopy(lista_txt[nlista], n, 16);
    scopy(lista_ruta[nlista], carpeta, 48);
    scopy(lista_ruta[nlista] + slen(lista_ruta[nlista]), "/", 2);
    scopy(lista_ruta[nlista] + slen(lista_ruta[nlista]), n, 30);
    lista_items[nlista] = lista_txt[nlista];
    nlista++;
}

static void cerrar(void)
{
    if (snd_on) { K->stream(2, 0, 0); snd_on = 0; }
    if (banco && K->ram) { K->ram(RAM_FREE, banco, 0, 0); banco = 0; dat = 0; }
    abierto = 0;
}

static void armar(void)
{
    int i;
    wt_background(C_T_CARA);
    if (K->ram) {
        banco = K->ram(RAM_ALTO, 0, 1, "MIDI");
        if (!banco) banco = K->ram(RAM_ALLOC, 0, 1, "MIDI");
        dat = (ms_u8 *)(unsigned long)banco;
    }
    nlista = 0;
    for (i = 0; carpetas[i] && !nlista; i++) {
        scopy(carpeta, carpetas[i], (int)sizeof carpeta);
        K->dir(carpeta, lista_cb);
    }
    wt_box(6, 4, 150, 266, "/MUSICA");
    c_lista = wt_list(12, 22, 138, 242, lista_items, nlista, &lista_sel, on_lista);
    wt_canvas(162, 8, 352, 228, dibuja, 0);
    c_prog = wt_progress(162, 242, 352, 10, &prog_v, 1000);
    c_tiempo = wt_label(162, 256, "00:00 / 00:00");
    c_pausa = wt_button(372, 254, 66, 22, "PAUSA", on_pausa);
    wt_button(444, 254, 70, 22, "INICIO", on_inicio);
    c_estado = wt_label(8, 278, "");
    avisa(nlista ? "DOBLE CLIC EN UNA CANCION, O ABRE UN .MID DESDE ARCHIVOS" : "ABRE UN .MID DESDE ARCHIVOS (DOBLE CLIC)");
    snd_on = K->stream ? K->stream(0, 0, 0) : 0;
    if (snd_on) { K->stream(4, 0, MS_RATE); K->stream(5, 0, 3); K->stream(6, "MIDI", 0); }
    else avisa("NO HAY TARJETA DE SONIDO (HDA O AC'97): SE VE PERO NO SUENA");
    wt_on_tick(tick);
    wt_on_key(on_tecla);
    wt_on_close(cerrar);
    (void)c_lista; (void)c_prog;
}

int mod_main(const struct kapi *k) { K = k; return wt_window("MIDI", 520, 296, 0, armar); }
