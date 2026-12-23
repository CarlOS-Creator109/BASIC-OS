/* c64app.c - C64.ELF: emulador de Commodore 64 en una ventana del escritorio.
 *
 * El nucleo (CPU 6510, VIC-II, CIAs) es tools/c64/c64.c, sin libc: el mismo que se prueba en Linux con c64test.
 * Este archivo solo pone la ventana, el teclado, los ROMs, el menu de programas y el sonido (el SID de c64sid.c, por
 * el flujo de audio del kernel a 44100 Hz; en MEZCLA sale como "C64").
 *
 * ROMs: si en /C64 de algun disco estan BASIC.ROM, KERNAL.ROM y CHARGEN.ROM (los originales, tuyos) se usan esos.
 * Si no, los de /C64/ABIERTAS: las Open ROMs de MEGA65 (LGPL-3.0+), libres pero aun incompletas (su BASIC todavia no
 * tiene FOR, ni cuentas con operadores). Los juegos en lenguaje maquina andan igual con las dos.
 *
 * Teclas (posicionales, como VICE):
 *   letras, numeros, espacio, Enter, Retroceso (DEL)   en su sitio
 *   los simbolos                                       se escriben como en tu teclado (se traducen)
 *   flechas                                            cursores (arriba/izquierda = Shift + abajo/derecha)
 *   Esc = RUN/STOP   Tab = C=   Ctrl izq = CTRL   Inicio = CLR/HOME   RePag = RESTORE   F1-F8 = F1-F8
 *   teclado numerico 8 4 6 2 + 0, 5 o Ctrl derecho     joystick
 *   F9 = programas y musica (.PRG y .SID de /C64)   F10 = joystick en puerto 1/2   F11 = reset
 *
 * Reproductor de .SID (c64psid.c): F9 y elegir un .SID, o doble clic en ARCHIVOS (kapi 22, app_arg). Muestra titulo,
 * autor, cancion, tiempo, las tres voces (onda, nota, envolvente) y un osciloscopio. Flechas izquierda/derecha
 * cambian de cancion, Espacio pausa, Esc vuelve al C64.
 */
#include "kapi.h"
#include "mod_head.h"
#include "../tools/c64/c64.c"

#define SND_HZ 44100
#define SND_N  (SND_HZ / 50)                /* muestras por cuadro PAL */

typedef unsigned char u8;
void *memset(void *dst, int c, unsigned long n);
void *memcpy(void *dst, const void *src, unsigned long n);

static const struct kapi *K;
static struct c64 C;
static u8 rom_b[8192], rom_k[8192], rom_c[4096];
static u8 fb[C64_W * C64_H];
/* 0007: con otro nucleo libre, el cuadro siguiente se emula alla (K->cpu CPU_FONDO) mientras el escritorio sigue en
 * el nucleo 0. El C64 escribe en fb mientras se pinta el cuadro de antes: se pinta desde vista, una copia. */
static u8 fb_vista[C64_W * C64_H];
static const u8 *vista = fb;
static int en_fondo;                        /* hay un cuadro emulandose en otro nucleo */
static u8 prg[65538];
static int romsrc;                          /* 0 = sin ROMs, 1 = abiertas, 2 = originales */
static int snd_on;
static short snd_m[SND_N], snd_st[SND_N * 2];

/* el sonido del cuadro que se acaba de emular (el SID suena por el flujo de audio del kernel, como Doom) */
static void sonar(void)
{
    int i;
    c64_sid_render(&C, snd_m, SND_N);       /* tambien sin tarjeta: el osciloscopio del reproductor lo usa */
    if (!snd_on) return;
    if (K->stream(3, 0, 0) > SND_HZ / 6) return;     /* mas de ~170 ms en cola: este cuadro no (que no se atrase) */
    for (i = 0; i < SND_N; i++) snd_st[i * 2] = snd_st[i * 2 + 1] = snd_m[i];
    K->stream(1, snd_st, SND_N);
}

static void un_cuadro(void)
{
    c64_frame(&C);
    sonar();
}

static void cuadro_fondo(void *a, int i) { (void)a; (void)i; c64_frame(&C); }   /* en el otro nucleo: solo calcula */

/* antes de tocar el estado del C64 desde aqui (teclas especiales, cargar, cerrar): que el otro nucleo acabe */
static void espera_fondo(void)
{
    if (!en_fondo) return;
    K->cpu(CPU_LISTO, 0, 0, 1);
    en_fondo = 0;
    sonar();
    memcpy(fb_vista, fb, sizeof fb);
}

