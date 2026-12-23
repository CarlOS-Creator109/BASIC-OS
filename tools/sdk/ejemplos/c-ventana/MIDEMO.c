/* MIDEMO.c - un programa con ventana para BASIC-OS 0007, hecho con WTK (el kit de ventanas del sistema).
 *
 *   Compilar:   ../../tools/bos-gcc MIDEMO.c -o MIDEMO.BIN       (o "make" en la raiz del kit)
 *   Meterlo:    ../../tools/mkbfs meter super-basicos.img MIDEMO.BIN /APPS
 *   Abrirlo:    en el escritorio sale su icono (los .BIN de /APPS con BIN_ICON salen ahi); o desde una TERMINAL del
 *               escritorio: RUNBIN "HD0.1:/APPS/MIDEMO.BIN"
 *
 * Muestra datos del sistema (version, nucleos, RAM, pantalla, tiempo encendido), un lienzo con bolitas que rebotan,
 * sonido, un menu y botones. Es una buena base: cambia armar() y lo que dibuja el lienzo.
 *
 * Reglas del juego (ver docs/KAPI.md): todo se le pide al sistema por K (struct kapi, kapi.h); WTK pone la ventana
 * (sys/wtk.h: wt_label, wt_button, wt_canvas...); mod_main devuelve lo que da wt_window (MOD_WINAPP) y el escritorio
 * se encarga del resto. Nada de libc aqui (para printf/fopen/malloc usa main() como en ../c-consola). */
#include "sys/wtk.h"
#include "mod_head.h"
#include "sys/binmeta.h"
#include "sys/binicon.h"
#include "version.h"

/* el icono del escritorio: 16x16, un digito hex por color del C64 (0 negro, 1 blanco, 2 rojo, 3 cian, 4 morado,
 * 5 verde, 6 azul, 7 amarillo, 8 naranja, 9 cafe, A rosa, B gris oscuro, C gris, D verde claro, E azul claro,
 * F gris claro) y '.' transparente. Con esto, un .BIN en /APPS sale como icono en el escritorio. */
BIN_ICON("MI DEMO",
         "ICB\n"
         "................\n"
         ".CCCCCCCCCCCCCC.\n"
         ".C000000000000C.\n"
         ".C0B0B0B0B0B00C.\n"
         ".C000000220000C.\n"
         ".C00000022200BC.\n"
         ".C0B000002000BC.\n"
         ".C000770000000C.\n"
         ".C007770000330C.\n"
         ".C0B0700000330C.\n"
         ".C000000000000C.\n"
         ".C0BBBBBBBBBB0C.\n"
         ".CCCCCCCCCCCCCC.\n"
         "......CCCC......\n"
         "....CCCCCCCC....\n"
         "................\n");

/* la ficha del programa: viaja dentro del .BIN (PKG y el escritorio la leen) */
BIN_META("Description: [demo] Mi demostracion de BASIC-OS hecha con WTK\n"
         "Version: 1\n");

#define LW 232                                      /* el lienzo */
#define LH 172
#define MAXB 24
static struct { int x, y, vx, vy, c; } bola[MAXB];  /* en 1/16 de pixel */
static int nbolas = 6, pausa, cuadros;
static int id_tiempo, id_ram, id_fps, id_lienzo;
static char t_tiempo[40], t_ram[48], t_fps[24];

/* ---- texto sin libc ---- */
static char *pon(char *o, const char *s) { while (*s) *o++ = *s++; *o = 0; return o; }
static char *num(char *o, unsigned v)
{
    char t[12];
    int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *o++ = t[--n];
    *o = 0;
    return o;
}

static void nueva_bola(int i)
{
    static const int colores[] = { C_RED, C_CYAN, C_YELLOW, C_LGREEN, C_ORANGE, C_PURPLE, C_LBLUE, C_WHITE };
    unsigned r = K->seed() + (unsigned)i * 2654435761u;
    bola[i].x = (int)(r % (LW - 20) + 10) * 16;
    bola[i].y = (int)((r >> 8) % (LH - 20) + 10) * 16;
    bola[i].vx = (int)((r >> 16) % 60) - 30;
    bola[i].vy = (int)((r >> 22) % 60) - 30;
    if (bola[i].vx > -8 && bola[i].vx < 8) bola[i].vx = 20;
    bola[i].c = colores[i % 8];
}

/* ---- el lienzo: se llama cada vez que hay que pintarlo ---- */
static void dibujar(struct surf *s, int w, int h)
{
    int i, x, y;
    s_rect(s, 0, 0, w, h, C_BLACK);
    for (y = 0; y < h; y += 24)                        /* una rejilla de fondo */
        s_rect(s, 0, y, w, 1, C_DGREY);
    for (x = 0; x < w; x += 24)
        s_rect(s, x, 0, 1, h, C_DGREY);
    for (i = 0; i < nbolas; i++) {
        int bx = bola[i].x / 16, by = bola[i].y / 16;
        s_rect(s, bx - 4, by - 6, 8, 12, bola[i].c);   /* una bolita "redonda" con dos rectangulos */
        s_rect(s, bx - 6, by - 4, 12, 8, bola[i].c);
        s_rect(s, bx - 3, by - 4, 3, 3, C_WHITE);      /* el brillo */
    }
    s_text(s, 6, h - 18, pausa ? "EN PAUSA" : "CLIC: UNA BOLITA MAS", C_LGREY, -1);
}
/* clic en el lienzo: una bolita mas donde hiciste clic */
static void clic(int id, int x, int y, int btn)
{
    (void)id;
    if (!(btn & 1) || nbolas >= MAXB) return;
    nueva_bola(nbolas);
    bola[nbolas].x = x * 16;
    bola[nbolas].y = y * 16;
    nbolas++;
    K->sound(SND_SQUARE, 660 + nbolas * 40, 0, 40);
}

