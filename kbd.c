/* kbd.c - teclado PS/2 por sondeo (scancode set 1)
 *
 * Tres distribuciones: ES (Espana, la de siempre), LA (latinoamericana) y US. Se elige al arrancar
 * (kbd_choose en kernel.c) o con el comando KEYB, y se guarda en el disco (LBA 514).
 * Los caracteres fuera de ASCII salen con los codigos de CP437, que es lo que dibuja la
 * fuente VGA:  ñ=A4 Ñ=A5  ç=87 Ç=80  ¡=AD  ¿=A8  º=A7  ª=A6  ·=FA  ¬=AA
 *
 * Las letras salen en MAYUSCULAS por defecto; Shift o Bloq Mayus las pasan a minusculas.
 * Las teclas muertas (acentos) no estan implementadas: ` ´ ¨ ^ salen directo.
 */
#include "kernel.h"

#define K_NTILDE 0xA4   /* ñ */
#define K_CCEDIL 0x87   /* ç */

/* ===== Espana (ES) ===== */
static const u8 es_n[0x57] = {
    [0x02] = '1', [0x03] = '2', [0x04] = '3', [0x05] = '4', [0x06] = '5',
    [0x07] = '6', [0x08] = '7', [0x09] = '8', [0x0A] = '9', [0x0B] = '0',
    [0x0C] = '\'', [0x0D] = 0xAD, [0x0E] = '\b', [0x0F] = '\t',
    [0x10] = 'q', [0x11] = 'w', [0x12] = 'e', [0x13] = 'r', [0x14] = 't',
    [0x15] = 'y', [0x16] = 'u', [0x17] = 'i', [0x18] = 'o', [0x19] = 'p',
    [0x1A] = '`', [0x1B] = '+', [0x1C] = '\n',
    [0x1E] = 'a', [0x1F] = 's', [0x20] = 'd', [0x21] = 'f', [0x22] = 'g',
    [0x23] = 'h', [0x24] = 'j', [0x25] = 'k', [0x26] = 'l', [0x27] = K_NTILDE,
    [0x28] = '\'', [0x29] = 0xA7, [0x2B] = K_CCEDIL,
    [0x2C] = 'z', [0x2D] = 'x', [0x2E] = 'c', [0x2F] = 'v', [0x30] = 'b',
    [0x31] = 'n', [0x32] = 'm', [0x33] = ',', [0x34] = '.', [0x35] = '-',
    [0x37] = '*', [0x39] = ' ', [0x56] = '<'
};
static const u8 es_s[0x57] = {
    [0x02] = '!', [0x03] = '"', [0x04] = 0xFA, [0x05] = '$', [0x06] = '%',
    [0x07] = '&', [0x08] = '/', [0x09] = '(', [0x0A] = ')', [0x0B] = '=',
    [0x0C] = '?', [0x0D] = 0xA8, [0x0E] = '\b', [0x0F] = '\t',
    [0x1A] = '^', [0x1B] = '*', [0x1C] = '\n',
    [0x28] = '"', [0x29] = 0xA6,
    [0x33] = ';', [0x34] = ':', [0x35] = '_',
    [0x37] = '*', [0x39] = ' ', [0x56] = '>'
};
static const u8 es_g[0x57] = {
    [0x02] = '|', [0x03] = '@', [0x04] = '#', [0x05] = '~', [0x07] = 0xAA,
    [0x1A] = '[', [0x1B] = ']', [0x28] = '{', [0x29] = '\\', [0x2B] = '}'
};

