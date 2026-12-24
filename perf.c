/* perf.c - PERFIL: el perfilador por muestreo de BASIC-OS.
 *
 *   PERFIL ON      empieza: cada tic del reloj (1000 por segundo y por nucleo) se anota donde estaba la CPU
 *   PERFIL [n]     para y muestra las n funciones donde mas tiempo se fue (de serie 20)
 *
 * Las muestras van a un banco de RAM (32 MB, ~4 millones). Cada una es la direccion interrumpida con el numero de
 * nucleo arriba; el tiempo que la CPU paso dentro de la BIOS (leyendo el disco) no lo ve el reloj, asi que
 * irq_bios_leave() lo anota aparte, un "tic" por milisegundo. Para poner nombres se lee KSYMS.TXT (lo arma
 * tools/ksyms.py con el kernel y los modulos de /SYS) de la particion; sin el salen direcciones.
 * Lo que cae en los bancos de programas (C64.ELF, DOOM, los .ELF de ring 3) sale con el nombre del dueno del banco.
 */
#include "kernel.h"
#include "kapi.h"
#include "fs.h"

#ifdef __x86_64__
#define P_BIOS   1ull                       /* direcciones falsas para lo que no es codigo nuestro */
#define P_USER   2ull
#define NUC(x)   ((unsigned)((x) >> 56))
#define DIR(x)   ((x) & 0x00FFFFFFFFFFFFFFull)

static u64 *buf;                            /* el banco de las muestras */
static u32 cap, n;                          /* 32 bits: en el kernel de 32 no hay atomicos de 64 */
static volatile int on;
static u64 t_ini, t_fin;


static void anota(u64 v)
{
    u32 i;
    if (!on) return;
    i = __atomic_fetch_add(&n, 1u, __ATOMIC_RELAXED);
    if (i < cap) buf[i] = v;
}

void perf_tick(u64 rip, u64 cs, int cpu)
{
    if (!on) return;
    anota(((cs & 3) == 3 ? P_USER : rip) | (u64)(cpu & 0xFF) << 56);
}

void perf_bios(u64 ms)
{
    if (!on) return;
    while (ms--) anota(P_BIOS);
}

static int banco(const char *quien)
{
    u64 a;
    if (buf) return 0;
    a = ram_alloc_alto(1, quien);
    if (!a) return -1;
    buf = (u64 *)(unsigned long)a;
    cap = (0x2000000u - 0x200000u) / 8;     /* los ultimos 2 MB: KSYMS.TXT y su tabla */
    return 0;
}

int perf_start(void)
{
    if (banco("PERFIL")) return -1;
    n = 0;
    t_ini = irq_ticks;
    on = 1;
    return 0;
}

/* ---------------- el informe ---------------- */
#define MAXSYM 4096
struct sym { u64 a; const char *nom; };

static char *txt;                           /* KSYMS.TXT, y detras la tabla y los contadores */
static struct sym *sym;
static int nsym;
static u64 *cuenta;                         /* una por funcion, y al final las especiales */
enum { E_BIOS, E_USER, E_SIN, E_PROG, NESP };
static int linea, nlin, top;
static u64 total, esp[NESP];
static int orden[64];
static char prog_nom[8][12];
static u64 prog_cnt[8];
static int nprog;

static u64 hexa(const char **p)
{
    u64 v = 0;
    for (;;) {
        char c = **p;
        if (c >= '0' && c <= '9') v = v * 16 + (u64)(c - '0');
        else if (c >= 'a' && c <= 'f') v = v * 16 + (u64)(c - 'a' + 10);
        else break;
        (*p)++;
    }
    return v;
}

static void cargar_simbolos(void)
{
    if (nsym) return;                       /* ya estan (perf_precarga) */
    static const char *const donde[] = { "HD0.1:KSYMS.TXT", "HD1.1:KSYMS.TXT", "HD0:KSYMS.TXT", "HD1:KSYMS.TXT",
                                         "USB0.1:KSYMS.TXT", "USB0:KSYMS.TXT", "CD0:KSYMS.TXT", 0 };
    unsigned total_b = 0;
    int i, r = -1;
    char *p;
    nsym = 0;
    txt = (char *)(buf + cap);                      /* los ultimos 2 MB del banco (las muestras no llegan ahi) */
    for (i = 0; donde[i] && r < 0; i++)
        r = fs_read(donde[i], txt, 0x100000, &total_b);
    if (r <= 0) return;
    txt[r] = 0;
    sym = (struct sym *)(txt + ((r + 16) & ~7));
    for (p = txt; *p && nsym < MAXSYM; ) {
        const char *q = p;
        u64 a = hexa(&q);
        char *nom;
        if (*q != ' ') break;
        nom = (char *)q + 1;
        while (*p && *p != '\n') p++;
        if (*p) *p++ = 0;
        sym[nsym].a = a;
        sym[nsym].nom = nom;
        nsym++;
    }
}