/* ---- reproductor de .SID ---- */
static u8 sidbuf[0x10000 + 0x80];
static struct c64psid P;
static int modo_sid, pausa, sid_cuadros, sid_titulo;

static const char *const discos[] = { "HD0.1:", "HD1.1:", "HD2.1:", "HD3.1:", "HD0:", "HD1:", "USB0.1:", "USB1.1:",
                                      "USB0:", "CD0:", 0 };

static void scat(char *d, const char *a, const char *b, const char *c2, int max)
{
    int n = 0;
    for (; *a && n < max - 1; a++) d[n++] = *a;
    for (; *b && n < max - 1; b++) d[n++] = *b;
    for (; c2 && *c2 && n < max - 1; c2++) d[n++] = *c2;
    d[n] = 0;
}

static int leer(const char *spec, u8 *buf, int sz)
{
    unsigned total = 0;
    int n = K->read(spec, (char *)buf, sz, &total);
    return (n == sz && total == (unsigned)sz) ? 1 : 0;
}

static int roms_en(const char *disco, const char *dir)
{
    char p[96];
    scat(p, disco, dir, "BASIC.ROM", sizeof p);   if (!leer(p, rom_b, 8192)) return 0;
    scat(p, disco, dir, "KERNAL.ROM", sizeof p);  if (!leer(p, rom_k, 8192)) return 0;
    scat(p, disco, dir, "CHARGEN.ROM", sizeof p); if (!leer(p, rom_c, 4096)) return 0;
    return 1;
}

static int cargar_roms(void)
{
    int i;
    for (i = 0; discos[i]; i++)
        if (roms_en(discos[i], "/C64/")) return 2;
    for (i = 0; discos[i]; i++)
        if (roms_en(discos[i], "/C64/ABIERTAS/")) return 1;
    return 0;
}

/* ================= teclado ================= */
static u8 phys[8];                          /* lo que esta pulsado de verdad (por scancode) */
static int fshift;                          /* cuantas teclas pulsadas piden Shift forzado (flechas arriba/izq) */
static int lsh, rsh;                        /* shifts como los ve el C64 (salen de la cola) */
static int lsh_real, rsh_real, altgr_real;  /* shifts y AltGr como estan ahora en el teclado */
static int joyport = 2, joy;
static struct { int col, row, sh, t; } inj; /* un caracter tecleado: se mantiene unos cuadros */

/* Cola de teclas. El KERNAL mira el teclado unas 60 veces por segundo; si llegan mas rapido (tecleo rapido, o
 * texto pegado) dos teclas se pisan y el C64 no ve ninguna. Por eso cada cambio entra en la cola y se aplica
 * uno cada 2 cuadros; un simbolo se tiene pulsado 3 cuadros y suelto 2. Vacia, una tecla entra al siguiente. */
/* El escritorio manda los scancodes y los caracteres por caminos distintos, y el caracter puede llegar despues de
 * las teclas que vinieron detras. Por eso al pulsar una tecla de simbolo se deja un HUECO en la cola, que espera a
 * su caracter (y se descarta si no llega: teclas muertas como el acento). */
enum { EV_MAT, EV_LSH, EV_RSH, EV_CHAR, EV_HUECO };
struct ev { unsigned char kind, col, row, on; signed char fsh; };
static struct ev cola[128];
static int cola_r, cola_w, espera, hueco_t;

static void encolar(int kind, int col, int row, int on, int fsh)
{
    int n = (cola_w + 1) & 127;
    if (n == cola_r) return;                /* llena: se pierde (no deberia pasar) */
    cola[cola_w].kind = (unsigned char)kind; cola[cola_w].col = (unsigned char)col;
    cola[cola_w].row = (unsigned char)row; cola[cola_w].on = (unsigned char)on; cola[cola_w].fsh = (signed char)fsh;
    cola_w = n;
}

/* scancode (set 1, sin E0) -> caracter de la tecla en su sitio */
static const char sc_ch[0x3A] = {
    0, 0, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', 0, 0, 0, 0,
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', 0, 0, 0, 0, 'a', 's',
    'd', 'f', 'g', 'h', 'j', 'k', 'l', 0, 0, 0, 0, 0, 'z', 'x', 'c', 'v',
    'b', 'n', 'm', 0, 0, 0, 0, 0, 0, ' '
};

static void mat(u8 *m, int col, int row, int on)
{
    if (on) m[col] |= (u8)(1 << row); else m[col] &= (u8)~(1 << row);
}