/* ===== Latinoamericano (LA) ===== */
static const u8 la_n[0x57] = {
    [0x29] = '|',
    [0x02] = '1', [0x03] = '2', [0x04] = '3', [0x05] = '4', [0x06] = '5',
    [0x07] = '6', [0x08] = '7', [0x09] = '8', [0x0A] = '9', [0x0B] = '0',
    [0x0C] = '\'', [0x0D] = 0xA8, [0x0E] = '\b', [0x0F] = '\t',
    [0x10] = 'q', [0x11] = 'w', [0x12] = 'e', [0x13] = 'r', [0x14] = 't',
    [0x15] = 'y', [0x16] = 'u', [0x17] = 'i', [0x18] = 'o', [0x19] = 'p',
    [0x1A] = '\'', [0x1B] = '+', [0x1C] = '\n',
    [0x1E] = 'a', [0x1F] = 's', [0x20] = 'd', [0x21] = 'f', [0x22] = 'g',
    [0x23] = 'h', [0x24] = 'j', [0x25] = 'k', [0x26] = 'l', [0x27] = K_NTILDE,
    [0x28] = '{', [0x2B] = '}',
    [0x2C] = 'z', [0x2D] = 'x', [0x2E] = 'c', [0x2F] = 'v', [0x30] = 'b',
    [0x31] = 'n', [0x32] = 'm', [0x33] = ',', [0x34] = '.', [0x35] = '-',
    [0x37] = '*', [0x39] = ' ', [0x56] = '<'
};
static const u8 la_s[0x57] = {
    [0x29] = 0xF8,                                      /* ° */
    [0x02] = '!', [0x03] = '"', [0x04] = '#', [0x05] = '$', [0x06] = '%',
    [0x07] = '&', [0x08] = '/', [0x09] = '(', [0x0A] = ')', [0x0B] = '=',
    [0x0C] = '?', [0x0D] = 0xAD, [0x0E] = '\b', [0x0F] = '\t',
    [0x1A] = '"', [0x1B] = '*', [0x1C] = '\n',
    [0x28] = '[', [0x2B] = ']',
    [0x33] = ';', [0x34] = ':', [0x35] = '_',
    [0x37] = '*', [0x39] = ' ', [0x56] = '>'
};
static const u8 la_g[0x57] = {
    [0x29] = 0xAA, [0x0C] = '\\', [0x10] = '@', [0x1B] = '~', [0x28] = '^', [0x2B] = '`'
};

/* ===== Estados Unidos (US) ===== */
static const u8 us_n[0x57] = {
    [0x29] = '`',
    [0x02] = '1', [0x03] = '2', [0x04] = '3', [0x05] = '4', [0x06] = '5',
    [0x07] = '6', [0x08] = '7', [0x09] = '8', [0x0A] = '9', [0x0B] = '0',
    [0x0C] = '-', [0x0D] = '=', [0x0E] = '\b', [0x0F] = '\t',
    [0x10] = 'q', [0x11] = 'w', [0x12] = 'e', [0x13] = 'r', [0x14] = 't',
    [0x15] = 'y', [0x16] = 'u', [0x17] = 'i', [0x18] = 'o', [0x19] = 'p',
    [0x1A] = '[', [0x1B] = ']', [0x1C] = '\n',
    [0x1E] = 'a', [0x1F] = 's', [0x20] = 'd', [0x21] = 'f', [0x22] = 'g',
    [0x23] = 'h', [0x24] = 'j', [0x25] = 'k', [0x26] = 'l', [0x27] = ';',
    [0x28] = '\'', [0x2B] = '\\',
    [0x2C] = 'z', [0x2D] = 'x', [0x2E] = 'c', [0x2F] = 'v', [0x30] = 'b',
    [0x31] = 'n', [0x32] = 'm', [0x33] = ',', [0x34] = '.', [0x35] = '/',
    [0x37] = '*', [0x39] = ' ', [0x56] = '\\'
};
static const u8 us_s[0x57] = {
    [0x29] = '~',
    [0x02] = '!', [0x03] = '@', [0x04] = '#', [0x05] = '$', [0x06] = '%',
    [0x07] = '^', [0x08] = '&', [0x09] = '*', [0x0A] = '(', [0x0B] = ')',
    [0x0C] = '_', [0x0D] = '+', [0x0E] = '\b', [0x0F] = '\t',
    [0x1A] = '{', [0x1B] = '}', [0x1C] = '\n',
    [0x27] = ':', [0x28] = '"', [0x2B] = '|',
    [0x33] = '<', [0x34] = '>', [0x35] = '?',
    [0x37] = '*', [0x39] = ' ', [0x56] = '|'
};
static const u8 us_g[0x57] = { [0x01] = 0 };

static const u8 *const maps[KB_COUNT][3] = {
    { es_n, es_s, es_g }, { la_n, la_s, la_g }, { us_n, us_s, us_g }
};
static const char *const kb_names[KB_COUNT] = { "ES", "LA", "US" };
static const char *const kb_long[KB_COUNT] = { "ESPANOL (ESPANA)", "LATINOAMERICANO", "INGLES (ESTADOS UNIDOS)" };
static int layout;
#define map_n (maps[layout][0])
#define map_s (maps[layout][1])
#define map_g (maps[layout][2])