static int buscar(u64 a)                    /* la funcion que contiene a (la ultima que empieza antes) */
{
    int lo = 0, hi = nsym - 1, r = -1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (sym[m].a <= a) { r = m; lo = m + 1; } else hi = m - 1;
    }
    if (r >= 0 && a - sym[r].a > 0x10000) return -1;   /* demasiado lejos: no es de esa */
    return r;
}

static void prog(const char *nom)
{
    int i, k;
    for (i = 0; i < nprog; i++) {
        for (k = 0; nom[k] && nom[k] == prog_nom[i][k]; k++) ;
        if (!nom[k] && !prog_nom[i][k]) { prog_cnt[i]++; return; }
    }
    if (nprog < 8) {
        for (k = 0; nom[k] && k < 11; k++) prog_nom[nprog][k] = nom[k];
        prog_nom[nprog][k] = 0;
        prog_cnt[nprog++] = 1;
    } else esp[E_PROG]++;
}

static void analizar(void)
{
    u32 i, m = n < cap ? n : cap;
    int k;
    cargar_simbolos();
    cuenta = (u64 *)(sym + nsym + 1);
    for (k = 0; k < nsym; k++) cuenta[k] = 0;
    for (k = 0; k < NESP; k++) esp[k] = 0;
    nprog = 0;
    total = m;
    for (i = 0; i < m; i++) {
        u64 a = DIR(buf[i]);
        if (a == P_BIOS) { esp[E_BIOS]++; continue; }
        if (a == P_USER) { esp[E_USER]++; continue; }
        if (a >= RAM_BANK_BASE) {           /* un programa en sus bancos: el dueno del banco */
            u64 ini;
            const char *o = ram_owner(a, &ini);
            prog(o ? o : "?");
            continue;
        }
        k = nsym ? buscar(a) : -1;
        if (k >= 0) cuenta[k]++;
        else esp[E_SIN]++;
    }
    /* las 'top' mas grandes (seleccion simple: son pocas) */
    nlin = 0;
    for (;;) {
        u64 mejor = 0;
        int b = -1, j;
        if (nlin >= top || nlin >= 64) break;
        for (k = 0; k < nsym; k++) {
            if (cuenta[k] <= mejor) continue;
            for (j = 0; j < nlin && orden[j] != k; j++) ;
            if (j < nlin) continue;
            mejor = cuenta[k];
            b = k;
        }
        if (b < 0) break;
        orden[nlin++] = b;
    }
}

