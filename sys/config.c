/* config.c - CONFIG.APP: la configuracion del sistema en una ventana, con pestanas (0007):
 * PANTALLA (tema, fondo y monitor), TECLADO, RED, NUCLEOS y FECHA Y HORA.
 *   TEMA     los colores del sistema (TEMA de BASIC). Se pone al momento y queda guardado en el disco (kapi 23).
 *   FONDO    el fondo del escritorio (lo mismo que el menu del escritorio): se le pide con launch("!FONDO n").
 *   MONITOR  la resolucion con virtio-gpu (QEMU -vga virtio). Al aplicar, el escritorio se cierra, el kernel hace
 *            MONITOR (que tambien se guarda) y el escritorio se vuelve a abrir solo con la pantalla nueva.
 *   TECLADO  ES / LA / US al momento y guardado (kapi 24, solo 64 bits), con una caja para probarlo.
 *   RED      si hay tarjeta y la IP; PEDIR IP corre BN (DHCP) en la terminal; PROBAR resuelve un nombre.
 *   NUCLEOS  cuantos trabajan, el modo de ahora y el del proximo arranque (kapi 24).
 *   FECHA Y HORA  el reloj de la placa (RTC, CMOS): se ve en vivo y se puede poner. Funciona tambien en 32 bits.
 * Hecha con WTK. Las pestanas son botones: cada una se acuerda de que controles son suyos y los muestra u oculta. */
#include "sys/wtk.h"
#include "mod_head.h"

static const char *const temas[] = { "MORADO", "CARBON", "PLATA", "SELVA", "98BOS", "98BOS2", "TEMA 7", "TEMA 8" };
static const char *const fondos[] = { "LISO", "AZUL", "PLASMA", "ESTRELLAS", "BARRAS", "FUEGO", "CUBO",
                                      "B 3D", "MAR", "COMPUTADORA", "IMAGEN", "GALAXIA", "AURORA", "TUNEL", "W98" };
#define NFONDOS 15
static const char *const modos[] = { "AUTO (LA DE QEMU)", "800 X 600", "1024 X 768", "1280 X 720", "1280 X 800",
                                     "1366 X 768", "1440 X 900", "1600 X 900", "1920 X 1080", "BIOS (VBE)" };
static const char *const margs[] = { "AUTO", "800,600", "1024,768", "1280,720", "1280,800",
                                     "1366,768", "1440,900", "1600,900", "1920,1080", "BIOS" };
#define NMODOS 10

static int tema_sel, fondo_sel = -1, modo_sel = -1, ntemas;
#define Y0 36                                       /* debajo de la fila de pestanas */
enum { T_PANTALLA, T_TECLADO, T_RED, T_NUCLEOS, T_FECHA, NTABS };
static const char *const tnom[NTABS] = { "PANTALLA", "TECLADO", "RED", "NUCLEOS", "FECHA Y HORA" };
static int tab_btn[NTABS], tab_de[NTABS], tab_a[NTABS], tab_now;
static int c_estado, c_aplicar, c_pantalla;
static char estado[80], pantalla[48];

static void avisa(const char *t)
{
    scopy(estado, t, (int)sizeof estado);
    wt_text(c_estado, estado);
}
static int v24(void) { return K->ver >= 24 && K->net_state; }
static char *num(char *o, unsigned v, int dig)      /* v con al menos dig cifras; devuelve el final */
{
    char t[12];
    int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v || n < dig);
    while (n) *o++ = t[--n];
    *o = 0;
    return o;
}

/* ---- TECLADO ---- */
static const char *const kbn[3] = { "ES  ESPANOL (ESPANA)", "LA  LATINOAMERICANO", "US  INGLES (ESTADOS UNIDOS)" };
static int kb_sel;
static char prueba[40];
static void on_kb(int id)
{
    (void)id;
    if (!v24()) return;
    avisa(K->net_state(4, (unsigned)kb_sel) ? "NO SE PUDO GUARDAR EN EL DISCO" : "TECLADO CAMBIADO (GUARDADO)");
}