/* tecla especial -> posicion; sh = 1 si en el C64 va con Shift */
static int especial(int sc, int e0, int *col, int *row, int *sh)
{
    *sh = 0;
    if (e0) {
        switch (sc) {
        case 0x48: *col = 0; *row = 7; *sh = 1; return 1;   /* arriba */
        case 0x50: *col = 0; *row = 7; return 1;            /* abajo */
        case 0x4B: *col = 0; *row = 2; *sh = 1; return 1;   /* izquierda */
        case 0x4D: *col = 0; *row = 2; return 1;            /* derecha */
        case 0x47: *col = 6; *row = 3; return 1;            /* inicio = CLR/HOME */
        case 0x53: *col = 0; *row = 0; return 1;            /* supr = INST/DEL */
        case 0x52: *col = 0; *row = 0; *sh = 1; return 1;   /* insert = INST */
        case 0x1C: *col = 0; *row = 1; return 1;            /* enter del teclado numerico */
        }
        return 0;
    }
    switch (sc) {
    case 0x1C: *col = 0; *row = 1; return 1;                /* RETURN */
    case 0x0E: *col = 0; *row = 0; return 1;                /* DEL */
    case 0x01: *col = 7; *row = 7; return 1;                /* RUN/STOP */
    case 0x0F: *col = 7; *row = 5; return 1;                /* C= */
    case 0x1D: *col = 7; *row = 2; return 1;                /* CTRL */
    case 0x3B: *col = 0; *row = 4; return 1;                /* F1 */
    case 0x3C: *col = 0; *row = 4; *sh = 1; return 1;       /* F2 */
    case 0x3D: *col = 0; *row = 5; return 1;
    case 0x3E: *col = 0; *row = 5; *sh = 1; return 1;
    case 0x3F: *col = 0; *row = 6; return 1;
    case 0x40: *col = 0; *row = 6; *sh = 1; return 1;
    case 0x41: *col = 0; *row = 3; return 1;                /* F7 */
    case 0x42: *col = 0; *row = 3; *sh = 1; return 1;       /* F8 */
    }
    return 0;
}

static void soltar_todo(void)
{
    memset(phys, 0, sizeof phys);
    fshift = lsh = rsh = lsh_real = rsh_real = altgr_real = 0;
    joy = 0;
    inj.t = 0;
    cola_r = cola_w = espera = hueco_t = 0;
    C.restore = 0;
}

/* saca de la cola lo que toque este cuadro */
static void atender_cola(void)
{
    struct ev *e;
    if (espera > 0) { espera--; return; }
    if (inj.t > 0 || cola_r == cola_w) return;
    e = &cola[cola_r];
    if (e->kind == EV_HUECO) {              /* esperando su caracter */
        if (++hueco_t < 150) return;            /* 3 s: en una maquina lenta el caracter tarda */
        hueco_t = 0;
        cola_r = (cola_r + 1) & 127;
        return;
    }
    hueco_t = 0;
    cola_r = (cola_r + 1) & 127;
    switch (e->kind) {
    case EV_MAT:
        mat(phys, e->col, e->row, e->on);
        fshift += e->fsh;
        if (fshift < 0) fshift = 0;
        espera = 1;
        break;
    case EV_LSH: lsh = e->on; espera = 1; break;
    case EV_RSH: rsh = e->on; espera = 1; break;
    case EV_CHAR: inj.col = e->col; inj.row = e->row; inj.sh = e->on; inj.t = 5; break;
    }
}

static void armar_matriz(void)
{
    int i;
    atender_cola();
    for (i = 0; i < 8; i++) C.keymat[i] = phys[i];
    mat(C.keymat, 1, 7, lsh || fshift);
    mat(C.keymat, 6, 4, rsh);
    if (inj.t > 0) {                        /* un simbolo: el Shift lo decide el simbolo, no el teclado */
        if (inj.t > 2) {
            mat(C.keymat, 1, 7, inj.sh);
            mat(C.keymat, 6, 4, 0);
            mat(C.keymat, inj.col, inj.row, 1);
        }
        inj.t--;
    }
    C.joy1 = joyport == 1 ? (u8)joy : 0;
    C.joy2 = joyport == 2 ? (u8)joy : 0;
}

static void teclear(const char *s)
{
    int col, row, sh;
    for (; *s; s++)
        if (c64_key_ascii(*s, &col, &row, &sh)) encolar(EV_CHAR, col, row, sh, 0);
}

/* ================= menu de programas (F9) ================= */
#define MAXPRG 64
static char nombres[MAXPRG][40];
static char rutas[MAXPRG][96];
static int nprg, menu_on, menu_sel;
static char dir_actual[48];
static char aviso[48];
static int aviso_t;

