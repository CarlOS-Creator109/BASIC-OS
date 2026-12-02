/* hubadmin.c - administrar la tienda de PKG (el hub) desde Linux, con SDL2: ver la lista, BORRAR y AGREGAR programas.
 *
 * Habla con hub/server.py:  GET /list,  POST /upload ("BOSUP 1", lo mismo que manda PKG)  y  POST /delete ("BOSDEL 1").
 * Borrar siempre pide la clave del hub (HUB_KEY, la personal), aunque la tienda acepte subidas sin clave.
 * La red la hace el programa curl en un hilo aparte (la ventana no se congela mientras Render despierta). La clave nunca
 * va en la linea de comandos de curl: va dentro del cuerpo, en un archivo temporal 0600 que se borra al terminar.
 *
 * Compilar:  make tools/hubadmin        (necesita SDL2, SDL2_ttf y curl:  sudo pacman -S sdl2 sdl2_ttf curl ttf-dejavu)
 * Usar:      tools/hubadmin [https://mi-hub.onrender.com] [tienda]
 *   Sin argumentos: https://basic-os.onrender.com, tienda principal. tienda = liberty, plugins... (la de /liberty/list)
 *   La clave se busca en BASICOS_ADMIN_KEY y luego en ~/BASIC-OS/hub.key; si no hay, se pide (y no se guarda en ningun lado).
 *
 * Teclas:  flechas/clic = elegir, Espacio = marcar varios, Supr o D = borrar (pregunta antes), A = agregar un archivo,
 *          T = cambiar de tienda, R/F5 = recargar, Esc = salir.  Tambien se puede ARRASTRAR un .BIN o .BAS a la ventana.
 * Licencia: GPL-2.0-or-later, como el resto de BASIC-OS.
 */
#define _GNU_SOURCE
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <sys/stat.h>

static const SDL_Color C_BG = { 0x35, 0x28, 0x79, 255 }, C_PANEL = { 0x6c, 0x5e, 0xb5, 255 }, C_WHITE = { 255, 255, 255, 255 },
                       C_GREEN = { 0x9a, 0xd2, 0x84, 255 }, C_YELLOW = { 0xb8, 0xc7, 0x6f, 255 }, C_CYAN = { 0x70, 0xa4, 0xb2, 255 },
                       C_GREY = { 0x95, 0x95, 0x95, 255 }, C_DARK = { 0x22, 0x1a, 0x52, 255 }, C_RED = { 0xd0, 0x70, 0x60, 255 };

static SDL_Window *Win;
static SDL_Renderer *R;
static TTF_Font *font;
static int WW = 980, WH = 640, cw = 8, chh = 16, mx, my;
static char hub[256] = "https://basic-os.onrender.com", store[32], key[160];
static char status[400];
static int status_err;

static void scopy(char *d, const char *s, size_t max) { snprintf(d, max, "%s", s); }
static void trim(char *s)
{
    int n = (int)strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ')) s[--n] = 0;
}
static void set_status(int err, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(status, sizeof status, fmt, ap);
    va_end(ap);
    status_err = err;
}
static int u8len(const char *s) { int n = 0; for (; *s; s++) if ((*s & 0xC0) != 0x80) n++; return n; }
static void u8pop(char *s)
{
    int n = (int)strlen(s);
    while (n > 0 && (s[n - 1] & 0xC0) == 0x80) n--;
    if (n > 0) n--;
    s[n] = 0;
}

static void load_key(void)
{
    const char *home = getenv("HOME");
    char path[512], line[256];
    FILE *f;
    if (getenv("BASICOS_ADMIN_KEY")) { scopy(key, getenv("BASICOS_ADMIN_KEY"), sizeof key); return; }
    if (!home) return;
    snprintf(path, sizeof path, "%s/BASIC-OS/hub.key", home);
    if ((f = fopen(path, "r"))) {
        if (fgets(line, sizeof line, f)) { trim(line); scopy(key, line, sizeof key); }
        fclose(f);
    }
}

/* ================= red: curl en un hilo ================= */
enum { J_NONE, J_LIST, J_UPLOAD, J_DELETE };
static SDL_atomic_t job_busy, job_done;
static int job_kind, job_code;
static char *job_out;
static size_t job_len;
static char job_url[600], job_file[256], job_name[16];