/* ---- RED ---- */
static int c_tarjeta, c_ip;
static char t_tarjeta[48], t_ip[48];
static void red_ver(void)
{
    int st = K->ver >= 20 && K->net_state ? K->net_state(0, 0) : 0;
    unsigned ip = v24() ? (unsigned)K->net_state(2, 0) : 0;
    char *o;
    scopy(t_tarjeta, (st & 1) ? "TARJETA: E1000 (SI HAY)" : "TARJETA: NO HAY (QEMU: -device e1000)", 48);
    if (ip) {
        int i;
        o = t_ip;
        scopy(o, "IP: ", 8); o += 4;
        for (i = 0; i < 4; i++) { o = num(o, (ip >> (i * 8)) & 255, 1); if (i < 3) *o++ = '.'; }
        *o = 0;
    } else scopy(t_ip, (st & 2) ? "IP: SI (BN LA PIDIO)" : "IP: TODAVIA NO (PULSA PEDIR IP)", 48);
    wt_text(c_tarjeta, t_tarjeta);
    wt_text(c_ip, t_ip);
}
static void on_pedir(int id) { struct wctx *c = wt_ctx(); (void)id; if (c) c->run_basic("BN"); avisa("BN PIDE LA IP EN LA TERMINAL"); }
static void on_probar(int id) { struct wctx *c = wt_ctx(); (void)id; if (c) c->run_basic("BN \"dns example.com\""); avisa("PROBANDO EN LA TERMINAL"); }

/* ---- NUCLEOS ---- */
static const char *const mnom[4] = { "", "UNO (SOLO EL PRINCIPAL)", "AYUDANTES (RECOMENDADO)", "TODO (TODOS TRABAJAN)" };
static int cpu_sel, c_cpus, c_modo;
static char t_cpus[48], t_modo[48];
static void cpu_ver(void)
{
    long n = K->ver >= 21 && K->cpu ? K->cpu(CPU_COUNT, 0, 0, 0) : 1, m = K->ver >= 21 && K->cpu ? K->cpu(CPU_MODE, 0, 0, 0) : 1;
    char *o = t_cpus;
    scopy(o, "NUCLEOS TRABAJANDO: ", 24);
    num(o + 20, (unsigned)(n > 0 ? n : 1), 1);
    scopy(t_modo, "MODO AHORA: ", 16);
    scopy(t_modo + 12, m >= 1 && m <= 3 ? mnom[m] : "UNO", 32);
    wt_text(c_cpus, t_cpus);
    wt_text(c_modo, t_modo);
}
static void on_cpu(int id)
{
    (void)id;
    if (!v24()) return;
    avisa(K->net_state(6, (unsigned)cpu_sel + 1) ? "NO SE PUDO GUARDAR EN EL DISCO" : "GUARDADO: SE USA AL REINICIAR");
}
static void on_detalle(int id) { struct wctx *c = wt_ctx(); (void)id; if (c) c->run_basic("NUCLEOS"); }

