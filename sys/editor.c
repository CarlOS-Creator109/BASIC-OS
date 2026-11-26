/* editor.c - EDITOR.APP: editor de texto de BASIC-OS, estilo nano.
 *
 * Funciona en los dos sitios:
 *   - En la TERMINAL: a pantalla completa, con los codigos de control de la consola
 *     (19 home, 17/29 mover el cursor, 18/146 video inverso). Usa TODA la pantalla (kapi 12: K->con_size).
 *   - En el ESCRITORIO: como ventana hecha con WTK (barra de menus + lienzo donde se pinta el texto).
 * Decide solo: si K->scr_w() > 0 el escritorio esta activo, asi que publica ventana.
 *
 * Teclas (como en nano):
 *   ^O guardar   ^X salir   ^G ayuda   ^W buscar   ^K cortar linea   ^U pegar
 *   flechas, Inicio/Fin (o ^A/^E), Re Pag/Av Pag (o ^Y/^V), Supr (o ^D)
 *
 * Uso desde BASIC:   EDITOR "PROGRAMA.C"
 *
 * Las lineas largas se desplazan de lado (como nano) y los tabuladores se ven como espacios hasta la
 * siguiente columna multiplo de TAB_W. Los archivos con fin de linea CRLF (Windows) se respetan al guardar.
 *
 * El texto vive en un banco de RAM que se le pide al asignador del sistema (K->ram), no en una
 * direccion fija; si el kernel es viejo y no lo tiene, cae a un buffer estatico mas chico.
 */
#include "sys/wtk.h"
#include "mod_head.h"

#define TAB_W      4
#define STATIC_MAX 60000                  /* respaldo si no hay K->ram */
#define BANK_TEXT  0x400000u              /* 4 MB de texto dentro del banco prestado */
#define BANK_CLIP  0x100000u              /* 1 MB para lo cortado con ^K */
#define BANK_SAVE  0x900000u              /* 9 MB para armar el archivo con CRLF al guardar */
#define STATIC_CLIP 4096
#define MAXCOLS    256

#ifndef KEY_HOME                          /* kapi < 12 */
#define KEY_HOME  130
#define KEY_END   131
#define KEY_PGUP  132
#define KEY_PGDN  133
#define KEY_DEL   134
#endif

static char  fallback[STATIC_MAX];
static char  fallback_clip[STATIC_CLIP];
static char *buf;                         /* el texto */
static int   cap;                         /* cuanto cabe */
static int   len;                         /* bytes usados */
static int   cur;                         /* cursor: offset dentro de buf */
static int   top;                         /* offset del inicio de la primera linea visible */
static int   left;                        /* primera columna visible (desplazamiento lateral) */
static int   want_col = -1;               /* columna (visual) deseada al subir/bajar (-1 = la actual) */
static int   dirty;                       /* hay cambios sin guardar */
static int   warned;                      /* ya avisamos de cambios sin guardar con ^X */
static int   quit;                        /* 1 = salir */
static int   crlf;                        /* el archivo venia con CRLF: se guarda igual */
static unsigned long bank;                /* banco prestado (0 = usamos el estatico) */
static char *clip;                        /* lineas cortadas con ^K */
static int   clip_cap, clip_len, clip_fresh;
static char  path[96];
static char  status[96];
static int   win_mode;                    /* 1 = ventana WTK, 0 = consola */
static int   page_rows = 20;              /* filas de texto visibles (para Re/Av Pag) */

/* modo "pregunta" en la barra de abajo (por ahora solo ^W buscar) */
static int   asking;
static char  answer[64];
static char  last_find[64];

/* ---------------------------------------------------------------- utilidades */

static int slen2(const char *s) { int n = 0; while (s[n]) n++; return n; }

static void sset(char *d, const char *s, int max)
{
    int i = 0;
    while (s[i] && i < max - 1) { d[i] = s[i]; i++; }
    d[i] = 0;
}