static int run_curl(const char *url, const char *postfile, char **out, size_t *len, int *code)
{
    int pfd[2];
    pid_t pid;
    size_t cap = 65536, n = 0;
    char *buf = malloc(cap), data[300];
    ssize_t r;
    if (!buf || pipe(pfd) < 0) return -1;
    pid = fork();
    if (pid == 0) {
        int dn = open("/dev/null", O_WRONLY);
        dup2(pfd[1], 1);
        if (dn >= 0) dup2(dn, 2);
        close(pfd[0]);
        if (postfile) {
            snprintf(data, sizeof data, "@%s", postfile);
            execlp("curl", "curl", "-sS", "-m", "300", "-w", "\n%{http_code}", "-H", "Content-Type: application/octet-stream",
                   "--data-binary", data, url, (char *)0);
        } else
            execlp("curl", "curl", "-sS", "-L", "-m", "180", "-w", "\n%{http_code}", url, (char *)0);
        _exit(127);
    }
    close(pfd[1]);
    while ((r = read(pfd[0], buf + n, cap - n - 1)) > 0) {
        n += (size_t)r;
        if (n + 1 >= cap) { cap *= 2; buf = realloc(buf, cap); }
    }
    close(pfd[0]);
    waitpid(pid, 0, 0);
    buf[n] = 0;
    {
        char *nl = strrchr(buf, '\n');
        *code = nl ? atoi(nl + 1) : 0;
        if (nl) { *nl = 0; n = (size_t)(nl - buf); }
    }
    *out = buf;
    *len = n;
    return 0;
}

static int job_thread(void *u)
{
    (void)u;
    run_curl(job_url, job_file[0] ? job_file : 0, &job_out, &job_len, &job_code);
    if (job_file[0]) unlink(job_file);                   /* llevaba la clave: no se queda en el disco */
    SDL_AtomicSet(&job_done, 1);
    return 0;
}

static void store_url(char *out, size_t n, const char *path)
{
    snprintf(out, n, "%s%s%s%s", hub, store[0] ? "/" : "", store, path);
}

static int start_job(int kind, const char *path, const char *postfile, const char *name)
{
    SDL_Thread *t;
    if (SDL_AtomicGet(&job_busy)) return 0;
    job_kind = kind;
    store_url(job_url, sizeof job_url, path);
    scopy(job_file, postfile ? postfile : "", sizeof job_file);
    scopy(job_name, name ? name : "", sizeof job_name);
    free(job_out); job_out = 0;
    SDL_AtomicSet(&job_done, 0);
    SDL_AtomicSet(&job_busy, 1);
    t = SDL_CreateThread(job_thread, "curl", 0);
    if (!t) { SDL_AtomicSet(&job_busy, 0); if (postfile) unlink(postfile); return 0; }
    SDL_DetachThread(t);
    return 1;
}

/* cuerpo de una peticion con clave: a un temporal 0600 */
static int body_file(char *path, size_t n, const char *head, const void *data, size_t len)
{
    int fd;
    snprintf(path, n, "/tmp/hubadmin-XXXXXX");
    fd = mkstemp(path);
    if (fd < 0) return -1;
    fchmod(fd, 0600);
    if (write(fd, head, strlen(head)) != (ssize_t)strlen(head) || (len && write(fd, data, len) != (ssize_t)len)) {
        close(fd); unlink(path); return -1;
    }
    close(fd);
    return 0;
}

/* ================= la lista ================= */
struct app { char name[16]; long size; char sha[72]; char desc[200]; int mark; };
#define MAXA 500
static struct app apps[MAXA];
static int napps, sel, scroll, loaded;

static void load_list(void)
{
    if (start_job(J_LIST, "/list", 0, 0))
        set_status(0, "Cargando la lista... (si el hub estaba dormido tarda ~1 minuto)");
}

static void parse_list(const char *s)
{
    napps = 0;
    while (*s && napps < MAXA) {
        const char *e = strchr(s, '\n');
        char ln[600];
        size_t l = e ? (size_t)(e - s) : strlen(s);
        if (l >= sizeof ln) l = sizeof ln - 1;
        memcpy(ln, s, l); ln[l] = 0;
        trim(ln);
        if (ln[0] && ln[0] != '#') {
            struct app *a = &apps[napps];
            char *p = ln, *q;
            memset(a, 0, sizeof *a);
            q = strchr(p, ' '); if (!q) goto next; *q = 0; scopy(a->name, p, sizeof a->name); p = q + 1;
            a->size = atol(p); q = strchr(p, ' '); if (!q) goto next; p = q + 1;
            q = strchr(p, ' ');
            if (q) { *q = 0; scopy(a->sha, p, sizeof a->sha); scopy(a->desc, q + 1, sizeof a->desc); }
            else scopy(a->sha, p, sizeof a->sha);
            napps++;
        }
    next:
        if (!e) break;
        s = e + 1;
    }
    if (sel >= napps) sel = napps - 1;
    if (sel < 0) sel = 0;
}