static int termina(const char *n, const char *ext)   /* ext en minusculas, con el punto */
{
    int l = 0, e = 0, i;
    while (n[l]) l++;
    while (ext[e]) e++;
    if (l <= e) return 0;
    for (i = 0; i < e; i++)
        if ((n[l - e + i] | (ext[i] == '.' ? 0 : 32)) != ext[i]) return 0;
    return 1;
}
static int termina_prg(const char *n) { return termina(n, ".prg") || termina(n, ".sid"); }

static void dir_cb(const char *name, unsigned int size, int isdir)
{
    int i;
    if (isdir || nprg >= MAXPRG || size < 3 || size > sizeof sidbuf || !termina_prg(name)) return;
    for (i = 0; i < nprg; i++) {            /* el mismo nombre en dos discos: el primero */
        int k = 0;
        while (nombres[i][k] && nombres[i][k] == name[k]) k++;
        if (!nombres[i][k] && !name[k]) return;
    }
    scat(nombres[nprg], name, "", 0, sizeof nombres[0]);
    scat(rutas[nprg], dir_actual, "/", name, sizeof rutas[0]);
    nprg++;
}

static void buscar_prgs(void)
{
    int i;
    nprg = 0;
    for (i = 0; discos[i]; i++) {
        scat(dir_actual, discos[i], "/C64", 0, sizeof dir_actual);
        K->dir(dir_actual, dir_cb);
    }
}

static void avisar(const char *t) { scat(aviso, t, "", 0, sizeof aviso); aviso_t = 150; }

static void salir_sid(void)
{
    if (!modo_sid) return;
    modo_sid = 0;
    pausa = 0;
    sid_titulo = 1;
    c64_reset(&C);
}

static void abrir_sid(const char *ruta)
{
    unsigned total = 0;
    int n = K->read(ruta, (char *)sidbuf, (int)sizeof sidbuf, &total);
    if (n < 0x7C || (unsigned)n != total || c64_psid_open(sidbuf, n, &P)) { avisar("NO ES UN .SID"); return; }
    soltar_todo();
    c64_psid_cancion(&C, &P, P.inicial);
    modo_sid = 1;
    pausa = 0;
    sid_cuadros = 0;
    sid_titulo = 1;
}

static void sid_cancion(int n)
{
    if (n < 1) n = P.canciones;
    if (n > P.canciones) n = 1;
    c64_psid_cancion(&C, &P, n);
    sid_cuadros = 0;
    pausa = 0;
}

static void cargar_ruta(const char *ruta)
{
    espera_fondo();
    unsigned total = 0;
    int n, a;
    if (termina(ruta, ".sid")) { abrir_sid(ruta); return; }
    n = K->read(ruta, (char *)prg, (int)sizeof prg, &total);
    if (n < 3 || (unsigned)n != total) { avisar("NO SE PUDO LEER"); return; }
    salir_sid();
    c64_reset(&C);                          /* desde cero, como al encender */
    for (a = 0; a < 200; a++) { armar_matriz(); c64_frame(&C); }     /* (mudo: el arranque no suena) */
    a = c64_load_prg(&C, prg, n);
    if (a == 0x0801) teclear("RUN\r");
    else if (a >= 0) {                      /* lenguaje maquina suelto: SYS a su direccion */
        char t[16];
        int k = 0, d = 10000, v = a;
        t[k++] = 'S'; t[k++] = 'Y'; t[k++] = 'S';
        while (d) { if (v >= d || k > 3 || d == 1) t[k++] = (char)('0' + v / d % 10); d /= 10; }
        t[k++] = '\r'; t[k] = 0;
        teclear(t);
    } else avisar("NO ES UN .PRG");
}

static void cargar_prg(int i) { cargar_ruta(rutas[i]); }

/* ================= pantalla ================= */
static int ox, oy, dw, dh;
static unsigned short xmap[2048];

static void texto(struct wctx *c, int x, int y, const char *t, int col, int fondo)
{
    const u8 *font = (const u8 *)FONT_ADDR;
    for (; *t; t++, x += 8) {
        const u8 *g = font + (u8)*t * 16;
        int r, k;
        for (r = 0; r < 16; r++)
            for (k = 0; k < 8; k++) {
                int px = x + k, py = y + r;
                if (px < 0 || py < 0 || px >= c->w || py >= c->h) continue;
                if (g[r] & (0x80 >> k)) c->pix[py * c->stride + px] = (u8)col;
                else if (fondo >= 0) c->pix[py * c->stride + px] = (u8)fondo;
            }
    }
}

