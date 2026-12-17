/* files.c - explorador de archivos en ventana (modulo /SYS/FILES.APP). Hecho con WTK.
 *
 * Lista las unidades (DRIVES) y la carpeta SYS:, navega por FAT, BFS, EXT4 e ISO9660. Doble clic o Enter abre:
 * .BAS se carga en BASIC y se ejecuta en una terminal, .ELF corre en ring 3, .ICB se ve como imagen, .APP de SYS:
 * se abre como ventana y el resto como texto. Retroceso sube de carpeta (o vuelve de un visor), ESC vuelve.
 */
#include "sys/wtk.h"
#include "mod_head.h"

#define MAXE 200
#define NAMEL 24

struct ent { char name[NAMEL]; unsigned size; u8 kind; };    /* kind: 0 archivo, 1 carpeta, 2 unidad */
enum { V_LIST, V_TEXT, V_ICB };

static struct ent ents[MAXE];
static int nents, status_err;
static char path[100];                      /* "" = raiz */
static struct icon ic_dir, ic_file, ic_bas, ic_drive, ic_cd, ic_view;
static int view = V_LIST;
static char fbuf[40961];
static char vtitle[NAMEL];
static const char *msg;

/* los renglones de la lista: "NOMBRE\tTAMANO" (WTK pone lo de despues del tabulador a la derecha) */
static char itxt[MAXE][NAMEL + 16];
static const char *items[MAXE];
static int sel = -1;
static char estado[48];
static int c_path, c_list, c_text, c_icb, c_up, c_back, c_est;

static void add(const char *name, unsigned size, int kind)
{
    if (nents >= MAXE || (name[0] == '.' && (name[1] == 0 || (name[1] == '.' && name[2] == 0))))
        return;
    scopy(ents[nents].name, name, NAMEL);
    ents[nents].size = size;
    ents[nents].kind = (u8)kind;
    nents++;
}

static void dircb(const char *name, unsigned size, int isdir)
{
    add(name, size, isdir ? 1 : 0);
}

static void sort_dirs_first(void)
{
    int i, j;
    static struct ent t;
    for (i = 1; i < nents; i++)
        for (j = i; j > 0 && ents[j].kind == 1 && ents[j - 1].kind == 0; j--) {
            t = ents[j]; ents[j] = ents[j - 1]; ents[j - 1] = t;
        }
}

static void list(void)
{
    nents = 0;
    status_err = 0;
    msg = 0;
    if (!path[0]) {
        char ln[64];
        int i, k;
        for (i = 0; K->drive_line(i, ln); i++) {
            for (k = 0; ln[k] && ln[k] != ' '; k++)
                ;
            ln[k] = 0;
            add(ln, 0, 2);
        }
        add("SYS", 0, 2);
        return;
    }
    status_err = K->dir(path, dircb);
    sort_dirs_first();
    if (!status_err && nents < MAXE) {          /* ".." arriba de todo: subir un nivel */
        int i;
        for (i = nents; i > 0; i--) ents[i] = ents[i - 1];
        scopy(ents[0].name, "..", NAMEL);
        ents[0].size = 0;
        ents[0].kind = 3;
        nents++;
    }
}

static void go_up(void)
{
    int n = slen(path);
    if (!n)
        return;
    while (n > 0 && path[n - 1] != '/' && path[n - 1] != ':')
        n--;
    if (n > 0 && path[n - 1] == ':')
        path[0] = 0;
    else if (n > 0)
        path[n - 1] = 0;
    else
        path[0] = 0;
    list();
}

static void full_path(char *out, const char *name)
{
    int n;
    scopy(out, path, 100);
    n = slen(out);
    if (n && out[n - 1] != ':' && n < 98)
        out[n++] = '/';
    scopy(out + n, name, 100 - n);
}


static const struct icon *icon_for(const struct ent *e)
{
    if (e->kind == 2)
        return (e->name[0] == 'C' && e->name[1] == 'D') ? &ic_cd : &ic_drive;
    if (e->kind == 1 || e->kind == 3)
        return &ic_dir;
    return ends_with(e->name, ".BAS") ? &ic_bas : &ic_file;
}

static void icono(struct surf *S, int x, int y, int item)
{
    if (item >= 0 && item < nents)
        icon_draw(S, icon_for(&ents[item]), x, y, 1);
}