/* ---- FECHA Y HORA: el reloj de la placa (MC146818: registros por los puertos 0x70/0x71) ---- */
static int rtc_rd(int r)
{
    unsigned char v;
    __asm__ volatile("outb %0, $0x70" : : "a"((unsigned char)r));
    __asm__ volatile("inb $0x71, %0" : "=a"(v));
    return v;
}
static void rtc_wr(int r, int v)
{
    __asm__ volatile("outb %0, $0x70" : : "a"((unsigned char)r));
    __asm__ volatile("outb %0, $0x71" : : "a"((unsigned char)v));
}
struct fh { int seg, min, hora, dia, mes, anio; };
static int de_bcd(int v, int bin) { return bin ? v : (v & 15) + (v >> 4) * 10; }
static int a_bcd(int v, int bin) { return bin ? v : ((v / 10) << 4) | (v % 10); }
static void rtc_lee(struct fh *f)
{
    int b, i, h;
    for (i = 0; i < 10000 && (rtc_rd(0x0A) & 0x80); i++) ;      /* no leer a media actualizacion */
    b = rtc_rd(0x0B);
    f->seg = de_bcd(rtc_rd(0), b & 4);
    f->min = de_bcd(rtc_rd(2), b & 4);
    h = rtc_rd(4);
    f->hora = de_bcd(h & 0x7F, b & 4);
    if (!(b & 2)) { if (f->hora == 12) f->hora = 0; if (h & 0x80) f->hora += 12; }   /* reloj de 12 horas */
    f->dia = de_bcd(rtc_rd(7), b & 4);
    f->mes = de_bcd(rtc_rd(8), b & 4);
    f->anio = 2000 + de_bcd(rtc_rd(9), b & 4);
}
static void rtc_pon(const struct fh *f)
{
    int b = rtc_rd(0x0B), bin = b & 4, h = f->hora;
    rtc_wr(0x0B, b | 0x80);                                     /* SET: el reloj se para mientras se escribe */
    rtc_wr(0, a_bcd(f->seg, bin));
    rtc_wr(2, a_bcd(f->min, bin));
    if (!(b & 2)) { int pm = h >= 12; h %= 12; if (!h) h = 12; rtc_wr(4, a_bcd(h, bin) | (pm ? 0x80 : 0)); }
    else rtc_wr(4, a_bcd(h, bin));
    rtc_wr(7, a_bcd(f->dia, bin));
    rtc_wr(8, a_bcd(f->mes, bin));
    rtc_wr(9, a_bcd(f->anio % 100, bin));
    rtc_wr(0x32, a_bcd(f->anio / 100, bin));                    /* siglo (QEMU y casi todas las placas) */
    rtc_wr(0x0B, b & ~0x80);
}
static const char *const dsem[7] = { "DOMINGO", "LUNES", "MARTES", "MIERCOLES", "JUEVES", "VIERNES", "SABADO" };
static int dia_semana(int d, int m, int a)                     /* 0 = domingo (Sakamoto) */
{
    static const int t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (m < 3) a--;
    return (a + a / 4 - a / 100 + a / 400 + t[(m - 1) % 12] + d) % 7;
}
static int dias_mes(int m, int a) { static const int d[12] = { 31,28,31,30,31,30,31,31,30,31,30,31 }; return m == 2 && ((a % 4 == 0 && a % 100) || a % 400 == 0) ? 29 : d[(m - 1) % 12]; }
/* 0008: zona horaria (kapi 25). El reloj de la placa puede estar en UTC (QEMU, Linux) o en hora local (Windows). */
static int v25(void) { return K->ver >= 25 && K->net_state; }
static const char *const zonn[] = { "-10:00 HAWAI", "-09:00 ALASKA", "-08:00 TIJUANA", "-07:00 SONORA", "-06:00 MEXICO CENTRO",
    "-05:00 CANCUN, LA HABANA", "-04:00 CARACAS, LA PAZ", "-03:00 BUENOS AIRES", "+00:00 UTC, LONDRES",
    "+01:00 MADRID", "+02:00 ATENAS", "+03:00 MOSCU", "+05:30 INDIA", "+08:00 PEKIN", "+09:00 TOKIO", "+10:00 SIDNEY" };