/* borrar: uno tras otro (cola de nombres) */
static char delq[MAXA][16];
static int ndel, idel, del_ok, del_fail;

static void next_delete(void)
{
    char path[256], head[256];
    while (idel < ndel) {
        snprintf(head, sizeof head, "BOSDEL 1\n%s\n%s\n", delq[idel], key);
        if (body_file(path, sizeof path, head, 0, 0) < 0) { set_status(1, "No pude crear un archivo temporal"); return; }
        if (start_job(J_DELETE, "/delete", path, delq[idel])) {
            set_status(0, "Borrando %s (%d de %d)...", delq[idel], idel + 1, ndel);
            idel++;
            return;
        }
        unlink(path);
        return;
    }
}

/* ================= ventanitas: confirmar, agregar, clave, tienda ================= */
enum { M_NONE, M_CONFIRM, M_ADD, M_KEY, M_STORE };
static int modal, focus;
static char f_path[512], f_name[16], f_desc[130], f_key[160], f_store[32];
static int after_key;                                    /* que hacer cuando se escriba la clave: 1 borrar, 2 subir */

static void begin_delete(void)
{
    int i;
    ndel = idel = del_ok = del_fail = 0;
    for (i = 0; i < napps; i++) if (apps[i].mark) scopy(delq[ndel++], apps[i].name, 16);
    if (!ndel && napps) scopy(delq[ndel++], apps[sel].name, 16);
    if (!ndel) return;
    if (!key[0]) { modal = M_KEY; f_key[0] = 0; after_key = 1; SDL_StartTextInput(); return; }
    modal = M_CONFIRM;
}

static const char *base_name(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }

static void suggest_name(void)
{
    const char *b = base_name(f_path);
    char stem[16] = "", ext[8] = "";
    const char *dot = strrchr(b, '.');
    int i, k = 0;
    for (i = 0; b + i < (dot ? dot : b + strlen(b)) && k < 8; i++)
        if (isalnum((unsigned char)b[i]) || b[i] == '_' || b[i] == '-') stem[k++] = (char)toupper((unsigned char)b[i]);
    stem[k] = 0;
    if (dot) { for (i = 0; dot[i] && i < 4; i++) ext[i] = (char)toupper((unsigned char)dot[i]); ext[i] = 0; }
    if (strcmp(ext, ".BIN") && strcmp(ext, ".BAS")) scopy(ext, ".BIN", sizeof ext);
    snprintf(f_name, sizeof f_name, "%s%s", stem[0] ? stem : "PROGRAMA", ext);
}

static void open_add(const char *path)
{
    modal = M_ADD;
    scopy(f_path, path ? path : "", sizeof f_path);
    f_desc[0] = 0;
    if (path) suggest_name(); else f_name[0] = 0;
    focus = path ? 2 : 0;
    SDL_StartTextInput();
}

static void close_modal(void) { modal = M_NONE; SDL_StopTextInput(); }

static int name_ok(const char *n)
{
    int i = 0, k;
    for (; n[i] && n[i] != '.'; i++) if (!isalnum((unsigned char)n[i]) && n[i] != '_' && n[i] != '-') return 0;
    if (i < 1 || i > 8) return 0;
    k = !strcmp(n + i, ".BIN") || !strcmp(n + i, ".BAS");
    return k;
}