static char *pon(char *o, const char *s) { while (*s) *o++ = *s++; return o; }
static char *num(char *o, u64 v, int ancho)
{
    char t[24];
    int k = 0;
    do { t[k++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (ancho-- > k) *o++ = ' ';
    while (k) *o++ = t[--k];
    return o;
}
static char *pct(char *o, u64 a, u64 b)    /* " 12.3%" */
{
    u64 x = b ? (a * 1000 + b / 2) / b : 0;
    o = num(o, x / 10, 3);
    *o++ = '.';
    *o++ = (char)('0' + x % 10);
    *o++ = '%';
    return o;
}

/* PERFIL [n]: la primera llamada (i = 0) para el muestreo y analiza; luego una linea por llamada */
int perf_line(int i, int n_top, char *out)
{
    char *o = out;
    if (i == 0) {
        on = 0;
        t_fin = irq_ticks;
        if (!buf || !n) { pon(out, "PERFIL: NO HAY MUESTRAS (PRIMERO PERFIL ON)")[0] = 0; linea = -1; return 1; }
        top = n_top > 0 ? n_top : 20;
        analizar();
        linea = 0;
    }
    if (linea < 0) return 0;
    if (linea == 0) {
        o = pon(o, "PERFIL: "); o = num(o, total, 0); o = pon(o, " MUESTRAS EN ");
        o = num(o, (t_fin - t_ini) / 1000, 0); o = pon(o, "."); o = num(o, (t_fin - t_ini) % 1000 / 100, 0);
        o = pon(o, " S"); if (!nsym) o = pon(o, "  (SIN KSYMS.TXT: SOLO DIRECCIONES)");
        if (n > cap) o = pon(o, "  (BANCO LLENO)");
    } else if (linea == 1) {
        o = pct(o, esp[E_BIOS], total); o = pon(o, "  DENTRO DE LA BIOS (DISCO)");
    } else if (linea == 2) {
        o = pct(o, esp[E_USER], total); o = pon(o, "  PROGRAMAS DE RING 3 (.ELF)");
    } else if (linea - 3 < nprog) {
        int k = linea - 3;
        o = pct(o, prog_cnt[k], total); o = pon(o, "  PROGRAMA "); o = pon(o, prog_nom[k]);
    } else if (linea - 3 - nprog < nlin) {
        int k = orden[linea - 3 - nprog];
        o = pct(o, cuenta[k], total); o = pon(o, "  "); o = pon(o, sym[k].nom);
    } else if (linea - 3 - nprog == nlin && esp[E_SIN]) {
        o = pct(o, esp[E_SIN], total); o = pon(o, "  (SIN NOMBRE)");
    } else {
        linea = -1;
        return 0;
    }
    *o = 0;
    linea++;
    return 1;
}
/* ---------------- ERROR GRAVE: nombres de funcion ----------------
 * irq.c ya imprimio los registros; esto lee KSYMS.TXT (si se puede: la lectura pasa por la BIOS) y dice en que funcion
 * estaba RIP y que funciones aparecen como direcciones de retorno en la pila. Si la caida fue a media lectura del disco
 * (o ya estamos dentro de otra caida) no se intenta: se queda lo que ya salio en pantalla. */
static void pon_sym(u64 a)
{
    char b[24];
    int k = buscar(a), i;
    u64 off;
    if (k < 0) return;
    panico_puts(sym[k].nom);
    off = a - sym[k].a;
    b[0] = '+'; b[1] = '0'; b[2] = 'x';
    for (i = 0; i < 4; i++) b[3 + i] = "0123456789ABCDEF"[(off >> (12 - 4 * i)) & 15];
    b[7] = 0;
    panico_puts(b);
}

/* al arrancar: los nombres quedan en RAM, para no leer el disco con el sistema roto (0008) */
void perf_precarga(void)
{
    if (ram_api(3 /* RAM_INFO */, 0, 3, 0) < 0x30000000ull || banco("SIMBOLOS")) return;     /* con menos de 768 MB, no */
    cargar_simbolos();
}

void perf_panico(u64 rip, u64 rsp)
{
    static int dentro;
    int i, vistos = 0;
    if (dentro++)
        return;
    if (!nsym) {                            /* no se cargaron al arrancar (poca RAM): leer el disco ahora, si se puede */
        if (blk_ocupado() || banco("PANICO")) return;
        panico_puts("\n (BUSCANDO NOMBRES EN KSYMS.TXT...)");
        cargar_simbolos();
    }
    if (!nsym) { panico_puts(" NO SE PUDO LEER"); return; }
    panico_puts("\n DONDE     ");
    if (buscar(rip) >= 0) pon_sym(rip); else panico_puts("(FUERA DEL KERNEL Y DE /SYS)");
    if (rsp < 0x1000 || rsp >= 0x40000000ull || (rsp & 7))
        return;
    panico_puts("\n LLAMADO DESDE");
    for (i = 0; i < 160 && vistos < 6; i++) {      /* las direcciones de retorno que se ven en la pila */
        u64 v = ((const u64 *)(unsigned long)rsp)[i];
        if (v < 0x1000ull || v >= 0x40000000ull || buscar(v) < 0) continue;
        panico_puts("\n   ");
        pon_sym(v);
        vistos++;
    }
}

#else
/* 32 bits: no cabe (el kernel de 32 va al limite de sectores) */
void perf_tick(u64 rip, u64 cs, int cpu) { (void)rip; (void)cs; (void)cpu; }
void perf_bios(u64 ms) { (void)ms; }
int perf_start(void) { return -1; }
int perf_line(int i, int n_top, char *out)
{
    const char *m = "PERFIL: SOLO EN 64 BITS";
    int k;
    (void)n_top;
    if (i) return 0;
    for (k = 0; m[k]; k++) out[k] = m[k];
    out[k] = 0;
    return 1;
}
void perf_panico(u64 rip, u64 rsp) { (void)rip; (void)rsp; }
void perf_precarga(void) {}
#endif
