/* calc.c - calculadora en ventana (modulo /SYS/CALC.APP): enteros de 32 bits, + - * / con raton o teclado.
 * Hecha con WTK: la pantalla es un lienzo y las teclas son botones que se reparten al cambiar el tamano (wt_move). */
#include "sys/wtk.h"
#include "mod_head.h"

static const char *const keys[5][4] = {
    { "C", "+/-", "%", "/" },
    { "7", "8", "9", "*" },
    { "4", "5", "6", "-" },
    { "1", "2", "3", "+" },
    { "0", "0", ".", "=" },
};

static long acc, cur;
static int op, fresh = 1, error;
static int bid[5][4];                   /* id de WTK de cada tecla (-1 = no hay: la segunda mitad del 0) */
static int disp;

#define DISP_H 40
#define GAP 4

static void draw_disp(struct surf *S, int w, int h)
{
    char t[24], *o = t;
    long v = cur;
    s_rect(S, 0, 0, w, h, C_BLACK);
    if (error) {
        scopy(t, "ERROR", 8);
    } else {
        if (v < 0) { *o++ = '-'; v = -v; }
        utoa(o, (unsigned)v);
    }
    s_text(S, w - 8 - slen(t) * 8, (h - 16) / 2, t, C_LGREEN, C_BLACK);
}

static void apply(void)
{
    if (op == '+') acc += cur;
    else if (op == '-') acc -= cur;
    else if (op == '*') acc *= cur;
    else if (op == '/') {
        if (!cur) { error = 1; return; }
        acc /= cur;
    } else acc = cur;
    if (acc > 2147483647L || acc < -2147483647L) { error = 1; return; }
    cur = acc;
}

static void press(const char *k)
{
    char c = k[0];
    if (error && c != 'C')
        return;
    if (c >= '0' && c <= '9') {
        if (fresh) { cur = 0; fresh = 0; }
        if (cur < 214748364L)
            cur = cur * 10 + (c - '0');
    } else if (c == 'C') {
        acc = cur = 0; op = 0; fresh = 1; error = 0;
    } else if (c == '+' && k[1] == '/') {
        cur = -cur;
    } else if (c == '%') {
        cur = cur / 100;
        fresh = 1;
    } else if (c == '.') {
        /* solo enteros */
    } else if (c == '+' || c == '-' || c == '*' || c == '/') {
        if (!fresh || op == 0) apply();
        op = c;
        fresh = 1;
    } else if (c == '=') {
        apply();
        op = 0;
        fresh = 1;
    }
    wt_redraw();
}

static void on_button(int id)
{
    int r, c;
    for (r = 0; r < 5; r++)
        for (c = 0; c < 4; c++)
            if (bid[r][c] == id) { press(keys[r][c]); return; }
}

/* reparte la pantalla y las teclas en lo que mida la ventana */
static void place(int W, int H)
{
    int bw = (W - GAP * 5) / 4, bh = (H - DISP_H - GAP * 7) / 5, r, c;
    if (bw < 16) bw = 16;
    if (bh < 14) bh = 14;
    wt_move(disp, GAP, GAP, W - GAP * 2, DISP_H - GAP);
    for (r = 0; r < 5; r++)
        for (c = 0; c < 4; c++)
            if (bid[r][c] >= 0)
                wt_move(bid[r][c], GAP + c * (bw + GAP), DISP_H + GAP * 2 + r * (bh + GAP),
                        (r == 4 && c == 0) ? bw * 2 + GAP : bw, bh);
}

static int on_key(int k)
{
    static char kb[2];
    kb[1] = 0;
    if ((k >= '0' && k <= '9') || k == '+' || k == '-' || k == '*' || k == '/' || k == '=' || k == '%') {
        kb[0] = (char)k;
        press(kb);
    } else if (k == '\n' || k == '\r') {
        press("=");
    } else if (k == 'c' || k == 'C') {
        press("C");
    } else if (k == '\b') {
        cur /= 10;
        wt_redraw();
    } else {
        return 0;                       /* Tab, Espacio... para WTK */
    }
    return 1;
}

static void build(void)
{
    int r, c;
    wt_background(C_LGREY);
    disp = wt_canvas(GAP, GAP, 100, DISP_H - GAP, draw_disp, 0);
    for (r = 0; r < 5; r++)
        for (c = 0; c < 4; c++) {
            if (r == 4 && c == 1) { bid[r][c] = -1; continue; }
            bid[r][c] = wt_button(0, 0, 10, 10, keys[r][c], on_button);
            wt_color(bid[r][c], C_BLACK, c == 3 ? C_ORANGE : (r == 0 ? C_LRED : C_WHITE));
        }
    place(wt_width(), wt_height());
    wt_on_key(on_key);
    wt_on_resize(place);
}

int mod_main(const struct kapi *api)
{
    K = api;
    return wt_window("CALCULADORA", 232, 300, 1, build);
}
