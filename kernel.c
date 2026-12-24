/* kernel.c - kmain() y la capa de plataforma que usa el interprete */
#include "version.h"
#ifdef BOS_MINI
#define SYSNAME "BOS KERNEL"                 /* el kernel solo (make boskernel) */
#else
#define SYSNAME "PC BASIC"
#endif
#include "kernel.h"
#include "basic.h"
#include "store.h"
#include "fs.h"
#include "audio.h"
#include "cd.h"
#include "kapi.h"
#include "module.h"
#include "sys.h"

/* ---- plataforma para basic.c ---- */

void plat_putc(char c)                    { vga_putc(c); }
int  plat_col(void)                       { return vga_col(); }
void plat_clear(void)                     { vga_clear(); bmg_api(8, 0, 0, 0, 0); }

static int cfg_tema;                       /* sector de ajustes [15]: tema + 1 (0 = el de fabrica) */
#ifdef __x86_64__
static int cfg_zona, cfg_local;            /* [17..18]: minutos respecto a UTC; [19]: 1 = el reloj de la placa esta en hora local */
static u32 cfg_sector(void);
static int cfg_disco;                      /* [16]: 1 = DISCO AHCI (se engancha al arrancar), 2 = tambien escribe */
#endif
static int keyb_save(int l);
int plat_tema(int n, char *nombre, int max)
{
    const char *s;
    int i;
    if (n >= 0) {
        if (vga_tema(n) < 0)
            return -1;
        cfg_tema = n + 1;
        keyb_save(kbd_get_layout());
    }
    s = vga_tema_nombre(vga_tema_n());
    for (i = 0; i < max - 1 && s[i]; i++)
        nombre[i] = s[i];
    if (max > 0)
        nombre[i] = 0;
    return vga_temas();
}
int  plat_eegs(void)                      { return vga_eegs(); }
const char *plat_eegs_msg(int i)          { return vga_eegs_msg(i); }
int  plat_bmg(int op, int a, int b, int c, const char *s) { return bmg_api(op, a, b, c, s); }
int  plat_keydown(int code)               { return kbd_held(code); }

/* CP: lee el archivo entero a bancos de RAM y lo escribe en el destino (BFS) */
int plat_copy(const char *from, const char *to)
{
    unsigned int total = 0, nb;
    char probe[4];
    int r = fs_read(from, probe, 0, &total);
    u64 buf;
    if (r < 0)
        return r;
    nb = (unsigned int)(((u64)total + 0x1FFFFFFull) / 0x2000000ull);
    if (!nb) nb = 1;
    buf = ram_api(RAM_ALLOC, 0, nb, "COPIA");
    if (!buf)
        return FS_ENOSPC;
    r = fs_read(from, (char *)(unsigned long)buf, (int)(total > 0x7FFFFFFFu ? 0x7FFFFFFFu : total), &total);
    if (r >= 0)
        r = fs_write(to, (const void *)(unsigned long)buf, (unsigned int)r);
#ifdef __x86_64__
    if (r == 0)
        fs_attr(FSOP_ATTR_COPY, from, to, 0, 0);        /* y sus atributos, si los dos discos son BOSFS */
#endif
    ram_api(RAM_FREE, buf, 0, 0);
    return r < 0 ? r : 0;
}
void plat_color(int fg, int bg)           { vga_setcolor(fg, bg); }
int  plat_readline(char *buf, int max)    { return kbd_readline(buf, max); }
int  plat_break(void)                     { return kbd_esc(); }
int  plat_inkey(void)                     { return kbd_inkey(); }
int  plat_mouse(int what)                 { return vga_mouse_get(what); }
int  plat_drive_line(int i, char *out)    { return blk_line(i, out); }
const char *plat_audio_info(void)         { return audio_info(); }
int  plat_pci_line(int i, char *out)      { return pci_line(i, out); }
int  plat_ram_line(int i, char *out)      { return ram_line(i, out); }
int  plat_task_line(int i, char *out)     { return task_line(i, out); }
static unsigned int api_ms(void);
int  plat_perfil_on(void)                 { return perf_start(); }
int  plat_cache(int op, char *out)        { return blk_cache(op, out); }
#ifdef __x86_64__
/* DISCO: 0 = como esta, 1 = AHCI (solo leer), 2 = BIOS, 3 = AHCI y que tambien escriba. Una linea en out (hasta 240) */
static char *ln_txt(char *o, const char *t) { while (*t) *o++ = *t++; *o = 0; return o; }
static char *ln_num(char *o, u64 v) { char t[24]; int k = 0; do { t[k++] = (char)('0' + v % 10); v /= 10; } while (v); while (k) *o++ = t[--k]; *o = 0; return o; }
void plat_disco(int op, char *out)
{
    u64 v[4];
    int n;
    char *o = out;
    if (op == 2) {
        ahci_apagar();
        if (cfg_disco) { cfg_disco = 0; keyb_save(kbd_get_layout()); }
        ln_txt(out, "DISCO: POR LA BIOS (GUARDADO)");
        return;
    }
    if (op == 1 || op == 3) {
        int c = 1;
        ahci_apagar();
        if (ahci_activar(blk_cache_zona()) > 0) {
            if (op == 3) {
                if (ahci_escrituras(1, cfg_sector()) > 0) c = 2;
                else o = ln_txt(o, "LA PRUEBA DE ESCRITURA NO PASO: SE SIGUE ESCRIBIENDO POR LA BIOS\n");
            }
            if (cfg_disco != c) { cfg_disco = c; keyb_save(kbd_get_layout()); }
        }
    }
    n = ahci_estado(v);
    if (n > 0) {
        o = ln_txt(o, "DISCO: AHCI (DMA) EN "); o = ln_num(o, (u64)n); o = ln_txt(o, n == 1 ? " DISCO, " : " DISCOS, ");
        o = ln_num(o, v[0]); o = ln_txt(o, " LECTURAS, "); o = ln_num(o, v[1]); o = ln_txt(o, " ESCRITURAS, "); o = ln_num(o, v[2]); o = ln_txt(o, " FALLOS");
        o = ln_txt(o, v[3] ? "\n  LEE Y ESCRIBE POR AHCI" : "\n  LEE POR AHCI Y ESCRIBE POR LA BIOS (DISCO AHCI ESCRIBE LO CAMBIA)");
    } else {
        o = ln_txt(o, n < 0 ? "DISCO: POR LA BIOS" : "DISCO: POR LA BIOS (AHCI NO ENGANCHO NINGUNO)");
    }
    if (ahci_diag[0] && n <= 0) { o = ln_txt(o, "\n  "); ln_txt(o, ahci_diag); }
}
#endif
unsigned int plat_ms(void)                { return api_ms(); }