static void do_upload(void)
{
    char path[512], tmp[256], head[400];
    FILE *f;
    unsigned char *d;
    long n;
    if (f_path[0] == '~' && getenv("HOME")) { snprintf(path, sizeof path, "%s%s", getenv("HOME"), f_path + 1); }
    else scopy(path, f_path, sizeof path);
    { char *p; for (p = f_name; *p; p++) *p = (char)toupper((unsigned char)*p); }
    if (!name_ok(f_name)) { set_status(1, "El nombre debe ser 8.3 y terminar en .BIN o .BAS (p.ej. NETSURF.BIN)"); return; }
    if (!(f = fopen(path, "rb"))) { set_status(1, "No puedo abrir %s", path); return; }
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > 2 * 1024 * 1024) { fclose(f); set_status(1, "%s: %ld bytes (el hub acepta hasta 2 MB)", path, n); return; }
    d = malloc((size_t)n);
    if (!d || fread(d, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(d); set_status(1, "No pude leer %s", path); return; }
    fclose(f);
    if (!strcmp(f_name + strlen(f_name) - 4, ".BIN")) {
        unsigned magic = d[0] | d[1] << 8 | d[2] << 16 | (unsigned)d[3] << 24, base = d[12] | d[13] << 8 | d[14] << 16 | (unsigned)d[15] << 24;
        if (n < 16 || magic != 0x4D424350u || base != 0x9000000u) {
            free(d); set_status(1, "%s no es un programa de la tienda (modulo PCBM enlazado a 0x9000000)", base_name(path)); return;
        }
    } else if (memchr(d, 0, (size_t)n)) { free(d); set_status(1, "Un .BAS debe ser texto"); return; }
    if (!key[0]) { free(d); modal = M_KEY; f_key[0] = 0; after_key = 2; return; }
    { char *p; for (p = f_desc; *p; p++) if (*p == '\n') *p = ' '; }
    snprintf(head, sizeof head, "BOSUP 1\n%s\n%s\n%s\n", f_name, key, f_desc);
    if (body_file(tmp, sizeof tmp, head, d, (size_t)n) < 0) { free(d); set_status(1, "No pude crear un archivo temporal"); return; }
    free(d);
    if (start_job(J_UPLOAD, "/upload", tmp, f_name)) {
        set_status(0, "Subiendo %s (%ld bytes)...", f_name, n);
        close_modal();
    } else
        unlink(tmp);
}

/* ================= dibujo ================= */
#define TOPH 48
#define BOTH 28
struct btn { SDL_Rect r; int id; };
static struct btn btns[24];
static int nbtn;
enum { B_RELOAD = 1, B_ADD, B_DEL, B_STORE, B_YES, B_NO, B_UP, B_CANCEL, B_OKKEY };

static void fill(int x, int y, int w, int h, SDL_Color c)
{
    SDL_Rect r = { x, y, w, h };
    SDL_SetRenderDrawColor(R, c.r, c.g, c.b, c.a);
    SDL_RenderFillRect(R, &r);
}
static void frame(int x, int y, int w, int h, SDL_Color c)
{
    SDL_Rect r = { x, y, w, h };
    SDL_SetRenderDrawColor(R, c.r, c.g, c.b, c.a);
    SDL_RenderDrawRect(R, &r);
}
static int text(int x, int y, const char *s, SDL_Color c)
{
    SDL_Surface *sf;
    SDL_Texture *tx;
    SDL_Rect r;
    if (!s || !*s) return 0;
    sf = TTF_RenderUTF8_Blended(font, s, c);
    if (!sf) return 0;
    tx = SDL_CreateTextureFromSurface(R, sf);
    r.x = x; r.y = y; r.w = sf->w; r.h = sf->h;
    SDL_RenderCopy(R, tx, 0, &r);
    SDL_DestroyTexture(tx);
    SDL_FreeSurface(sf);
    return r.w;
}
static void text_clip(int x, int y, const char *s, int maxc, SDL_Color c)
{
    char b[600];
    int i = 0, k = 0;
    while (s[i] && k < maxc && i < (int)sizeof b - 8) {
        b[i] = s[i]; i++;
        while ((s[i] & 0xC0) == 0x80 && i < (int)sizeof b - 8) { b[i] = s[i]; i++; }
        k++;
    }
    b[i] = 0;
    if (s[i]) strcat(b, "...");
    text(x, y, b, c);
}
static int button(int x, int y, const char *label, int id)
{
    int w = u8len(label) * cw + 20, h = chh + 10;
    int hov = mx >= x && mx < x + w && my >= y && my < y + h;
    fill(x, y, w, h, hov ? C_CYAN : C_PANEL);
    frame(x, y, w, h, C_WHITE);
    text(x + 10, y + 5, label, C_WHITE);
    if (nbtn < 24) { btns[nbtn].r = (SDL_Rect){ x, y, w, h }; btns[nbtn].id = id; nbtn++; }
    return w;
}