static void medir(struct wctx *c)
{
    int s, i;
    s = c->w / C64_W < c->h / C64_H ? c->w / C64_W : c->h / C64_H;
    if (s >= 1) { dw = C64_W * s; dh = C64_H * s; }
    else {                                  /* mas chica que el C64: se encoge manteniendo la forma */
        dw = c->w; dh = dw * C64_H / C64_W;
        if (dh > c->h) { dh = c->h; dw = dh * C64_W / C64_H; }
    }
    if (dw > 2048) dw = 2048;
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    ox = (c->w - dw) / 2; oy = (c->h - dh) / 2;
    for (i = 0; i < dw; i++) xmap[i] = (unsigned short)(i * C64_W / dw);
    for (i = 0; i < c->h; i++) memset(c->pix + i * c->stride, 0, (unsigned long)c->w);
}

static void caja(struct wctx *c, int x, int y, int w, int h, int col)
{
    int i, j;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > c->w) w = c->w - x;
    if (y + h > c->h) h = c->h - y;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) c->pix[(y + j) * c->stride + x + i] = (u8)col;
}

static void numero(char *o, unsigned v, int cifras)  /* con ceros a la izquierda */
{
    int i;
    for (i = cifras - 1; i >= 0; i--) { o[i] = (char)('0' + v % 10); v /= 10; }
    o[cifras] = 0;
}

/* nota mas cercana a una frecuencia del SID (sin coma flotante: tabla por multiplicaciones) */
static void nota_de(unsigned fn, char *o)
{
    static const char *const nom[12] = { "C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-" };
    unsigned long long f = 71270;           /* Fn de C0 (16.35 Hz) * 256 */
    unsigned long long x = (unsigned long long)fn * 256;
    int n;
    if (fn < 200) { o[0] = o[1] = o[2] = '-'; o[3] = 0; return; }
    for (n = 0; n < 96; n++) {
        unsigned long long sig = f * 69433 >> 16;            /* un semitono mas arriba */
        if (x < (f + sig) / 2) break;
        f = sig;
    }
    o[0] = nom[n % 12][0]; o[1] = nom[n % 12][1]; o[2] = (char)('0' + n / 12); o[3] = 0;
}

static void pintar_sid(struct wctx *c)
{
    static const char *const ondas[16] = { "----", "TRI ", "SIER", "T+S ", "PULS", "T+P ", "S+P ", "TSP ",
                                           "RUID", "?   ", "?   ", "?   ", "?   ", "?   ", "?   ", "?   " };
    char t[64], nota[4];
    int i, y, x0, x1, ym, h, alto;
    unsigned seg = (unsigned)sid_cuadros / 50;
    caja(c, 0, 0, c->w, c->h, 6);
    texto(c, 12, 8, "REPRODUCTOR DE SID", 1, -1);
    texto(c, c->w - 12 - 8 * 7, 8, P.rsid ? "RSID" : "PSID", 15, -1);
    texto(c, 12, 34, P.nombre[0] ? P.nombre : "(SIN NOMBRE)", 7, -1);
    texto(c, 12, 52, P.autor, 14, -1);
    texto(c, 12, 70, P.publicado, 14, -1);
    scat(t, "CANCION ", "", 0, sizeof t);
    numero(t + 8, (unsigned)P.cancion, 3); t[11] = '/'; numero(t + 12, (unsigned)P.canciones, 3);
    t[15] = ' '; t[16] = ' '; numero(t + 17, seg / 60, 2); t[19] = ':'; numero(t + 20, seg % 60, 2);
    t[22] = 0;
    texto(c, 12, 96, t, 1, -1);
    if (P.cia) {
        unsigned hz = 985248u / ((unsigned)C.cia1.la + 1);
        int k = 4, d;
        scat(t, "CIA ", "", 0, sizeof t);
        for (d = 1000; d; d /= 10) if (hz >= (unsigned)d || d == 1) t[k++] = (char)('0' + hz / (unsigned)d % 10);
        scat(t + k, " HZ", "", 0, 8);
    } else scat(t, "VBI  50 HZ", "", 0, sizeof t);
    texto(c, c->w - 12 - 8 * 11, 96, t, 15, -1);
    if (pausa) texto(c, 12 + 8 * 24, 96, "PAUSA", 7, -1);
    /* las tres voces: onda, nota y envolvente */
    for (i = 0; i < 3; i++) {
        const c64u8 *r = C.sreg + i * 7;
        int env = C.sv[i].env, ancho = c->w - 12 - 8 * 21 - 12;
        y = 124 + i * 22;
        scat(t, "VOZ ", "", 0, sizeof t); t[4] = (char)('1' + i); t[5] = ' '; t[6] = 0;
        texto(c, 12, y, t, 14, -1);
        texto(c, 12 + 8 * 6, y, ondas[r[4] >> 4], 1, -1);
        nota_de(r[0] | (unsigned)r[1] << 8, nota);
        texto(c, 12 + 8 * 11, y, (r[4] >> 4) ? nota : "---", 7, -1);
        if (C.sreg[23] & (1 << i)) texto(c, 12 + 8 * 15, y, "FILT", 13, -1);
        if (ancho > 16) {
            caja(c, 12 + 8 * 21, y + 3, ancho, 10, 0);
            caja(c, 12 + 8 * 21, y + 3, ancho * env / 255, 10, i == 0 ? 5 : i == 1 ? 13 : 3);
        }
    }
    /* osciloscopio de lo que sale */
    x0 = 12; x1 = c->w - 12;
    y = 196; alto = c->h - 30 - y;
    if (alto > 20 && x1 - x0 > 20) {
        int prev = -1;
        caja(c, x0, y, x1 - x0, alto, 0);
        ym = y + alto / 2;
        caja(c, x0, ym, x1 - x0, 1, 11);
        h = alto / 2 - 2;
        for (i = 0; i < x1 - x0; i++) {
            int v = snd_m[i * SND_N / (x1 - x0)], py = ym - v * h / 32768, a, b;
            if (prev < 0) prev = py;
            a = prev < py ? prev : py; b = prev < py ? py : prev;
            caja(c, x0 + i, a, 1, b - a + 1, 13);
            prev = py;
        }
    }
    texto(c, 12, c->h - 22, "<- -> CANCION  ESPACIO PAUSA  F9 ARCHIVOS  ESC AL C64", 14, -1);
}