#ifdef __x86_64__
/* MEDIR: pruebas fijas para comparar antes y despues de optimizar. Usan un banco de RAM prestado. */
static char *med_num(char *o, u64 v)
{
    char t[24];
    int k = 0;
    do { t[k++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (k) *o++ = t[--k];
    return o;
}
static char *med_txt(char *o, const char *s) { while (*s) *o++ = *s++; return o; }
int plat_medir(int prueba, const char *arg, char *out)
{
    u64 bank = ram_alloc_alto(1, "MEDIR");
    char *o = out;
    u8 *b;
    if (!bank) { med_txt(out, "MEDIR: NO HAY UN BANCO DE RAM LIBRE")[0] = 0; return -1; }
    b = (u8 *)(unsigned long)bank;
    if (prueba == 0) {                          /* disco: el mismo archivo dos veces (la segunda ve la cache) */
        static const char *const def[] = { "HD0.1:DOOM1.WAD", "HD1.1:DOOM1.WAD", "HD0:DOOM1.WAD", "USB0.1:DOOM1.WAD",
                                           "HD0.1:BZIMAGE", "HD0:BZIMAGE", 0 };
        unsigned tot = 0, t0, t1, t2;
        int r = -1, i;
        const char *usado = arg;
        char tmp[128];
        if (arg && *arg) r = fs_read(arg, (char *)b, 0xF00000, &tot);
        else for (i = 0; def[i] && r < 0; i++) { usado = def[i]; r = fs_read(def[i], (char *)b, 0xF00000, &tot); }
        if (r <= 0) { o = med_txt(o, "DISCO: NO PUDE LEER "); o = med_txt(o, arg && *arg ? arg : "(NINGUN ARCHIVO DE PRUEBA)"); }
        else {
            blk_cache(1, tmp);                  /* la primera, en frio de verdad: sin nada en la cache */
            t0 = api_ms(); fs_read(usado, (char *)b, 0xF00000, &tot); t1 = api_ms();
            fs_read(usado, (char *)b + 0x1000000, 0xF00000, &tot); t2 = api_ms();
            for (i = 0; i < r && b[i] == b[0x1000000 + i]; i++) { }
            o = med_txt(o, "DISCO: "); o = med_txt(o, usado); o = med_txt(o, " ");
            o = med_num(o, (u64)r / 1024); o = med_txt(o, " KB  ");
            o = med_num(o, (u64)(t1 - t0)); o = med_txt(o, " MS = ");
            o = med_num(o, (u64)r * 1000 / 1024 / ((t1 - t0) ? (t1 - t0) : 1)); o = med_txt(o, " KB/S  OTRA VEZ: ");
            o = med_num(o, (u64)(t2 - t1)); o = med_txt(o, " MS = ");
            o = med_num(o, (u64)r * 1000 / 1024 / ((t2 - t1) ? (t2 - t1) : 1)); o = med_txt(o, " KB/S");
            o = med_txt(o, i == r ? "  (IGUALES)" : "  (DISTINTOS! LA CACHE FALLA)");
            {   u32 suma = 0; int q;                /* para comparar con el archivo de verdad: SUMA = sum(byte*(i%251+1)) */
                for (q = 0; q < r; q++) suma += (u32)b[q] * (u32)(q % 251 + 1);
                o = med_txt(o, " SUMA "); o = med_num(o, suma); }
        }
    } else {                                    /* memoria: 16 MB de un lado al otro, 8 veces */
        unsigned t0, t1;
        int i;
        t0 = api_ms();
        for (i = 0; i < 8; i++) memcpy(b + (i & 1 ? 0 : 0x1000000), b + (i & 1 ? 0x1000000 : 0), 0x1000000);
        t1 = api_ms();
        o = med_txt(o, "MEMORIA: 128 MB COPIADOS EN "); o = med_num(o, (u64)(t1 - t0)); o = med_txt(o, " MS = ");
        o = med_num(o, (u64)128 * 1000 / ((t1 - t0) ? (t1 - t0) : 1)); o = med_txt(o, " MB/S");
    }
    *o = 0;
    ram_api(RAM_FREE, bank, 0, 0);
    return 0;
}
#else
int plat_medir(int prueba, const char *arg, char *out)      /* 32 bits: no cabe */
{
    const char *m = prueba ? "" : "MEDIR: DISCO Y MEMORIA SOLO EN 64 BITS";
    int k;
    (void)arg;
    for (k = 0; m[k]; k++) out[k] = m[k];
    out[k] = 0;
    return 0;
}
#endif
int  plat_perfil_line(int i, int t, char *o) { return perf_line(i, t, o); }
int  plat_gfx_w(void)                     { return vga_gfx_w(); }
int  plat_gfx_h(void)                     { return vga_gfx_h(); }
void plat_plot(int x, int y, int c)       { vga_plot(x, y, c); }
void plat_hline(int x1, int x2, int y, int c) { vga_hline(x1, x2, y, c); }

/* ---- sonido y tiempo: altavoz del PC (PIT canal 2) y PIT canal 0 como reloj ---- */

#define PIT_HZ 1193182u

static void sleep_ms(int ms, int use_esc)
{
    if (irq_active()) {                       /* con reloj: la CPU duerme entre milisegundos */
        u64 end = irq_ticks + (u64)(unsigned)ms;
        while ((long long)(irq_ticks - end) < 0) {
            vga_splash_tick();                /* la bandera sigue ondeando mientras algo espera */
            audio_service();
            if (use_esc && kbd_esc()) {
                kbd_esc_again();
                break;
            }
            task_yield();
            cpu_idle();
        }
        return;
    }
    u64 need = (u64)(unsigned int)ms * PIT_HZ / 1000, got = 0;
    u32 prev, cur;

    outb(0x43, 0x34);                         /* canal 0, modo 2, cuenta 65536 */
    outb(0x40, 0);
    outb(0x40, 0);
    outb(0x43, 0x00);
    prev = inb(0x40);
    prev |= (u32)inb(0x40) << 8;
    while (got < need) {
        outb(0x43, 0x00);                     /* latch */
        cur = inb(0x40);
        cur |= (u32)inb(0x40) << 8;
        got += (prev - cur) & 0xFFFF;
        prev = cur;
        audio_service();
        if (use_esc && kbd_esc()) {
            kbd_esc_again();                  /* que BASIC tambien vea el ESC y detenga el programa */
            break;
        }
    }
}

void plat_sleep(int ms) { sleep_ms(ms, 1); }
void delay_ms(int ms)   { sleep_ms(ms, 0); }

void plat_sndwait(void)
{
    while (audio_busy()) {
        if (kbd_esc()) {
            audio_stop();
            break;
        }
        delay_ms(5);
        audio_service();
    }
}

int plat_sound(int kind, int hz, int arg, int ms)
{
    return audio_sound(kind, hz, arg, ms);
}

void plat_beep(int ms, int hz)
{
    if (hz > 0 && audio_open()) {               /* tarjeta de sonido (HDA o AC'97) */
        audio_sound(SND_SINE, hz, 0, ms);
        plat_sndwait();
        return;
    }
    if (hz > 0) {
        u32 div = PIT_HZ / (u32)hz;
        if (div < 1) div = 1;
        if (div > 0xFFFF) div = 0xFFFF;
        outb(0x43, 0xB6);                     /* canal 2, onda cuadrada */
        outb(0x42, (u8)div);
        outb(0x42, (u8)(div >> 8));
        outb(0x61, inb(0x61) | 3);
    }
    plat_sleep(ms);
    outb(0x61, inb(0x61) & ~3);
}

int  plat_cd_toc(int i, char *out)        { return cd_toc(i, out); }
int  plat_cd_play(int track)              { return cd_play(track); }
void plat_cd_stop(void)                   { cd_stop(); }
int  plat_cd_eject(void)                  { return cd_eject(); }
int  plat_cd_status(int *t, int *s)       { return cd_status(t, s); }
void plat_locate(int col, int row)        { vga_locate(col, row); }

/* ---- modulos de /SYS ---- */

void (*g_gui_tick)(void);                 /* la llama kbd_poll() ~60 veces por segundo (ver kbd.c) */
static const struct wapp *pub_app;
static int basic_running;

static unsigned int tsc_ms(void);
/* milisegundos desde el arranque. Con interrupciones (64 bits) sale del reloj PIT (irq_ticks): el TSC no sirve de
 * reloj cuando la CPU hace hlt en algunas maquinas (AMD K10 / Turion II con KVM: el TSC se frena al dormir). */
static unsigned int api_ms(void)
{
    if (irq_active())
        return (unsigned int)irq_ticks;
    return tsc_ms();
}

static unsigned int tsc_ms(void)
{
    static u64 t0;
    u64 hz = g_tsc_hz ? g_tsc_hz : 2000000000ull, t = rdtsc();
    if (!t0)
        t0 = t;
    return (unsigned int)((t - t0) / (hz / 1000));
}
unsigned plat_ms_now(void)                { return api_ms(); }

static int api_poll(void)                 { return kbd_inkey(); }
static void api_mouse(int *x, int *y, int *b)
{
    kbd_poll();
    *x = vga_mouse_get(0);
    *y = vga_mouse_get(1);
    *b = vga_mouse_get(2);
}
static void api_sleep(int ms)             { delay_ms(ms); }
static void api_sound(int k, int hz, int arg, int ms) { audio_sound(k, hz, arg, ms); }
static int  api_dir(const char *spec, kapi_dircb cb)  { return fs_dir(spec, cb); }
static int api_fsop_raw(int op, const char *spec, const void *data, unsigned long long size, const char *spec2)
{
    switch (op) {
    case FSOP_WRITE:  return size > 0xFFFFFFFFull ? FS_E2BIG : fs_write(spec, data, (unsigned int)size);
    case FSOP_MKDIR:  return fs_mkdir(spec);
    case FSOP_REMOVE: return fs_remove(spec);
    case FSOP_RENAME: return spec2 ? fs_rename(spec, spec2) : FS_ENOENT;
    case FSOP_SPACE: {
        unsigned long long *o = (unsigned long long *)data;
        return fs_space(spec, o, o + 1);
    }
    case FSOP_FORMAT: return fs_format(spec, data ? (const char *)data : "BASIC-OS", spec2 && !memcmp(spec2, "BOSFS", 6));
#ifdef __x86_64__
    case FSOP_ATTR_GET: case FSOP_ATTR_SET: case FSOP_ATTR_LIST: case FSOP_ATTR_COPY: case FSOP_FIND:
        return fs_attr(op, spec, spec2, (char *)data, size > 0x7FFFFFFF ? 0x7FFFFFFF : (int)size);
#endif
    case FSOP_KIND: {
        int r = fs_space(spec, 0, 0), i;
        const char *k = fs_kind();
        if (r && r != FS_EROFS) return r;
        for (i = 0; k[i] && i < 7; i++) ((char *)data)[i] = k[i];
        ((char *)data)[i] = 0;
        return 0;
    }
    }
    return FS_ENOENT;
}
static int api_fsop(int op, const char *spec, const void *data, unsigned long long size, const char *spec2)
{
    int r;
    g_io_prog++;                              /* un programa espera: los bucles de disco pueden atender el escritorio */
    r = api_fsop_raw(op, spec, data, size, spec2);
    g_io_prog--;
    return r;
}
static int  api_read(const char *spec, char *buf, int max, unsigned int *total)
{
    return fs_read(spec, buf, max, total);
}
extern char net_args[];
/* BASHTERM: Linux arranca con el mismo teclado que se eligio en BASIC (K->args = "kmap=es") */
static void bash_kmap(const char *name)
{
    static const char *const km[KB_COUNT] = { "kmap=es", "kmap=la", "kmap=us" };
    const char *k = km[kbd_get_layout()];
    int i = 0;
    if (name[0] != 'B' || name[1] != 'A' || name[2] != 'S' || name[3] != 'H') return;
    while ((net_args[i] = k[i])) i++;
}
static int  api_exec(const char *name)    { bash_kmap(name); return mod_exec(name, 0); }
static int  api_load_basic(const char *t, int n) { basic_load_text(t, n); return 0; }
static unsigned int api_seed(void)        { return plat_seed(); }
static int  api_saved(const char *name, char *buf, int max) { return store_load(name, buf, max); }
static int  api_scr_w(void)               { return vga_gui_active() ? vga_main_w() : 0; }
static int  api_scr_h(void)               { return vga_gui_active() ? vga_main_h() : 0; }
/* numeracion de kapi.h: 0 FB0, 1 FB1, 2 FB2, 3 FB3, 4 plano del escritorio (internas 0, 1, 3, 4, 2) */
static u8  *api_layer(int n)
{
    static const int map[5] = { 0, 1, 3, 4, 2 };
    return (n >= 0 && n < 5) ? fb_layer(map[n]) : NULL;
}
static void api_cursor(int on)            { fb_cursor_show(on); }

/* Ejecuta una linea de BASIC como si se hubiera escrito en la consola actual */
static void api_basic_run(const char *line)
{
    char buf[128];
    int i;
    for (i = 0; line[i] && i < 127; i++)
        buf[i] = line[i];
    buf[i] = 0;
    basic_running++;
    if (basic_exec_line(buf)) {
        if (vga_col())
            vga_putc('\n');
        basic_prompt();
    }
    basic_running--;
}
static int  api_basic_busy(void)          { return basic_running; }
static void api_set_tick(void (*fn)(void)) { g_gui_tick = fn; }
static void api_wm_publish(const struct wapp *a) { pub_app = a; }
static const struct wapp *api_wm_take(void)      { const struct wapp *a = pub_app; pub_app = 0; return a; }

/* wm_keys: un buzon de un solo hueco entre el programa de ventana y el escritorio.
 *   el programa:   wm_keys(1) / wm_keys(0)   "quiero (o ya no quiero) scancodes"
 *   el escritorio: wm_keys(-1)               lo lee y lo vacia; -1 = ese programa no dijo nada
 * Se vacia en cada lectura para que el escritorio sepa a QUE ventana atribuirlo: lo consulta justo
 * despues de llamar al callback de una, y si hay algo es de ella. */
/* v17: ver kapi.h. El orden importa: primero callar el sonido (que el reloj no vuelva a llenar el anillo),
 * luego el DMA y al final las interrupciones (irq_shutdown hace cli y deja el PIC/PIT como la BIOS). */
static int api_handoff_prep(void)
{
    int n;
    audio_stop();                           /* sin tarjeta no hace nada; el DMA de la tarjeta lo corta pci_stop_dma */
    n = pci_stop_dma();
    irq_shutdown();
    return n;
}

static int wm_keys_box = -1;
static int api_wm_keys(int on)
{
    int v = wm_keys_box;
    if (on < 0) { wm_keys_box = -1; return v; }
    wm_keys_box = on ? 1 : 0;
    return wm_keys_box;
}

extern char net_args[];                   /* basic.c: argumento de NET */

static void api_con_size(int *c, int *r)          /* kapi 12 */
{
    if (c) *c = vga_cols();
    if (r) *r = vga_rows();
}

/* kapi 22: el argumento con el que se abre una aplicacion (un archivo, normalmente) */
static char arg_buf[128], arg_out[128];
static int arg_hay;
static const char *api_app_arg(const char *set)
{
    int i;
    if (set) {
        for (i = 0; set[i] && i < 127; i++) arg_buf[i] = set[i];
        arg_buf[i] = 0;
        arg_hay = i > 0;
        return arg_buf;
    }
    if (!arg_hay) return 0;
    for (i = 0; arg_buf[i]; i++) arg_out[i] = arg_buf[i];
    arg_out[i] = 0;
    arg_hay = 0;
    return arg_out;
}

/* kapi 23: CONFIG pide otra resolucion; el escritorio se cierra y DESKTOP (basic.c) la aplica y lo vuelve a abrir */
static char mon_pend[24];
static int api_monitor(const char *arg)
{
    int i;
    if (!arg) return mon_pend[0] != 0;
    for (i = 0; arg[i] && i < 23; i++) mon_pend[i] = arg[i];
    mon_pend[i] = 0;
    return 0;
}
int plat_desk_monitor(char *out)                        /* lo pendiente (y lo borra); 0 si no hay */
{
    int i;
    if (!mon_pend[0]) return 0;
    for (i = 0; mon_pend[i]; i++) out[i] = mon_pend[i];
    out[i] = 0;
    mon_pend[0] = 0;
    return 1;
}
static int api_vgpu(void) { return vgpu_active() ? 2 : vgpu_present() ? 1 : 0; }

extern const struct wtk_api wtk_core;    /* wtkcore.c */
const struct kapi kernel_api = {
#ifdef __x86_64__
    26,                                         /* 0007: net_state con los ajustes de CONFIG; 0008: y la zona horaria (solo 64 bits) */
#else
    KAPI_VER,
#endif
    api_scr_w, api_scr_h, api_poll, api_mouse, api_ms, api_sleep, api_sound, blk_line,
    api_dir, api_read, api_exec, api_load_basic, kbd_esc, api_seed,
    api_layer, fb_dirty, fb_flush, fb_pool, api_cursor,
    vga_con_attach, vga_con_detach, vga_con_resize, vga_con_putc, vga_con_select, vga_con_cursor,
    api_basic_run, api_basic_busy, api_set_tick, api_wm_publish, api_wm_take,
    vga_vid, audio_pcm_play, audio_pcm_stop, audio_pcm_ms, vga_puts,
    (void *(*)(unsigned long long, unsigned))map_mmio, net_args,
    kbd_rawin,
    audio_stream_ctl,
    (int (*)(const char *, int, unsigned long long, unsigned, void *))blk_api,
    api_saved,
    basic_do, basic_eval, vga_col,
    fb_overlay, ram_api, task_api, api_fsop,
    fd_open, fd_read, fd_write, fd_seek, fd_close, api_con_size, kbd_esc_again,
    bin_api, fb_cursor_shape, api_wm_keys, api_handoff_prep, &wtk_core, vga_gui_active,
    vga_pal_set, net_state, cpu_api, api_app_arg,
    plat_tema, api_monitor, api_vgpu
};

static int is_gui(const char *n)
{
    const char *g = "GUI.SYS";
    while (*g && ((*n >= 'a' && *n <= 'z') ? *n - 32 : *n) == *g) { n++; g++; }
    return !*g && !*n;
}

int plat_exec(const char *name)
{
    int r;
    bash_kmap(name);
    if (!is_gui(name))                          /* modulos de pantalla completa (YAAI...): sin escritorio */
    {
        int rr;
        if (!vga_gui_active())
            pub_app = 0;                        /* solo cuenta la ventana que publique ESTE modulo */
        rr = mod_exec(name, 0);
        if (rr != MOD_WINAPP)
            return rr;
        /* el modulo dejo una ventana publicada (p.ej. PKG con un programa de la tienda que abre ventana) */
        if (!pub_app)
            return MODERR_BADHDR;
        if (vga_gui_active())
            return 0;                           /* ya estamos en el escritorio: la terminal que lo corrio la recoge */
        if (!vga_is_gfx() || vga_gui(1) < 0) {
            pub_app = 0;
            return MODERR_BADHDR;
        }
        rr = mod_exec("GUI.SYS", 0);            /* el escritorio la recoge al arrancar (wm_take) */
        g_gui_tick = 0;
        vga_con_select(0);
        vga_gui(0);
        pub_app = 0;
        return rr == MOD_WINAPP ? 0 : rr;
    }
    if (!vga_is_gfx())
        return MODERR_BADHDR;                   /* el escritorio necesita el modo grafico */
    if (vga_gui_active())
        return MODERR_BUSY;                     /* ya estamos dentro del escritorio */
    if (vga_gui(1) < 0)
        return MODERR_NOMEM;
    pub_app = 0;    /* DESKTOP a secas: una ventana publicada que nadie recogio (de un modulo que ya salio) apuntaria a
                     * memoria que ya es de otro, y el escritorio la arrancaba (ERROR GRAVE con RIP basura) */
    r = mod_exec(name, 0);
    g_gui_tick = 0;
    vga_con_select(0);
    vga_gui(0);                                 /* volver a la consola con su texto intacto */
    if (r == MOD_WINAPP)
        r = MODERR_BADHDR;                      /* una app de ventana necesita el escritorio abierto */
    return r;
}

/* RUNBIN "HD0.1:/X.BIN": corre un programa de la tienda (modulo PCBM enlazado a 0x9000000) desde el disco, sin PKG ni red.
 * Los argumentos (RUNBIN "X.BIN","a b c") llegan en K->args, y con la libc en argv. Usa el banco TIENDA, que es el
 * mismo del escritorio: por eso solo desde la consola. */
#define RB_BASE 0x9000000u
#define RB_MAX  0x2000000u
/* ---- cambio de consola virtual (F1 / F2) ----------------------------------------------------------
 * Lo llama el sondeo del teclado, o sea desde cualquier sitio donde el sistema este esperando una tecla:
 * el prompt del BASIC, un INPUT, una espera. F2 le devuelve el turno al BASIC de anillo 3 que quedo en
 * pausa y F1 se lo quita; ninguno de los dos muere, cada uno sigue donde estaba y con su pantalla.
 *
 * Lo que NO se puede es cambiar en mitad de un bucle de BASIC que no mire el teclado (un FOR...NEXT
 * calculando): el cambio ocurre en la siguiente pausa. Y mientras uno esta delante, el otro esta PARADO,
 * no repartiendo tiempo: para eso haria falta interrumpir tambien al BASIC de anillo 0.
 */
static void vc_service(void)
{
    int r = kbd_vc_req();
    if (r == 1) {                               /* F2: al BASIC de anillo 3 */
        if (user_suspended())
            user_resume();
    } else if (r == 0)                          /* F1: al BASIC de anillo 0 */
        user_leave();
}

/* RING 3: abre el BASIC de anillo 3 en su consola, o retoma el que quedo en pausa */
int plat_ring3(void)
{
    if (user_suspended())
        return user_resume();
    return plat_run3("HD0.1:/BIN/BASIC3.ELF", "");
}

int plat_ring_state(void) { return user_suspended(); }   /* 0 = no hay sesion, 1 = la hay en pausa */

void plat_run3_inline(void) { user_inline(1); }

int plat_capa(int op, int r, int c, int g)
{
    switch (op) {
    case 0: return vga_capa(0);
    case 1: return vga_capa(1);
    case 2: return vga_capa_put(r, c, (unsigned)g, vga_get_fg(), vga_get_bg());
    case 3: vga_capa_limpia(); return 0;
    }
    return -1;
}

int plat_run3(const char *spec, const char *args)
{
    int r = user_run(spec, args);
    return r == -2 || r == -5 ? -2 : r == -3 ? -5 : r;      /* a los codigos de exec_fail() de BASIC */
}

char g_tienda[16];                          /* ver kernel.h */
int plat_runbin(const char *spec)
{
    const struct { u32 magic, end, entry, base; } *h = (const void *)(unsigned long)RB_BASE;
    unsigned total = 0;
    int n, r;
    int (*entry)(const struct kapi *);
    {   /* .BIN reubicable: a sus propios bancos, con el nombre del archivo. Tambien desde la terminal del escritorio:
         * no toca la zona fija ni la pantalla, escribe en la terminal como PKG */
        unsigned long long o[3];
        char own[12];
        int i, k = 0;
        for (i = 0; spec[i]; i++) if (spec[i] == '/' || spec[i] == ':') k = i + 1;
        for (i = 0; spec[k + i] && spec[k + i] != '.' && i < 11; i++) own[i] = spec[k + i];
        own[i] = 0;
        r = (int)bin_api(0, spec, 0, 0, own, o);
        if (r < 0)
            return r;
        if (r == 1 && vga_gui_active())         /* de los de antes (0x9000000, pantalla propia): solo en la consola */
            return MODERR_BUSY;
        if (r == 0) {
            entry = (int (*)(const struct kapi *))(unsigned long)o[2];
            {   int d = bkl_drop();             /* SMP: el programa corre sin el candado del kernel */
                r = entry(&kernel_api);
                bkl_restore(d); }
            bin_api(1, 0, 0, 0, 0, o);          /* sus tareas y sus bancos se van con el */
            return r == MOD_WINAPP ? MODERR_BADHDR : 0;
        }
    }
    {   int i, k = 0;                           /* su nombre: el del candado y el de la pantalla de error (irq.c) */
        for (i = 0; spec[i]; i++) if (spec[i] == '/' || spec[i] == ':') k = i + 1;
        for (i = 0; spec[k + i] && i < 15; i++) g_tienda[i] = spec[k + i];
        g_tienda[i] = 0; }
    if (!ram_api(RAM_TIENDA, 0, TND_TAKE, g_tienda))   /* de los de antes: la zona fija es de uno solo a la vez */
        return MODERR_TIENDA;
    n = fs_read(spec, (char *)(unsigned long)RB_BASE, (int)RB_MAX, &total);
    if (n < 0 || total > RB_MAX || n < 16 || h->magic != 0x4D424350u || h->base != RB_BASE || h->end < RB_BASE + (unsigned)n ||
        h->end > RB_BASE + RB_MAX || h->entry < RB_BASE || h->entry >= RB_BASE + (unsigned)n) {
        ram_api(RAM_TIENDA, 0, TND_FREE, g_tienda);
        return n < 0 ? MODERR_NOFILE : total > RB_MAX ? MODERR_TOOBIG : MODERR_BADHDR;
    }
    memset((char *)(unsigned long)(RB_BASE + (unsigned)n), 0, h->end - (RB_BASE + (unsigned)n));
    entry = (int (*)(const struct kapi *))(unsigned long)h->entry;
    r = entry(&kernel_api);
    task_api(TASK_KILLRANGE, (void (*)(void *))(unsigned long)RB_BASE, (void *)0xB000000ul, 0);
    ram_api(RAM_TIENDA, 0, TND_FREE, g_tienda);
    return r == MOD_WINAPP ? MODERR_BADHDR : 0;
}

/* Direcciones "magicas" del C64: borde, fondo y color de texto */
#define C64_BORDER 53280
#define C64_BG     53281
#define C64_FG     646

/* La memoria mapeada con identidad llega a 1 GB */
#define MEM_LIMIT 0x40000000u

int plat_peek(unsigned int addr)
{
    if (addr == C64_BORDER) return vga_get_border();
    if (addr == C64_BG)     return vga_get_bg();
    if (addr == C64_FG)     return vga_get_fg();
    if (!ram_ok(addr))      return 0;
    return *(volatile u8 *)(unsigned long)addr;
}

void plat_poke(unsigned int addr, int v)
{
    if (addr == C64_BORDER) { vga_set_border(v & 15); return; }
    if (addr == C64_BG)     { vga_set_bg(v); return; }
    if (addr == C64_FG)     { vga_set_fg(v); return; }
    if (!ram_ok(addr))      return;
    *(volatile u8 *)(unsigned long)addr = (u8)v;
}

unsigned int plat_seed(void)
{
    u32 lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return lo;
}

static struct {
    u16 limit;
    u64 base;
} __attribute__((packed)) null_idt = { 0, 0 };

void plat_reboot(void)
{
    int i;
    for (i = 0; i < 0x10000 && (inb(0x64) & 2); i++)
        ;
    outb(0x64, 0xFE);                         /* pulso de reset del 8042 */
    __asm__ volatile("lidt %0; int3" : : "m"(null_idt));   /* triple fault */
    for (;;)
        __asm__ volatile("hlt");
}

/* ---- distribucion del teclado: menu con flechas al arrancar y comando KEYB ----
 * Se guarda en el LBA 514 de la imagen de arranque (hueco libre entre el directorio de SAVE, 512-513,
 * y sus datos, 520+). Si el disco no se puede escribir (CD), solo dura hasta apagar. */
#ifdef __x86_64__
#define KEYB_LBA 778                            /* 64 bits: el kernel ocupa hasta el 764; SAVE 776-777, este, datos 784+ */
#else
#define KEYB_LBA 514
#endif
static const char keyb_magic[8] = "PCBKEY1";

/* el sector de ajustes guarda: [8] teclado, [9] tamano de letra (0 = automatico, 1..4),
 * [10..11] y [12..13] resolucion de MONITOR (ancho, alto; 0 = la de la BIOS; 1 x 1 = AUTO, lo que pida QEMU) */
static int cfg_font, cfg_mw, cfg_mh, cfg_cpu;

static int keyb_load(void)
{
    u8 sec[512];
    int i;
    if (plat_disk_read(KEYB_LBA, sec))
        return -1;
    for (i = 0; i < 8; i++)
        if (sec[i] != (u8)keyb_magic[i])
            return -1;
    cfg_font = sec[9] <= 4 ? sec[9] : 0;
    cfg_mw = sec[10] | sec[11] << 8;
    cfg_mh = sec[12] | sec[13] << 8;
    cfg_cpu = sec[14] <= SMP_TODO ? sec[14] : 0;  /* NUCLEOS (0 = no se eligio: ayudantes) */
    cfg_tema = sec[15];
#ifdef __x86_64__
    cfg_disco = sec[16] <= 2 ? sec[16] : 0;
    cfg_zona = (short)(sec[17] | sec[18] << 8);
    if (cfg_zona < -720 || cfg_zona > 840) cfg_zona = 0;
    cfg_local = sec[19] == 1;
#endif
    return sec[8] < KB_COUNT ? sec[8] : -1;
}

#ifdef __x86_64__
static u32 cfg_sector(void) { return KEYB_LBA; }
#endif
static int keyb_save(int l)
{
    u8 sec[512];
    int i;
    for (i = 0; i < 512; i++)
        sec[i] = 0;
    for (i = 0; i < 8; i++)
        sec[i] = (u8)keyb_magic[i];
    sec[8] = (u8)l;
    sec[9] = (u8)cfg_font;
    sec[10] = (u8)cfg_mw; sec[11] = (u8)(cfg_mw >> 8);
    sec[12] = (u8)cfg_mh; sec[13] = (u8)(cfg_mh >> 8);
    sec[14] = (u8)cfg_cpu;
    sec[15] = (u8)cfg_tema;
#ifdef __x86_64__
    sec[16] = (u8)cfg_disco;
    sec[17] = (u8)cfg_zona; sec[18] = (u8)(cfg_zona >> 8);
    sec[19] = (u8)cfg_local;
#endif
    return plat_disk_write(KEYB_LBA, sec);
}

static void keyb_line(int l, int sel)
{
    const char *n = kbd_layout_name(l, 1);
    int k = 0;
    vga_puts(l == sel ? "  > " : "    ");
    if (l == sel)
        vga_putc((char)18);                   /* video inverso */
    vga_putc(' ');
    vga_puts(kbd_layout_name(l, 0));
    vga_puts("  ");
    vga_puts(n);
    while (n[k]) k++;
    for (; k < 24; k++)
        vga_putc(' ');
    if (l == sel)
        vga_putc((char)146);
    vga_puts("   ");
}

static void keyb_count(int secs)
{
    vga_putc('\r');
    if (secs > 0) {
        vga_puts("  ARRANCA SOLO EN ");
        vga_putc((char)('0' + secs / 10 % 10));
        vga_putc((char)('0' + secs % 10));
        vga_puts(" S (CUALQUIER FLECHA LO DETIENE)   ");
    } else
        vga_puts("  ENTER = USAR ESTE   ESC = DEJAR EL QUE ESTABA              ");
}

/* timeout en segundos (0 = esperar). Devuelve la distribucion elegida o -1 si ESC. */
static int keyb_menu(int sel, int timeout)
{
    int l, ticks = timeout * 50, r = -1;
    vga_puts("\nTECLADO / KEYBOARD   (FLECHAS ARRIBA/ABAJO + ENTER)\n\n");
    for (l = 0; l < KB_COUNT; l++) {
        keyb_line(l, sel);
        vga_putc('\n');
    }
    vga_putc('\n');
    keyb_count(timeout);
    kbd_esc();
    for (;;) {
        int c = kbd_inkey();
        if (kbd_esc()) { r = -1; break; }
        if (c == '\n' || c == '\r') { r = sel; break; }
        if (c == 145 || c == 17 || c == 157 || c == 29) {     /* flechas */
            if (c == 145 || c == 157) sel = (sel + KB_COUNT - 1) % KB_COUNT;
            else sel = (sel + 1) % KB_COUNT;
            ticks = 0;
            vga_putc('\r');
            for (l = 0; l < KB_COUNT + 1; l++)
                vga_putc((char)145);
            for (l = 0; l < KB_COUNT; l++) {
                vga_putc('\r');
                keyb_line(l, sel);
                vga_putc((char)17);
            }
            vga_putc((char)17);
            keyb_count(0);
            continue;
        }
        if (c)
            continue;
        if (timeout && ticks > 0) {
            delay_ms(20);
            if (--ticks == 0) { r = sel; break; }
            if (ticks % 50 == 0)
                keyb_count(ticks / 50);
        } else
            delay_ms(10);
    }
    vga_putc('\n');
    return r;
}

static void keyb_apply(int l, int save)
{
    kbd_set_layout(l);
    vga_puts("TECLADO: ");
    vga_puts(kbd_layout_name(l, 1));
    if (save && keyb_save(l))
        vga_puts("  (NO SE PUDO GUARDAR EN EL DISCO)");
    vga_putc('\n');
}

/* al arrancar: el guardado preseleccionado, 8 segundos para cambiarlo */
static int monitor_apply(int w, int h);

static void keyb_boot(void)
{
    int saved = keyb_load(), r, moved = 0;
    if (saved >= 0)
        kbd_set_layout(saved);
    if (cfg_tema)                                       /* tema guardado con TEMA o CONFIG */
        vga_tema(cfg_tema - 1);
#ifdef __x86_64__
    if (cfg_disco)                                      /* DISCO AHCI guardado: se vuelve a enganchar */
        if (ahci_activar(blk_cache_zona()) > 0 && cfg_disco == 2) ahci_escrituras(0, 0);
#endif
    if (cfg_mw && vgpu_present())                       /* resolucion guardada con MONITOR (virtio-gpu) */
        moved = monitor_apply(cfg_mw, cfg_mh) == 0;
    if (moved && !cfg_font) {
        vga_puts("\n");
        vga_fuente(1);                      /* el nombre del sistema, con la fuente del logo */
        vga_puts(SYSNAME);
        vga_fuente(0);
        vga_puts(" " PCB_NOMBRE " (" BITS_STR ")\n\n");
        sysinfo_print();
    }
    if (cfg_font && vga_set_scale(cfg_font) > 0) {      /* letra guardada con LETRA: se repinta lo de arriba */
        vga_puts("\n");
        vga_fuente(1);                      /* el nombre del sistema, con la fuente del logo */
        vga_puts(SYSNAME);
        vga_fuente(0);
        vga_puts(" " PCB_NOMBRE " (" BITS_STR ")\n\n");
        sysinfo_print();
    }
    r = keyb_menu(kbd_get_layout(), 8);
    if (r < 0)
        r = kbd_get_layout();
    keyb_apply(r, r != saved);
    vga_puts("(PARA CAMBIARLO DESPUES: KEYB, KEYB ES, KEYB LA O KEYB US)\n\n");
}

#ifdef __x86_64__
/* lo que hay que restarle al reloj de la placa para tener UTC, en segundos (user.c) */
int reloj_utc_resta(void) { return cfg_local ? cfg_zona * 60 : 0; }

/* comando CRASH de BASIC (0008): truena el kernel a proposito, para probar la Purple Display. -1 = numero que no hay */
int plat_crash(int n)
{
    if (n == 0) __asm__ volatile("xorl %%ecx, %%ecx; movl $1, %%eax; cltd; idivl %%ecx" ::: "eax", "ecx", "edx", "cc");   /* con 1/z, GCC evita la division */
    else if (n == 6) __asm__ volatile("ud2");
    else if (n == 13) (void)*(volatile u8 *)0x8000000000000000ull;      /* direccion no canonica */
    else if (n == 14) *(volatile u8 *)0x00007F0000000000ull = 1;        /* pagina que no existe */
    return -1;
}

/* comando ZONA de BASIC (0008): ZONA, ZONA -6, ZONA 5.5, ZONA 5:30, ZONA UTC / ZONA LOCAL (como esta el reloj de la placa) */
int plat_zona(const char *a)
{
    char ln[24], *o = ln;
    int z, neg = 0, h = 0, m = 0, n = 0;
    while (*a == ' ') a++;
    if ((a[0] & ~32) == 'U' && (a[1] & ~32) == 'T' && (a[2] & ~32) == 'C') cfg_local = 0;
    else if ((a[0] & ~32) == 'L' && (a[1] & ~32) == 'O' && (a[2] & ~32) == 'C') cfg_local = 1;
    else if (*a) {
        if (*a == '-' || *a == '+') neg = *a++ == '-';
        while (*a >= '0' && *a <= '9' && n < 2) { h = h * 10 + *a++ - '0'; n++; }
        if (!n) return -1;
        if (*a == '.') {                                /* decimal: .5 = media hora, .75 = 45 minutos */
            int d = 0, p = 1;
            for (a++; *a >= '0' && *a <= '9' && p < 100; a++) { d = d * 10 + *a - '0'; p *= 10; }
            m = d * 60 / p;
        } else if (*a == ':') {
            for (a++, n = 0; *a >= '0' && *a <= '9' && n < 2; n++) m = m * 10 + *a++ - '0';
        }
        while (*a == ' ') a++;
        z = h * 60 + m;
        if (neg) z = -z;
        if (*a || m > 59 || z < -720 || z > 840) return -1;
        cfg_zona = z;
    } else n = -1;                                      /* ZONA solo: ver */
    z = cfg_zona < 0 ? -cfg_zona : cfg_zona;
    *o++ = cfg_zona < 0 ? '-' : '+';
    *o++ = (char)('0' + z / 600); *o++ = (char)('0' + z / 60 % 10); *o++ = ':';
    *o++ = (char)('0' + z % 60 / 10); *o++ = (char)('0' + z % 10); *o = 0;
    if (n >= 0 && keyb_save(kbd_get_layout()))
        vga_puts("(NO SE PUDO GUARDAR EN EL DISCO)\n");
    vga_puts("ZONA: UTC");
    vga_puts(ln);
    vga_puts(cfg_local ? "   RELOJ DE LA PLACA: EN HORA LOCAL\n" : "   RELOJ DE LA PLACA: EN UTC\n");
    return 0;
}
#endif

/* comando NUCLEOS de BASIC: sin argumento lista los nucleos; NUCLEOS SMP / AYUDANTES / UNO lo cambia (al reiniciar) */
int plat_nucleos(const char *arg)
{
    static const char *const nm[] = { "", "UNO", "AYUDANTES", "SMP" };
    char ln[96];
    int i, m = 0;
    while (*arg == ' ' || *arg == '"') arg++;
    if (!*arg) {
        for (i = 0; smp_line(i, ln); i++) {
            vga_puts(ln);
            vga_putc('\n');
        }
        if (smp_cpus() < 2)
            vga_puts("(UN SOLO NUCLEO: EL PROCESADOR NO TIENE MAS, EL MODO ES UNO, O ES EL SISTEMA DE 32 BITS)\n");
        return 0;
    }
    for (i = 1; i <= SMP_TODO; i++) {
        const char *a = arg, *b = nm[i];
        while (*b && (*a & ~32) == *b) { a++; b++; }
        if (!*b && (*a == 0 || *a == ' ' || *a == '"')) m = i;
    }
    if (!m && (arg[0] & ~32) == 'T')        /* NUCLEOS TODO = SMP */
        m = SMP_TODO;
    if (!m)
        return -1;
    cfg_cpu = m;
    if (keyb_save(kbd_get_layout()))
        vga_puts("NO SE PUDO GUARDAR EN EL DISCO\n");
    else {
        vga_puts("MODO ");
        vga_puts(nm[m]);
        vga_puts(m == smp_mode_now() ? " (YA ESTA PUESTO)\n" : ": SE USA AL REINICIAR\n");
    }
    return 0;
}

/* comando KEYB de BASIC: sin argumento abre el menu */
int plat_keyb(const char *arg)
{
    int l, r;
    while (*arg == ' ') arg++;
    if (!*arg) {
        r = keyb_menu(kbd_get_layout(), 0);
        if (r >= 0)
            keyb_apply(r, 1);
        return 0;
    }
    for (l = 0; l < KB_COUNT; l++) {
        const char *n = kbd_layout_name(l, 0);
        if ((arg[0] & ~32) == n[0] && (arg[1] & ~32) == n[1] && (arg[2] == 0 || arg[2] == ' ')) {
            keyb_apply(l, 1);
            return 0;
        }
    }
    return -1;
}

/* ---- MONITOR: resolucion de la pantalla con virtio-gpu (QEMU -vga virtio) ---- */
static const u16 mon_modes[][2] = {
    { 1024, 768 }, { 1280, 720 }, { 1280, 800 }, { 1280, 1024 }, { 1366, 768 }, { 1440, 900 }, { 1600, 900 },
    { 1680, 1050 }, { 1920, 1080 }, { 1920, 1200 }, { 2560, 1440 }, { 2560, 1600 }, { 3840, 2160 },
};
#define NMODES ((int)(sizeof mon_modes / sizeof mon_modes[0]))

static void mon_num(unsigned v)
{
    char t[12];
    int n = 0;
    if (!v) t[n++] = '0';
    while (v) { t[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) vga_putc(t[--n]);
}

/* w x h con virtio-gpu (1 x 1 = AUTO); al cambiar se rehace la consola */
static int monitor_apply(int w, int h)
{
    int r;
    if (w == 1 && h == 1) {
        vgpu_pref(&w, &h);
        if (w < 320 || h < 200) { w = 1280; h = 800; }
    }
    if (vgpu_active() && vga_width() == w && vga_height() == h)
        return 0;
    r = vgpu_set_mode(w, h);
    if (r)
        return r;
    vga_init();
    if (cfg_font) vga_set_scale(cfg_font);
    return 0;
}

static void mon_status(void)
{
    vga_puts("MONITOR: ");
    if (vga_is_gfx()) { mon_num((unsigned)vga_width()); vga_putc('X'); mon_num((unsigned)vga_height()); }
    else vga_puts("TEXTO 80X25");
    vga_puts(vgpu_active() ? "  (VIRTIO-GPU)" : vgpu_present() ? "  (VBE; HAY VIRTIO-GPU)" : "  (VBE)");
    vga_puts("   GUARDADO: ");
    if (!cfg_mw) vga_puts("EL DE LA BIOS");
    else if (cfg_mw == 1) vga_puts("AUTO");
    else { mon_num((unsigned)cfg_mw); vga_putc('X'); mon_num((unsigned)cfg_mh); }
    vga_putc('\n');
}

static void mon_line(int i, int sel, int pw, int ph)
{
    int k = 0;
    vga_puts(i == sel ? "  > " : "    ");
    if (i == sel) vga_putc((char)18);
    vga_putc(' ');
    if (i == 0) {
        vga_puts("AUTO (LA VENTANA DE QEMU: ");
        mon_num((unsigned)pw); vga_putc('X'); mon_num((unsigned)ph); vga_puts(")");
        k = 26 + (pw >= 1000 ? 4 : 3) + 1 + (ph >= 1000 ? 4 : 3) + 1;
    } else if (i == NMODES + 1) {
        vga_puts("EL DE LA BIOS (VBE, AL REINICIAR)");
        k = 33;
    } else {
        mon_num(mon_modes[i - 1][0]); vga_putc('X'); mon_num(mon_modes[i - 1][1]);
        k = (mon_modes[i - 1][0] >= 1000 ? 4 : 3) + 1 + (mon_modes[i - 1][1] >= 1000 ? 4 : 3);
    }
    for (; k < 36; k++) vga_putc(' ');
    if (i == sel) vga_putc((char)146);
    vga_puts("   ");
}

/* menu con flechas: devuelve la opcion (0 = AUTO, 1..NMODES, NMODES+1 = BIOS) o -1 */
static int mon_menu(void)
{
    int n = NMODES + 2, sel = 0, i, pw, ph, c;
    vgpu_pref(&pw, &ph);
    for (i = 0; i < NMODES; i++)
        if (vga_width() == mon_modes[i][0] && vga_height() == mon_modes[i][1]) sel = i + 1;
    vga_puts("\nRESOLUCION   (FLECHAS ARRIBA/ABAJO + ENTER, ESC = DEJARLA)\n\n");
    for (i = 0; i < n; i++) { mon_line(i, sel, pw, ph); vga_putc('\n'); }
    kbd_esc();
    for (;;) {
        c = kbd_inkey();
        if (kbd_esc()) return -1;
        if (c == '\n' || c == '\r') return sel;
        if (c == 145 || c == 17 || c == 157 || c == 29) {
            sel = (c == 145 || c == 157) ? (sel + n - 1) % n : (sel + 1) % n;
            for (i = 0; i < n; i++) vga_putc((char)145);
            for (i = 0; i < n; i++) { vga_putc('\r'); mon_line(i, sel, pw, ph); vga_putc((char)17); }
            continue;
        }
        if (!c) delay_ms(10);
    }
}

/* comando MONITOR: sin argumento el menu; MONITOR 1920,1080 (o 1920X1080), MONITOR AUTO, MONITOR BIOS.
 * Se guarda en el disco y se aplica al arrancar. Solo en la consola (el escritorio usa la pantalla). */
int plat_monitor(const char *arg)
{
    int w = 0, h = 0, r;
    while (*arg == ' ') arg++;
    if (vga_gui_active()) {
        vga_puts("MONITOR: SAL DEL ESCRITORIO PRIMERO (SALIR) Y ESCRIBELO EN LA CONSOLA\n");
        return 0;
    }
    if (!*arg) {
        mon_status();
        if (!vgpu_present()) {
            vga_puts("NO HAY VIRTIO-GPU: LA RESOLUCION LA ELIGE LA BIOS (VBE). EN QEMU USA -vga virtio\n");
            return 0;
        }
        r = mon_menu();
        if (r < 0) return 0;
        if (r == 0) { w = 1; h = 1; }
        else if (r <= NMODES) { w = mon_modes[r - 1][0]; h = mon_modes[r - 1][1]; }
    } else if ((arg[0] & ~32) == 'A') { w = 1; h = 1; }
    else if ((arg[0] & ~32) == 'B' || (arg[0] & ~32) == 'V') { w = 0; h = 0; }
    else {
        while (*arg >= '0' && *arg <= '9') w = w * 10 + *arg++ - '0';
        while (*arg == ' ' || *arg == ',' || *arg == 'X' || *arg == 'x') arg++;
        while (*arg >= '0' && *arg <= '9') h = h * 10 + *arg++ - '0';
        if (w < 320 || h < 200 || w > 7680 || h > 4320) return -1;
    }
    if (w && !vgpu_present()) {
        vga_puts("NO HAY VIRTIO-GPU: LA RESOLUCION LA ELIGE LA BIOS (VBE). EN QEMU USA -vga virtio\n");
        return 0;
    }
    if (w) {
        r = monitor_apply(w, h);
        if (r) {
            vga_puts(r == -2 ? "MONITOR: NO HAY RAM PARA ESA PANTALLA\n" : "MONITOR: QEMU NO ACEPTO ESA RESOLUCION\n");
            return 0;
        }
    }
    cfg_mw = w; cfg_mh = h;
    mon_status();
    if (!w) vga_puts("(AL REINICIAR VUELVE EL MODO DE LA BIOS)\n");
    if (keyb_save(kbd_get_layout()))
        vga_puts("(NO SE PUDO GUARDAR EN EL DISCO)\n");
    return 0;
}

/* comando LETRA de BASIC: LETRA (ver el tamano), LETRA 1..4, LETRA 0 = automatico. Se guarda en el disco. */
int plat_font(const char *arg)
{
    int n, r;
    while (*arg == ' ') arg++;
    if (!*arg) {
        vga_puts("LETRA: ");
        vga_putc((char)('0' + cfg_font));
        vga_puts(cfg_font ? "" : " (AUTOMATICA)");
        vga_puts("   USA LETRA 1, 2, 3, 4 O LETRA 0 = AUTOMATICA\n");
        return 0;
    }
    if (arg[0] < '0' || arg[0] > '4' || (arg[1] && arg[1] != ' '))
        return -1;
    n = arg[0] - '0';
    r = vga_set_scale(n);
    if (r < 0) {
        vga_puts("LETRA: SOLO EN LA CONSOLA CON VIDEO GRAFICO (NO DENTRO DEL ESCRITORIO)\n");
        return 0;
    }
    cfg_font = n;
    vga_puts("LETRA ");
    vga_putc((char)('0' + r));
    if (n && r != n) vga_puts(" (LA MAS GRANDE QUE CABE)");
    if (keyb_save(kbd_get_layout()))
        vga_puts("  (NO SE PUDO GUARDAR EN EL DISCO)");
    vga_putc('\n');
    return 0;
}

/* LAG: ver (y poner en cero) lo mas que el kernel estuvo sin atender escritorio/raton/audio */
static void lag_num(unsigned v)
{
    char t[12];
    int n = 0;
    if (!v) t[n++] = '0';
    while (v) { t[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) vga_putc(t[--n]);
}

static void lag_hex(unsigned long v)
{
    int i;
    for (i = 28; i >= 0; i -= 4)
        vga_putc("0123456789ABCDEF"[(v >> i) & 15]);
}

/* STALL n: se queda n segundos SIN ceder el turno (ni teclado, ni escritorio, ni audio): sirve para probar que el audio
 * aguanta una traba larga porque lo mezcla el reloj. */
void plat_stall(int sec)
{
    u64 end = irq_ticks + (u64)sec * 1000;
    if (!irq_active()) return;              /* 32 bits: sin reloj irq_ticks no avanza */
    while ((long long)(irq_ticks - end) < 0)
        __asm__ volatile("hlt");
}

void plat_lag(void)
{
    unsigned mx, n50, n200, calls;
    unsigned long ra = kbd_lag_ra(0), rb = kbd_lag_ra(1);
    kbd_lag_get(&mx, &n50, &n200, &calls, 1);
    vga_puts("LAG: MAXIMO ");
    lag_num(mx);
    vga_puts(" MS   >=50MS: ");
    lag_num(n50);
    vga_puts("   >=200MS: ");
    lag_num(n200);
    vga_puts("   TURNOS: ");
    lag_num(calls);
    vga_putc('\n');
    {   unsigned gn, ga, gm, gs;
        kbd_gui_get(&gn, &ga, &gm, &gs);
        vga_puts("ESCRITORIO: DIBUJOS ");
        lag_num(gn);
        vga_puts("  MEDIO ");
        lag_num(ga / 10); vga_putc('.'); lag_num(ga % 10);
        vga_puts(" MS  MAXIMO ");
        lag_num(gm);
        vga_puts(" MS  >=40MS: ");
        lag_num(gs);
        vga_putc('\n');
    }
    vga_puts("ENTRE ");
    lag_hex(ra);
    vga_puts(" Y ");
    lag_hex(rb);
    vga_putc('\n');
}

/* ---- kernel ---- */

/* PKG deja los paquetes comprimidos (.PKG) en /.CACHEPKG mientras los instala (sys/pkg.c). Ya desempaquetados en
 * /APPS no sirven para nada, asi que cada arranque vacia esa carpeta en todos los discos escribibles: da igual si
 * la maquina se reinicio, se apago bien o se le fue la luz. */
static char pc_nom[24][40];
static int pc_n;
static void pc_cb(const char *name, unsigned int size, int isdir)
{
    int i;
    (void)size;
    if (isdir || pc_n >= 24) return;
    for (i = 0; name[i] && i < 39; i++) pc_nom[pc_n][i] = name[i];
    pc_nom[pc_n][i] = 0;
    pc_n++;
}
static void pkgcache_clean(void)
{
    static const char dir[] = "/.CACHEPKG";
    int d, p, i, k, borrados = 0;
    for (d = 0; d < blk_count(); d++) {
        struct blk *b = blk_get(d);
        char base[24];
        if (!b || b->bps != 512 || b->name[0] == 'F' || b->name[0] == 'C')
            continue;                               /* disquetes y CD: ni se escriben ni guardan la cache */
        for (p = 1; p <= 4; p++) {
            int j = 0, vueltas = 0, existe = 0;
            for (i = 0; b->name[i]; i++) base[j++] = b->name[i];
            base[j++] = '.'; base[j++] = (char)('0' + p); base[j++] = ':';
            for (i = 0; dir[i]; i++) base[j++] = dir[i];
            base[j] = 0;
            do {                                    /* de 24 en 24 hasta que quede vacia */
                pc_n = 0;
                if (fs_dir(base, pc_cb) < 0) break;
                existe = 1;
                for (k = 0; k < pc_n; k++) {
                    char sp[80];
                    int q = 0;
                    for (i = 0; base[i]; i++) sp[q++] = base[i];
                    sp[q++] = '/';
                    for (i = 0; pc_nom[k][i]; i++) sp[q++] = pc_nom[k][i];
                    sp[q] = 0;
                    if (!fs_remove(sp)) borrados++;
                }
            } while (pc_n == 24 && ++vueltas < 50);
            if (existe) fs_remove(base);            /* y la carpeta, ya vacia */
        }
    }
    (void)borrados;
}

/* kapi v20: estado de la red para el icono de la barra. BN avisa la IP al terminar el DHCP. */
static u32 net_ip;
int net_state(int op, unsigned v)
{
    int b, d, f;
    if (op == 1) { net_ip = v; return 0; }
    if (op == 12) { vga_borde(v); return 0; }          /* 0008 (32 y 64 bits): color del anillo que pide el fondo */
#ifdef __x86_64__
    /* kapi 24 (CONFIG): 2 = la IP (orden de red); 3 = el teclado (KB_*), 4 = ponerlo (v) y guardarlo;
     * 5 = el modo de nucleos guardado (el del proximo arranque), 6 = guardarlo (v = SMP_UNO..SMP_TODO) */
    if (op == 2) return (int)net_ip;
    if (op == 3) return kbd_get_layout();
    if (op == 4) { if (v >= KB_COUNT) return -1; kbd_set_layout((int)v); return keyb_save((int)v) ? -1 : 0; }
    if (op == 5) return cfg_cpu ? cfg_cpu : smp_mode_now();
    if (op == 6) { if (v < 1 || v > SMP_TODO) return -1; cfg_cpu = (int)v; return keyb_save(kbd_get_layout()) ? -1 : 0; }
    /* kapi 25 (0008): 7 = la zona horaria (minutos respecto a UTC, con signo), 8 = guardarla;
     * 9 = 1 si el reloj de la placa esta en hora local (0 = UTC), 10 = guardarlo */
    if (op == 11) return (int)reloj_utc();              /* la hora en UTC (sin signo), para los certificados de TLS */
    if (op == 7) return cfg_zona;
    if (op == 8) { if ((int)v < -720 || (int)v > 840) return -1; cfg_zona = (int)v; return keyb_save(kbd_get_layout()) ? -1 : 0; }
    if (op == 9) return cfg_local;
    if (op == 10) { if (v > 1) return -1; cfg_local = (int)v; return keyb_save(kbd_get_layout()) ? -1 : 0; }
#endif
    return (pci_find(2, 0, -1, 0, &b, &d, &f) ? 1 : 0) | (net_ip ? 2 : 0);
}

static void live_prog(int pct)               /* la barra del arranque mientras se copia el CD a RAM */
{
    vga_splash(15 + pct * 25 / 100, "CARGANDO EL SISTEMA EN RAM (LIVE)");
}

/* del 24 de noviembre al 1 de enero, el logo del arranque lleva gorro. En 64 bits, con la fecha de aqui (UTC + ZONA);
 * en 32 bits no hay ZONA: la fecha de la placa tal cual */
static int es_navidad(void)
{
    int m, d;
#ifdef __x86_64__
    int doe, yoe, doy, mp;
    doe = (int)((((long)reloj_utc() + cfg_zona * 60) / 86400 + 719468) % 146097);      /* fecha civil a partir de los dias */
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
#else
    outb(0x70, 8); m = inb(0x71);
    outb(0x70, 7); d = inb(0x71);
    outb(0x70, 0x0B);
    if (!(inb(0x71) & 4)) { m = (m & 15) + (m >> 4) * 10; d = (d & 15) + (d >> 4) * 10; }
#endif
    return (m == 11 && d >= 24) || m == 12 || (m == 1 && d == 1);
}

void kmain(void)
{
    char line[128];
    int live;


    smp_park();                             /* los demas nucleos, quietos ya (smp.c: la BIOS los dejo en 0x10000) */
    ram_init();
    *(volatile u32 *)0xB2F0000ul = 0;           /* sys/binwin.h: tras un reinicio en caliente la RAM conserva el aviso */
    *(volatile u32 *)0xB2F0004ul = 0;           /* "hay un programa de la tienda con ventana" y ya no se podria abrir otro */
    irq_init();
    vga_init();
    keyb_load();                            /* 0008: antes que nada, el tema (el color del anillo) y la zona horaria */
    if (cfg_tema) vga_tema(cfg_tema - 1);
    vga_splash_navidad(es_navidad());
    vga_splash(0, "INICIANDO...");
    audio_tune_boot();                      /* suena desde que aparece la B (no bloquea; sin tarjeta de sonido no hace nada) */
    mouse_init();
    {                                       /* las fuentes viven en /SYS, no dentro del kernel */
        static char fbuf[20480];
        unsigned int tot = 0;
        int n = sys_read("FONT.BIN", fbuf, (int)sizeof fbuf, &tot);
        if (n > 0)
            vga_font_set((const u8 *)fbuf, n);
        /* si falta el archivo no se dice nada: la consola se queda con CP437 y funciona igual */
    }
    vga_splash(15, "DETECTANDO HARDWARE");
    live = blk_live(live_prog);             /* ISO live: el disco del CD pasa entero a RAM */
    vga_puts("\n");
        vga_fuente(1);                      /* el nombre del sistema, con la fuente del logo */
        vga_puts(SYSNAME);
        vga_fuente(0);
        vga_puts(" " PCB_NOMBRE " (" BITS_STR ")\n\n");
    sysinfo_print();
    if (live)
        vga_puts("LIVE: EL SISTEMA CORRE EN RAM. LO QUE GUARDES SE PIERDE AL APAGAR (INSTALL LO PASA A UN DISCO).\n\n");
    vga_splash(45, "CARGANDO BASIC");
    g_vc_tick = vc_service;                 /* F1/F2 entre el BASIC de anillo 0 y el de anillo 3 */
    basic_init();
    pkgcache_clean();                       /* los .PKG de la instalacion anterior ya no hacen falta */
    vga_splash(100, "LISTO");
    vga_splash_wait(SPLASH_MS);             /* una tecla la salta; el valor esta en kernel.h */
    vga_splash_end();
    keyb_boot();
    {   /* los demas nucleos (smp.c), en el modo guardado con NUCLEOS. ESC al arrancar = uno solo esta vez (por si
         * el modo guardado no se lleva con esta maquina y ya no deja llegar a escribir NUCLEOS UNO) */
        int esc = kbd_esc() || kbd_held(256 + 0x01);
        if (esc && cfg_cpu != SMP_UNO)
            vga_puts("ESC: ESTA VEZ CON UN SOLO NUCLEO (NUCLEOS UNO LO DEJA ASI)\n\n");
        smp_init(esc ? SMP_UNO : cfg_cpu);
    }
    if (smp_cpus() > 1) {
        static const char *const mn[] = { "", "UNO", "AYUDANTES", "SMP" };
        char b[4];
        b[0] = (char)('0' + smp_cpus() / 10); b[1] = (char)('0' + smp_cpus() % 10); b[2] = 0;
        vga_puts("NUCLEOS: ");
        vga_puts(b[0] == '0' ? b + 1 : b);
        vga_puts(" EN MODO ");
        vga_puts(mn[smp_mode_now()]);
        vga_puts("  (PARA CAMBIARLO: NUCLEOS; ESC AL ARRANCAR = UNO)\n\n");
    }
    perf_precarga();                        /* los nombres de funcion para la Purple Display */
#ifdef BOS_MINI
    { void mini_init_loop(void); mini_init_loop(); }    /* BOS Kernel: init en ring 3 (nobasic.c) */
#endif
    basic_banner();

    for (;;) {
        kbd_readline(line, sizeof line);
        if (basic_exec_line(line)) {
            if (vga_col())
                vga_putc('\n');
            basic_prompt();
        }
    }
}