static SDL_Rect fr[4];
static void field(int f, int x, int y, int w, const char *label, const char *val, int secret)
{
    int foc = focus == f, h = chh + 12, maxc = (w - 12) / cw - 1, n;
    char shown[200];
    const char *from;
    text(x, y, label, C_GREEN);
    y += chh + 4;
    fill(x, y, w, h, C_DARK);
    frame(x, y, w, h, foc ? C_YELLOW : C_GREY);
    fr[f] = (SDL_Rect){ x, y, w, h };
    if (secret) { int i, m = u8len(val); for (i = 0; i < m && i < 60; i++) shown[i] = '*'; shown[i] = 0; val = shown; }
    n = u8len(val);
    from = val;
    while (n > maxc) { from++; while ((*from & 0xC0) == 0x80) from++; n--; }
    {
        int tw = text(x + 6, y + 6, from, C_WHITE);
        if (foc && (SDL_GetTicks() / 500) % 2 == 0) fill(x + 6 + tw + 1, y + 6, 2, chh, C_YELLOW);
    }
}

static void panel(int pw, int ph, int *px, int *py)
{
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(R, 0, 0, 0, 140);
    { SDL_Rect all = { 0, 0, WW, WH }; SDL_RenderFillRect(R, &all); }
    *px = (WW - pw) / 2; *py = (WH - ph) / 2;
    fill(*px, *py, pw, ph, C_PANEL);
    frame(*px, *py, pw, ph, C_WHITE);
}

