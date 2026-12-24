/* pkg.c - PKG.APP: la "tienda" de BASIC-OS. Baja programas de un hub (hub/server.py en Render) por HTTPS y los ejecuta.
 *
 * Flujo:  PKG.APP -> BNM (BN.APP: "@bnm fetch list https://HUB/list") -> memoria fija -> menu en pantalla
 *         -> elegir uno -> BNM otra vez ("@bnm fetch app https://HUB/get/NOMBRE") -> comprobar SHA-256 y cabecera
 *         PCBM -> saltar a su mod_main.
 * Toda la red pasa por BNM (BOS Net Manager), que usa BN (la pila propia) y, si no da servicio, iPXE de reserva.
 * PKG ya no llama a NET.APP directamente.
 * Los programas de la tienda son modulos PCBM enlazados a 0x9000000 (hasta 32 MB). Si el disco de arranque es FAT16 y lo ve la
 * BIOS (el que crea INSTALL), cada programa bajado se guarda en HDn.1:/APPS/ y la proxima vez se ejecuta desde el disco, sin red.
 * Direccion del hub: primera linea de HUB.CFG en la particion FAT (HD0.1:HUB.CFG ...) o la que escribas con U.
 * No hay direccion por defecto a proposito: PKG ejecuta lo que baja, asi que solo habla con el hub que tu pongas.
 * Uso:  PKG   (o EXEC "PKG.APP")     Teclas: numero + Enter = ejecutar (del disco si ya esta), +numero = bajar otra vez,
 *       -numero = borrar del disco, I 3 6 8 = instalar varios sin abrirlos (y seguir en la tienda),
 *       S = subir un paquete al hub, R = recargar, U = direccion del hub, Q/ESC = salir.
 *       Con muchos paquetes: F texto = buscar en nombre y descripcion (F solo = quitar el filtro), T = ver las etiquetas,
 *       T etiqueta = solo esa, flechas o N / A = pagina siguiente / anterior (12 por pagina). La etiqueta es el [texto] con el que empieza la
 *       descripcion. Los numeros no cambian al filtrar: son los de la lista completa.
 * Paquetes: NOMBRE.BIN (modulo PCBM, se ejecuta), NOMBRE.BAS (programa BASIC en texto: se carga y se escribe RUN) o
 *   NOMBRE.PKG (comprimido: tar.gz con uno o varios archivos; se guarda en /.CACHEPKG, se desempaqueta en /APPS y se abre
 *   su NOMBRE.BIN. El kernel vacia /.CACHEPKG al arrancar).
 * Subir (S): un programa guardado con SAVE (se sube como NOMBRE.BAS) o un archivo de la particion (HD0.1:RUTA/X.BIN).
 *   Viaja por HTTPS como POST a HUB/upload por BNM ("@bnm post"). El hub pide una clave: la segunda linea de
 *   HUB.CFG, o la que escribas. Maximo 2 MB por paquete.
 * Compilar (C): convierte un programa BASIC (guardado con SAVE o un .BAS de la particion) en NOMBRE.BIN con bas2bin
 *   (tools/bas2bin): nativo (x86-64, rapido) o empaquetado (todo el BASIC). Se guarda en HDn.1:/APPS/.
 */
#include "kapi.h"
#include "mod_head.h"
#include "sys/binwin.h"
#include "sys/tienda.h"
#include "tools/bas2bin/b2b.c"                 /* el compilador de .BAS a .BIN (mismo codigo que en Linux) */

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
void *memset(void *dst, int c, unsigned long n);
void *memcpy(void *dst, const void *src, unsigned long n);
unsigned long strlen(const char *s);

#define APP_BASE   0x9000000u
#define APP_MAX    0x2000000u
#define LIST_ADDR  0xB000000u
#define LIST_MAX   0x100000u
#define MBOX_ADDR  0xB100000u
#define NEED_RAM   0xB300000u           /* hay que tener RAM hasta aqui: ~179 MB (usa -m 256 en QEMU) */
/* Memoria PRIVADA de PKG (escritor FAT + tablas): un banco de 32 MB que pedimos al asignador del
 * sistema (K->ram) en vez de hardcodear direcciones. g_priv es su base; todo lo privado son offsets. */
static unsigned long g_priv;
static int g_priv_own;                    /* 1 = g_priv es un banco del asignador (hay que devolverlo) */
#define MBOX_MAGIC 0x48545342u          /* 'BSTH' */

struct mbox { u32 magic, app_len, list_len, spare; };
struct hdr { u32 magic, end, entry, base; };

/* ---- bootinfo (stage2.asm): para saber cuanta RAM hay ---- */
struct bootinfo { u32 magic; u16 w, h, pitch; u8 bpp, gfx; u32 fb; u8 rs, rp, gs, gp, bs, bp; u16 e820n; u16 extkb; } __attribute__((packed));
struct e820 { u64 base, len; u32 type, attr; } __attribute__((packed));
#define BI ((const struct bootinfo *)0x6000)
#define E8 ((const struct e820 *)0x6020)

static const struct kapi *K;

static u64 ram_end(void)
{
    u64 end = 0;
    int i;
    if (BI->e820n) {
        for (i = 0; i < BI->e820n; i++)
            if (E8[i].type == 1 && E8[i].base <= 0x4000000ull && E8[i].base + E8[i].len > 0x4000000ull)
                end = E8[i].base + E8[i].len;
    } else {
        end = ((u64)BI->extkb + 1024) * 1024;
    }
    return end;
}

/* ---- SHA-256 (para comprobar lo descargado contra la lista del hub): la misma copia que el kernel ---- */
#include "sha256.h"

/* ---- utilidades ---- */
static void pr(const char *s) { K->print(s); }

static void prnum(unsigned v)
{
    char b[12];
    int i = 11;
    b[i] = 0;
    do { b[--i] = (char)('0' + v % 10); v /= 10; } while (v);
    pr(b + i);
}

static void prsize(unsigned v)
{
    if (v >= 1024 * 1024) { prnum(v / (1024 * 1024)); pr("."); prnum(v / 1024 % 1024 * 10 / 1024); pr(" MB"); }
    else if (v >= 1024) { prnum(v / 1024); pr("."); prnum(v % 1024 * 10 / 1024); pr(" KB"); }
    else { prnum(v); pr(" B"); }
}

static int streq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

/* ---- direccion del hub ---- */
static int streq_n(const char *a, const char *b, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (a[i] != b[i] || !a[i])
            return 0;
    return 1;
}

static char hub[96];
static char hubkey[64];

static void load_cfg(void)
{
    static const char *const where[] = {
        "HD0.1:HUB.CFG", "HD1.1:HUB.CFG", "HD2.1:HUB.CFG", "HD3.1:HUB.CFG", "HD0:HUB.CFG", "FD1:HUB.CFG", "USB0.1:HUB.CFG", 0
    };
    char buf[200];
    unsigned total = 0;
    int i, n;
    for (i = 0; where[i]; i++) {
        total = 0;
        n = K->read(where[i], buf, (int)sizeof buf - 1, &total);
        if (n > 8) {
            int j = 0, k = 0;
            while (j < n && (buf[j] == ' ' || buf[j] == '\r' || buf[j] == '\n'))
                j++;
            while (j < n && buf[j] > ' ' && k < (int)sizeof hub - 1)
                hub[k++] = buf[j++];
            while (k > 0 && hub[k - 1] == '/')
                k--;
            hub[k] = 0;
            {   int q = 0;                          /* segunda linea (opcional): clave para subir paquetes */
                while (j < n && buf[j] != '\n')
                    j++;
                while (j < n && (buf[j] == ' ' || buf[j] == '\r' || buf[j] == '\n'))
                    j++;
                while (j < n && buf[j] > ' ' && q < (int)sizeof hubkey - 1)
                    hubkey[q++] = buf[j++];
                hubkey[q] = 0; }
            if (k > 8)
                return;
        }
    }
    hub[0] = 0;
}


#include "fatw.h"                               /* escritor FAT16 (compartido con BCC) */
#include "sys/inflate.h"                        /* gzip con limites: los paquetes comprimidos (.PKG) */

/* ---- el buzon 'BSTH' compartido con BNM/BN ---- */
static void clear_mbox(void)
{
    struct mbox *m = (struct mbox *)(unsigned long)MBOX_ADDR;
    m->magic = 0; m->app_len = 0; m->list_len = 0;
}