static void draw_path(struct surf *S, int w, int h)
{
    s_rect(S, 0, 0, w, h, C_BLACK);
    s_text(S, 4, (h - 16) / 2, view == V_LIST ? (path[0] ? path : "UNIDADES") : vtitle, C_LGREEN, C_BLACK);
}

static void draw_icb(struct surf *S, int w, int h)
{
    int blk = 12;
    s_rect(S, 0, 0, w, h, C_BLACK);
    while (blk > 1 && (ic_view.w * blk > w - 8 || ic_view.h * blk > h - 8))
        blk--;
    icon_draw(S, &ic_view, (w - ic_view.w * blk) / 2, (h - ic_view.h * blk) / 2, blk);
}

/* pasa ents[] a los renglones de la lista y pone el estado de abajo */
static void refrescar(void)
{
    int i;
    for (i = 0; i < nents; i++) {
        char *o = itxt[i];
        const struct ent *e = &ents[i];
        scopy(o, e->name, NAMEL);
        o += slen(o);
        if (e->kind == 0) { *o++ = '\t'; utoa(o, e->size); }
        else if (e->kind == 1) scopy(o, "\t<CARPETA>", 12);
        else if (e->kind == 3) scopy(o, "\t<ARRIBA>", 12);
        items[i] = itxt[i];
    }
    if (status_err) { items[0] = "NO SE PUDO LEER (SIN DISCO / FORMATO)"; nents = 0; }
    sel = -1;
    wt_items(c_list, items, status_err ? 1 : nents);
    if (msg) scopy(estado, msg, (int)sizeof estado);
    else { char *o = utoa(estado, (unsigned)(nents && ents[0].kind == 3 ? nents - 1 : nents)); scopy(o, nents == 1 ? " ELEMENTO" : " ELEMENTOS", 12); }
    wt_text(c_est, estado);
    wt_color(c_est, msg ? C_RED : C_T_TEXTO_DIS, -1);
}

/* que se ve: la lista o uno de los visores */
static void ver(int v)
{
    view = v;
    wt_show(c_list, v == V_LIST);
    wt_show(c_up, v == V_LIST);
    wt_show(c_est, v == V_LIST);
    wt_show(c_text, v == V_TEXT);
    wt_show(c_icb, v == V_ICB);
    wt_show(c_back, v != V_LIST);
    wt_focus(v == V_LIST ? c_list : v == V_TEXT ? c_text : c_back);
    wt_redraw();
}

static void open_entry(int i)
{
    const struct ent *e = &ents[i];
    struct wctx *c = wt_ctx();
    char full[100];
    unsigned total = 0;
    int n;

    msg = 0;
    if (e->kind == 3) {
        go_up();
        return;
    }
    if (e->kind == 2) {
        scopy(path, e->name, 90);
        n = slen(path);
        path[n] = ':';
        path[n + 1] = 0;
        list();
        return;
    }
    if (e->kind == 1) {
        full_path(full, e->name);
        scopy(path, full, 100);
        list();
        return;
    }
    full_path(full, e->name);
    if (ends_with(e->name, ".BAS")) {
        if (K->basic_busy()) { msg = "BASIC OCUPADO"; return; }
        n = K->read(full, fbuf, 40960, &total);
        if (n < 0 || total > 40960) { msg = "NO SE PUDO CARGAR"; return; }
        K->load_basic(fbuf, n);
        if (c) c->run_basic("RUN");
        msg = "CARGADO Y EJECUTANDO EN LA TERMINAL";
        return;
    }
    if (ends_with(e->name, ".ELF")) {             /* programa de ring 3: corre en la terminal con su NPA */
        char ln[140];
        int k = 0;
        const char *p = "RUN3 \"";
        while (*p) ln[k++] = *p++;
        for (p = full; *p && k < 136; p++) ln[k++] = *p;
        ln[k++] = '"';
        ln[k] = 0;
        if (c) c->run_basic(ln);
        msg = "EJECUTANDO EN LA TERMINAL (RING 3)";
        return;
    }
    if ((ends_with(e->name, ".SID") || ends_with(e->name, ".PRG")) && K->ver >= 22) {   /* al emulador de C64 */
        char ln[140];
        int k = 0;
        const char *p = "C64.APP ";
        while (*p) ln[k++] = *p++;
        for (p = full; *p && k < 138; p++) ln[k++] = *p;
        ln[k] = 0;
        if (c) c->launch(ln);
        msg = ends_with(e->name, ".SID") ? "SONANDO EN EL C64" : "CARGADO EN EL C64";
        return;
    }
    if (ends_with(e->name, ".APP") && full[0] == 'S' && full[1] == 'Y' && full[2] == 'S') {
        if (c) c->launch(e->name);
        return;
    }
    scopy(vtitle, e->name, NAMEL);
    if (ends_with(e->name, ".ICB")) {
        n = K->read(full, fbuf, 1200, 0);
        if (n <= 0 || !icb_parse(&ic_view, fbuf, n)) { msg = "ICONO NO VALIDO"; return; }
        ver(V_ICB);
        return;
    }
    n = K->read(full, fbuf, 40960, &total);
    if (n < 0) { msg = "NO SE PUDO LEER"; return; }
    fbuf[n] = 0;
    wt_textsrc(c_text, fbuf);
    ver(V_TEXT);
}