/* ---- cada cuadro (~60 por segundo): mover y actualizar los datos ---- */
static void tic(void)
{
    static unsigned ult, ult_seg, cuadros_seg;
    unsigned ahora = K->ms();
    int i;
    if (ahora - ult < 30) return;                      /* ~33 cuadros por segundo es suficiente */
    ult = ahora;
    if (!pausa) {
        for (i = 0; i < nbolas; i++) {
            bola[i].x += bola[i].vx;
            bola[i].y += bola[i].vy;
            bola[i].vy += 2;                           /* gravedad */
            if (bola[i].x < 6 * 16 || bola[i].x > (LW - 6) * 16) { bola[i].vx = -bola[i].vx; bola[i].x += bola[i].vx; }
            if (bola[i].y > (LH - 6) * 16) { bola[i].vy = -bola[i].vy * 15 / 16; bola[i].y = (LH - 6) * 16; }
            if (bola[i].y < 6 * 16) { bola[i].vy = -bola[i].vy; bola[i].y = 6 * 16; }
        }
        cuadros++;
        wt_redraw();
    }
    if (ahora - ult_seg >= 1000) {                     /* una vez por segundo: los textos */
        unsigned s = ahora / 1000, libres = (unsigned)K->ram(RAM_INFO, 0, 1, 0), total = (unsigned)K->ram(RAM_INFO, 0, 0, 0);
        unsigned banco = (unsigned)(K->ram(RAM_INFO, 0, 2, 0) >> 20);
        char *o;
        o = pon(t_tiempo, "ENCENDIDO HACE ");
        o = num(o, s / 60); o = pon(o, " MIN "); o = num(o, s % 60); pon(o, " S");
        o = pon(t_ram, "RAM: ");
        o = num(o, libres * banco); o = pon(o, " DE "); o = num(o, total * banco); pon(o, " MB LIBRES");
        o = pon(t_fps, "CUADROS/S: ");
        num(o, (cuadros - cuadros_seg) * 1000 / (ahora - ult_seg));
        cuadros_seg = cuadros;
        ult_seg = ahora;
        wt_text(id_tiempo, t_tiempo);
        wt_text(id_ram, t_ram);
        wt_text(id_fps, t_fps);
    }
}

/* ---- botones y menu ---- */
static void sonar(int id)
{
    static const int notas[] = { 523, 659, 784, 1047 };   /* do mi sol do */
    int i;
    (void)id;
    for (i = 0; i < 4; i++) {
        K->sound(SND_SQUARE, notas[i], 0, 90);
        K->sleep(100);
    }
}
static void pausar(int id) { (void)id; pausa = !pausa; }
static void reiniciar(int id) { int i; (void)id; nbolas = 6; for (i = 0; i < nbolas; i++) nueva_bola(i); }
static void cerrar(int id) { (void)id; wt_close(); }
static const char *const m_prog[] = { "ACERCA DE", "REINICIAR BOLITAS", "CERRAR" };
static void menu_prog(int i)
{
    if (i == 0) wt_msg("MIDEMO: demostracion de BASIC-OS 0007 hecha con el kit de desarrollo (WTK + kapi).");
    else if (i == 1) reiniciar(0);
    else wt_close();
}

/* ---- la ventana: armar() pone los controles cuando el escritorio la abre ---- */
static void armar(void)
{
    static char t_ver[48], t_cpu[40], t_pan[40];
    char *o;
    long ncpu = K->ver >= 21 && K->cpu ? K->cpu(CPU_COUNT, 0, 0, 0) : 1;

    o = pon(t_ver, "BASIC-OS "); o = pon(o, PCB_VERSION); o = pon(o, " (KAPI "); o = num(o, K->ver); pon(o, ")");
    o = pon(t_cpu, "NUCLEOS TRABAJANDO: "); num(o, (unsigned)(ncpu > 0 ? ncpu : 1));
    o = pon(t_pan, "PANTALLA: "); o = num(o, (unsigned)K->scr_w()); o = pon(o, " X "); num(o, (unsigned)K->scr_h());

    wt_menu("PROGRAMA", m_prog, 3, menu_prog);
    wt_box(8, 8, 216, 172, "TU SISTEMA");
    wt_label(18, 30, t_ver);
    wt_label(18, 52, t_cpu);
    wt_label(18, 74, t_pan);
    id_ram = wt_label(18, 96, "RAM: ...");
    id_tiempo = wt_label(18, 118, "ENCENDIDO HACE ...");
    id_fps = wt_label(18, 140, "CUADROS/S: ...");

    id_lienzo = wt_canvas(232, 8, LW, LH, dibujar, clic);
    wt_button(8, 190, 104, 26, "SONIDO", sonar);
    wt_button(120, 190, 104, 26, "PAUSA", pausar);
    wt_button(232, 190, 110, 26, "REINICIAR", reiniciar);
    wt_button(354, 190, 110, 26, "CERRAR", cerrar);
    wt_on_tick(tic);
    reiniciar(0);
}

int mod_main(const struct kapi *api)
{
    K = api;
    return wt_window("MI DEMO", 472, 248, 0, armar);
}