/* ---- bajar por BNM (BOS Net Manager): BN primero, iPXE de reserva; deja el resultado en el buzon 'BSTH' ----
 * label = "list" (-> LIST_ADDR) o "app" (-> APP_BASE). La URL es a+b+c (hub + sufijo). */
static int run_bnm(const char *label, const char *a, const char *b, const char *c)
{
    char *args = (char *)K->args;
    const char *parts[6];
    int i = 0, q, j;
    parts[0] = "@bnm fetch "; parts[1] = label; parts[2] = " "; parts[3] = a; parts[4] = b; parts[5] = c;
    for (q = 0; q < 6; q++)
        for (j = 0; parts[q] && parts[q][j] && i < 159; j++)
            args[i++] = parts[q][j];
    args[i] = 0;
    return K->exec("BN.APP");
}

/* ---- subir por BNM: el cuerpo ya esta armado en APP_BASE y su tamano en el buzon (m->spare).
 * BN lo manda por POST y, si no puede, BNM pasa a iPXE (bospost) solo. La URL es a+b. */
static int run_bnm_post(const char *a, const char *b)
{
    char *args = (char *)K->args;
    const char *parts[3];
    int i = 0, q, j;
    parts[0] = "@bnm post "; parts[1] = a; parts[2] = b;
    for (q = 0; q < 3; q++)
        for (j = 0; parts[q] && parts[q][j] && i < 159; j++)
            args[i++] = parts[q][j];
    args[i] = 0;
    return K->exec("BN.APP");
}


/* ---- lista de programas (texto del hub: "#HUB 1 n" y lineas "NOMBRE.BIN bytes sha256 descripcion") ---- */
#define MAXAPPS 400
struct app { char name[16]; u32 size; char sha[65]; char desc[56]; u8 hub, inst; };
struct dfile { char name[16]; u32 size; };
#define APPS_ADDR  (g_priv + 0x60000u)  /* tabla de programas: 400 x 144 B, en el banco privado */
#define DISK_ADDR  (g_priv + 0x70000u)  /* archivos que ya estan en el disco: 400 x 20 B */
#define apps ((struct app *)(unsigned long)APPS_ADDR)
static int napps;
static int truncated;                   /* el hub tiene mas de MAXAPPS programas */

/* ---- paquetes comprimidos (.PKG) ----
 * NOMBRE.PKG = un tar.gz con uno o varios archivos (o un .gz de un solo archivo). Sirve para lo que no cabe en el hub
 * tal cual (MPLAY: 7 MB -> 2.6 MB) y para bajar menos por la red. PKG lo deja en HDn.1:/.CACHEPKG/ (el kernel vacia esa
 * carpeta cada vez que arranca BOS), lo desempaqueta en /APPS/ y abre el programa principal: el NOMBRE.BIN de dentro.
 * En la lista, un .PKG cuenta como instalado si ya esta su NOMBRE.BIN en /APPS. */
static int ends_with(const char *n, const char *ext)
{
    int a = (int)strlen(n), b = (int)strlen(ext), i;
    if (a < b) return 0;
    for (i = 0; i < b; i++) {
        char c = n[a - b + i];
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c != ext[i]) return 0;
    }
    return 1;
}
static int is_pkg(const char *name) { return ends_with(name, ".PKG"); }
static void pkg_main(char *out, const char *pkg)        /* "MPLAY.PKG" -> "MPLAY.BIN" */
{
    int i;
    for (i = 0; pkg[i] && pkg[i] != '.' && i < 11; i++) out[i] = pkg[i];
    out[i++] = '.'; out[i++] = 'B'; out[i++] = 'I'; out[i++] = 'N'; out[i] = 0;
}
static int same_pkg(const char *app, const char *file)  /* el archivo del disco es el programa de ese .PKG */
{
    char m[16];
    if (!is_pkg(app)) return 0;
    pkg_main(m, app);
    return streq(m, file);
}

/* ---- lo que ya esta guardado en el disco ---- */
#define disk ((struct dfile *)(unsigned long)DISK_ADDR)
static int ndisk;
static void disk_cb(const char *name, unsigned size, int isdir)
{
    int i;
    if (isdir || ndisk >= MAXAPPS || name[0] == '.')
        return;
    for (i = 0; name[i] && i < 15; i++)
        disk[ndisk].name[i] = name[i];
    disk[ndisk].name[i] = 0;
    disk[ndisk].size = size;
    ndisk++;
}
static void merge_disk(void)
{
    char spec[40];
    int i, j;
    ndisk = 0;
    if (!fw.ok)
        return;
    fw_spec(spec, 0);
    K->dir(spec, disk_cb);
    for (i = 0; i < ndisk; i++) {
        int pk = 0;
        for (j = 0; j < napps; j++) {
            if (same_pkg(apps[j].name, disk[i].name)) { apps[j].inst = 1; pk = 1; }   /* y sigue: puede estar suelto tambien */
            if (streq(apps[j].name, disk[i].name)) { apps[j].inst = 1; break; }
        }
        if (j == napps && !pk && napps < MAXAPPS) {
            int k;
            for (k = 0; disk[i].name[k]; k++) apps[napps].name[k] = disk[i].name[k];
            apps[napps].name[k] = 0;
            apps[napps].size = disk[i].size; apps[napps].sha[0] = 0;
            { const char *t = "(solo en el disco)"; for (k = 0; t[k]; k++) apps[napps].desc[k] = t[k]; apps[napps].desc[k] = 0; }
            apps[napps].hub = 0; apps[napps].inst = 1;
            napps++;
        }
    }
}


static void parse_list(void)
{
    const char *p = (const char *)(unsigned long)LIST_ADDR;
    const struct mbox *m = (const struct mbox *)(unsigned long)MBOX_ADDR;
    const char *end = p + m->list_len;
    napps = 0;
    truncated = 0;
    while (p < end) {
        if (napps >= MAXAPPS) { truncated = 1; break; }
        const char *e = p;
        int i, k;
        u32 v = 0;
        while (e < end && *e != '\n')
            e++;
        if (*p != '#' && e > p) {
            for (k = 0; p < e && *p != ' ' && k < 15; )
                apps[napps].name[k++] = *p++;
            apps[napps].name[k] = 0;
            while (p < e && *p == ' ')
                p++;
            while (p < e && *p >= '0' && *p <= '9')
                v = v * 10 + (u32)(*p++ - '0');
            apps[napps].size = v;
            while (p < e && *p == ' ')
                p++;
            for (k = 0; p < e && *p != ' ' && k < 64; )
                apps[napps].sha[k++] = *p++;
            apps[napps].sha[k] = 0;
            while (p < e && *p == ' ')
                p++;
            for (i = 0; p < e && *p != '\r' && i < (int)sizeof apps[0].desc - 1; )
                apps[napps].desc[i++] = *p++;
            apps[napps].desc[i] = 0;
            apps[napps].hub = 1; apps[napps].inst = 0;
            if (k == 64 && apps[napps].name[0])
                napps++;
        }
        p = e + 1;
    }
}

static int fetch_list(void)
{
    const struct mbox *m = (const struct mbox *)(unsigned long)MBOX_ADDR;
    pr("\nBajando la lista de "); pr(hub); pr(" ...\n");
    clear_mbox();
    run_bnm("list", hub, "/list", 0);
    if (m->magic != MBOX_MAGIC || m->list_len == 0) {
        pr("\nPKG: no pude bajar la lista. Revisa el cable de red, la direccion del hub (HUB.CFG)\n"
           "y que el hub este despierto (en Render gratis tarda ~1 minuto la primera vez).\n");
        return 0;
    }
    parse_list();
    return 1;
}

/* ---- buscar: filtro por texto (F), por etiqueta (T) y paginas (N/A) ----
 * La etiqueta es lo que va entre corchetes al principio de la descripcion: "[juego] Pong de dos jugadores". */
#define PER_PAGE 12
static char filt[24];                           /* filtro actual en minusculas ("" = sin filtro) */
static int filt_tag;                            /* 1 = filt es una etiqueta exacta, 0 = texto dentro del nombre o la descripcion */
static int page;
static int view[MAXAPPS], nview;

