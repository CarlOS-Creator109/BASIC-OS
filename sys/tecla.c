/* tecla.c - TECLA.APP: comprobador de teclado. Enseña el ultimo scancode, si fue pulsar o soltar, y la
 * lista de las teclas que estan apretadas ahora mismo. Sirve para ver de un vistazo que la cadena de
 * teclas crudas funciona: kernel (modo espia) -> escritorio -> K->wm_keys -> WK_RAW -> wt_on_key.
 *
 * No va en la imagen: para meterlo, anade TECLA.APP=$(SYSDIR)/TECLA.APP a SYSFILES en el Makefile.
 * Se abre con  EXEC "TECLA.APP"  desde una terminal del escritorio. */
#include "wtk.h"
#include "mod_head.h"

static int held[128], last, lastup, lastraw, nraw;

static int on_key(int k)
{
    if (!(k & WK_RAW))
        return 0;
    nraw++;
    lastraw = k;
    last = WK_SC(k);
    lastup = (k & WK_UP) ? 1 : 0;
    held[last & 127] = !lastup;
    wt_redraw();
    return 1;
}

static void pinta(struct surf *s, int w, int h)
{
    char t[64];
    int i, x = 0, y = 40;
    s_rect(s, 0, 0, w, h, C_T_CARA);
    scopy(t, "ultimo sc: ", 64);
    utoa(t + 11, (unsigned)last);
    s_text(s, 4, 4, t, C_T_TEXTO, -1);
    s_text(s, 4, 20, lastup ? "SOLTADA" : "PULSADA", lastup ? C_LRED : C_LGREEN, -1);
    scopy(t, "eventos: ", 64);
    utoa(t + 9, (unsigned)nraw);
    s_text(s, 150, 4, t, C_T_TEXTO, -1);
    for (i = 0; i < 128; i++)
        if (held[i]) {
            utoa(t, (unsigned)i);
            s_text(s, 4 + x, y, t, C_T_ACENTO, -1);
            x += 32;
            if (x > w - 40) { x = 0; y += 16; }
        }
    s_text(s, 4, h - 16, held[0x11] ? "W ABAJO" : "w arriba", C_T_TEXTO, -1);
}

static void armar(void)
{
    wt_on_key(on_key);
    wt_keys(1);
    wt_anchor(wt_canvas(0, 0, 4, 4, pinta, 0), WT_FILLW | WT_FILLH);
}

int mod_main(const struct kapi *k) { K = k; return wt_window("TECLAS", 320, 200, 1, armar); }