static void draw(void)
{
    int y, i, rowh = chh + 10, rows, x;
    char b[600];
    nbtn = 0;
    SDL_SetRenderDrawColor(R, C_BG.r, C_BG.g, C_BG.b, 255);
    SDL_RenderClear(R);
    fill(0, 0, WW, TOPH, C_DARK);
    snprintf(b, sizeof b, "HUB de PKG  -  %s%s%s", hub, store[0] ? "/" : "", store);
    text(12, 14, b, C_YELLOW);
    x = WW - 12;
    x -= u8len("Tienda (T)") * cw + 20; button(x, 10, "Tienda (T)", B_STORE);
    x -= u8len("Recargar (R)") * cw + 28; button(x, 10, "Recargar (R)", B_RELOAD);
    x -= u8len("Borrar (Supr)") * cw + 28; button(x, 10, "Borrar (Supr)", B_DEL);
    x -= u8len("Agregar (A)") * cw + 28; button(x, 10, "Agregar (A)", B_ADD);

    y = TOPH + 8;
    snprintf(b, sizeof b, "   %-12s %10s   %s", "NOMBRE", "BYTES", "DESCRIPCION");
    text(12, y, b, C_GREY);
    y += chh + 6;
    rows = (WH - y - BOTH - 4) / rowh;
    if (sel < scroll) scroll = sel;
    if (sel >= scroll + rows) scroll = sel - rows + 1;
    if (scroll < 0) scroll = 0;
    for (i = scroll; i < napps && i < scroll + rows; i++) {
        struct app *a = &apps[i];
        if (i == sel) fill(6, y - 3, WW - 12, rowh, C_PANEL);
        snprintf(b, sizeof b, "%s %-12s %10ld   ", a->mark ? "[x]" : "[ ]", a->name, a->size);
        x = 12 + text(12, y, b, a->mark ? C_RED : C_WHITE);
        text_clip(x, y, a->desc, (WW - x - 12) / cw, C_CYAN);
        y += rowh;
    }
    if (loaded && !napps) text(12, y, "(la tienda esta vacia)", C_GREY);
    if (!loaded && !SDL_AtomicGet(&job_busy)) text(12, y, "(sin lista: R para recargar)", C_GREY);

    fill(0, WH - BOTH, WW, BOTH, C_DARK);
    if (SDL_AtomicGet(&job_busy)) {
        static const char sp[] = "|/-\\";
        snprintf(b, sizeof b, "%c %s", sp[(SDL_GetTicks() / 150) % 4], status);
        text(10, WH - BOTH + 5, b, C_YELLOW);
    } else
        text(10, WH - BOTH + 5, status[0] ? status : "Espacio marca, Supr borra, A agrega (o arrastra un .BIN aqui), T tienda, Esc sale",
             status_err ? C_RED : C_GREEN);

    if (modal == M_CONFIRM) {
        int px, py, pw, ph = 150 + (ndel > 6 ? 6 : ndel) * chh;
        snprintf(b, sizeof b, "Borrar %d programa%s de la tienda %s? No se puede deshacer", ndel, ndel == 1 ? "" : "s",
                 store[0] ? store : "principal");
        pw = u8len(b) * cw + 40;
        if (pw < 420) pw = 420;
        panel(pw, ph, &px, &py);
        text(px + 20, py + 16, b, C_YELLOW);
        for (i = 0; i < ndel && i < 6; i++) text(px + 40, py + 48 + i * chh, delq[i], C_WHITE);
        if (ndel > 6) { snprintf(b, sizeof b, "... y %d mas", ndel - 6); text(px + 40, py + 48 + 6 * chh, b, C_GREY); }
        button(px + 20, py + ph - 44, "Si, borrar (S)", B_YES);
        button(px + 40 + 16 * cw, py + ph - 44, "No (Esc)", B_NO);
    } else if (modal == M_ADD) {
        int px, py, pw = WW - 120 < 760 ? WW - 120 : 760, ph = 330;
        panel(pw, ph, &px, &py);
        text(px + 20, py + 14, "Agregar un programa (o arrastra el archivo a la ventana)", C_YELLOW);
        memset(fr, 0, sizeof fr);
        field(0, px + 20, py + 48, pw - 40, "Archivo (.BIN o .BAS):", f_path, 0);
        field(1, px + 20, py + 48 + 2 * chh + 22, 16 * cw, "Nombre en el hub (8.3):", f_name, 0);
        field(2, px + 20, py + 48 + 4 * chh + 44, pw - 40, "Descripcion (una linea):", f_desc, 0);
        button(px + 20, py + ph - 44, "Subir (Enter)", B_UP);
        button(px + 40 + 14 * cw, py + ph - 44, "Cancelar (Esc)", B_CANCEL);
    } else if (modal == M_KEY || modal == M_STORE) {
        int px, py, pw = 600, ph = 170;
        panel(pw, ph, &px, &py);
        memset(fr, 0, sizeof fr);
        focus = 3;
        if (modal == M_KEY) {
            text(px + 20, py + 14, "Clave del hub (HUB_KEY). No se guarda.", C_YELLOW);
            field(3, px + 20, py + 46, pw - 40, "Clave:", f_key, 1);
        } else {
            text(px + 20, py + 14, "Tienda: vacio = la principal; o liberty, plugins...", C_YELLOW);
            field(3, px + 20, py + 46, pw - 40, "Tienda:", f_store, 0);
        }
        button(px + 20, py + ph - 44, "Aceptar (Enter)", B_OKKEY);
        button(px + 40 + 16 * cw, py + ph - 44, "Cancelar (Esc)", B_CANCEL);
    }
    SDL_RenderPresent(R);
}

/* ================= respuestas ================= */
static void job_finished(void)
{
    char first[300] = "";
    if (job_out) { const char *e = strchr(job_out, '\n'); size_t l = e ? (size_t)(e - job_out) : strlen(job_out); if (l >= sizeof first) l = sizeof first - 1; memcpy(first, job_out, l); first[l] = 0; }
    switch (job_kind) {
    case J_LIST:
        if (job_code == 200) { parse_list(job_out); loaded = 1; set_status(0, "%d programas en la tienda %s", napps, store[0] ? store : "principal"); }
        else set_status(1, "No pude leer la lista (HTTP %d) %s", job_code, first);
        break;
    case J_UPLOAD:
        if (job_code == 200) { set_status(0, "Subido: %s", first); load_list(); }
        else { if (job_code == 403) key[0] = 0; set_status(1, "No se pudo subir %s (HTTP %d) %s", job_name, job_code, first); }
        break;
    case J_DELETE:
        if (job_code == 200) del_ok++; else del_fail++;
        if (job_code == 403) { key[0] = 0; set_status(1, "Clave equivocada (o el hub no tiene POST /delete: actualiza hub/server.py)"); ndel = idel; break; }
        if (job_code != 200) set_status(1, "No se pudo borrar %s (HTTP %d) %s", job_name, job_code, first);
        if (idel < ndel) { next_delete(); break; }
        if (!del_fail) set_status(0, "Borrados: %d", del_ok);
        else set_status(1, "Borrados: %d, fallaron: %d (%s)", del_ok, del_fail, first);
        { int i; for (i = 0; i < napps; i++) apps[i].mark = 0; }
        load_list();
        break;
    }
}