static char lc(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

static int has_ci(const char *hay, const char *needle)
{
    int i, j;
    if (!needle[0])
        return 1;
    for (i = 0; hay[i]; i++) {
        for (j = 0; needle[j] && hay[i + j] && lc(hay[i + j]) == needle[j]; j++)
            ;
        if (!needle[j])
            return 1;
    }
    return 0;
}

/* etiqueta de una descripcion en minusculas; devuelve 1 si tiene */
static int get_tag(const char *desc, char *out, int max)
{
    int k = 0;
    while (*desc == ' ')
        desc++;
    if (*desc != '[')
        return 0;
    desc++;
    while (*desc && *desc != ']' && k < max - 1)
        out[k++] = lc(*desc++);
    out[k] = 0;
    return *desc == ']' && k > 0;
}

static void build_view(void)
{
    int i, pages;
    char tag[20];
    nview = 0;
    for (i = 0; i < napps; i++) {
        int ok;
        if (!filt[0]) ok = 1;
        else if (filt_tag) ok = get_tag(apps[i].desc, tag, sizeof tag) && streq(tag, filt);
        else ok = has_ci(apps[i].name, filt) || has_ci(apps[i].desc, filt);
        if (ok)
            view[nview++] = i;
    }
    pages = (nview + PER_PAGE - 1) / PER_PAGE;
    if (page >= pages) page = pages - 1;
    if (page < 0) page = 0;
}

static void set_filter(const char *arg, int tag)
{
    int k = 0;
    while (*arg == ' ')
        arg++;
    while (arg[k] && k < (int)sizeof filt - 1) { filt[k] = lc(arg[k]); k++; }
    while (k > 0 && filt[k - 1] == ' ') k--;
    filt[k] = 0;
    filt_tag = tag && k > 0;
    page = 0;
}

static void show_tags(void)
{
    static char tg[32][20];
    static int cnt[32];
    int i, j, nt = 0, none = 0;
    char t[20];
    for (i = 0; i < napps; i++) {
        if (!get_tag(apps[i].desc, t, sizeof t)) { none++; continue; }
        for (j = 0; j < nt && !streq(tg[j], t); j++)
            ;
        if (j == nt) {
            if (nt >= 32) continue;
            { int k; for (k = 0; t[k]; k++) tg[nt][k] = t[k]; tg[nt][k] = 0; }
            cnt[nt++] = 0;
        }
        cnt[j]++;
    }
    if (!nt) {
        pr("\nNingun programa tiene etiqueta todavia. Al subir, empieza la descripcion con [etiqueta], por ejemplo: [juego] Mi juego.\n");
        return;
    }
    pr("\nEtiquetas:\n");
    for (j = 0; j < nt; j++) {
        pr("  "); pr(tg[j]); pr(" ("); prnum((unsigned)cnt[j]); pr(")");
        if (j % 4 == 3) pr("\n");
    }
    if (nt % 4) pr("\n");
    if (none) { pr("  sin etiqueta: "); prnum((unsigned)none); pr("\n"); }
    pr("T etiqueta = ver solo esa   (por ejemplo: T "); pr(tg[0]); pr(")\n");
}

static void show_list(void)
{
    int i, pages;
    build_view();
    pages = (nview + PER_PAGE - 1) / PER_PAGE;
    pr("\n=== BASIC-OS: ");
    if (filt[0]) { prnum((unsigned)nview); pr(" de "); }
    prnum((unsigned)napps); pr(" programas");
    if (filt[0]) { pr(filt_tag ? "  etiqueta: " : "  buscando: "); pr(filt); }
    if (pages > 1) { pr("  pagina "); prnum((unsigned)page + 1); pr("/"); prnum((unsigned)pages); }
    pr(" ===\n");
    if (!nview)
        pr("Nada coincide. F (solo) quita el filtro.\n");
    for (i = page * PER_PAGE; i < nview && i < (page + 1) * PER_PAGE; i++) {
        const struct app *a = &apps[view[i]];
        prnum((unsigned)view[i] + 1); pr(") ");
        pr(a->name); pr(a->inst ? " [en disco]  " : "  "); prsize(a->size);
        if (a->desc[0]) { pr("  - "); pr(a->desc); }
        pr("\n");
    }
    if (truncated) { pr("(el hub tiene mas de "); prnum(MAXAPPS); pr(" programas: solo se ven los primeros)\n"); }
    pr("\nNumero = ejecutar (del disco si ya esta, si no se baja y se guarda)   +N = bajar otra vez   -N = borrar del disco\n"
       "F texto = buscar   T = etiquetas   T etiqueta = solo esa   flechas (o N / A) = cambiar de pagina\n"
       "I 3 6 8 = instalar varios sin abrirlos   S = subir un paquete   C = compilar un .BAS a .BIN\n"
       "R = recargar   U = hub   Q = salir\n");
}

/* leer una linea corta con eco; devuelve la longitud, -1 si ESC.
 * Con arrows != 0 (solo el menu principal) una flecha con la linea vacia devuelve -2 y deja en arrow_dir +1 (derecha/abajo) o -1 (izquierda/arriba). */
static int arrows, arrow_dir;
static int readline(char *buf, int max, int invert)
{
    int len = 0;
    for (;;) {
        int c = K->poll();
        if (!c) { K->sleep(5); continue; }
        if (arrows && len == 0 && (c == KEY_RIGHT || c == KEY_DOWN || c == KEY_LEFT || c == KEY_UP)) {
            arrow_dir = (c == KEY_RIGHT || c == KEY_DOWN) ? 1 : -1;
            buf[0] = 0;
            return -2;
        }
        if (invert) {                           /* BASIC-OS entrega MAYUSCULAS por defecto: sin Shift = minusculas, como en NET */
            if (c >= 'a' && c <= 'z') c -= 32;
            else if (c >= 'A' && c <= 'Z') c += 32;
        }
        if (c == 27) return -1;
        if (c == '\r' || c == '\n') { pr("\n"); buf[len] = 0; return len; }
        if ((c == 8 || c == 127 || c == 20) && len) { len--; pr("\b \b"); continue; }
        if (c >= 32 && c < 127 && len < max - 1) {
            char s[2];
            buf[len++] = (char)c;
            s[0] = (char)c; s[1] = 0;
            pr(s);
        }
    }
}

static int is_bas(const char *name)
{
    int n = (int)strlen(name);
    return n > 4 && name[n - 4] == '.' && (name[n - 3] | 32) == 'b' && (name[n - 2] | 32) == 'a' && (name[n - 1] | 32) == 's';
}

static int bas_loaded;                          /* 1 = se cargo un .BAS: PKG sale para que el usuario escriba RUN */
static int win_opened;                          /* 1 = el programa abrio una ventana: PKG sale y el escritorio la muestra */

/* ventana de un programa de la tienda: la struct wapp se copia a memoria fija (binwin.h) y su stop() pasa por aqui para
 * apagar el aviso cuando se cierre. Original en spare[0..127], la que ve el escritorio en spare[128..255]. */
#define BW_ORIG ((struct wapp *)(unsigned long)(BINWIN_ADDR + 24))
#define BW_PUB  ((struct wapp *)(unsigned long)(BINWIN_ADDR + 24 + 128))
static void own_of(const char *name, char *own)      /* nombre en el candado de la zona fija: sin extension */
{
    int i;
    for (i = 0; name[i] && name[i] != '.' && i < 11; i++) own[i] = name[i];
    own[i] = 0;
}
static void bw_stop(struct wctx *c)
{
    char own[12];
    if (K->ver >= 8 && K->task) K->task(TASK_KILLRANGE, (void (*)(void *))0x9000000ul, (void *)0xB000000ul, 0);   /* sus tareas se van con el */
    if (BW_ORIG->stop)
        BW_ORIG->stop(c);
    own_of((const char *)BINWIN->name, own);
    binwin_clear();
    tienda_free(K, own);
}
static void bw_open(const char *name, const struct wapp *a)
{
    int i;
    {   char own[12];                               /* PKG se va, el programa se queda con la zona fija */
        own_of(name, own);
        tienda_give(K, "PKG", own); }
    memcpy(BW_ORIG, a, sizeof *a);
    memcpy(BW_PUB, a, sizeof *a);
    BW_PUB->stop = bw_stop;
    for (i = 0; name[i] && i < 15; i++)
        BINWIN->name[i] = name[i];
    BINWIN->name[i] = 0;
    BINWIN->magic = BINWIN_MAGIC;
    BINWIN->check = ~BINWIN_MAGIC;
    K->wm_publish(BW_PUB);
    win_opened = 1;
}

static int launch(const char *name, u32 n)
{
    const struct hdr *h = (const struct hdr *)(unsigned long)APP_BASE;
    int (*entry)(const struct kapi *);
    if (is_bas(name)) {
        K->load_basic((const char *)(unsigned long)APP_BASE, (int)n);
        pr("Programa BASIC "); pr(name); pr(" cargado. Escribe RUN (o LIST para verlo; SAVE para guardarlo).\n");
        bas_loaded = 1;
        return 1;
    }
    if (n >= sizeof *h + 4 && h->magic == 0x4D424350u &&              /* plugin: base fija de antes, o firma 'MPPL' */
        ((h->base > APP_BASE && h->base < APP_BASE + APP_MAX) || *(const u32 *)(unsigned long)(APP_BASE + 16) == 0x4C50504Du)) {
        pr("(PKG) "); pr(name); pr(" es un complemento (plugin) de otro programa: ya quedo guardado en el disco y ese programa lo usa solo.\n");
        return 1;
    }
    if (n < sizeof *h || h->magic != 0x4D424350u || h->base != APP_BASE || h->end < APP_BASE + n ||
        h->end > APP_BASE + APP_MAX || h->entry < APP_BASE || h->entry >= APP_BASE + n) {
        pr("PKG: no es un modulo de BASIC-OS valido para la tienda (debe enlazarse a 0x9000000)\n");
        return 0;
    }
    if (K->ver >= 13 && K->binload) {               /* reubicable: a sus propios bancos; 0x9000000 queda libre */
        unsigned long long mem[3];
        char own[12];
        int i, r;
        for (i = 0; name[i] && name[i] != '.' && i < 11; i++) own[i] = name[i];
        own[i] = 0;
        r = (int)K->binload(0, 0, (const void *)(unsigned long)APP_BASE, n, own, mem);
        if (r < 0) {
            pr("PKG: no pude cargarlo (sin RAM o archivo danado).\n");
            return 0;
        }
        if (r == 0) {
            pr("Ejecutando "); pr(name); pr(" ...\n\n");
            if (((int (*)(const struct kapi *))(unsigned long)mem[2])(K) == MOD_WINAPP) {
                const struct wapp *a = K->wm_take();
                const struct wapp *pub = a ? (const struct wapp *)(unsigned long)K->binload(2, 0, a, 0, 0, mem) : 0;
                if (pub) {
                    K->wm_publish(pub);
                    win_opened = 1;
                    pr("(PKG) "); pr(name); pr(" abre una ventana en el escritorio.\n");
                    return 1;
                }
            }
            K->binload(1, 0, 0, 0, 0, mem);
            pr("\n(PKG) el programa termino.\n");
            return 1;
        }
    }
    memset((void *)(unsigned long)(APP_BASE + n), 0, h->end - (APP_BASE + n));
    pr("Ejecutando "); pr(name); pr(" ...\n\n");
    entry = (int (*)(const struct kapi *))(unsigned long)h->entry;
    if (entry(K) == MOD_WINAPP) {
        const struct wapp *a = K->wm_take();
        if (a) {
            bw_open(name, a);
            pr("(PKG) "); pr(name); pr(" abre una ventana en el escritorio.\n");
            return 1;
        }
    }
    if (K->ver >= 8 && K->task) K->task(TASK_KILLRANGE, (void (*)(void *))0x9000000ul, (void *)0xB000000ul, 0);   /* sus tareas se van con el */
    pr("\n(PKG) el programa termino.\n");
    return 1;
}

static int run_disk(int i)
{
    char sp[40], sum[65];
    unsigned total = 0;
    int n;
    char nm[16];
    const char *name = apps[i].name;
    if (is_pkg(name)) { pkg_main(nm, name); name = nm; }    /* de un .PKG se abre su programa principal */
    fw_spec(sp, name);
    pr("\nCargando "); pr(sp); pr(" del disco ...\n");
    n = K->read(sp, (char *)(unsigned long)APP_BASE, (int)APP_MAX, &total);
    if (n <= 0 || (unsigned)n != total) {
        pr("PKG: no pude leerlo del disco.\n");
        return 0;
    }
    if (apps[i].hub && apps[i].sha[0] && name == apps[i].name) {
        sha256_hex((const u8 *)(unsigned long)APP_BASE, (u32)n, sum);
        if (!streq(sum, apps[i].sha))
            pr("(aviso: es distinto al del hub; usa +numero para actualizarlo)\n");
    }
    return launch(name, (u32)n);
}

/* ================= fichas de los paquetes: dependencias y metapaquetes =================
 * Un .BIN puede traer dentro un bloque 'BMTA' con campos "Clave: valor" (ver sys/binmeta.h):
 *
 *     Description: [video] Reproductor con FFmpeg
 *     Dependences: [mplayav1]
 *
 * PKG lo lee del archivo recien bajado (o del que ya estaba en el disco), resuelve cada nombre contra la
 * lista del hub POR PARECIDO y baja lo que falte antes de abrir el programa. Con 'Contains:' en vez de
 * 'Dependences:' el paquete es un METAPAQUETE: solo instala lo que nombra y no se ejecuta.
 */
#define BMTA_MAGIC 0x41544D42u
#define META_MAXDEP 12
#define META_DEPTH  4
static int meta_sucio;                         /* alguien uso APP_BASE para bajar una dependencia */                           /* hasta donde se siguen las dependencias de las dependencias */

/* busca el bloque en el archivo; devuelve el texto o 0 */
static const char *meta_find(const u8 *buf, u32 n)
{
    u32 i;
    if (n < 16)
        return 0;
    for (i = 0; i + 8 <= n; i += 4) {           /* el bloque va alineado a 4 */
        u32 mg = (u32)buf[i] | ((u32)buf[i+1] << 8) | ((u32)buf[i+2] << 16) | ((u32)buf[i+3] << 24);
        u32 vr = (u32)buf[i+4] | ((u32)buf[i+5] << 8) | ((u32)buf[i+6] << 16) | ((u32)buf[i+7] << 24);
        if (mg == BMTA_MAGIC && vr == 1u && i + 8 < n)
            return (const char *)(buf + i + 8);
    }
    return 0;
}

/* el valor de un campo ("Dependences") en 'out'; 1 si estaba. La clave no distingue mayusculas. */
static int meta_field(const char *txt, const char *key, char *out, int max)
{
    const char *p = txt;
    int k;
    if (!txt)
        return 0;
    while (*p) {
        const char *ini = p;
        for (k = 0; key[k] && p[k] && lc(p[k]) == lc(key[k]); k++)
            ;
        if (!key[k]) {
            const char *v = p + k;
            while (*v == ' ') v++;
            if (*v == ':') {
                v++;
                while (*v == ' ') v++;          /* los corchetes NO se tocan aqui: en Description: el
                                                 * "[etiqueta]" del principio es parte del valor y es lo
                                                 * que PKG usa para filtrar con T. De las listas ya se
                                                 * encarga dep_lista, que se salta '[' y para en ']'. */
                for (k = 0; v[k] && v[k] != '\n' && v[k] != '\r' && k < max - 1; k++)
                    out[k] = v[k];
                while (k > 0 && out[k-1] == ' ') k--;
                out[k] = 0;
                return k > 0;
            }
        }
        while (*p && *p != '\n') p++;           /* a la linea siguiente */
        if (*p) p++;
        if (p == ini) break;
    }
    return 0;
}

/* el nombre "pelado" de un paquete: minusculas, sin extension y sin lo que no sea letra o numero.
 * Asi "NETSURF.BIN", "netsurf" y "Net-Surf" son lo mismo. */
static void pelado(const char *s, char *o, int max)
{
    int k = 0, i;
    for (i = 0; s[i] && k < max - 1; i++) {
        char c = lc(s[i]);
        if (c == '.') break;                    /* la extension no cuenta */
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
            o[k++] = c;
    }
    o[k] = 0;
}

/* busca en la lista el paquete que mas se parezca a 'quiero'. -1 = ninguno.
 * Primero el nombre igual, luego el que empieza igual, y por ultimo el que lo lleva dentro. */
static int dep_buscar(const char *quiero)
{
    char q[24], c[24];
    int i, pref = -1, dentro = -1;
    pelado(quiero, q, sizeof q);
    if (!q[0])
        return -1;
    for (i = 0; i < napps; i++) {
        pelado(apps[i].name, c, sizeof c);
        if (streq(c, q))
            return i;
        if (pref < 0 && has_ci(c, q))           /* q esta dentro de c: "ruby" encuentra "rubyirb" */
            pref = i;
        if (dentro < 0 && has_ci(q, c) && c[0])  /* c esta dentro de q */
            dentro = i;
    }
    return pref >= 0 ? pref : dentro;
}

/* instala (sin abrirlo) el paquete i si falta. 1 = quedo instalado */
static int dep_instalar(int i, int prof);

/* recorre una lista "a, b, c" e instala cada uno. Devuelve cuantos fallaron. */
static int dep_lista(const char *lista, int prof, const char *que)
{
    const char *p = lista;
    int fallos = 0;
    while (*p) {
        char nom[24];
        int k = 0, d;
        while (*p == ' ' || *p == ',' || *p == '[') p++;
        while (*p && *p != ',' && *p != ']' && *p != '\n' && k < (int)sizeof nom - 1)
            nom[k++] = *p++;
        while (k > 0 && nom[k-1] == ' ') k--;
        nom[k] = 0;
        if (!k) { if (*p) p++; continue; }
        d = dep_buscar(nom);
        if (d < 0) {
            pr("  "); pr(que); pr(" "); pr(nom); pr(": no esta en el hub (sigo sin el)\n");
            fallos++;
        } else if (apps[d].inst) {
            pr("  "); pr(que); pr(" "); pr(apps[d].name); pr(": ya estaba\n");
        } else if (!dep_instalar(d, prof)) {
            fallos++;
        }
        if (*p == ',' || *p == ']') p++;
    }
    return fallos;
}

/* lo que diga la ficha, como atributos del archivo en /APPS (solo si el disco es BOSFS): FIND "AUTOR=..." lo encuentra */
static void meta_attrs(const char *name, const char *txt)
{
    static const char *const cl[][3] = { { "VERSION", "Version", "Version" }, { "AUTOR", "Autor", "Author" },
                                         { "LICENCIA", "Licencia", "License" }, { "DESCRIPCION", "Description", "Descripcion" } };
    char sp[40], v[120], era[64];
    int i, n, r;
    if (!fw.ok || K->ver < 26) return;
    fw_spec(sp, name);
    for (i = 0; i < 4; i++) {
        if (!meta_field(txt, cl[i][1], v, sizeof v) && !meta_field(txt, cl[i][2], v, sizeof v)) continue;
        for (n = 0; v[n]; n++) ;
        if (!n) continue;
        if (!i && (r = K->fsop(FSOP_ATTR_GET, sp, era, sizeof era - 1, "VERSION")) > 0 && r < (int)sizeof era) {
            era[r] = 0;
            if (!streq(era, v)) { pr("Version "); pr(era); pr(" -> "); pr(v); pr("\n"); }
        }
        if (K->fsop(FSOP_ATTR_SET, sp, v, (unsigned)n, cl[i][0])) return;      /* BFS, FAT: no los guardan */
    }
}

/* Lee la ficha de lo que haya en APP_BASE (n bytes) y atiende sus campos.
 * Los valores se COPIAN antes de tocar nada: instalar una dependencia vuelve a usar APP_BASE y se llevaria
 * por delante el texto de la ficha que estamos leyendo.
 * Devuelve 1 si era un METAPAQUETE (no hay nada que ejecutar). */
static int meta_aplicar(const char *name, u32 n, int prof)
{
    const char *txt = meta_find((const u8 *)(unsigned long)APP_BASE, n);
    char dentro[160], necesita[160];
    int hay_dentro, hay_nec, meta = 0;
    if (!txt)
        return 0;
    meta_attrs(name, txt);
    hay_dentro = meta_field(txt, "Contains", dentro, sizeof dentro);
    hay_nec    = meta_field(txt, "Dependences", necesita, sizeof necesita) ||
                 meta_field(txt, "Dependencies", necesita, sizeof necesita);
    if (!hay_dentro && !hay_nec)
        return 0;
    if (!fw.ok) {                               /* sin disco no hay donde dejarlas */
        pr("("); pr(name); pr(" pide otros paquetes, pero sin disco FAT no puedo instalarlos: usa INSTALL)\n");
        return 0;
    }
    if (prof >= META_DEPTH) {
        pr("  (cadena de paquetes demasiado larga, paro aqui)\n");
        return hay_dentro;
    }
    if (hay_dentro) {
        pr("("); pr(name); pr(" es un metapaquete: "); pr(dentro); pr(")\n");
        meta = 1;
        dep_lista(dentro, prof + 1, "incluye");
    }
    if (hay_nec) {
        pr(name); pr(" necesita: "); pr(necesita); pr("\n");
        dep_lista(necesita, prof + 1, "dependencia");
    }
    return meta;
}

/* ---- desempaquetar un .PKG que ya esta en APP_BASE (n bytes, SHA-256 comprobado) ----
 * Devuelve el tamano del programa principal (ya copiado a APP_BASE, con su nombre en mainn), 0 si el paquete no trae
 * NOMBRE.BIN (solo datos o plugins: queda instalado y ya) o -1 si fallo. */
#define CACHE_DIR ".CACHEPKG"
static void cache_spec(char *o, const char *name)
{
    int j = 0, i;
    const char *d = CACHE_DIR;
    for (i = 0; fw.dev[i]; i++) o[j++] = fw.dev[i];
    o[j++] = '.'; o[j++] = fw.pn ? fw.pn : '1'; o[j++] = ':'; o[j++] = '/';
    for (i = 0; d[i]; i++) o[j++] = d[i];
    if (name) { o[j++] = '/'; for (i = 0; name[i] && j < 70; i++) o[j++] = name[i]; }
    o[j] = 0;
}

static u32 tar_octal(const u8 *p, int n)
{
    u32 v = 0;
    int i;
    for (i = 0; i < n && (p[i] == ' ' || (p[i] >= '0' && p[i] <= '7')); i++)
        if (p[i] >= '0' && p[i] <= '7') v = v * 8 + (u32)(p[i] - '0');
    return v;
}

static long pkg_unpack(const char *pkgname, u32 n, char *mainn)
{
    const u8 *src = (const u8 *)(unsigned long)APP_BASE;
    u32 isz, cap, nb, bank;
    unsigned long long buf = 0;
    long r, mainsz = 0;
    char want[16];
    u8 *out;
    int nfiles = 0, guardados = 0;

    pkg_main(want, pkgname);
    mainn[0] = 0;
    if (!gz_is(src, n)) { pr("PKG: "); pr(pkgname); pr(" no es un paquete comprimido (gzip).\n"); return -1; }
    if (fw.ok) {                                 /* la copia comprimida, para desempaquetar "desde el disco" */
        char sp[80];
        cache_spec(sp, 0);
        K->fsop(FSOP_MKDIR, sp, 0, 0, 0);
        cache_spec(sp, pkgname);
        if (!K->fsop(FSOP_WRITE, sp, src, n, 0)) { pr("Comprimido en "); pr(sp); pr(" (se borra al reiniciar)\n"); }
    }
    isz = gz_size(src, n);
    if (K->ver < 7 || !K->ram) { pr("PKG: este kernel no presta RAM para desempaquetar.\n"); return -1; }
    bank = (u32)K->ram(RAM_INFO, 0, 2, 0);
    cap = isz + 16;
    nb = (cap + bank - 1) / bank;
    if (!nb) nb = 1;
    buf = K->ram(RAM_ALLOC, 0, nb, "PKG");
    if (!buf) { pr("PKG: no hay RAM libre para desempaquetarlo ("); prsize(isz); pr(").\n"); return -1; }
    out = (u8 *)(unsigned long)buf;
    pr("Descomprimiendo "); pr(pkgname); pr(" ("); prsize(n); pr(" -> "); prsize(isz); pr(") ...\n");
    r = gz_inflate(src, n, out, cap);
    if (r < 0) {
        pr("PKG: el paquete esta danado (el gzip no cuadra).\n");
        K->ram(RAM_FREE, buf, 0, 0);
        return -1;
    }
    if (r >= 512 && out[257] == 'u' && out[258] == 's' && out[259] == 't' && out[260] == 'a' && out[261] == 'r') {
        u32 off = 0;
        while (off + 512 <= (u32)r && out[off]) {
            const u8 *h = out + off;
            u32 fsz = tar_octal(h + 124, 12), k, b = 0;
            char t = (char)h[156], nm[16];
            off += 512;
            if (off + fsz > (u32)r) { pr("PKG: el tar viene cortado.\n"); break; }
            if (t == '0' || t == 0) {
                for (k = 0; k < 100 && h[k]; k++) if (h[k] == '/') b = k + 1;   /* sin carpetas: todo va a /APPS */
                for (k = 0; k < 15 && h[b + k] && b + k < 100; k++) {
                    char c = (char)h[b + k];
                    nm[k] = (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
                }
                nm[k] = 0;
                if (nm[0] && nm[0] != '.') {
                    nfiles++;
                    if (fw.ok && !fw_save(nm, out + off, fsz)) guardados++;
                    else if (fw.ok) { pr("PKG: no pude guardar "); pr(nm); pr("\n"); }
                    pr("  "); pr(nm); pr(" ("); prsize(fsz); pr(")\n");
                    if (streq(nm, want) && fsz <= APP_MAX) { mainsz = (long)fsz; for (k = 0; nm[k]; k++) mainn[k] = nm[k]; mainn[k] = 0;
                        memcpy((void *)(unsigned long)APP_BASE, out + off, fsz); }
                }
            }
            off += (fsz + 511) & ~511u;
        }
    } else {                                     /* un .gz de un solo archivo: es el programa */
        nfiles = 1;
        if ((u32)r <= APP_MAX) {
            if (fw.ok && !fw_save(want, out, (u32)r)) guardados++;
            pr("  "); pr(want); pr(" ("); prsize((u32)r); pr(")\n");
            memcpy((void *)(unsigned long)APP_BASE, out, (u32)r);
            mainsz = r;
            for (nb = 0; want[nb]; nb++) mainn[nb] = want[nb];
            mainn[nb] = 0;
        }
    }
    K->ram(RAM_FREE, buf, 0, 0);
    if (fw.ok) { pr("Desempaquetado en "); { char sp[40]; fw_spec(sp, 0); pr(sp); } pr(": "); prnum((unsigned)guardados);
                 pr(" de "); prnum((unsigned)nfiles); pr(" archivos.\n"); }
    if (!nfiles) { pr("PKG: el paquete venia vacio.\n"); return -1; }
    return mainsz;
}

/* Baja el programa, comprueba tamano y SHA-256 y lo guarda en el disco. Con ejecutar=0 se queda ahi y
 * PKG sigue en el menu: asi se pueden instalar varios de una sentada (el comando I) sin tener que volver
 * a entrar en la tienda y recargar la lista por cada uno. */
static int run_app(int i, int ejecutar, int prof)
{
    char sum[65], mainn[16];
    const char *name = apps[i].name;
    const struct mbox *m = (const struct mbox *)(unsigned long)MBOX_ADDR;
    u32 n;

    pr("\nBajando "); pr(apps[i].name); pr(" ...\n");
    clear_mbox();
    run_bnm("app", hub, "/get/", apps[i].name);
    if (m->magic != MBOX_MAGIC || m->app_len == 0) {
        pr("\nPKG: la descarga fallo.\n");
        return 0;
    }
    n = m->app_len;
    if (n != apps[i].size) {
        pr("\nPKG: el tamano no coincide con la lista (descarga cortada). No se ejecuta.\n");
        return 0;
    }
    sha256_hex((const u8 *)(unsigned long)APP_BASE, n, sum);
    if (!streq(sum, apps[i].sha)) {
        pr("\nPKG: la suma SHA-256 no coincide con la del hub. No se ejecuta.\n");
        return 0;
    }
    pr("SHA-256 correcto: "); pr(sum); pr("\n");
    if (is_pkg(name)) {                         /* comprimido: a /.CACHEPKG, se desempaqueta en /APPS y sigue con lo de dentro */
        long mn = pkg_unpack(apps[i].name, n, mainn);
        if (mn < 0)
            return 0;
        if (fw.ok) apps[i].inst = 1;
        if (mn == 0) {
            pr("Paquete "); pr(apps[i].name); pr(" instalado (no trae "); { char w[16]; pkg_main(w, apps[i].name); pr(w); } pr(" que abrir).\n");
            return 1;
        }
        n = (u32)mn;
        name = mainn;
    } else if (fw.ok) {
        int r = fw_save(apps[i].name, (const u8 *)(unsigned long)APP_BASE, n);
        if (r) { pr("PKG: no pude guardarlo en el disco (codigo "); prnum((unsigned)r); pr("); se ejecuta desde la RAM.\n"); }
        else { char sp[40]; fw_spec(sp, apps[i].name); pr("Guardado en "); pr(sp); pr("\n"); apps[i].inst = 1; }
    }
    {   /* la ficha del paquete: dependencias y metapaquetes (ver sys/binmeta.h) */
        int era_meta = meta_aplicar(name, n, prof);
        if (era_meta) {
            pr("Metapaquete "); pr(name); pr(" instalado.\n");
            return 1;
        }
        if (!ejecutar) {
            pr("Instalado. (Sigues en la tienda: pon otro numero, o Q para salir.)\n");
            return 1;
        }
        /* bajar las dependencias reutiliza APP_BASE, asi que el programa hay que volver a leerlo */
        if (meta_sucio) {
            char sp[40];
            unsigned total = 0;
            int r;
            meta_sucio = 0;
            fw_spec(sp, name);
            r = K->read(sp, (char *)(unsigned long)APP_BASE, (int)APP_MAX, &total);
            if (r <= 0 || (unsigned)r != total) {
                pr("PKG: instale lo que faltaba, pero no pude releer "); pr(name); pr(" del disco.\n");
                return 0;
            }
            n = (u32)r;
        }
    }
    return launch(name, n);
}

/* Instala el paquete i sin abrirlo (y de paso lo suyo). 1 = quedo instalado. */
static int dep_instalar(int i, int prof)
{
    if (!apps[i].hub) {
        pr("  "); pr(apps[i].name); pr(": solo esta en el disco, no lo puedo bajar\n");
        return 0;
    }
    pr("  instalando "); pr(apps[i].name); pr(" ...\n");
    meta_sucio = 1;                             /* esto pisa APP_BASE: quien nos llamo tendra que releer */
    if (!run_app(i, 0, prof))
        return 0;
    apps[i].inst = 1;
    return 1;
}

/* ---- subir un paquete al hub ---- */
#define POST_MAX 0x200000u                      /* lo que acepta bospost (el heap de iPXE es de 4 MB) */
#define POST_DATA (APP_BASE + 4096u)            /* el archivo se lee aqui y luego se pega detras de la cabecera */

static int name_ok(const char *n)              /* NOMBRE.BIN / NOMBRE.BAS, 8.3 */
{
    int i = 0;
    while (n[i] && n[i] != '.') {
        char c = n[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '~') || i >= 8)
            return 0;
        i++;
    }
    if (i == 0 || n[i] != '.')
        return 0;
    return streq(n + i, ".BIN") || streq(n + i, ".BAS") || streq(n + i, ".PKG");
}

static void up_name(char *dst, const char *src, const char *ext)   /* nombre 8.3 en mayusculas desde cualquier texto */
{
    int k = 0, i;
    for (i = 0; src[i] && src[i] != '.' && k < 8; i++) {
        char c = src[i];
        if (c >= 'a' && c <= 'z') c -= 32;
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '~')) c = '_';
        dst[k++] = c;
    }
    if (!k) dst[k++] = 'X';
    while (*ext) dst[k++] = *ext++;
    dst[k] = 0;
}