static const short zonm[] = { -600, -540, -480, -420, -360, -300, -240, -180, 0, 60, 120, 180, 330, 480, 540, 600 };
#define NZONAS ((int)(sizeof zonm / sizeof zonm[0]))
static int zona_sel = -1, reloj_utc = 1;
static int desfase(void) { return v25() && !K->net_state(9, 0) ? K->net_state(7, 0) : 0; }   /* de la placa a lo que se ve */
static void fh_suma(struct fh *f, int min)             /* min: menos de un dia, con signo */
{
    int t = f->hora * 60 + f->min + min;
    if (f->mes < 1 || f->mes > 12) return;
    if (t < 0) {
        t += 1440;
        if (--f->dia < 1) { if (--f->mes < 1) { f->mes = 12; f->anio--; } f->dia = dias_mes(f->mes, f->anio); }
    } else if (t >= 1440) {
        t -= 1440;
        if (++f->dia > dias_mes(f->mes, f->anio)) { f->dia = 1; if (++f->mes > 12) { f->mes = 1; f->anio++; } }
    }
    f->hora = t / 60; f->min = t % 60;
}
static void hora_lee(struct fh *f) { rtc_lee(f); fh_suma(f, desfase()); }
static int c_reloj, c_fecha;
static char t_reloj[16], t_fecha[40], in_hora[8], in_fecha[12];
static void reloj_ver(void)
{
    struct fh f;
    char *o;
    hora_lee(&f);
    o = num(t_reloj, (unsigned)f.hora, 2); *o++ = ':'; o = num(o, (unsigned)f.min, 2); *o++ = ':'; num(o, (unsigned)f.seg, 2);
    scopy(t_fecha, f.mes >= 1 && f.mes <= 12 ? dsem[dia_semana(f.dia, f.mes, f.anio)] : "?", 12);
    o = t_fecha + slen(t_fecha);
    *o++ = ' ';
    o = num(o, (unsigned)f.dia, 2); *o++ = '/'; o = num(o, (unsigned)f.mes, 2); *o++ = '/'; num(o, (unsigned)f.anio, 4);
    wt_text(c_reloj, t_reloj);
    wt_text(c_fecha, t_fecha);
}
static void fecha_llena(void)                       /* las cajas con lo que marca el reloj ahora */
{
    struct fh f;
    char *o;
    hora_lee(&f);
    o = num(in_hora, (unsigned)f.hora, 2); *o++ = ':'; num(o, (unsigned)f.min, 2);
    o = num(in_fecha, (unsigned)f.dia, 2); *o++ = '/'; o = num(o, (unsigned)f.mes, 2); *o++ = '/'; num(o, (unsigned)f.anio, 4);
}
static int lee_num(const char **p, int max)
{
    int v = 0, n = 0;
    while (**p == ' ') (*p)++;
    while (**p >= '0' && **p <= '9' && n < max) { v = v * 10 + (**p - '0'); (*p)++; n++; }
    return n ? v : -1;
}
static void on_poner(int id)
{
    struct fh f;
    const char *p = in_hora;
    (void)id;
    if (wt_ev && wt_ev != WT_EV_ACTIVATE) return;
    f.seg = 0;
    f.hora = lee_num(&p, 2); if (*p) p++;          /* cualquier separador: 08:30, 08.30, 08 30... */
    f.min = lee_num(&p, 2);
    p = in_fecha;
    f.dia = lee_num(&p, 2); if (*p) p++;
    f.mes = lee_num(&p, 2); if (*p) p++;
    f.anio = lee_num(&p, 4);
    if (f.anio >= 0 && f.anio < 100) f.anio += 2000;
    if (f.hora < 0 || f.hora > 23 || f.min < 0 || f.min > 59) { avisa("HORA NO VALIDA (HH:MM, 24 HORAS)"); return; }
    if (f.mes < 1 || f.mes > 12 || f.anio < 2000 || f.anio > 2099 || f.dia < 1 || f.dia > dias_mes(f.mes, f.anio))
        { avisa("FECHA NO VALIDA (DD/MM/AAAA)"); return; }
    fh_suma(&f, -desfase());                        /* lo escrito es la hora de aqui: a la placa va como este su reloj */
    if (f.anio < 2000 || f.anio > 2099) { avisa("FECHA NO VALIDA (DD/MM/AAAA)"); return; }
    rtc_pon(&f);
    reloj_ver();
    avisa("RELOJ PUESTO (QUEDA EN LA PLACA)");
}

static void on_zona(int id)
{
    (void)id;
    if (!v25() || zona_sel < 0 || zona_sel >= NZONAS) return;
    avisa(K->net_state(8, (unsigned)(int)zonm[zona_sel]) ? "NO SE PUDO GUARDAR EN EL DISCO" : "ZONA HORARIA GUARDADA");
    reloj_ver(); fecha_llena(); wt_redraw();
}
static void on_utc(int id)
{
    (void)id;
    if (!v25()) return;
    avisa(K->net_state(10, reloj_utc ? 0 : 1) ? "NO SE PUDO GUARDAR EN EL DISCO"
          : reloj_utc ? "EL RELOJ DE LA PLACA SE TOMA COMO UTC" : "EL RELOJ DE LA PLACA SE TOMA COMO HORA LOCAL");
    reloj_ver(); fecha_llena(); wt_redraw();
}