static void modal_ok(void)
{
    if (modal == M_ADD) { do_upload(); return; }
    if (modal == M_KEY) {
        if (!f_key[0]) return;
        scopy(key, f_key, sizeof key);
        memset(f_key, 0, sizeof f_key);
        if (after_key == 1) { modal = M_CONFIRM; SDL_StopTextInput(); }
        else if (after_key == 2) { modal = M_ADD; focus = 2; do_upload(); }
        else close_modal();
        return;
    }
    if (modal == M_STORE) {
        char *p;
        for (p = f_store; *p; p++) *p = (char)tolower((unsigned char)*p);
        scopy(store, f_store, sizeof store);
        close_modal();
        napps = 0; loaded = 0; sel = 0;
        load_list();
    }
}

static char *cur_field(size_t *max)
{
    if (modal == M_KEY) { *max = sizeof f_key; return f_key; }
    if (modal == M_STORE) { *max = sizeof f_store; return f_store; }
    if (focus == 0) { *max = sizeof f_path; return f_path; }
    if (focus == 1) { *max = sizeof f_name; return f_name; }
    *max = sizeof f_desc; return f_desc;
}

static void click(int x, int y)
{
    int i;
    for (i = 0; i < nbtn; i++) {
        SDL_Rect *r = &btns[i].r;
        if (x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h) {
            if (modal && btns[i].id < B_YES) return;          /* con una ventanita abierta, la barra de arriba no cuenta */
            switch (btns[i].id) {
            case B_RELOAD: load_list(); break;
            case B_ADD: open_add(0); break;
            case B_DEL: begin_delete(); break;
            case B_STORE: modal = M_STORE; scopy(f_store, store, sizeof f_store); SDL_StartTextInput(); break;
            case B_YES: close_modal(); next_delete(); break;
            case B_NO: case B_CANCEL: close_modal(); break;
            case B_UP: case B_OKKEY: modal_ok(); break;
            }
            return;
        }
    }
    if (modal == M_ADD) {
        for (i = 0; i < 3; i++) if (fr[i].w && x >= fr[i].x && x < fr[i].x + fr[i].w && y >= fr[i].y && y < fr[i].y + fr[i].h) focus = i;
        return;
    }
    if (modal) return;
    if (y > TOPH + chh + 14 && y < WH - BOTH) {
        int k = scroll + (y - (TOPH + 8 + chh + 6) + 3) / (chh + 10);
        if (k >= 0 && k < napps) {
            if (x < 12 + 4 * cw) apps[k].mark ^= 1;
            sel = k;
        }
    }
}

static void key_down(SDL_Keysym k)
{
    int ctrl = (k.mod & KMOD_CTRL) != 0;
    if (modal == M_CONFIRM) {
        if (k.sym == SDLK_s || k.sym == SDLK_y || k.sym == SDLK_RETURN) { close_modal(); next_delete(); }
        else if (k.sym == SDLK_ESCAPE || k.sym == SDLK_n) close_modal();
        return;
    }
    if (modal) {
        size_t max;
        char *f = cur_field(&max);
        if (k.sym == SDLK_ESCAPE) close_modal();
        else if (k.sym == SDLK_RETURN || k.sym == SDLK_KP_ENTER) {
            if (modal == M_ADD && focus == 0 && f_path[0] && !f_name[0]) { suggest_name(); focus = 2; }
            else modal_ok();
        } else if (k.sym == SDLK_TAB && modal == M_ADD) {
            focus = (focus + ((k.mod & KMOD_SHIFT) ? 2 : 1)) % 3;
            if (focus == 1 && !f_name[0] && f_path[0]) suggest_name();
        } else if (k.sym == SDLK_BACKSPACE) u8pop(f);
        else if (k.sym == SDLK_v && ctrl) {
            char *t = SDL_GetClipboardText();
            if (t) { trim(t); if (strlen(f) + strlen(t) < max) strcat(f, t); SDL_free(t); }
        }
        return;
    }
    switch (k.sym) {
    case SDLK_ESCAPE: { SDL_Event q; q.type = SDL_QUIT; SDL_PushEvent(&q); } break;
    case SDLK_UP: if (sel > 0) sel--; break;
    case SDLK_DOWN: if (sel < napps - 1) sel++; break;
    case SDLK_PAGEUP: sel -= 10; if (sel < 0) sel = 0; break;
    case SDLK_PAGEDOWN: sel += 10; if (sel >= napps) sel = napps - 1; if (sel < 0) sel = 0; break;
    case SDLK_HOME: sel = 0; break;
    case SDLK_END: sel = napps ? napps - 1 : 0; break;
    case SDLK_SPACE: if (napps) { apps[sel].mark ^= 1; if (sel < napps - 1) sel++; } break;
    case SDLK_DELETE: case SDLK_d: begin_delete(); break;
    case SDLK_a: open_add(0); break;
    case SDLK_t: modal = M_STORE; scopy(f_store, store, sizeof f_store); SDL_StartTextInput(); break;
    case SDLK_r: case SDLK_F5: load_list(); break;
    }
}