static void upload(void)
{
    char what[64], name[16], desc[64], key[64];
    struct mbox *m = (struct mbox *)(unsigned long)MBOX_ADDR;
    u8 *out = (u8 *)(unsigned long)APP_BASE, *src = (u8 *)(unsigned long)POST_DATA;
    unsigned total = 0;
    int n, i, hl, colon = 0, last = 0;
    char sum[65];

    if (!hub[0]) { pr("Primero pon la direccion del hub (U).\n"); return; }
    pr("\nSUBIR AL HUB. Que quieres subir?\n"
       "  NOMBRE              un programa guardado con SAVE (se sube como NOMBRE.BAS)\n"
       "  HD0.1:RUTA/X.BIN    un archivo de la particion (.BIN o .BAS)\n> ");
    n = readline(what, sizeof what, 0);
    if (n <= 0)
        return;
    for (i = 0; what[i]; i++)
        if (what[i] == ':') colon = 1;
    if (colon) {
        const char *b, *dot = 0;
        int j;
        n = K->read(what, (char *)src, (int)(POST_MAX - 4096u + 1), &total);
        if (n < 0) { pr("PKG: no pude leer ese archivo.\n"); return; }
        if (total > POST_MAX - 4096u) { pr("PKG: el archivo pasa de 2 MB.\n"); return; }
        for (i = 0; what[i]; i++)
            if (what[i] == ':' || what[i] == '/' || what[i] == '\\') last = i + 1;
        b = what + last;
        for (j = 0; b[j]; j++)
            if (b[j] == '.') dot = b + j;
        up_name(name, b, (dot && (dot[1] | 32) == 'b' && (dot[2] | 32) == 'a' && (dot[3] | 32) == 's') ? ".BAS" :
                         (dot && (dot[1] | 32) == 'p' && (dot[2] | 32) == 'k' && (dot[3] | 32) == 'g') ? ".PKG" : ".BIN");
    } else {
        n = K->saved(what, (char *)src, (int)(POST_MAX - 4096u));
        if (n < 0) { pr("PKG: no hay un programa guardado con ese nombre (mira DIR).\n"); return; }
        up_name(name, what, ".BAS");
    }
    if (n == 0) { pr("PKG: esta vacio.\n"); return; }
    if (is_pkg(name)) {
        if (!gz_is(src, (u32)n)) { pr("PKG: un .PKG debe ser un tar.gz (o un .gz).\n"); return; }
    } else if (!is_bas(name)) {
        const struct hdr *h = (const struct hdr *)src;
        if ((u32)n < sizeof *h || h->magic != 0x4D424350u || h->base != APP_BASE) {
            pr("PKG: un .BIN de la tienda debe ser un modulo PCBM enlazado a 0x9000000 (mira apps/hello.c).\n");
            return;
        }
    }
    pr("Nombre en el hub ["); pr(name); pr("]: ");
    i = readline(what, 13, 0);
    if (i < 0) return;
    if (i > 0) {
        for (i = 0; what[i]; i++) if (what[i] >= 'a' && what[i] <= 'z') what[i] -= 32;
        if (!name_ok(what)) { pr("PKG: el nombre debe ser 8.3 terminado en .BIN o .BAS\n"); return; }
        for (i = 0; what[i]; i++) name[i] = what[i];
        name[i] = 0;
    }
    {   /* si el .BIN trae su bloque BIN_META, su Description es la de por defecto (Enter = esa) */
        char md[64];
        const char *mt = (is_bas(name) || is_pkg(name)) ? 0 : meta_find(src, (u32)n);
        md[0] = 0;
        if (mt) meta_field(mt, "Description", md, 56);
        if (md[0]) { pr("Descripcion ["); pr(md); pr("]: "); }
        else pr("Descripcion (una linea, mejor con [etiqueta] al inicio: [juego] Mi juego; Enter = ninguna): ");
        if (readline(desc, 56, 0) < 0) return;
        if (!desc[0] && md[0])
            for (i = 0; (desc[i] = md[i]); i++) ;
    }
    if (hubkey[0]) {
        for (i = 0; hubkey[i]; i++) key[i] = hubkey[i];
        key[i] = 0;
    } else {
        pr("Clave del hub (HUB_KEY; ponla en la 2a linea de HUB.CFG para no escribirla): ");
        if (readline(key, sizeof key, 1) <= 0) return;
    }
    /* cuerpo: "BOSUP 1\nNOMBRE\nCLAVE\nDESCRIPCION\n" + datos */
    hl = 0;
    {   const char *parts[4];
        int j, q;
        parts[0] = "BOSUP 1"; parts[1] = name; parts[2] = key; parts[3] = desc;
        for (j = 0; j < 4; j++) {
            for (q = 0; parts[j][q]; q++) out[hl++] = (u8)parts[j][q];
            out[hl++] = '\n';
        } }
    for (i = 0; i < n; i++)
        out[hl + i] = src[i];
    sha256_hex(out + hl, (u32)n, sum);
    pr("Subiendo "); pr(name); pr(" ("); prsize((unsigned)n); pr(") a "); pr(hub); pr(" ...\n");
    m->magic = MBOX_MAGIC; m->app_len = 0; m->list_len = 0; m->spare = (u32)(hl + n);
    run_bnm_post(hub, "/upload");
    if (m->magic != MBOX_MAGIC || m->list_len == 0) {
        pr("\nPKG: la subida fallo (clave equivocada, hub dormido o sin red).\n");
        return;
    }
    {   /* respuesta del hub: "OK NOMBRE bytes sha256" o un mensaje de error */
        const char *r = (const char *)(unsigned long)LIST_ADDR;
        char line[120];
        u32 j;
        int ok = 0;
        for (j = 0; j < m->list_len && j < sizeof line - 1 && r[j] != '\n'; j++) line[j] = r[j];
        line[j] = 0;
        pr("Hub: "); pr(line); pr("\n");
        if (line[0] == 'O' && line[1] == 'K') {
            for (j = 0; line[j]; j++)
                if (streq_n(line + j, sum, 64)) ok = 1;
            pr(ok ? "Subido y comprobado (SHA-256 igual).\n" : "Subido, pero el hub reporta otra suma: revisa.\n");
        }
    }
}