/* ---- pestanas ---- */
static void tab_pon(int t)
{
    int i, k;
    tab_now = t;
    for (i = 0; i < NTABS; i++) {
        wt_enable(tab_btn[i], i != t);              /* la pestana abierta se ve hundida (apagada) */
        for (k = tab_de[i]; k <= tab_a[i]; k++) wt_show(k, i == t);
    }
    if (t == T_RED) red_ver();
    if (t == T_NUCLEOS) cpu_ver();
    if (t == T_FECHA) { reloj_ver(); fecha_llena(); }
    avisa(t == T_PANTALLA ? (K->ver < 23 || !K->vgpu || K->vgpu() == 0 ? "SIN VIRTIO-GPU: LA PONE LA BIOS (QEMU: -vga virtio)"
                                                                         : "AL APLICAR, EL ESCRITORIO SE CIERRA Y VUELVE SOLO")
          : t == T_FECHA ? (v25() ? "ELIGE TU ZONA; EN BASIC: ZONA -6" : "LA HORA ES LA DEL RELOJ DE LA PLACA (SIN ZONA HORARIA)")
          : v24() ? "" : "ESTO NECESITA EL SISTEMA DE 64 BITS (KAPI 24)");
    wt_redraw();
}
static void on_tab(int id)
{
    int i;
    for (i = 0; i < NTABS; i++) if (tab_btn[i] == id) tab_pon(i);
}
static void tic(void)
{
    static unsigned ult;
    if (K->ms() - ult < 500) return;
    ult = K->ms();
    if (tab_now == T_FECHA) reloj_ver();
    if (tab_now == T_RED) red_ver();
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
    {   /* 98BOS2 trae su fondo (lo pone el escritorio, y al salir regresa el de antes): que la lista lo diga */
        static int antes = -1, en98;
        const char *a = nom, *b = "98BOS2";
        while (*a && *a == *b) { a++; b++; }
        if (*a == *b) {
            if (!en98 && fondo_sel != 14) antes = fondo_sel;
            fondo_sel = 14;
            en98 = 1;
        } else if (en98 || fondo_sel == 14) {
            if (fondo_sel == 14 && antes >= 0) fondo_sel = antes;
            en98 = 0;
        }
        wt_redraw();
    }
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
    avisa(fondo_sel == 10 ? "FONDO: IMAGEN (SI HAY UNA EN /FONDOS)" : "FONDO CAMBIADO (GUARDADO)");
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
static int borde_f = 1;
static void on_borde(int id)
{
    char ln[16];
    struct wctx *w = wt_ctx();
    (void)id;
    if (!w) return;
    scopy(ln, borde_f ? "!BORDE 1" : "!BORDE 0", 16);
    w->launch(ln);
    avisa(borde_f ? "EL BORDE DE LA PANTALLA LO PONE EL FONDO" : "EL BORDE DE LA PANTALLA ES EL DEL TEMA");
}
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
                if ((n == 0 || buf[n - 1] == '\n') && buf[n] == 'B' && buf[n + 1] == 'O' && buf[n + 2] == 'R' && buf[n + 5] == '=')
                    borde_f = buf[n + 6] != '0';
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
    int i, g, x = 8, y = Y0;

    wt_background(C_T_CARA);
    for (i = 0; i < NTABS; i++)
        tab_btn[i] = wt_button(8 + i * 111, 4, 107, 26, tnom[i], on_tab);
    tab_de[T_PANTALLA] = tab_btn[NTABS - 1] + 1;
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

    fondo_sel = fondo_actual();
    wt_check(x + 12, y + 222, "BORDE DEL FONDO", &borde_f, on_borde);

    /* FONDO */
    x += 178;
    wt_box(x, y, 170, 250, "FONDO");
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

    if (K->ver < 23 || !K->vgpu || K->vgpu() == 0)
        wt_enable(g, 0);
    tab_a[T_PANTALLA] = c_aplicar;

    /* TECLADO */
    x = 8;
    kb_sel = v24() ? K->net_state(3, 0) : 0;
    tab_de[T_TECLADO] = wt_box(x, y, 550, 250, "DISTRIBUCION DEL TECLADO");
    for (i = 0; i < 3; i++) {
        int r = wt_radio(x + 16, y + 28 + i * 26, kbn[i], &kb_sel, i, on_kb);
        if (!v24()) wt_enable(r, 0);
    }
    wt_label(x + 16, y + 120, "PRUEBALO AQUI (N, ACENTOS, SIMBOLOS):");
    wt_input(x + 16, y + 142, 500, prueba, (int)sizeof prueba, 0);
    tab_a[T_TECLADO] = wt_label(x + 16, y + 180, "SE GUARDA EN EL DISCO: QUEDA PARA EL PROXIMO ARRANQUE");

    /* RED */
    tab_de[T_RED] = wt_box(x, y, 550, 250, "RED");
    c_tarjeta = wt_label(x + 16, y + 30, "");
    c_ip = wt_label(x + 16, y + 54, "");
    wt_button(x + 16, y + 90, 200, 28, "PEDIR IP (DHCP)", on_pedir);
    wt_button(x + 228, y + 90, 200, 28, "PROBAR (DNS)", on_probar);
    wt_label(x + 16, y + 140, "LA RED LA LLEVA BN (TARJETA E1000).");
    tab_a[T_RED] = wt_label(x + 16, y + 162, "COSMOS, PKG Y FORO LA PIDEN SOLOS AL USARLA.");

    /* NUCLEOS */
    tab_de[T_NUCLEOS] = wt_box(x, y, 550, 250, "NUCLEOS DEL PROCESADOR");
    c_cpus = wt_label(x + 16, y + 30, "");
    c_modo = wt_label(x + 16, y + 52, "");
    wt_label(x + 16, y + 84, "PARA EL PROXIMO ARRANQUE:");
    cpu_sel = v24() ? K->net_state(5, 0) - 1 : 1;
    if (cpu_sel < 0 || cpu_sel > 2) cpu_sel = 1;
    for (i = 0; i < 3; i++) {
        int r = wt_radio(x + 16, y + 106 + i * 26, mnom[i + 1], &cpu_sel, i, on_cpu);
        if (!v24()) wt_enable(r, 0);
    }
    tab_a[T_NUCLEOS] = wt_button(x + 16, y + 192, 220, 28, "DETALLE (TERMINAL)", on_detalle);

    /* FECHA Y HORA */
    tab_de[T_FECHA] = wt_box(x, y, 550, 250, "FECHA Y HORA (RELOJ DE LA PLACA)");
    c_reloj = wt_label(x + 16, y + 30, "");
    c_fecha = wt_label(x + 16, y + 52, "");
    wt_label(x + 16, y + 92, "HORA (HH:MM):");
    wt_input(x + 136, y + 88, 80, in_hora, (int)sizeof in_hora, on_poner);
    wt_label(x + 16, y + 124, "FECHA (DD/MM/AAAA):");
    wt_input(x + 176, y + 120, 120, in_fecha, (int)sizeof in_fecha, on_poner);
    wt_button(x + 16, y + 160, 220, 28, "PONER EN EL RELOJ", on_poner);
    if (v25()) {
        int z = K->net_state(7, 0);
        reloj_utc = !K->net_state(9, 0);
        for (i = 0; i < NZONAS; i++) if (zonm[i] == z) { zona_sel = i; break; }
    }
    wt_label(x + 320, y + 30, "ZONA HORARIA:");
    g = wt_list(x + 320, y + 52, 216, 160, zonn, NZONAS, &zona_sel, on_zona);
    if (!v25()) wt_enable(g, 0);
    tab_a[T_FECHA] = wt_check(x + 16, y + 206, "EL RELOJ DE LA PLACA ESTA EN UTC", &reloj_utc, on_utc);
    if (!v25()) wt_enable(tab_a[T_FECHA], 0);

    c_estado = wt_label(8, Y0 + 258, "");
    wt_on_tick(tic);
    tab_pon(T_PANTALLA);
    (void)c_pantalla;
}

int mod_main(const struct kapi *k) { K = k; return wt_window("CONFIG", 570, 318, 0, armar); }