static void pintar_menu(struct wctx *c)
{
    int i, top = menu_sel > 10 ? menu_sel - 10 : 0, y0 = 8;
    texto(c, 8, y0, " PROGRAMAS Y MUSICA (/C64)  ENTER ABRE, ESC SALE ", 1, 6);
    if (!nprg) texto(c, 8, y0 + 20, " NO HAY .PRG NI .SID EN /C64 DE NINGUN DISCO ", 7, 0);
    for (i = top; i < nprg && i < top + 12; i++)
        texto(c, 16, y0 + 20 + (i - top) * 16, nombres[i], i == menu_sel ? 0 : 15, i == menu_sel ? 3 : 6);
}

static void pintar(struct wctx *c)
{
    int y, x;
    if (modo_sid) {
        pintar_sid(c);
        if (menu_on) pintar_menu(c);
        if (aviso_t > 0) { texto(c, 8, c->h - 44, aviso, 1, 2); aviso_t--; }
        c->damage(c, 0, 0, c->w, c->h);
        return;
    }
    for (y = 0; y < dh; y++) {
        const u8 *src = vista + (y * C64_H / dh) * C64_W;
        u8 *d = c->pix + (oy + y) * c->stride + ox;
        for (x = 0; x < dw; x++) d[x] = src[xmap[x]];
    }
    if (menu_on) pintar_menu(c);
    if (aviso_t > 0) { texto(c, 8, c->h - 20, aviso, 1, 2); aviso_t--; }
    c->damage(c, 0, 0, c->w, c->h);
}

/* ================= la ventana ================= */
static unsigned t0, cuadro;

static void w_start(struct wctx *c)
{
    c->title(c, romsrc == 2 ? "COMMODORE 64" : "COMMODORE 64 (OPEN ROMS)");
    if (K->wm_keys) K->wm_keys(1);
    medir(c);
    t0 = K->ms(); cuadro = 0;
    avisar("F9 PROGRAMAS  F10 PUERTO JOY  F11 RESET");
}