/* ---- compilar un .BAS a .BIN con bas2bin ---- */
#define B2B_SRC  0xA000000u                     /* texto del programa (64 KB) */
#define B2B_OUT  0xA100000u                     /* el .BIN compilado (hasta 14 MB) */
#define B2B_OMAX 0xE00000u

static void compile_bas(void)
{
    char what[64], name[16], msg[120];
#ifndef B2B_NO_NATIVE
    char mode[8];
#endif
    char *src = (char *)(unsigned long)B2B_SRC;
    unsigned char *outb = (unsigned char *)(unsigned long)B2B_OUT;
    unsigned total = 0;
    int n, i, colon = 0, last = 0, nat = 1, r;

    pr("\nCOMPILAR A .BIN. Que programa?\n"
       "  NOMBRE              uno guardado con SAVE\n"
       "  HD0.1:RUTA/X.BAS    un archivo de la particion\n> ");
    if (readline(what, sizeof what, 0) <= 0)
        return;
    for (i = 0; what[i]; i++)
        if (what[i] == ':') colon = 1;
    if (colon) {
        n = K->read(what, src, 65535, &total);
        if (n < 0) { pr("PKG: no pude leer ese archivo.\n"); return; }
        if (total > 65535) { pr("PKG: el programa es demasiado grande.\n"); return; }
        for (i = 0; what[i]; i++)
            if (what[i] == ':' || what[i] == '/' || what[i] == '\\') last = i + 1;
        up_name(name, what + last, ".BIN");
    } else {
        n = K->saved(what, src, 65535);
        if (n < 0) { pr("PKG: no hay un programa guardado con ese nombre (mira DIR).\n"); return; }
        up_name(name, what, ".BIN");
    }
#ifdef B2B_NO_NATIVE
    pr("(PC BASIC de 32 bits: se empaqueta, el modo nativo es solo de 64 bits)\n");
    nat = 0;
#else
    pr("Modo:  N = nativo (codigo x86-64, mucho mas rapido)   P = empaquetado (todo el BASIC)  [N]: ");
    if (readline(mode, sizeof mode, 0) < 0) return;
    nat = !(mode[0] == 'P' || mode[0] == 'p');
#endif
    pr("Compilando "); pr(what); pr(nat ? " (nativo) ...\n" : " (empaquetado) ...\n");
    r = b2b_compile(src, n, nat, outb, (int)B2B_OMAX, msg, (int)sizeof msg);
    if (r < 0) {
        pr("bas2bin: "); pr(msg); pr("\n");
        if (nat) pr("(si usa algo que el compilador no entiende, prueba el modo P)\n");
        return;
    }
    pr("Listo: "); pr(name); pr(" ("); prsize((unsigned)r); pr(")\n");
    if (fw.ok) {
        char sp[40];
        int e = fw_save(name, outb, (u32)r);
        if (e) { pr("PKG: no pude guardarlo en el disco (codigo "); prnum((unsigned)e); pr(")\n"); return; }
        fw_spec(sp, name);
        pr("Guardado en "); pr(sp); pr(". Corre con su numero en la lista; subelo con S y esa ruta.\n");
    } else {
        pr("(no hay disco FAT16 de la BIOS para guardarlo: se ejecuta desde la RAM)\n");
        memcpy((void *)(unsigned long)APP_BASE, outb, (unsigned long)r);
        launch(name, (u32)r);
    }
}