static void on_list(int id)
{
    (void)id;
    if (wt_ev != WT_EV_ACTIVATE || sel < 0 || sel >= nents) return;
    open_entry(sel);
    if (view == V_LIST) refrescar();
}

static void on_up(int id) { (void)id; msg = 0; go_up(); refrescar(); }
static void on_back(int id) { (void)id; ver(V_LIST); }

static int on_key(int k)
{
    if (k == 8 || k == 27) {
        if (view != V_LIST) ver(V_LIST);
        else if (k == 8) on_up(0);
        else return 0;
        return 1;
    }
    return 0;
}

static int seqs(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

/* kapi 22: ARCHIVOS abierto con una ruta (un icono de ~/DESKTOP): si es carpeta se entra; si es archivo, se va a su
 * carpeta y se abre como con doble clic. Se mira tambien despues, por si ya estaba abierto. */
static void abrir_arg(void)
{
    const char *a;
    char p[100];
    int n, i;
    if (K->ver < 22 || !K->app_arg || !(a = K->app_arg(0)))
        return;
    scopy(p, a, 100);
    n = slen(p);
    while (n > 0 && p[n - 1] != '/' && p[n - 1] != ':') n--;
    if (n <= 0) return;
    msg = 0;
    scopy(path, p, 100);                        /* primero como carpeta */
    list();
    if (status_err) {                           /* no: es un archivo, a su carpeta */
        path[p[n - 1] == '/' ? n - 1 : n] = 0;
        list();
        for (i = 0; i < nents; i++)
            if (seqs(ents[i].name, p + n)) { if (view != V_LIST) ver(V_LIST); open_entry(i); break; }
    }
    if (view == V_LIST) { refrescar(); ver(V_LIST); }
}

static void build(void)
{
    icon_load(&ic_dir, "DIR.ICB");
    icon_load(&ic_file, "FILE.ICB");
    icon_load(&ic_bas, "BAS.ICB");
    icon_load(&ic_drive, "DRIVE.ICB");
    icon_load(&ic_cd, "CD.ICB");
    wt_background(C_LGREY);
    c_path = wt_canvas(4, 2, 4, 18, draw_path, 0);
    wt_anchor(c_path, WT_FILLW);
    c_list = wt_list(4, 22, 4, 34, items, 0, &sel, on_list);
    wt_anchor(c_list, WT_FILLW | WT_FILLH);
    wt_list_icons(c_list, icono);
    c_text = wt_textview(4, 22, 4, 34, "");
    wt_anchor(c_text, WT_FILLW | WT_FILLH);
    wt_color(c_text, C_LGREEN, C_BLACK);
    c_icb = wt_canvas(4, 22, 4, 34, draw_icb, 0);
    wt_anchor(c_icb, WT_FILLW | WT_FILLH);
    c_up = wt_button(4, 4, 72, 24, "SUBIR", on_up);
    wt_anchor(c_up, WT_BOTTOM);
    c_back = wt_button(4, 4, 80, 24, "VOLVER", on_back);
    wt_anchor(c_back, WT_BOTTOM);
    c_est = wt_label(84, 8, "");
    wt_anchor(c_est, WT_BOTTOM);
    wt_on_key(on_key);
    wt_on_tick(abrir_arg);
    path[0] = 0;
    list();
    refrescar();
    ver(V_LIST);
    abrir_arg();
}

int mod_main(const struct kapi *api)
{
    K = api;
    return wt_window("ARCHIVOS", 520, 380, 1, build);
}