/* pega 'src' al final de 'd' sin pasarse de max */
static void scat(char *d, const char *src, int max)
{
    int i = slen2(d), j = 0;
    while (src[j] && i < max - 1) d[i++] = src[j++];
    d[i] = 0;
}

static char *num(char *o, int v)                  /* entero -> texto, devuelve el fin */
{
    char t[12];
    int n = 0;
    if (v < 0) { *o++ = '-'; v = -v; }
    if (!v) t[n++] = '0';
    while (v) { t[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) *o++ = t[--n];
    *o = 0;
    return o;
}

static void mcpy(char *d, const char *s, int n)
{
    if (d < s) { while (n--) *d++ = *s++; }
    else { d += n; s += n; while (n--) *--d = *--s; }
}

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

/* ---------------------------------------------------------- lineas del texto */

static int line_start(int off)
{
    while (off > 0 && buf[off - 1] != '\n') off--;
    return off;
}

static int line_end(int off)
{
    while (off < len && buf[off] != '\n') off++;
    return off;
}

/* numero de linea (1..n) del offset, para la barra de estado */
static int lineno_of(int off)
{
    int i, n = 1;
    for (i = 0; i < off; i++)
        if (buf[i] == '\n') n++;
    return n;
}

static int prev_line(int off)                     /* inicio de la linea anterior (o la misma si es la 1a) */
{
    int s = line_start(off);
    return s ? line_start(s - 1) : s;
}

static int next_line(int off)                     /* inicio de la linea siguiente (o la misma si es la ultima) */
{
    int e = line_end(off);
    return e < len ? e + 1 : line_start(off);
}

/* columna en pantalla de 'off' (los tabuladores ocupan hasta la siguiente parada) */
static int vcol_of(int off)
{
    int i = line_start(off), v = 0;
    for (; i < off; i++)
        v = buf[i] == '\t' ? (v / TAB_W + 1) * TAB_W : v + 1;
    return v;
}

/* coloca el cursor en la linea que empieza en 'ls', lo mas cerca posible de la columna visual 'c' */
static void goto_vcol(int ls, int c)
{
    int e = line_end(ls), v = 0, i = ls;
    while (i < e) {
        int nv = buf[i] == '\t' ? (v / TAB_W + 1) * TAB_W : v + 1;
        if (nv > c) break;
        v = nv;
        i++;
    }
    cur = i;
}

/* como se ve un byte del texto en pantalla (los de control no deben mover el cursor ni cambiar colores) */
static int shown(int c)
{
    c &= 255;
    if (c < 32 || c == 127 || (c >= 128 && c < 160)) return '?';
    return c;
}

/* arma en 'o' (max 'w' celdas, rellenas con espacios) lo que se ve de la linea que empieza en 'ls' */
static void render_line(int ls, char *o, int w)
{
    int e = line_end(ls), v = 0, i, k;
    for (k = 0; k < w; k++) o[k] = ' ';
    for (i = ls; i < e && v < left + w; i++) {
        if (buf[i] == '\t') { v = (v / TAB_W + 1) * TAB_W; continue; }
        if (v >= left) o[v - left] = (char)shown(buf[i]);
        v++;
    }
}

/* ------------------------------------------------------------- edicion */

static int ins_n(const char *s, int n)
{
    if (len + n >= cap) { sset(status, "Texto lleno", sizeof status); return 0; }
    mcpy(buf + cur + n, buf + cur, len - cur);
    mcpy(buf + cur, s, n);
    cur += n;
    len += n;
    dirty = 1;
    warned = 0;
    return 1;
}

static void ins_ch(int ch) { char c = (char)ch; ins_n(&c, 1); }

static void del_range(int a, int b)               /* borra buf[a..b) */
{
    if (b <= a) return;
    mcpy(buf + a, buf + b, len - b);
    len -= b - a;
    if (cur > b) cur -= b - a; else if (cur > a) cur = a;
    dirty = 1;
    warned = 0;
}

static void del_back(void) { if (cur) del_range(cur - 1, cur); }
static void del_fwd(void)  { if (cur < len) del_range(cur, cur + 1); }

/* ^K: corta la linea entera; varios ^K seguidos se juntan (como en nano) */
static void cut_line(void)
{
    int a = line_start(cur), b = line_end(cur), n;
    if (b < len) b++;                             /* con su salto de linea */
    else if (a == b && a > 0) return;             /* ultima linea vacia: nada */
    n = b - a;
    if (!clip_fresh) clip_len = 0;
    if (clip_len + n > clip_cap) { sset(status, "Lo cortado no cabe", sizeof status); return; }
    mcpy(clip + clip_len, buf + a, n);
    clip_len += n;
    cur = a;
    del_range(a, b);
    clip_fresh = 1;
}

static void paste(void)
{
    if (!clip_len) { sset(status, "No hay nada cortado (^K corta una linea)", sizeof status); return; }
    ins_n(clip, clip_len);
}

static void find_next(const char *what)
{
    int n = slen2(what), i, j, s;
    if (!n) return;
    for (s = 0; s < 2; s++) {                     /* desde el cursor hasta el final, luego desde el principio */
        for (i = s ? 0 : cur + 1; i + n <= len && (!s || i <= cur); i++) {
            for (j = 0; j < n && lower((unsigned char)buf[i + j]) == lower((unsigned char)what[j]); j++)
                ;
            if (j == n) {
                cur = i;
                want_col = -1;
                if (s) sset(status, "Busqueda: volvio al principio", sizeof status);
                return;
            }
        }
    }
    sset(status, "No encontrado: ", sizeof status);
    scat(status, what, sizeof status);
}

static void do_save(void)
{
    int r, n = len;
    const char *data = buf;
    if (!path[0]) { sset(status, "Sin nombre: usa EDITOR \"ARCHIVO\"", sizeof status); return; }
    if (K->ver < 9 || !K->fsop) { sset(status, "Este kernel no puede escribir archivos", sizeof status); return; }
    if (crlf && bank) {                           /* volver a poner los CR que quitamos al cargar */
        char *o = (char *)(bank + BANK_SAVE);
        int i, k = 0, lim = 0x2000000 - BANK_SAVE - 2;
        for (i = 0; i < len && k < lim; i++) {
            if (buf[i] == '\n') o[k++] = '\r';
            o[k++] = buf[i];
        }
        data = o;
        n = k;
    }
    r = K->fsop(FSOP_WRITE, path, data, (unsigned long long)n, 0);
    if (r == 0) {
        dirty = 0;
        warned = 0;
        sset(status, "Guardado: ", sizeof status);
        scat(status, path, sizeof status);
    } else {
        sset(status, r == -7 ? "Disco de solo lectura" :
                     r == -8 ? "No hay espacio en el disco" :
                     r == -2 ? "No existe esa ruta" : "No se pudo guardar", sizeof status);
    }
}

static const char *HELP = "^O guarda ^X sale ^W busca ^K corta ^U pega ^G ayuda  Inicio/Fin Re/Av Pag Supr";

/* ------------------------------------------------------------- teclas */

/* La consola entrega MAYUSCULAS sin Shift; en un editor de codigo conviene al reves (igual que
 * hacen las cajas de WTK): sin Shift salen minusculas. */
static int swapcase(int c)
{
    if (c >= 'A' && c <= 'Z') return c + 32;
    if (c >= 'a' && c <= 'z') return c - 32;
    return c;
}

/* tecla mientras se pregunta algo en la barra de abajo */
static void ask_key(int k)
{
    int n = slen2(answer);
    if (k == '\r' || k == '\n') {
        asking = 0;
        if (answer[0]) sset(last_find, answer, sizeof last_find);
        find_next(last_find);
    } else if (k == 3 || k == 7 || k == 24 || k == 27) {      /* ^C, ^G, ^X: cancelar */
        asking = 0;
        sset(status, "Cancelado", sizeof status);
    } else if (k == 8) {
        if (n) answer[n - 1] = 0;
    } else if (k >= 32 && k < 256 && !(k >= 127 && k < 160) && n < (int)sizeof answer - 1) {
        answer[n] = (char)swapcase(k);
        answer[n + 1] = 0;
    }
}

static void move_up(int times)
{
    int c = want_col < 0 ? vcol_of(cur) : want_col, i;
    for (i = 0; i < times && line_start(cur); i++) cur = prev_line(cur);
    goto_vcol(line_start(cur), c);
    want_col = c;
}

static void move_down(int times)
{
    int c = want_col < 0 ? vcol_of(cur) : want_col, i;
    for (i = 0; i < times && line_end(cur) < len; i++) cur = next_line(cur);
    goto_vcol(line_start(cur), c);
    want_col = c;
}

/* devuelve 0 si hay que salir del editor */
static int handle_key(int k)
{
    int i, keep_col = 0, keep_clip = 0;

    if (asking) { ask_key(k); return 1; }
    switch (k) {
    case 15:                                      /* ^O guardar */
        do_save();
        break;
    case 24:                                      /* ^X salir */
        if (dirty && !warned) {
            warned = 1;                           /* una segunda pulsacion sale sin guardar */
            sset(status, "Hay cambios sin guardar: ^O guarda, ^X otra vez sale sin guardar", sizeof status);
            return 1;
        }
        quit = 1;
        return 0;
    case 7:                                       /* ^G ayuda */
        sset(status, HELP, sizeof status);
        break;
    case 23:                                      /* ^W buscar */
        asking = 1;
        answer[0] = 0;
        break;
    case 11:                                      /* ^K cortar linea */
        cut_line();
        keep_clip = 1;
        break;
    case 21:                                      /* ^U pegar */
        paste();
        break;
    case KEY_LEFT:
        if (cur) cur--;
        break;
    case KEY_RIGHT:
        if (cur < len) cur++;
        break;
    case KEY_UP:
        move_up(1);
        keep_col = 1;
        break;
    case KEY_DOWN:
        move_down(1);
        keep_col = 1;
        break;
    case KEY_PGDN:
    case 22:                                      /* ^V avanzar pagina */
        move_down(page_rows > 2 ? page_rows - 1 : 1);
        keep_col = 1;
        break;
    case KEY_PGUP:
    case 25:                                      /* ^Y retroceder pagina */
        move_up(page_rows > 2 ? page_rows - 1 : 1);
        keep_col = 1;
        break;
    case KEY_HOME:
    case 1:                                       /* ^A inicio de linea (si ya esta, salta la sangria) */
        i = line_start(cur);
        if (cur == i) while (i < len && (buf[i] == ' ' || buf[i] == '\t')) i++;
        cur = i;
        break;
    case KEY_END:
    case 5:                                       /* ^E fin de linea */
        cur = line_end(cur);
        break;
    case 8:                                       /* borrar hacia atras */
        del_back();
        break;
    case KEY_DEL:
    case 4:                                       /* ^D borrar hacia adelante */
        del_fwd();
        break;
    case '\r':
    case '\n':                                    /* Enter: copia la sangria de la linea de arriba */
        {
            int a = line_start(cur), b = a;
            while (b < cur && (buf[b] == ' ' || buf[b] == '\t')) b++;
            if (ins_n("\n", 1) && b > a) {
                char ind[64];
                int n = b - a > 63 ? 63 : b - a;
                mcpy(ind, buf + a, n);
                ins_n(ind, n);
            }
        }
        break;
    case '\t':
        for (i = 0; i < TAB_W; i++) ins_ch(' ');
        break;
    default:
        if (k >= 32 && k < 256 && !(k >= 127 && k < 160))
            ins_ch(swapcase(k));
        break;
    }
    if (!keep_col) want_col = -1;
    if (!keep_clip) clip_fresh = 0;
    return 1;
}

/* mueve 'top' y 'left' para que el cursor quede a la vista, en 'rows' filas de 'cols' columnas */
static void scroll_to_cursor(int rows, int cols)
{
    int ls = line_start(cur), t = top, i, v;
    if (t > len) t = 0;
    t = line_start(t);
    top = t;
    if (ls < t) top = ls;
    else {
        for (i = 0; i < rows; i++) {              /* ¿el cursor cae dentro de las 'rows' lineas que empiezan en t? */
            if (t == ls) break;
            if (line_end(t) >= len) { i = rows; break; }
            t = next_line(t);
        }
        if (i >= rows) {                          /* quedo por debajo: la linea del cursor pasa a ser la ultima */
            t = ls;
            for (i = 0; i < rows - 1 && line_start(t); i++) t = prev_line(t);
            top = t;
        }
    }
    /* de lado: el cursor siempre visible, con un poco de margen */
    v = vcol_of(cur);
    if (cols < 8) cols = 8;
    if (v < left) left = v > cols / 4 ? v - cols / 4 : 0;
    if (v >= left + cols - 1) left = v - cols + cols / 4 + 1;
    if (left < 0) left = 0;
}

/* arma el texto de la barra de estado: nombre, marca de cambios y linea:columna */
static void status_bar(char *o, int max)
{
    char t[128];
    char *p = t;
    int i = 0;
    { const char *s = " EDITOR  "; while (*s) *p++ = *s++; }
    while (path[i] && i < 40) { *p++ = path[i]; i++; }
    if (!i) { const char *s = "(sin nombre)"; while (*s) *p++ = *s++; }
    if (dirty) { const char *s = " *"; while (*s) *p++ = *s++; }
    { const char *s = "   L"; while (*s) *p++ = *s++; }
    p = num(p, lineno_of(cur));
    *p++ = ' ';
    *p++ = 'C';
    p = num(p, vcol_of(cur) + 1);
    if (crlf) { const char *s = "  CRLF"; while (*s) *p++ = *s++; }
    *p = 0;
    sset(o, t, max);
}

/* lo que va en la linea de mensajes: la pregunta, el aviso o la ayuda */
static void msg_line(char *o, int max)
{
    if (asking) {
        sset(o, "Buscar", max);
        if (last_find[0] && !answer[0]) { scat(o, " [", max); scat(o, last_find, max); scat(o, "]", max); }
        scat(o, ": ", max);
        scat(o, answer, max);
        scat(o, "_", max);
    } else
        sset(o, status[0] ? status : HELP, max);
}

/* ============================================================ MODO CONSOLA */

static char scr[MAXCOLS + 8];

static void pc(int c) { char s[2]; s[0] = (char)c; s[1] = 0; K->print(s); }

/* lo que mide la consola. kapi 12 lo dice; los kernels viejos son de 80x25 */
static void con_dims(int *cols, int *rows)
{
    *cols = 80;
    *rows = 25;
    if (K->ver >= 12 && K->con_size) K->con_size(cols, rows);
    if (*cols > MAXCOLS) *cols = MAXCOLS;
    if (*cols < 20) *cols = 20;
    if (*rows < 5) *rows = 5;
}

/* escribe 'w' celdas de s en la fila actual (sin dar la vuelta: nunca se llega a la ultima columna) */
static void put_row(const char *s, int w)
{
    int i, end = 0;
    for (i = 0; i < w; i++) {
        if (!end && !s[i]) end = 1;
        scr[i] = end ? ' ' : s[i];
    }
    scr[w] = 0;
    K->print(scr);
}

static void con_draw(int cols, int rows)
{
    int r, t = top, crow = 0, ls = line_start(cur), w = cols - 1, tr = rows - 2, ended = 0;
    char line[128];

    pc(146);
    pc(19);                                       /* home: se repinta encima, sin borrar (no parpadea) */
    for (r = 0; r < tr; r++) {
        if (!ended && t == ls) crow = r;
        if (ended) { int i; for (i = 0; i < w; i++) scr[i] = ' '; scr[w] = 0; K->print(scr); }
        else {
            render_line(t, scr, w);
            scr[w] = 0;
            K->print(scr);
            if (line_end(t) >= len) ended = 1;
            else t = next_line(t);
        }
        pc('\n');
    }
    /* barra de estado en video inverso */
    status_bar(line, sizeof line);
    pc(18);
    put_row(line, w);
    pc(146);
    pc('\n');
    msg_line(line, sizeof line);
    put_row(line, w);
    /* cursor donde toca */
    pc(19);
    for (r = 0; r < crow; r++) pc(17);
    {
        int c = asking ? 0 : vcol_of(cur) - left;
        if (asking) { for (r = crow; r < rows - 1; r++) pc(17); c = slen2(line) - 1; }
        if (c > w - 1) c = w - 1;
        for (r = 0; r < c; r++) pc(29);
    }
}

static void console_editor(void)
{
    int cols, rows;
    con_dims(&cols, &rows);
    page_rows = rows - 2;
    pc(146);
    pc(147);
    if (K->cursor) K->cursor(1);
    if (!status[0]) sset(status, HELP, sizeof status);
    while (!quit) {
        int k;
        scroll_to_cursor(rows - 2, cols - 1);
        con_draw(cols, rows);
        do {
            k = K->poll();
            if (!k) K->sleep(5);
        } while (!k);
        status[0] = 0;
        handle_key(k);
    }
    pc(147);
    pc(19);
}

/* ============================================================ MODO VENTANA (WTK) */

static int id_canvas, can_cols = 50;
static const char *const m_archivo[] = { "Guardar  ^O", "Guardar y salir", "Salir  ^X", "Ayuda  ^G" };
static const char *const m_editar[]  = { "Buscar  ^W", "Buscar otra vez", "Cortar linea  ^K", "Pegar  ^U" };

static void menu_archivo(int item)
{
    if (item == 0) do_save();
    else if (item == 1) { do_save(); if (!dirty) wt_close(); }
    else if (item == 2) { if (handle_key(24) == 0) wt_close(); }
    else wt_msg(HELP);
    wt_redraw();
}

static void menu_editar(int item)
{
    if (item == 0) handle_key(23);
    else if (item == 1) { if (last_find[0]) find_next(last_find); else handle_key(23); }
    else if (item == 2) handle_key(11);
    else handle_key(21);
    wt_redraw();
}

static void draw_canvas(struct surf *s, int w, int h)
{
    int cols = w / 8, rows = (h / 16) - 2, r, t, ls = line_start(cur), x, ended = 0;
    char line[128], row[MAXCOLS + 1];

    if (rows < 1) rows = 1;
    if (cols < 1) cols = 1;
    if (cols > MAXCOLS) cols = MAXCOLS;
    page_rows = rows;
    can_cols = cols;
    scroll_to_cursor(rows, cols);
    t = top;
    s_rect(s, 0, 0, w, h, C_WHITE);
    for (r = 0; r < rows && !ended; r++) {
        render_line(t, row, cols);
        for (x = 0; x < cols; x++)
            if (row[x] != ' ') s_glyph(s, x * 8, r * 16, (u8)row[x], C_BLACK, C_WHITE);
        if (t == ls && !asking) {                           /* el cursor: celda en inverso */
            int cc = vcol_of(cur) - left;
            if (cc >= 0 && cc < cols)
                s_glyph(s, cc * 8, r * 16, (u8)row[cc], C_WHITE, C_BLACK);
        }
        if (line_end(t) >= len) ended = 1;
        else t = next_line(t);
    }
    /* barra de estado y linea de mensajes abajo */
    s_rect(s, 0, h - 32, w, 16, C_BLUE);
    status_bar(line, sizeof line);
    s_text(s, 2, h - 32, line, C_WHITE, -1);
    s_rect(s, 0, h - 16, w, 16, asking ? C_LGREY : C_WHITE);
    msg_line(line, sizeof line);
    s_text(s, 2, h - 16, line, C_BLACK, -1);
}

/* clic en el texto: pone el cursor ahi */
static void click_canvas(int id, int x, int y, int btn)
{
    int r = y / 16, t = top, i;
    (void)id; (void)btn;
    if (r >= page_rows || asking) return;
    for (i = 0; i < r && line_end(t) < len; i++) t = next_line(t);
    goto_vcol(t, left + x / 8);
    want_col = -1;
    wt_redraw();
}

static int key_hook(int k)
{
    if (k == 27 && asking) k = 3;                  /* ESC cancela la busqueda */
    status[0] = 0;
    handle_key(k);
    if (quit) { wt_close(); return 1; }
    wt_redraw();
    return 1;                                      /* el editor se come todas las teclas */
}

static void free_bank(void)
{
    if (bank && K->ram) K->ram(RAM_FREE, bank, 0, 0);
    bank = 0;
}

static void armar(void)
{
    wt_menu("Archivo", m_archivo, 4, menu_archivo);
    wt_menu("Editar", m_editar, 4, menu_editar);
    id_canvas = wt_canvas(0, 0, 0, 0, draw_canvas, click_canvas);     /* con FILLW|FILLH, w y h son el margen */
    wt_anchor(id_canvas, WT_FILLW | WT_FILLH);
    wt_on_key(key_hook);
    wt_on_close(free_bank);                        /* devolver el banco de RAM al cerrar la ventana */
    if (!status[0]) sset(status, HELP, sizeof status);
}

/* ============================================================ arranque */

static void load_file(void)
{
    unsigned total = 0;
    int n, i, k;
    const char *a = K->args;

    path[0] = 0;
    if (a) {
        int j = 0;
        i = 0;
        while (a[i] == ' ' || a[i] == '"') i++;             /* quita espacios y comillas */
        while (a[i] && a[i] != '"' && j < (int)sizeof path - 1) path[j++] = a[i++];
        while (j > 0 && path[j - 1] == ' ') j--;            /* y el espacio del final */
        path[j] = 0;
    }
    if (!path[0]) { sset(status, "Archivo nuevo (sin nombre)", sizeof status); return; }
    n = K->read(path, buf, cap - 1, &total);
    if (n < 0) {
        len = 0;
        sset(status, "Archivo nuevo: ", sizeof status);
        scat(status, path, sizeof status);
        return;
    }
    /* CRLF -> LF (se vuelven a poner al guardar) */
    for (i = k = 0; i < n; i++) {
        if (buf[i] == '\r' && i + 1 < n && buf[i + 1] == '\n') { crlf = 1; continue; }
        buf[k++] = buf[i];
    }
    len = k;
    if (total > (unsigned)n) sset(status, "OJO: el archivo no cabe entero (no lo guardes)", sizeof status);
}

int mod_main(const struct kapi *k)
{
    K = k;
    /* memoria del texto: un banco del asignador del sistema; si no hay, el estatico */
    bank = 0;
    if (K->ver >= 7 && K->ram) {
        bank = (unsigned long)K->ram(RAM_ALLOC, 0, 1, "EDITOR");
        if (bank) { buf = (char *)bank; cap = BANK_TEXT; clip = (char *)(bank + BANK_TEXT); clip_cap = BANK_CLIP; }
    }
    if (!bank) { buf = fallback; cap = STATIC_MAX; clip = fallback_clip; clip_cap = STATIC_CLIP; }
    len = cur = top = left = 0;
    dirty = warned = quit = crlf = asking = 0;
    clip_len = clip_fresh = 0;
    want_col = -1;
    status[0] = 0;
    load_file();

    if (K->scr_w && K->scr_w() > 0) {              /* el escritorio esta abierto: ventana */
        win_mode = 1;
        return wt_window("EDITOR", 640, 420, 1, armar);
    }
    win_mode = 0;
    console_editor();
    free_bank();
    return MOD_OK;
}