static void w_frame(struct wctx *c)
{
    unsigned now = K->ms(), due;
    int n = 0;
    if (!c->focus) soltar_todo();
    if (K->ver >= 22 && K->app_arg) {       /* nos abrieron con un archivo (ARCHIVOS, doble clic) */
        const char *a = K->app_arg(0);
        if (a) { menu_on = 0; cargar_ruta(a); }
    }
    if (sid_titulo) {
        char t[48];
        sid_titulo = 0;
        if (modo_sid) { scat(t, "SID: ", P.nombre, 0, sizeof t); c->title(c, t); }
        else c->title(c, romsrc == 2 ? "COMMODORE 64" : "COMMODORE 64 (OPEN ROMS)");
        medir(c);
    }
    due = t0 + cuadro * 20u;                /* PAL: 50 cuadros por segundo */
    if (en_fondo) {                         /* el cuadro que se emulaba en el otro nucleo */
        if (!K->cpu(CPU_LISTO, 0, 0, 0))
            return;                         /* todavia no: el escritorio sigue, sin esperar */
        en_fondo = 0;
        sonar();
        memcpy(fb_vista, fb, sizeof fb);
        cuadro++;
        due = t0 + cuadro * 20u;
        n = 1;
    }
    if (!modo_sid && !menu_on && K->ver >= 21 && K->cpu && now >= due) {
        armar_matriz();
        if (K->cpu(CPU_FONDO, cuadro_fondo, 0, 0) == 1) {
            en_fondo = 1;
            vista = fb_vista;
            if (n) pintar(c);
            return;
        }
        un_cuadro();                        /* un solo nucleo (u otro programa usa el de fondo): aqui mismo */
        vista = fb;
        cuadro++; n++;
        due = t0 + cuadro * 20u;
    }
    while (now >= due && n < 3) {           /* si nos atrasamos, hasta 3 cuadros de golpe */
        if (modo_sid) {                     /* la musica sigue aunque este el menu abierto */
            if (!pausa) { c64_psid_cuadro(&C, &P); sonar(); sid_cuadros++; }
        } else if (!menu_on) { armar_matriz(); un_cuadro(); }
        cuadro++; n++;
        due = t0 + cuadro * 20u;
    }
    if (now - due > 200u && now > due) { t0 = now; cuadro = 0; }
    if (n) pintar(c);
}

