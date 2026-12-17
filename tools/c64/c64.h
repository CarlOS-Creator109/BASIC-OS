/* c64.h - emulador de Commodore 64 de BASIC-OS (C64.BIN). Nucleo portable: no usa libc ni el kernel, asi que se
 * prueba igual en Linux (tools/c64/c64test.c) que dentro de BOS (sys/c64app.c).
 *
 * Que emula: CPU 6510 (todos los opcodes oficiales, modo decimal y los ilegales comunes), la memoria con sus bancos
 * (puerto $01), VIC-II PAL por lineas (texto, bitmap, multicolor, ECM, sprites con prioridad y choques, IRQ de raster,
 * lineas malas), las dos CIA (teclado, joystick, timers, TOD, IRQ y NMI) y el SID (c64sid.c: 3 voces con sus 4
 * ondas y combinaciones, ADSR como el chip, sync, ring, filtro de 12 dB; todo con enteros). La salida es una imagen de 384x272 con los 16 colores del C64 (los mismos indices que la paleta de BOS).
 *
 * ROMs: las de MEGA65 Open ROMs (LGPL-3.0, tools/c64/roms) de serie; las originales si el usuario las pone. */
#ifndef C64_EMU_H
#define C64_EMU_H

typedef unsigned char  c64u8;
typedef unsigned short c64u16;
typedef unsigned int   c64u32;

#define C64_W 384                       /* 320 + bordes de 32 */
#define C64_H 272                       /* 200 + bordes de 36 */
#define C64_LINES 312                   /* PAL */
#define C64_CYCLES 63                   /* ciclos por linea */
#define C64_FRAME_CYC (C64_LINES * C64_CYCLES)

struct c64cia {
    c64u8 pra, prb, ddra, ddrb;
    c64u16 ta, tb, la, lb;              /* contador y latch */
    c64u8 cra, crb;
    c64u8 icr_data, icr_mask;
    c64u8 tod[4], tod_latch[4], tod_alarm[4];
    int tod_latched, tod_stopped, tod_div;
    c64u8 sdr;
};

struct c64 {
    /* CPU */
    c64u16 pc;
    c64u8 a, x, y, sp, p;
    int nmi_line, nmi_prev, jammed;
    long long cycles;
    /* memoria */
    c64u8 ram[65536];
    c64u8 color[1024];
    const c64u8 *basic, *kernal, *chargen;
    c64u8 port_ddr, port_dat;           /* $00/$01 */
    /* VIC-II */
    c64u8 vic[64];
    int raster, irq_raster;
    int vcbase, vc, rc, display;
    c64u8 vmline[40], cline[40];        /* linea de pantalla leida en la linea mala */
    c64u8 vic_irq;                      /* $D019 sin el bit 7 */
    c64u8 sprite_mc[8];
    /* CIA y SID */
    struct c64cia cia1, cia2;
    c64u8 sid[32];
    /* entrada */
    c64u8 keymat[8];                    /* columna (bit de PA) -> filas pulsadas (bit de PB) */
    c64u8 joy1, joy2;                   /* bits 0-4: arriba, abajo, izq, der, disparo (1 = pulsado) */
    int restore;
    /* salida */
    c64u8 *fb;                          /* C64_W * C64_H, indices 0-15 */
    int frame;
    /* sonido (c64sid.c): las escrituras al SID de este cuadro, con su ciclo, para sonar en su momento */
    struct c64sid_voz {
        unsigned long long acc;         /* acumulador de 24 bits, con 16 de fraccion */
        unsigned lfsr;                  /* ruido */
        int env, estado, cnt, expcnt;   /* ADSR: nivel 0-255, 0 ataque / 1 decaimiento / 2 relajacion */
        int gate, msb_sube;
    } sv[3];
    int sf_lp, sf_bp;                   /* filtro */
    c64u8 sreg[32];                     /* registros tal como los ve el sintetizador */
    struct { unsigned cyc; c64u8 reg, val; } slog[4096];
    int slog_n, slog_pend;
    long long frame_cyc0;
};

void c64_init(struct c64 *c, const c64u8 *basic, const c64u8 *kernal, const c64u8 *chargen, c64u8 *fb);
void c64_reset(struct c64 *c);
void c64_frame(struct c64 *c);                         /* corre un cuadro PAL (312 lineas) y lo pinta en fb */
void c64_key(struct c64 *c, int col, int row, int down); /* tecla de la matriz */
int  c64_key_ascii(int ch, int *col, int *row, int *shift); /* tecla para un caracter (1 si la hay) */
int  c64_load_prg(struct c64 *c, const c64u8 *d, int n); /* mete un .PRG en memoria (como LOAD"X",8,1) */
c64u8 c64_peek(struct c64 *c, int a);
void c64_poke(struct c64 *c, int a, int v);
/* ---- reproductor de .SID (c64psid.c): PSID v1-v4 y RSID ---- */
struct c64psid {
    char nombre[33], autor[33], publicado[33];
    int rsid, version, canciones, inicial;
    c64u16 carga, init, play;
    c64u32 velocidad;                   /* bit n = cancion n+1 va con la CIA (si no, 50 Hz) */
    const c64u8 *datos;                 /* lo que va a la RAM (sin la cabecera ni la direccion) */
    int ndatos;
    /* estado mientras suena */
    int cancion, cia;                   /* la que suena (1..) y si va con la CIA */
    unsigned acc;                       /* ciclos hasta la proxima llamada a play */
};
/* lee la cabecera; 0 = bien, -1 = no es un .SID (o esta roto). Los datos se quedan donde estan: no los liberes. */
int c64_psid_open(const c64u8 *d, int n, struct c64psid *p);
/* empieza la cancion n (1..canciones): reinicia el C64, carga y llama a init. Las RSID arrancan el C64 de verdad
 * (hacen falta las ROMs); las PSID solo necesitan el KERNAL para las rutinas que usen. */
void c64_psid_cancion(struct c64 *c, struct c64psid *p, int n);
/* un cuadro (1/50 s) de musica: llama a play las veces que tocan. Despues, c64_sid_render() como siempre. */
void c64_psid_cuadro(struct c64 *c, struct c64psid *p);

/* sonido del ultimo cuadro: n muestras mono (n = muestras por segundo / 50, p. ej. 882 a 44100 Hz). Llamarla
 * despues de cada c64_frame; si no se llama, el SID sigue igual (mudo) sin perder el estado. */
void c64_sid_render(struct c64 *c, short *out, int n);

/* matriz: columnas (PA0-7) x filas (PB0-7) */
#define C64K(col, row) ((col) * 8 + (row))
enum {
    C64K_DEL = C64K(0,0), C64K_RETURN = C64K(0,1), C64K_RIGHT = C64K(0,2), C64K_F7 = C64K(0,3), C64K_F1 = C64K(0,4),
    C64K_F3 = C64K(0,5), C64K_F5 = C64K(0,6), C64K_DOWN = C64K(0,7),
    C64K_LSHIFT = C64K(1,7), C64K_RSHIFT = C64K(6,4), C64K_HOME = C64K(6,3), C64K_CTRL = C64K(7,2),
    C64K_SPACE = C64K(7,4), C64K_CBM = C64K(7,5), C64K_STOP = C64K(7,7), C64K_LEFTARROW = C64K(7,1),
    C64K_UPARROW = C64K(6,6), C64K_POUND = C64K(6,0)
};

#endif