void kbd_set_layout(int l)  { if (l >= 0 && l < KB_COUNT) layout = l; }
int  kbd_get_layout(void)   { return layout; }
const char *kbd_layout_name(int l, int longname)
{
    if (l < 0 || l >= KB_COUNT) return "";
    return longname ? kb_long[l] : kb_names[l];
}

#define QSIZE 1024
static u8 queue[QSIZE];
static int qhead, qtail;
static int shift, caps, altgr, ctrl, ext, esc_flag;
static int lalt;                        /* Alt izquierdo (0x38 sin prefijo E0); AltGr es E0 38 */
static int vc_busy;             /* dentro del gancho de cambio de consola */

/* ---- entrada cruda: scancodes tal cual (DOOM y otros juegos de pantalla completa) ---- */
#define RQSIZE 512
/* raw_on: 0 = apagado, 1 = EXCLUSIVO (el kernel no interpreta nada: Doom a pantalla completa, NetSurf),
 *         2 = ESPIA (encola los scancodes Y sigue interpretando). El modo espia es el que deja al
 *         escritorio mandarle a una ventana las teclas pulsadas Y SOLTADAS sin quedarse sin teclado:
 *         sin eso un juego en ventana no puede saber cuando dejas de pulsar para andar. */
static u8 rawq[RQSIZE];
static int rawh, rawt, raw_on;

static void push(u8 c)
{
    int n = (qhead + 1) & (QSIZE - 1);
    if (n != qtail) {
        queue[qhead] = c;
        qhead = n;
    }
}

static int is_letter(u8 c)
{
    return (c >= 'a' && c <= 'z') || c == K_NTILDE || c == K_CCEDIL;
}

static u8 to_upper(u8 c)
{
    if (c >= 'a' && c <= 'z')
        return (u8)(c - 32);
    if (c == K_NTILDE)
        return 0xA5;                    /* Ñ */
    if (c == K_CCEDIL)
        return 0x80;                    /* Ç */
    return c;
}

void audio_service(void);
extern void (*g_gui_tick)(void);        /* kernel.c: gancho del escritorio */
void (*g_vc_tick)(void);                /* kernel.c: atiende el cambio de consola (F1/F2) */
static int vc_want = -1;                /* 0 = quieren anillo 0, 1 = anillo 3, -1 = nada pedido */

/* Que consola se ha pedido con F1/F2 (y se olvida). -1 = ninguna. */
int kbd_vc_req(void)
{
    int r = vc_want;
    vc_want = -1;
    return r;
}
extern u64 g_tsc_hz;

static u64 lag_now_us(void);
static unsigned gt_n, gt_max, gt_slow;           /* LAG: cuantos dibujos del escritorio, el peor (ms) y cuantos pasaron de 40 ms */
static u64 gt_sum;

/* Profundidad del gancho del escritorio. Un solo cerrojo (busy = 0 o 1) parecia lo seguro, pero dejaba muerta
 * toda la parte de "service anidado" de sys/gui.c: cuando una ventana se queda trabajando (COSMOS bajando un
 * archivo, por ejemplo) su callback corre DENTRO de este gancho, y la espera de BN vuelve a pasar por aqui con
 * el cerrojo echado, asi que el escritorio no repintaba nada hasta que acababa la descarga: la ventana se
 * quedaba congelada y no habia forma de saber si estaba pasando algo (el problema #3 de Nomura). Con dos
 * niveles, esa segunda vuelta si entra; service() ya trae sus propias defensas (in_service/nested/cb_win) y no
 * vuelve a llamar al callback de la ventana que esta trabajando. Mas de dos niveles no hacen falta y podrian
 * encadenarse sin fin, asi que ahi se corta. */