static void ask_hub(void)
{
    char buf[96];
    int n, k;
    pr("\nDireccion del hub (por ejemplo https://mi-hub.onrender.com), Enter = no cambiar:\n> ");
    n = readline(buf, sizeof buf, 1);
    if (n <= 0)
        return;
    for (k = 0; k < n && k < (int)sizeof hub - 1; k++)
        hub[k] = buf[k];
    while (k > 0 && hub[k - 1] == '/')
        k--;
    hub[k] = 0;
}

static int pkg_run(const struct kapi *k);
/* PKG baja a la zona fija 0x9000000 (APP_BASE) y ahi corre los .BIN de los de antes: la toma entera mientras esta
 * abierto (candado del kernel, kapi 18). Si la tiene otro programa, no se abre: antes se pisaban. */
int mod_main(const struct kapi *k)
{
    int r;
    K = k;
    if (!tienda_take(K, "PKG")) {
        pr("\nPKG: la zona de programas (0x9000000) la esta usando "); pr(tienda_owner(K));
        pr(".\nCierralo primero y vuelve a abrir PKG.\n");
        return 1;
    }
    r = pkg_run(k);
    tienda_free(K, "PKG");                          /* si se la paso a un programa con ventana, ya no es suya: no hace nada */
    return r;
}

static int pkg_run(const struct kapi *k)
{
    char line[40];
    int loaded = 0;
    K = k;
    pr("\nBASIC-OS PKG: tienda de programas por HTTPS\n");
    if (ram_end() < NEED_RAM) {
        pr("PKG necesita ~180 MB de RAM (la tienda usa memoria alta). En QEMU: -m 256\n");
        return 1;
    }
    {   const char *b = binwin_busy(ram_end());
        if (b) {
            pr("\nPKG: "); pr(b); pr(" tiene una ventana abierta en el escritorio y usa la memoria de la tienda.\n"
               "Cierrala primero (o sal del escritorio) y vuelve a abrir PKG.\n");
            return 1;
        } }
    /* memoria privada de PKG: un banco del asignador del sistema (no una direccion fija) */
    /* Solo pedimos banco si sobran: el programa que PKG va a ejecutar tambien puede necesitar uno
     * (malloc de la libc, descriptores...). Con poca RAM (256 MB = 3 bancos) usamos el hueco de
     * siempre en la zona NET/PKG del banco SISTEMA (0xB200000-0xB300000), que ya esta reservada. */
    g_priv = 0; g_priv_own = 0;
    if (K->ver >= 7 && K->ram && K->ram(RAM_INFO, 0, 1, 0) >= 2) {
        g_priv = (unsigned long)K->ram(RAM_ALLOC, 0, 1, "PKG");
        g_priv_own = g_priv != 0;
    }
    if (!g_priv)
        g_priv = 0xB200000u;
    load_cfg();
    if (!hub[0]) {
        pr("\nNo hay HUB.CFG en el disco: escribe la direccion de tu hub.\n");
        ask_hub();
    }
    fw_init();
    if (hub[0])
        loaded = fetch_list();
    if (!loaded)
        napps = 0;
    merge_disk();
    if (fw.ok) { char pn[2]; pn[0] = fw.pn; pn[1] = 0; pr("Disco de programas: "); pr(fw.dev); pr("."); pr(pn); pr(":/APPS/\n"); }
    else pr("(el disco de arranque no es FAT16 de la BIOS: los programas viven solo en RAM; usa INSTALL)\n");
    for (;;) {
        int n, i, v = 0, force = 0, del = 0;
        char *p;
        if (napps)
            show_list();
        else
            pr("\nI 3 6 8 = instalar varios sin abrirlos   U = direccion del hub   S = subir un paquete\n"
               "C = compilar un .BAS   R = reintentar   Q = salir\n");
        pr("> ");
        arrows = 1;
        n = readline(line, sizeof line, 0);
        arrows = 0;
        if (n == -2) { page += arrow_dir; if (page < 0) page = 0; pr("\n"); continue; }
        if (n < 0 || line[0] == 'q' || line[0] == 'Q' || line[0] == 0)
            break;
        if ((line[0] == 'f' || line[0] == 'F' || line[0] == '/') && (line[1] == 0 || line[1] == ' ' || line[0] == '/')) {
            set_filter(line + 1, 0);
            continue;
        }
        if ((line[0] == 't' || line[0] == 'T') && (line[1] == 0 || line[1] == ' ')) {
            if (line[1] == ' ' && line[2]) set_filter(line + 1, 1);
            else { show_tags(); }
            continue;
        }
        if ((line[0] == 'n' || line[0] == 'N') && line[1] == 0) { page++; continue; }
        if ((line[0] == 'a' || line[0] == 'A') && line[1] == 0) { if (page > 0) page--; continue; }
        if (line[0] == 'u' || line[0] == 'U') {
            ask_hub();
            loaded = hub[0] ? fetch_list() : 0;
            if (!loaded) napps = 0;
            merge_disk();
            continue;
        }
        if (line[0] == 'c' || line[0] == 'C') {
            compile_bas();
            if (bas_loaded)
                break;
            merge_disk();
            continue;
        }
        if (line[0] == 's' || line[0] == 'S') {
            upload();
            loaded = hub[0] ? fetch_list() : 0;
            if (!loaded) napps = 0;
            merge_disk();
            continue;
        }
        if (line[0] == 'i' || line[0] == 'I') {
            /* I 3 6 8  ->  baja e instala esos tres y SIGUE en la tienda. Antes, bajar un programa que
             * abre ventana (MPLAY, NETSURF) cerraba PKG, asi que para el siguiente habia que volver a
             * entrar y recargar la lista entera. */
            const char *q = line + 1;
            int hubo = 0;
            if (!loaded) { pr("No hay lista del hub: pulsa R para recargarla.\n"); continue; }
            while (*q) {
                int num = 0, d = 0;
                while (*q == ' ' || *q == ',') q++;
                while (*q >= '0' && *q <= '9') { num = num * 10 + (*q++ - '0'); d = 1; }
                if (!d) break;
                hubo = 1;
                if (num < 1 || num > napps) { pr("Numero no valido: "); prnum((unsigned)num); pr("\n"); continue; }
                if (!apps[num - 1].hub) { pr(apps[num - 1].name); pr(": ese solo esta en el disco.\n"); continue; }
                if (apps[num - 1].inst) { pr(apps[num - 1].name); pr(": ya estaba instalado.\n"); continue; }
                run_app(num - 1, 0, 0);
            }
            if (!hubo) pr("Uso: I 3 6 8   (baja e instala esos, sin abrirlos, y sigues aqui)\n");
            merge_disk();
            continue;
        }
        if (line[0] == 'r' || line[0] == 'R') {
            loaded = hub[0] ? fetch_list() : 0;
            if (!loaded) napps = 0;
            merge_disk();
            continue;
        }
        p = line;
        if (*p == '+') { force = 1; p++; }
        else if (*p == '-') { del = 1; p++; }
        for (i = 0; p[i] >= '0' && p[i] <= '9'; i++)
            v = v * 10 + (p[i] - '0');
        if (i == 0 || v < 1 || v > napps) {
            pr("Numero no valido\n");
            continue;
        }
        v--;
        if (del) {
            if (!apps[v].inst) { pr("No esta en el disco.\n"); continue; }
            char dn[16];
            const char *dname = apps[v].name;
            if (is_pkg(dname)) { pkg_main(dn, dname); dname = dn; }
            if (fw_delete(dname)) pr("PKG: no pude borrarlo.\n");
            else { pr("Borrado de "); pr(apps[v].name); pr("\n"); apps[v].inst = 0;
                   if (!apps[v].hub) { int j; for (j = v; j + 1 < napps; j++) apps[j] = apps[j + 1]; napps--; } }
            continue;
        }
        if (apps[v].inst && !force)
            run_disk(v);
        else if (apps[v].hub && loaded)
            run_app(v, 1, 0);
        else
            pr("Ese programa solo existe en el disco, o no hay conexion con el hub.\n");
        if (bas_loaded)
            break;
        if (win_opened) {
            if (g_priv_own) K->ram(RAM_FREE, g_priv, 0, 0);
            return MOD_WINAPP;
        }
    }
    if (g_priv_own) K->ram(RAM_FREE, g_priv, 0, 0);
    return 0;
}