int main(int argc, char **argv)
{
    const char *fontpath = getenv("FOROSDL_FONT");
    static const char *const fonts[] = {
        "/usr/share/fonts/TTF/DejaVuSansMono.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
        "/usr/share/fonts/dejavu/DejaVuSansMono.ttf", "/usr/share/fonts/liberation/LiberationMono-Regular.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf", "/usr/share/fonts/noto/NotoSansMono-Regular.ttf", 0
    };
    int i, running = 1;
    load_key();
    if (argc > 1) scopy(hub, argv[1], sizeof hub);
    if (argc > 2) scopy(store, argv[2], sizeof store);
    { int n = (int)strlen(hub); while (n && hub[n - 1] == '/') hub[--n] = 0; }
    if (SDL_Init(SDL_INIT_VIDEO) < 0 || TTF_Init() < 0) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    if (fontpath) font = TTF_OpenFont(fontpath, 16);
    for (i = 0; !font && fonts[i]; i++) font = TTF_OpenFont(fonts[i], 16);
    if (!font) { fprintf(stderr, "No encuentro una fuente monoespaciada. Instala ttf-dejavu o usa FOROSDL_FONT=/ruta/fuente.ttf\n"); return 1; }
    TTF_SizeUTF8(font, "M", &cw, &chh);
    Win = SDL_CreateWindow("HUB de PKG - BASIC-OS", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, WW, WH, SDL_WINDOW_RESIZABLE);
    R = Win ? SDL_CreateRenderer(Win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC) : 0;
    if (Win && !R) R = SDL_CreateRenderer(Win, -1, SDL_RENDERER_SOFTWARE);
    if (!Win || !R) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    SDL_SetWindowMinimumSize(Win, 700, 380);
    SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
    SDL_StopTextInput();
    load_list();
    while (running) {
        SDL_Event e;
        if (SDL_WaitEventTimeout(&e, 100)) {
            do {
                switch (e.type) {
                case SDL_QUIT: running = 0; break;
                case SDL_WINDOWEVENT: if (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) SDL_GetWindowSize(Win, &WW, &WH); break;
                case SDL_MOUSEMOTION: mx = e.motion.x; my = e.motion.y; break;
                case SDL_MOUSEBUTTONDOWN: if (e.button.button == SDL_BUTTON_LEFT) click(e.button.x, e.button.y); break;
                case SDL_MOUSEWHEEL: if (!modal) { sel -= e.wheel.y * 3; if (sel < 0) sel = 0; if (sel >= napps) sel = napps ? napps - 1 : 0; } break;
                case SDL_KEYDOWN: key_down(e.key.keysym); break;
                case SDL_TEXTINPUT:
                    if (modal && modal != M_CONFIRM) {
                        size_t max;
                        char *f = cur_field(&max);
                        if (strlen(f) + strlen(e.text.text) < max) strcat(f, e.text.text);
                    }
                    break;
                case SDL_DROPFILE:
                    if (!modal) open_add(e.drop.file);
                    SDL_free(e.drop.file);
                    break;
                }
            } while (SDL_PollEvent(&e));
        }
        if (SDL_AtomicGet(&job_done) && SDL_AtomicGet(&job_busy)) {
            SDL_AtomicSet(&job_busy, 0);
            job_finished();
        }
        draw();
    }
    memset(key, 0, sizeof key);
    TTF_CloseFont(font);
    TTF_Quit();
    SDL_Quit();
    return 0;
}