#define GT_HONDO 2
static void gui_tick(void)
{
    static u64 next, next_ms;
    static int busy;
    u64 t;
    if (!g_gui_tick || busy >= GT_HONDO)
        return;
    if (irq_active()) {                 /* con reloj: 60 veces por segundo contadas en milisegundos del PIT */
        if (irq_ticks < next_ms)
            return;
        next_ms = irq_ticks + 16;
    } else {
        t = rdtsc();
        if (t < next)
            return;
        next = t + (g_tsc_hz ? g_tsc_hz : 2000000000ull) / 60;
    }
    busy++;
    {   u64 t0 = lag_now_us(), t1;
        g_gui_tick();
        t1 = lag_now_us();
        if (t1 >= t0) {
            unsigned ms = (unsigned)((t1 - t0) / 1000);
            gt_n++; gt_sum += ms;
            if (ms > gt_max) gt_max = ms;
            if (ms >= 40) gt_slow++;
        }
    }
    busy--;
}

/* teclas apretadas ahora mismo (para juegos: KEYDOWN de BASIC, BMG). Se lleva por scancode: el de 1 byte y el
 * extendido (E0 xx: flechas...) por separado */
static u8 held[128], held_e[128], held_pfx;

static void track_held(u8 sc)
{
    if (sc == 0xE0) { held_pfx = 1; return; }
    if (sc == 0xE1) return;                     /* Pausa: se ignora */
    if (held_pfx) held_e[sc & 0x7F] = !(sc & 0x80);
    else held[sc & 0x7F] = !(sc & 0x80);
    held_pfx = 0;
}

/* code: letra o simbolo (su ASCII; da igual mayuscula o minuscula), 13 Enter, 32 espacio, flechas con los codigos
 * PETSCII que da INKEY (145 arriba, 17 abajo, 157 izquierda, 29 derecha), 256+n = scancode n tal cual */
int kbd_held(int code)
{
    int sc;
    if (code >= 256 && code < 384) return held[code - 256];
    switch (code) {
    case 145: return held_e[0x48];
    case 17:  return held_e[0x50];
    case 157: return held_e[0x4B];
    case 29:  return held_e[0x4D];
    case 13:  return held[0x1C] || held_e[0x1C];
    case 32:  return held[0x39];
    case 27:  return held[0x01];
    case 9:   return held[0x0F];
    case 8:   return held[0x0E];
    }
    if (code >= 'a' && code <= 'z') code -= 32;
    for (sc = 1; sc < 0x57; sc++) {
        int c = map_n[sc];
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c && c == code) return held[sc];
    }
    return 0;
}

/* LAG: mide cuanto tiempo pasa el kernel sin llamar a kbd_poll (= sin atender escritorio, raton y audio) */
static unsigned lag_max, lag_n50, lag_n200, lag_calls;
static u64 lag_prev;
static unsigned long lag_ra, lag_ra_a, lag_ra_b;

static u64 lag_now_us(void)
{
    if (irq_active())
        return irq_ticks * 1000ull;
    return g_tsc_hz ? rdtsc() / (g_tsc_hz / 1000000ull) : 0;
}

static void lag_note(unsigned long ra)
{
    u64 t = lag_now_us();
    if (lag_prev && t > lag_prev) {
        unsigned ms = (unsigned)((t - lag_prev) / 1000);
        if (ms > lag_max) { lag_max = ms; lag_ra_a = lag_ra; lag_ra_b = ra; }
        if (ms >= 50) lag_n50++;
        if (ms >= 200) lag_n200++;
    }
    lag_prev = t;
    lag_ra = ra;
    lag_calls++;
}

unsigned long kbd_lag_ra(int which) { return which ? lag_ra_b : lag_ra_a; }

void kbd_gui_get(unsigned *n, unsigned *avg10, unsigned *mx, unsigned *slow)
{
    *n = gt_n; *avg10 = gt_n ? (unsigned)(gt_sum * 10 / gt_n) : 0; *mx = gt_max; *slow = gt_slow;
    gt_n = gt_max = gt_slow = 0; gt_sum = 0;
}

void kbd_lag_get(unsigned *mx, unsigned *n50, unsigned *n200, unsigned *calls, int reset)
{
    *mx = lag_max; *n50 = lag_n50; *n200 = lag_n200; *calls = lag_calls;
    if (reset) { lag_max = lag_n50 = lag_n200 = lag_calls = 0; lag_prev = 0; }
}

/* Cede el turno desde bucles largos de disco: atiende todo (escritorio, raton, tareas, audio). Mientras tanto
 * io_in_pump=1 y las puertas del sistema de archivos (fs.c) contestan "ocupado" a quien intente usarlas, para que una
 * ventana (Archivos, COSMOS...) no pise la operacion en curso. */
