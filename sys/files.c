/* files.c - explorador de archivos en ventana (modulo /SYS/FILES.APP). Hecho con WTK.
 *
 * Lista las unidades (DRIVES) y la carpeta SYS:, navega por FAT, BFS, EXT4 e ISO9660. Doble clic o Enter abre:
 * .BAS se carga en BASIC y se ejecuta en una terminal, .ELF corre en ring 3, .ICB se ve como imagen, .APP de SYS:
 * se abre como ventana y el resto como texto. Retroceso sube de carpeta (o vuelve de un visor), ESC vuelve.
 *
 * 0007: CARPETA (nueva), RENOMBRAR y BORRAR (pregunta antes; una carpeta tiene que estar vacia). Arrastrar un renglon
 * y soltarlo FUERA de la ventana lo copia a ~/DESKTOP (sale en el escritorio; una carpeta se copia con lo de adentro);
 * soltarlo sobre una carpeta de la lista lo mueve ahi (o sobre ".." a la de arriba). Supr = BORRAR.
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
static int c_new, c_ren, c_del, c_lnom, c_inp, c_ok, c_no;
static int pedir;                                   /* 0 nada, 1 nombre de la carpeta nueva, 2 nombre nuevo */
static char nombre[NAMEL];
static char hecho[48];                              /* lo que salio bien (se ve en gris abajo) */
static int borrar_pend = -1;                        /* BORRAR pulsado una vez sobre ese renglon: falta confirmar */
static int seqs(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}
static int ver_lista_botones(void);
static void on_no(int id);
static void on_del(int id);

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
    ver_lista_botones();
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
    if (ends_with(e->name, ".MID") && K->ver >= 22) {           /* 0007: al reproductor MIDI */
        char ln[140];
        int k = 0;
        const char *p = "MIDI.APP ";
        while (*p) ln[k++] = *p++;
        for (p = full; *p && k < 138; p++) ln[k++] = *p;
        ln[k] = 0;
        if (c) c->launch(ln);
        msg = "SONANDO EN MIDI";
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
    if (pedir) {                                    /* escribiendo un nombre: Esc cancela, lo demas a la caja */
        if (k == 27) { on_no(0); return 1; }
        return 0;
    }
    if (view == V_LIST && k == KEY_DEL) { on_del(0); return 1; }    /* Supr */
    if (k == 8 || k == 27) {
        if (view != V_LIST) ver(V_LIST);
        else if (k == 8) on_up(0);
        else return 0;
        return 1;
    }
    return 0;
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

/* ---- 0007: carpeta nueva, renombrar, borrar, copiar y mover ---- */
static int ver_lista_botones(void)
{
    int l = view == V_LIST, p = l && pedir;
    wt_show(c_up, l && !p); wt_show(c_new, l && !p); wt_show(c_ren, l && !p); wt_show(c_del, l && !p);
    wt_show(c_est, l && !p);
    wt_show(c_lnom, p); wt_show(c_inp, p); wt_show(c_ok, p); wt_show(c_no, p);
    return 0;
}
static int en_carpeta(void) { return path[0] && !(path[0] == 'S' && path[1] == 'Y' && path[2] == 'S' && path[3] == ':'); }
static int nombre_ok(const char *n)
{
    int i;
    if (!n[0] || (n[0] == '.' && (!n[1] || n[1] == '.'))) return 0;
    for (i = 0; n[i]; i++)
        if (n[i] == '/' || n[i] == ':' || n[i] == '"' || n[i] == '\\' || n[i] == '*' || n[i] == '?') return 0;
    return 1;
}
static void preguntar(int que)
{
    if (!en_carpeta()) { msg = "ENTRA A UNA CARPETA"; refrescar(); return; }
    if (que == 2 && (sel < 0 || sel >= nents || ents[sel].kind > 1)) { msg = "ELIGE QUE RENOMBRAR"; refrescar(); return; }
    pedir = que;
    scopy(nombre, que == 2 ? ents[sel].name : "", NAMEL);   /* carpeta nueva: vacio (Enter solo = CARPETA) */
    wt_text(c_lnom, que == 1 ? "CARPETA:" : "NOMBRE:");
    ver_lista_botones();
    wt_focus(c_inp);
    wt_redraw();
}
static void reponer(const char *quien)              /* volver a leer y dejar seleccionado ese nombre */
{
    int i;
    list();
    refrescar();
    for (i = 0; quien && i < nents; i++)
        if (seqs(ents[i].name, quien)) { sel = i; break; }
    wt_redraw();
}
static void on_ok(int id)
{
    char a[100], b[100];
    const char *m = 0;
    int i;
    (void)id;
    if (wt_ev && wt_ev != WT_EV_ACTIVATE) return;
    for (i = 0; nombre[i]; i++) if (nombre[i] >= 'a' && nombre[i] <= 'z') nombre[i] = (char)(nombre[i] - 32);
    if (pedir == 1 && !nombre[0]) {                 /* sin nombre: CARPETA, CARPETA2, CARPETA3... */
        int n = 1, k, hay;
        do {
            scopy(nombre, "CARPETA", NAMEL);
            if (n > 1) { nombre[7] = (char)('0' + n % 10); nombre[8] = 0; }
            for (hay = 0, k = 0; k < nents; k++) if (seqs(ents[k].name, nombre)) hay = 1;
        } while (hay && ++n < 10);
    }
    if (!nombre_ok(nombre)) m = "NOMBRE NO VALIDO";
    else if (pedir == 1) {
        full_path(a, nombre);
        if (K->fsop(FSOP_MKDIR, a, 0, 0, 0) != 0) m = "NO SE PUDO CREAR";
    } else if (pedir == 2 && sel >= 0 && sel < nents) {
        full_path(a, ents[sel].name);
        full_path(b, nombre);
        if (!seqs(a, b) && K->fsop(FSOP_RENAME, a, 0, 0, b) != 0) m = "NO SE PUDO RENOMBRAR";
    }
    pedir = 0;
    ver_lista_botones();
    wt_focus(c_list);
    reponer(m ? 0 : nombre);
    if (m) { msg = m; refrescar(); }
}
static void on_no(int id) { (void)id; pedir = 0; ver_lista_botones(); wt_focus(c_list); wt_redraw(); }
static void on_new(int id) { (void)id; preguntar(1); }
static void on_ren(int id) { (void)id; preguntar(2); }
static void on_del(int id)
{
    char a[100];
    (void)id;
    msg = 0;
    if (!en_carpeta() || sel < 0 || sel >= nents || ents[sel].kind > 1) { msg = "ELIGE QUE BORRAR"; refrescar(); return; }
    if (borrar_pend != sel) {                       /* no hay papelera: se pide otra vez */
        int k = sel;
        borrar_pend = sel;
        msg = "PULSA BORRAR OTRA VEZ";
        refrescar();
        sel = k;
        return;
    }
    borrar_pend = -1;
    full_path(a, ents[sel].name);
    if (K->fsop(FSOP_REMOVE, a, 0, 0, 0) != 0) msg = ents[sel].kind == 1 ? "CARPETA NO VACIA" : "NO SE PUDO BORRAR";
    reponer(0);
    if (msg) refrescar();
}

/* copiar un archivo entero: se lee a un banco de RAM y se escribe de un golpe (sirve para cualquier tamano) */
static int sin_at;
static int copiar_archivo(const char *de, const char *a, unsigned size)
{
    unsigned n = size / 0x2000000u + 1, total = 0;
    unsigned long long bank = K->ram(RAM_ALLOC, 0, n, "ARCHIVOS");
    int r, e;
    if (!bank) return -1;
    r = K->read(de, (char *)(unsigned long)bank, (int)(n * 0x2000000u - 1), &total);
    e = r < 0 ? -1 : K->fsop(FSOP_WRITE, a, (const void *)(unsigned long)bank, (unsigned)r, 0);
    K->ram(RAM_FREE, bank, 0, 0);
    if (!e && K->ver >= 26 && K->fsop(FSOP_ATTR_COPY, de, 0, 0, a) == -13) sin_at = 1;   /* tenia atributos y ese disco no los guarda */
    return e;
}
/* una carpeta con todo lo de adentro (hasta 6 niveles y 64 cosas por carpeta) */
#define CP_MAX 64
static struct { char n[NAMEL]; unsigned size; char dir; } cpl[6][CP_MAX];
static int cpn[6], cpd;
static void cp_cb(const char *name, unsigned size, int isdir)
{
    if (cpn[cpd] >= CP_MAX || name[0] == '.') return;
    scopy(cpl[cpd][cpn[cpd]].n, name, NAMEL);
    cpl[cpd][cpn[cpd]].size = size;
    cpl[cpd][cpn[cpd]].dir = (char)(isdir != 0);
    cpn[cpd]++;
}
static void unir(char *o, const char *dir, const char *n)
{
    int k;
    scopy(o, dir, 100);
    k = slen(o);
    if (k && o[k - 1] != ':' && k < 98) o[k++] = '/';
    scopy(o + k, n, 100 - k);
}
static int copiar(const char *de, const char *a, int dir, unsigned size)
{
    int i, e = 0;
    char x[100], y[100];
    if (!dir) return copiar_archivo(de, a, size);
    if (cpd >= 5) return -1;
    if (K->fsop(FSOP_MKDIR, a, 0, 0, 0) != 0) return -1;
    cpd++;
    cpn[cpd] = 0;
    if (K->dir(de, cp_cb) == 0)
        for (i = 0; i < cpn[cpd] && !e; i++) {
            unir(x, de, cpl[cpd][i].n);
            unir(y, a, cpl[cpd][i].n);
            e = copiar(x, y, cpl[cpd][i].dir, cpl[cpd][i].size);
        }
    cpd--;
    return e;
}
/* la ~/DESKTOP de este sistema (la misma lista que el escritorio) */
static int buscar_desktop(char *o)
{
    static const char *const dd[] = { "HD0.1:/DESKTOP", "HD0:/DESKTOP", "HD1.1:/DESKTOP", "HD2.1:/DESKTOP", "USB0.1:/DESKTOP", 0 };
    int i;
    cpd = 0;
    for (i = 0; dd[i]; i++) {
        cpn[0] = 0;
        if (K->dir(dd[i], cp_cb) == 0) { scopy(o, dd[i], 100); return 0; }
    }
    return -1;
}
static int existe_en(const char *dir, const char *n)
{
    int i;
    cpd = 0; cpn[0] = 0;
    if (K->dir(dir, cp_cb) != 0) return 0;
    for (i = 0; i < cpn[0]; i++) if (seqs(cpl[0][i].n, n)) return 1;
    return 0;
}
static void al_escritorio(int i)
{
    char d[100], de[100], a[100], nom[NAMEL];
    int n = 2, k;
    if (buscar_desktop(d)) { msg = "NO ENCUENTRO ~/DESKTOP"; return; }
    full_path(de, ents[i].name);
    if (seqs(de, d)) { msg = "ES LA MISMA CARPETA"; return; }
    scopy(nom, ents[i].name, NAMEL);
    while (existe_en(d, nom) && n < 10) {           /* ya hay uno: NOMBRE2, NOMBRE3... (antes del punto) */
        int p = slen(ents[i].name), q;
        for (q = p; q > 0 && ents[i].name[q - 1] != '.'; q--) ;
        if (!q || ents[i].kind == 1) q = p + 1;
        k = q - 1 < NAMEL - 3 ? q - 1 : NAMEL - 3;
        scopy(nom, ents[i].name, k + 1);
        nom[k] = (char)('0' + n);
        scopy(nom + k + 1, q <= p ? ents[i].name + q - 1 : "", NAMEL - k - 1);
        n++;
    }
    unir(a, d, nom);
    cpd = 0;
    msg = copiar(de, a, ents[i].kind == 1, ents[i].size) ? "NO SE PUDO COPIAR" : 0;
    if (!msg) scopy(hecho, sin_at ? "COPIADO (SIN SUS ATRIBUTOS)" : "COPIADO AL ESCRITORIO", 48);
    sin_at = 0;
}
static void mover_a(int i, int dest)                /* soltar el renglon i sobre la carpeta dest (o "..") */
{
    char de[100], a[100], d[100];
    full_path(de, ents[i].name);
    if (ents[dest].kind == 3) {                     /* ".." = la de arriba */
        int n = slen(path);
        scopy(d, path, 100);
        while (n > 0 && d[n - 1] != '/' && d[n - 1] != ':') n--;
        if (n > 0 && d[n - 1] == '/') n--;         /* "HD0.1:/A/B" -> "HD0.1:/A"; "HD0.1:/A" -> "HD0.1:" */
        if (n <= 0) return;
        d[n] = 0;
    } else full_path(d, ents[dest].name);
    unir(a, d, ents[i].name);
    if (K->fsop(FSOP_RENAME, de, 0, 0, a) != 0) {   /* otro disco: copiar y borrar */
        cpd = 0;
        if (copiar(de, a, ents[i].kind == 1, ents[i].size) || (ents[i].kind == 0 && K->fsop(FSOP_REMOVE, de, 0, 0, 0)))
            { msg = "NO SE PUDO MOVER"; return; }
    }
    scopy(hecho, "MOVIDO A ", 48);
    scopy(hecho + 9, ents[dest].kind == 3 ? ".." : ents[dest].name, 38);
    if (sin_at) scopy(hecho, "MOVIDO (ESE DISCO NO GUARDA SUS ATRIBUTOS)", 48);
    sin_at = 0;
    list();
}

/* el raton pasa primero por aqui (se envuelve el de WTK): arrastrar renglones de la lista */
static void (*wt_raton)(struct wctx *, int, int, int, int);
static int arr_de = -1, arr_x, arr_y, arr_mov;
static int fila_en(int x, int y)
{
    const struct wt_widget *g = &wt_me.w[c_list];
    int r;
    if (x < g->rx || x >= g->rx + g->rw - 16 || y < g->ry + 2 || y >= g->ry + g->rh - 2) return -1;
    r = g->top + (y - g->ry - 2) / 16;
    return r < nents ? r : -1;
}
static void raton(struct wctx *c, int x, int y, int btn, int prev)
{
    int press = (btn & 1) && !(prev & 1), rel = !(btn & 1) && (prev & 1);
    if (view == V_LIST && !pedir && !status_err && en_carpeta()) {
        if (press) {
            int f = fila_en(x, y);
            arr_de = f >= 0 && ents[f].kind <= 1 ? f : -1;
            arr_x = x; arr_y = y; arr_mov = 0;
        } else if ((btn & 1) && arr_de >= 0) {
            if (!arr_mov && (x - arr_x) * (x - arr_x) + (y - arr_y) * (y - arr_y) > 64) {
                arr_mov = 1;
                wt_text(c_est, "FUERA = AL ESCRITORIO");
                wt_color(c_est, C_BLUE, -1);
            }
            if (arr_mov) return;                    /* que WTK no mueva la seleccion mientras tanto */
        } else if (rel && arr_de >= 0 && arr_mov) {
            int i = arr_de, f = fila_en(x, y);
            arr_de = -1;
            msg = 0;
            hecho[0] = 0;
            if (x < 0 || y < 0 || x >= c->w || y >= c->h) al_escritorio(i);
            else if (f >= 0 && f != i && (ents[f].kind == 1 || ents[f].kind == 3)) mover_a(i, f);
            refrescar();
            if (!msg && hecho[0]) { scopy(estado, hecho, 48); wt_text(c_est, estado); }
            wt_redraw();
            return;
        } else if (rel) arr_de = -1;
    }
    wt_raton(c, x, y, btn, prev);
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
    c_up = wt_button(4, 4, 64, 24, "SUBIR", on_up);
    wt_anchor(c_up, WT_BOTTOM);
    c_new = wt_button(72, 4, 80, 24, "CARPETA", on_new);
    wt_anchor(c_new, WT_BOTTOM);
    c_ren = wt_button(156, 4, 96, 24, "RENOMBRAR", on_ren);
    wt_anchor(c_ren, WT_BOTTOM);
    c_del = wt_button(256, 4, 72, 24, "BORRAR", on_del);
    wt_anchor(c_del, WT_BOTTOM);
    c_lnom = wt_label(4, 8, "NOMBRE:");
    wt_anchor(c_lnom, WT_BOTTOM);
    c_inp = wt_input(76, 6, 200, nombre, NAMEL, on_ok);
    wt_anchor(c_inp, WT_BOTTOM);
    c_ok = wt_button(284, 4, 88, 24, "ACEPTAR", on_ok);
    wt_anchor(c_ok, WT_BOTTOM);
    c_no = wt_button(376, 4, 96, 24, "CANCELAR", on_no);
    wt_anchor(c_no, WT_BOTTOM);
    c_back = wt_button(4, 4, 80, 24, "VOLVER", on_back);
    wt_anchor(c_back, WT_BOTTOM);
    c_est = wt_label(336, 8, "");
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
    int r;
    K = api;
    r = wt_window("ARCHIVOS", 520, 380, 1, build);
    if (r == MOD_WINAPP && wt_me.app.mouse != raton) {     /* el raton pasa antes por raton() (arrastrar) */
        wt_raton = wt_me.app.mouse;
        wt_me.app.mouse = raton;
    }
    return r;
}