static void w_key(struct wctx *c, int k)
{
    int sc, e0, up, col, row, sh;
    (void)c;
    if ((k & WK_RAW) && !(k & WK_UP))
        espera_fondo();                     /* F9, F11, el menu... tocan el C64: que el otro nucleo acabe antes */
    if (!(k & WK_RAW)) {                    /* un caracter: solo los simbolos (lo demas va por scancode) */
        int ch = k & 0xFF;
        if (menu_on || modo_sid || ch < 33 || ch > 126 || k > 255) return;
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')) return;
        if (c64_key_ascii(ch, &col, &row, &sh)) {
            int i;
            for (i = cola_r; i != cola_w; i = (i + 1) & 127)
                if (cola[i].kind == EV_HUECO) {
                    cola[i].kind = EV_CHAR; cola[i].col = (unsigned char)col; cola[i].row = (unsigned char)row;
                    cola[i].on = (unsigned char)sh;
                    return;
                }
            encolar(EV_CHAR, col, row, sh, 0);
        } else {                            /* un caracter que el C64 no tiene: libera su hueco */
            int i;
            for (i = cola_r; i != cola_w; i = (i + 1) & 127)
                if (cola[i].kind == EV_HUECO) { cola[i].kind = EV_MAT; cola[i].col = 0; cola[i].row = 0; cola[i].on = 0; cola[i].fsh = 0; break; }
        }
        return;
    }
    sc = WK_SC(k); e0 = (k & WK_E0) != 0; up = (k & WK_UP) != 0;

    if (modo_sid && !menu_on) {            /* teclas del reproductor */
        if (up) return;
        if (e0 && sc == 0x4B) sid_cancion(P.cancion - 1);
        else if (e0 && sc == 0x4D) sid_cancion(P.cancion + 1);
        else if (!e0 && sc == 0x39) pausa = !pausa;
        else if (!e0 && sc == 0x01) salir_sid();
        else if (!e0 && sc == 0x43) { buscar_prgs(); menu_sel = 0; menu_on = 1; }
        return;
    }
    if (menu_on) {
        if (up) return;
        if (e0 && sc == 0x48 && menu_sel > 0) menu_sel--;
        else if (e0 && sc == 0x50 && menu_sel < nprg - 1) menu_sel++;
        else if (sc == 0x01 || sc == 0x43) menu_on = 0;
        else if (sc == 0x1C && nprg) { menu_on = 0; cargar_prg(menu_sel); }
        return;
    }
    if (!e0) {                              /* las teclas del emulador */
        if (sc == 0x43 && !up) { soltar_todo(); buscar_prgs(); menu_sel = 0; menu_on = 1; return; }
        if (sc == 0x44 && !up) { joyport = 3 - joyport; avisar(joyport == 2 ? "JOYSTICK EN PUERTO 2" : "JOYSTICK EN PUERTO 1"); return; }
        if (sc == 0x57 && !up) { soltar_todo(); salir_sid(); c64_reset(&C); return; }
        if (sc == 0x2A) { lsh_real = !up; encolar(EV_LSH, 0, 0, !up, 0); return; }
        if (sc == 0x36) { rsh_real = !up; encolar(EV_RSH, 0, 0, !up, 0); return; }
        {   /* teclado numerico = joystick */
            int b = sc == 0x48 ? 1 : sc == 0x50 ? 2 : sc == 0x4B ? 4 : sc == 0x4D ? 8 : (sc == 0x52 || sc == 0x4C) ? 16 : 0;
            if (b) { if (up) joy &= ~b; else joy |= b; return; }
        }
    } else {
        if (sc == 0x49) { C.restore = !up; return; }        /* RePag = RESTORE */
        if (sc == 0x1D) {                                   /* Ctrl derecho = disparo */
            if (up) joy &= ~16; else joy |= 16;
            return;
        }
        if (sc == 0x38) { altgr_real = !up; return; }       /* AltGr: solo para escribir simbolos */
        if (sc == 0x35 && !up) { encolar(EV_HUECO, 0, 0, 0, 0); return; }   /* '/' del teclado numerico */
    }
    if (especial(sc, e0, &col, &row, &sh)) {
        encolar(EV_MAT, col, row, !up, sh ? (up ? -1 : 1) : 0);
        return;
    }
    if (!e0 && sc < 0x3A && sc_ch[sc]) {
        int ch = sc_ch[sc];
        /* un numero con Shift en tu teclado da otro simbolo que en el C64: ese lo escribe el caracter */
        /* un numero con Shift o AltGr da en tu teclado otro simbolo que en el C64: ese lo escribe el caracter */
        if ((lsh_real || rsh_real || altgr_real) && ch >= '0' && ch <= '9') {
            if (!up) encolar(EV_HUECO, 0, 0, 0, 0);
            return;
        }
        if (altgr_real && !up) { encolar(EV_HUECO, 0, 0, 0, 0); return; }    /* AltGr+letra (p. ej. el euro) */
        if (c64_key_ascii(ch, &col, &row, &sh)) encolar(EV_MAT, col, row, !up, 0);
        return;
    }
    /* el resto de teclas que escriben algo (simbolos): hueco para su caracter */
    if (!e0 && !up && (sc == 0x0C || sc == 0x0D || sc == 0x1A || sc == 0x1B || sc == 0x27 || sc == 0x28 ||
                       sc == 0x29 || sc == 0x2B || sc == 0x33 || sc == 0x34 || sc == 0x35 || sc == 0x56 ||
                       sc == 0x37 || sc == 0x4A || sc == 0x4E))
        encolar(EV_HUECO, 0, 0, 0, 0);
}

static void w_resize(struct wctx *c) { medir(c); }

static void w_stop(struct wctx *c)
{
    (void)c;
    espera_fondo();                         /* que ningun nucleo siga escribiendo en la memoria que se va a soltar */
    if (K->wm_keys) K->wm_keys(0);
    soltar_todo();
    if (snd_on) { K->stream(2, 0, 0); snd_on = 0; }
}

static const struct wapp c64_win = {
    "COMMODORE 64", C64_W * 2, C64_H * 2, C64_W / 2, C64_H / 2, 1, w_start, w_frame, w_key, 0, w_resize, w_stop
};

int mod_main(const struct kapi *api)
{
    K = api;
    if (K->ver < 19 || !K->gui_active || !K->gui_active() || !K->wm_publish) {
        K->print("C64: se abre desde el escritorio (GUI)\n");
        return 1;
    }
    romsrc = cargar_roms();
    if (!romsrc) {
        K->print("C64: no encuentro los ROMs (BASIC.ROM, KERNAL.ROM, CHARGEN.ROM) en /C64 ni en /C64/ABIERTAS\n");
        return 1;
    }
    c64_init(&C, rom_b, rom_k, rom_c, fb);
    soltar_todo();
    snd_on = K->stream ? K->stream(0, 0, 0) : 0;
    if (snd_on) {                           /* ganancia x1: el SID ya sale a nivel completo (la de serie, x6, es para Doom) */
        K->stream(4, 0, SND_HZ); K->stream(5, 0, 1); K->stream(6, "C64", 0);
    }
    menu_on = 0;
    K->wm_publish(&c64_win);
    return MOD_WINAPP;
}