int g_io_prog;
int io_in_pump;
void io_pump(void)
{
    static unsigned long long last;
    unsigned long long t = lag_now_us();
    if (t - last < 4000 && t >= last)           /* a lo mas cada ~4 ms: no gastar el tiempo en ceder */
        return;
    last = t;
    io_in_pump++;
    kbd_poll();
    io_in_pump--;
}

void kbd_poll(void)
{
    lag_note((unsigned long)__builtin_return_address(0));
    audio_service();                    /* el sonido sigue mientras BASIC espera o calcula */
    gui_tick();                         /* el escritorio sigue vivo mientras BASIC corre */
    task_yield();                       /* y las tareas de fondo reciben su turno (task.c) */
    if (vc_want >= 0 && g_vc_tick && !vc_busy) {    /* F1/F2: cambiar de consola desde donde se este esperando */
        vc_busy = 1;                    /* el otro lado tambien sondea el teclado: no reentrar */
        g_vc_tick();
        vc_busy = 0;
    }
    while (inb(0x64) & 1) {
        u8 st = inb(0x64);
        u8 sc = inb(0x60);

        if (st & 0x20) {                /* dato del raton */
            mouse_byte(sc);
            continue;
        }
        track_held(sc);
        if (raw_on) {                   /* modo crudo: el scancode va a su cola */
            int n = (rawh + 1) & (RQSIZE - 1);
            if (n != rawt) {
                rawq[rawh] = sc;
                rawh = n;
            }
            if (raw_on == 1)
                continue;               /* exclusivo: ademas, no se interpreta */
        }                               /* espia: sigue hacia abajo y tambien sale como caracter */
        if (sc == 0x3B || sc == 0x3C) { /* F1 / F2: cambio de consola virtual, no son caracteres */
            vc_want = sc - 0x3B;
            continue;
        }
        if (!ext && sc == 0x38) {       /* Alt izquierdo pulsado */
            lalt = 1;
            continue;
        }
        if (!ext && sc == 0xB8) {       /* Alt izquierdo soltado */
            lalt = 0;
            continue;
        }
        if (lalt && sc == 0x30) {       /* Alt+B: enciende o apaga la fuente del logo */
            vga_fuente(!vga_fuente(-1));
            continue;
        }
        if (lalt && sc == 0xB0)         /* al soltar la B, nada */
            continue;
        if (sc == 0xBB || sc == 0xBC)   /* al soltarlas, nada */
            continue;
        if (sc == 0xE0) {               /* prefijo de tecla extendida */
            ext = 1;
            continue;
        }
        if (ext) {                      /* AltGr = Alt derecho (E0 38 / E0 B8); el resto se ignora */
            ext = 0;
            if (sc == 0x38)
                altgr = 1;
            else if (sc == 0xB8)
                altgr = 0;
            else if (sc == 0x1D)
                ctrl = 1;               /* Ctrl derecho (E0 1D) */
            else if (sc == 0x9D)
                ctrl = 0;
            else if (sc == 0x48)
                push(145);              /* flechas: codigos PETSCII del cursor */
            else if (sc == 0x50)
                push(17);
            else if (sc == 0x4B)
                push(157);
            else if (sc == 0x4D)
                push(29);
            else if (sc == 0x47)
                push(130);              /* Inicio  (KEY_HOME, ver kapi.h) */
            else if (sc == 0x4F)
                push(131);              /* Fin     (KEY_END) */
            else if (sc == 0x49)
                push(132);              /* Re Pag  (KEY_PGUP) */
            else if (sc == 0x51)
                push(133);              /* Av Pag  (KEY_PGDN) */
            else if (sc == 0x53)
                push(134);              /* Supr    (KEY_DEL) */
            continue;
        }
        if (sc & 0x80) {                /* soltar tecla */
            u8 k = sc & 0x7F;
            if (k == 0x2A || k == 0x36)
                shift = 0;
            else if (k == 0x1D)
                ctrl = 0;
            continue;
        }
        if (sc == 0x2A || sc == 0x36) {
            shift = 1;
            continue;
        }
        if (sc == 0x1D) {               /* Ctrl izquierdo */
            ctrl = 1;
            continue;
        }
        if (sc == 0x3A) {
            caps ^= 1;
            continue;
        }
        if (sc == 0x01) {
            esc_flag = 1;
            continue;
        }
        if (sc < 0x57) {
            u8 base = map_n[sc], c;
            if (ctrl && base >= 'a' && base <= 'z')
                c = (u8)(base & 0x1F);                          /* Ctrl+letra -> 1..26 (^A..^Z) */
            else if (altgr)
                c = map_g[sc];
            else if (is_letter(base))
                c = (caps ^ shift) ? base : to_upper(base);     /* MAYUSCULAS por defecto */
            else
                c = shift ? map_s[sc] : base;
            if (c)
                push(c);
        }
    }
}

