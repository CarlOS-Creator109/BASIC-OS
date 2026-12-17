/* config.c - CONFIG.APP: la configuracion del sistema en una ventana.
 *   TEMA     los colores del sistema (TEMA de BASIC). Se pone al momento y queda guardado en el disco (kapi 23).
 *   FONDO    el fondo del escritorio (lo mismo que el menu del escritorio): se le pide con launch("!FONDO n").
 *   MONITOR  la resolucion con virtio-gpu (QEMU -vga virtio). Al aplicar, el escritorio se cierra, el kernel hace
 *            MONITOR (que tambien se guarda) y el escritorio se vuelve a abrir solo con la pantalla nueva.
 * Hecha con WTK. */
#include "sys/wtk.h"
#include "mod_head.h"

static const char *const temas[] = { "MORADO", "CARBON", "PLATA", "SELVA", "TEMA 5", "TEMA 6", "TEMA 7", "TEMA 8" };
static const char *const fondos[] = { "LISO", "AZUL", "PLASMA", "ESTRELLAS", "BARRAS", "FUEGO", "CUBO",
                                      "B 3D", "MAR", "COMPUTADORA", "IMAGEN" };
#define NFONDOS 11
static const char *const modos[] = { "AUTO (LA DE QEMU)", "800 X 600", "1024 X 768", "1280 X 720", "1280 X 800",
                                     "1366 X 768", "1440 X 900", "1600 X 900", "1920 X 1080", "BIOS (VBE)" };
static const char *const margs[] = { "AUTO", "800,600", "1024,768", "1280,720", "1280,800",
                                     "1366,768", "1440,900", "1600,900", "1920,1080", "BIOS" };
#define NMODOS 10

static int tema_sel, fondo_sel = -1, modo_sel = -1, ntemas;
static int c_estado, c_aplicar, c_pantalla;
static char estado[80], pantalla[48];

static void avisa(const char *t)
{
    scopy(estado, t, (int)sizeof estado);
    wt_text(c_estado, estado);
}

static void on_tema(int id)
{
    char nom[24], t[64];
    (void)id;
    if (K->ver < 23 || !K->tema || K->tema(tema_sel, nom, (int)sizeof nom) < 0) { avisa("NO SE PUDO CAMBIAR EL TEMA"); return; }
    scopy(t, "TEMA ", 64);
    scopy(t + 5, nom, 40);
    scopy(t + slen(t), " (GUARDADO)", 20);
    avisa(t);
}

static void on_fondo(int id)
{
    char ln[16];
    struct wctx *c = wt_ctx();
    (void)id;
    if (fondo_sel < 0 || fondo_sel >= NFONDOS || !c) return;
    scopy(ln, "!FONDO ", 16);
    utoa(ln + 7, (unsigned)fondo_sel);
    c->launch(ln);
    avisa(fondo_sel == NFONDOS - 1 ? "FONDO: IMAGEN (SI HAY UNA EN /FONDOS)" : "FONDO CAMBIADO (GUARDADO)");
}

static void on_modo(int id)
{
    (void)id;
    wt_enable(c_aplicar, modo_sel >= 0 && K->vgpu && K->vgpu() > 0);
}

static void on_aplicar(int id)
{
    (void)id;
    if (modo_sel < 0 || modo_sel >= NMODOS || K->ver < 23 || !K->monitor) return;
    avisa("CAMBIANDO LA PANTALLA...");
    K->monitor(margs[modo_sel]);
}

/* el fondo puesto: la linea FONDO= de DESK.CFG */
static int fondo_actual(void)
{
    static const char *const p[] = { "HD0.1:/DESK.CFG", "HD1.1:/DESK.CFG", "HD0:/DESK.CFG", "USB0.1:/DESK.CFG", 0 };
    static char buf[2048];
    unsigned total = 0;
    int i, n;
    for (i = 0; p[i]; i++) {
        n = K->read(p[i], buf, (int)sizeof buf - 1, &total);
        if (n > 0) {
            buf[n] = 0;
            for (n = 0; buf[n]; n++)
                if ((n == 0 || buf[n - 1] == '\n') && buf[n] == 'F' && buf[n + 1] == 'O' && buf[n + 5] == '=') {
                    int v = 0;
                    const char *q = buf + n + 6;
                    while (*q >= '0' && *q <= '9') v = v * 10 + *q++ - '0';
                    return v < NFONDOS ? v : -1;
                }
            return -1;
        }
    }
    return -1;
}

static void armar(void)
{
    char nom[24];
    int i, g, x = 8, y = 6;

    wt_background(C_T_CARA);
    ntemas = (K->ver >= 23 && K->tema) ? K->tema(-1, nom, (int)sizeof nom) : 0;
    if (ntemas > 8) ntemas = 8;
    for (i = 0; i < ntemas; i++) {                      /* el tema puesto: el que tiene ese nombre */
        const char *a = temas[i], *b = nom;
        while (*a && *a == *b) { a++; b++; }
        if (*a == *b) tema_sel = i;
    }

    /* TEMA */
    wt_box(x, y, 170, 250, "TEMA (COLORES)");
    for (i = 0; i < ntemas; i++)
        wt_radio(x + 12, y + 24 + i * 24, temas[i], &tema_sel, i, on_tema);
    if (!ntemas)
        wt_label(x + 12, y + 24, "NECESITA KAPI 23");

    /* FONDO */
    x += 178;
    wt_box(x, y, 170, 250, "FONDO");
    fondo_sel = fondo_actual();
    wt_list(x + 8, y + 22, 154, 220, fondos, NFONDOS, &fondo_sel, on_fondo);

    /* MONITOR */
    x += 178;
    wt_box(x, y, 190, 250, "MONITOR (VIRTIO-GPU)");
    g = wt_list(x + 8, y + 22, 174, 164, modos, NMODOS, &modo_sel, on_modo);
    scopy(pantalla, "AHORA: ", 48);
    utoa(pantalla + 7, (unsigned)K->scr_w());
    scopy(pantalla + slen(pantalla), " X ", 8);
    utoa(pantalla + slen(pantalla), (unsigned)K->scr_h());
    c_pantalla = wt_label(x + 8, y + 192, pantalla);
    c_aplicar = wt_button(x + 8, y + 214, 174, 26, "APLICAR", on_aplicar);
    wt_enable(c_aplicar, 0);

    c_estado = wt_label(8, 264, "");
    if (K->ver < 23 || !K->vgpu || K->vgpu() == 0) {
        wt_enable(g, 0);
        avisa("SIN VIRTIO-GPU: LA PONE LA BIOS (QEMU: -vga virtio)");
    } else
        avisa("AL APLICAR, EL ESCRITORIO SE CIERRA Y VUELVE SOLO");
    (void)c_pantalla;
}

int mod_main(const struct kapi *k) { K = k; return wt_window("CONFIG", 570, 288, 0, armar); }