int kbd_rawin(int op, int *a, int *b)
{
    int v;
    switch (op) {
    case 0:
        raw_on = 1;
        vgpu_raw(1);                    /* virtio-gpu: el programa pinta solo, mandar la imagen entera */
        rawh = rawt = 0;
        mouse_raw_mode(1);
        return 0;
    case 1:
        raw_on = 0;
        vgpu_raw(0);
        rawh = rawt = 0;
        ext = shift = altgr = 0;
        esc_flag = 0;
        mouse_raw_mode(0);
        return 0;
    case 2:
        kbd_poll();
        if (rawh == rawt)
            return -1;
        v = rawq[rawt];
        rawt = (rawt + 1) & (RQSIZE - 1);
        return v;
    case 3:
        kbd_poll();
        return mouse_raw_get(a, b);
    case 4:                             /* espiar: encolar scancodes SIN dejar de interpretar */
        if (raw_on != 1) {              /* si alguien ya tiene el modo exclusivo, no se le quita */
            raw_on = 2;
            rawh = rawt = 0;
        }
        return raw_on;
    case 5:                             /* dejar de espiar (el exclusivo se apaga con la op 1) */
        if (raw_on == 2) {
            raw_on = 0;
            rawh = rawt = 0;
        }
        return raw_on;
    }
    return -1;
}

/* Mete una tecla en la cola (lo usa el pegado con el raton) */
void kbd_inject(u8 c)
{
    push(c);
}

static u64 blink_cycles;

void kbd_set_blink(u64 cycles)
{
    blink_cycles = cycles;
}

int kbd_getc(void)
{
    int cursor = 0, on = 1;
    u64 next = 0;

    for (;;) {
        kbd_poll();
        if (qhead != qtail) {
            u8 c = queue[qtail];
            qtail = (qtail + 1) & (QSIZE - 1);
            if (cursor)
                vga_cursor_show(0);
            return c;
        }
        if (!cursor) {                          /* esperando: mostrar el cursor */
            cursor = 1;
            vga_cursor_show(1);
            if (blink_cycles)
                next = rdtsc() + blink_cycles;
        } else if (blink_cycles && rdtsc() >= next) {
            on ^= 1;
            vga_cursor_show(on);
            next = rdtsc() + blink_cycles;
        }
        cpu_idle();                             /* hlt hasta el siguiente milisegundo (o pause sin reloj) */
    }
}

/* Tecla pendiente sin esperar (0 = ninguna) */
int kbd_inkey(void)
{
    u8 c;
    kbd_poll();
    if (qhead == qtail)
        return 0;
    c = queue[qtail];
    qtail = (qtail + 1) & (QSIZE - 1);
    return c;
}

void kbd_esc_again(void)
{
    esc_flag = 1;                       /* devolver un ESC ya leido (lo usan las esperas) */
}

/* Devuelve 1 (y limpia la bandera) si se pulso ESC desde la ultima vez */
int kbd_esc(void)
{
    int r;
    kbd_poll();
    r = esc_flag;
    esc_flag = 0;
    return r;
}

int kbd_readline(char *buf, int max)
{
    int n = 0;
    esc_flag = 0;
    for (;;) {
        int c = kbd_getc();
        if (c == '\n') {
            vga_putc('\n');
            buf[n] = 0;
            return n;
        }
        if (c == '\b') {
            if (n > 0) {
                n--;
                vga_putc('\b');
            }
            continue;
        }
        if (((c >= 32 && c < 127) || c >= 160) && n < max - 1) {
            buf[n++] = (char)c;
            vga_putc((char)c);
        }
    }
}
