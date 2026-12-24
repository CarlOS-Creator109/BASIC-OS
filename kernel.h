/* kernel.h - tipos, E/S de puertos y prototipos del kernel */
#ifndef KERNEL_H
#define KERNEL_H

typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned int   u32;
typedef signed int     i32;
typedef short          s16;
typedef unsigned long  size_t;
typedef unsigned long long u64;

#define NULL ((void *)0)

#ifdef __x86_64__
#define BITS_STR "64-BIT"
#else
#define BITS_STR "32-BIT"
#endif

static inline void outb(u16 port, u8 v)
{
    __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(port));
}

static inline u8 inb(u16 port)
{
    u8 r;
    __asm__ volatile("inb %1, %0" : "=a"(r) : "Nd"(port));
    return r;
}

/* bootinfo: lo deja stage2.asm en 0x6000 */
struct bootinfo {
    u32 magic;                          /* 'PCBI' */
    u16 w, h, pitch;                    /* modo grafico VBE */
    u8  bpp, gfx;                       /* gfx = 1 si hay framebuffer */
    u32 fb;                             /* direccion fisica del framebuffer */
    u8  rs, rp, gs, gp, bs, bp;         /* tamano/posicion de los canales R, G, B */
    u16 e820n;                          /* entradas del mapa de memoria */
    u16 extkb;                          /* KB sobre 1 MB segun INT 15h/88h */
} __attribute__((packed));

struct e820 {
    u64 base, len;
    u32 type, attr;                     /* type 1 = RAM utilizable */
} __attribute__((packed));

#define BOOTINFO   ((const struct bootinfo *)0x6000)
#define E820_TABLE ((const struct e820 *)0x6020)

static inline u64 rdtsc(void)
{
    u32 lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((u64)hi << 32) | lo;
}

/* lib.c */
void  *memset(void *dst, int c, size_t n);
void  *memcpy(void *dst, const void *src, size_t n);
void  *memmove(void *dst, const void *src, size_t n);
int    memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);

/* vga.c */
void vga_init(void);
void vga_clear(void);
/* Cuanto se queda la pantalla de carga despues de estar todo listo, en milisegundos. Es espera pura:
 * bajalo a 0 si quieres que arranque de golpe, subelo si quieres leer los mensajes. Una tecla la salta. */
#define SPLASH_MS 1500

void vga_splash(int pct, const char *msg);
void vga_splash_navidad(int si);         /* 0008: el logo con gorro (antes del primer vga_splash) */
void vga_splash_end(void);
void vga_splash_tick(void);              /* repinta un cuadro de la bandera (si ya pasaron 40 ms) */
void vga_splash_wait(int min_ms);        /* mantiene la pantalla de carga al menos min_ms; una tecla la salta */
int  vga_eegs(void);                     /* EEGS: la bandera otra vez, con TODOS los mensajes (0 = sin graficos) */
int  vga_eegs_total(void);               /* cuantos mensajes hay */
const char *vga_eegs_msg(int i);         /* el mensaje i (0 si no existe) */
int vga_vid(int op, const unsigned char *chars, int w, int h);
void vga_putc(char c);
void vga_puts(const char *s);
void vga_setcolor(int fg, int bg);
void vga_set_fg(int c);
void vga_set_bg(int c);
void vga_set_border(int c);
int  vga_get_fg(void);
int  vga_get_bg(void);
int  vga_get_border(void);
int  vga_col(void);
int  vga_row(void);
int  vga_cols(void);
int  vga_rows(void);
extern int g_io_prog;
extern int io_in_pump;
void io_pump(void);
unsigned long kbd_lag_ra(int which);
void kbd_gui_get(unsigned *n, unsigned *avg10, unsigned *mx, unsigned *slow);
void kbd_lag_get(unsigned *mx, unsigned *n50, unsigned *n200, unsigned *calls, int reset);
int  vga_set_scale(int s);                 /* LETRA: 0 automatico, 1..4 */
int  vga_is_gfx(void);
int  vga_width(void);
int  vga_height(void);
int  vga_bpp(void);
void vga_cursor_show(int on);
void vga_mouse(int dx, int dy, int buttons);
int  vga_mouse_get(int what);          /* 0 = x, 1 = y (px logicos), 2 = botones */
int  vga_main_w(void);                 /* tamano de la consola del kernel (no el de la ventana actual) */
int  vga_main_h(void);
int  vga_gfx_w(void);
int  vga_gfx_h(void);
void vga_plot(int x, int y, int c);
void vga_hline(int x1, int x2, int y, int c);
int  vga_rect_bytes(int w, int h);           /* BMG: guardar/restaurar debajo de un sprite y pintarlo */
void vga_rect_get(int x, int y, int w, int h, u8 *buf);
void vga_rect_set(int x, int y, int w, int h, const u8 *buf);
void vga_sprite(int x, int y, int w, int h, const u8 *pix, int stride);
int  bmg_api(int op, int a, int b, int c, const char *s);   /* bmg.c */
int  kbd_held(int code);                     /* kbd.c: 1 si la tecla esta apretada ahora */
int  vga_gui(int on);                   /* 0 = bien; <0 = sin memoria para las capas */
int  vga_gui_active(void);
void vga_locate(int col, int row);

/* geometria del framebuffer real, para el compositor (fb.c) */
struct vgeom {
    volatile u8 *fb;
    u32 pitch, bpp;
    int x0, y0, scale, w, h;            /* w x h = area logica (la de PLOT) */
    u32 pal[256];                       /* 0-15 C64, 16-254 tema, 255 transparente */
};
void vga_geom(struct vgeom *g);
int  vga_fuente(int on);
int  vga_font_set(const u8 *d, int n);      /* carga /SYS/FONT.BIN; <0 si el archivo no vale */

/* Capa de encima de la consola (vga.c). NO es una segunda terminal: sin cursor, sin scroll, sin
 * saltos de linea. Un plano de celdas que tapa el texto donde hay algo; glifo 0 = transparente.
 * Para que los programas dibujen sin pelearse con lo que el BASIC escribe debajo. */
int  vga_capa(int on);                                  /* encender/apagar; <0 si no hay sitio */
int  vga_capa_put(int r, int c, unsigned g, int fg, int bg);  /* glifo 0 = borrar esa celda */
void vga_capa_limpia(void);                    /* fuente del logo: 1 on, 0 off, -1 solo preguntar */
void fb_repal(void);
int  vga_pal_set(int first, int n, const unsigned *rgbv);   /* kapi v20 */
void vga_borde(u32 c);                                      /* 0008: anillo de la pantalla (0xRRGGBB; todo unos = el del tema) */
int  net_state(int op, unsigned v);                         /* kapi v20 */
/* smp.c: varios nucleos (kapi v21) */
int  cpu_self(void);
int  smp_cpus(void);
int  smp_mode_now(void);
void smp_init(int mode);
void smp_park(void);
void smp_fix_gs(void);
int  smp_line(int i, char *o);
long cpu_api(int op, void (*fn)(void *, int), void *arg, int n);
void lapic_eoi(void);
int  bkl_try(void);
void bkl_enter(void);
void bkl_leave(void);
int  bkl_drop(void);
void bkl_restore(int d);
int  bkl_get_depth(void);
void bkl_set_depth(int d);                        /* el tema cambio: recargar la paleta del compositor */

/* temas de color (vga.c) */
int  vga_temas(void);                       /* cuantos hay */
int  vga_tema_n(void);                      /* cual esta puesto */
int  vga_tema(int n);                       /* cambiarlo; -1 si n no vale */
const char *vga_tema_nombre(int n);
int  vga_tema_fondo(void);                  /* indice de color para el fondo del escritorio */

/* consolas adicionales (ventanas de terminal): cada una con su cuadricula de texto y su plano de PLOT */
typedef void (*con_dirty_fn)(void *user, int x, int y, int w, int h);
int  vga_con_attach(int id, u8 *txt, u8 *gfx, int stride, int cols, int rows, con_dirty_fn cb, void *user);
void vga_con_detach(int id);
void vga_con_select(int id);
void vga_con_resize(int id, int cols, int rows);
void vga_con_putc(int id, int ch);
void vga_con_cursor(int id, int on);

/* fb.c: capas y compositor */
int   fb_open(void);
void  fb_close(void);
u8   *fb_layer(int n);
void *fb_pool(unsigned int *bytes);
void  fb_dirty(int x, int y, int w, int h);
void  fb_flush(void);
void  fb_present(int x, int y, int w, int h);
int   fb_overlay(int op, int *r);
void  fb_cursor_show(int show);
void  fb_cursor_move(int x, int y);
void  fb_cursor_shape(int shape);

/* bios.c: INT 13h desde modo largo */
struct bregs { u16 ax, bx, cx, dx, si; };
#define BOUNCE_BUF 0x80000              /* buffer de rebote bajo 1 MB (64 KB) */
#define BOUNCE_SEG 0x8000
int bios_int13(struct bregs *r);

/* blk.c: dispositivos de bloques (discos y disqueteras de la BIOS, lectoras USB) */
struct blk;
typedef int (*blk_read_fn)(struct blk *b, u64 lba, int n, void *buf);
/* Comando SCSI/MMC (CDB de 6 a 12 bytes) con datos de entrada. 0 = bien */
typedef int (*blk_scsi_fn)(struct blk *b, const u8 *cdb, int cdblen, void *data, int dlen);
struct blk {
    char name[8];                       /* FD0, HD0, CD0... */
    int  bios;                          /* numero de unidad de la BIOS (o -1) */
    int  boot;                          /* 1 = unidad de la que arrancamos */
    int  edd;                           /* 1 = INT 13h extendido */
    u32  bps;                           /* bytes por sector (512, 2048) */
    u64  sectors;
    u32  cyls, heads, spt;              /* geometria CHS (disquetes / sin EDD) */
    blk_read_fn rd;                     /* lectura propia (USB/ATAPI); NULL = BIOS */
    blk_scsi_fn scsi;                   /* comandos SCSI (lectoras de CD); NULL = no */
    void *priv;
    u8  *ram;                           /* ISO live: el disco entero copiado a RAM (lee y escribe aqui) */
    blk_read_fn nat;                    /* lectura nativa (ahci.c) en vez de la BIOS; NULL = BIOS */
    int (*natw)(struct blk *b, u64 lba, int n, const void *buf);   /* y escritura nativa; NULL = BIOS */
};
int  blk_count(void);
struct blk *blk_get(int i);
int  blk_find(const char *name, int len);
int  blk_read(struct blk *b, u64 lba, int n, void *buf);   /* 0 = bien */
int  blk_write(struct blk *b, u64 lba, int n, const void *buf);
int  blk_live(void (*prog)(int pct));
struct blk *blk_boot_ram(void);          /* la de arranque si esta en RAM (live), si no 0 */   /* arranque desde la ISO live: copia el disco a RAM. 1 = si */
int  blk_api(const char *name, int op, u64 lba, unsigned n, void *buf);
int  blk_cache(int op, char *out);       /* CACHE: 0 estado, 1 vaciar, 2 apagar, 3 encender -> linea en out */
int  blk_read_bios(struct blk *b, u64 lba, int n, void *buf);   /* siempre por la BIOS (ahci.c compara con esto) */
int  blk_write_bios(struct blk *b, u64 lba, int n, const void *buf);
int  blk_ocupado(void);                  /* 64 bits: hay un blk_read/blk_write a medias */
void perf_panico(u64 rip, u64 rsp);     /* ERROR GRAVE: nombres de funcion (perf.c) */
void perf_precarga(void);                /* KSYMS.TXT a la RAM al arrancar */
void panico_puts(const char *t);         /* irq.c: a la pantalla y al puerto serie */
void vga_panico(void);                   /* vga.c: pantalla morada limpia, sin escritorio ni capas */
void smp_panico(void);                   /* smp.c: parar los demas nucleos */
u8  *blk_cache_zona(void);               /* 128 KB al final del banco de la cache (tablas y bufer de ahci.c) */
int  ahci_activar(u8 *zona);             /* DISCO AHCI: engancha los discos que coincidan; -> cuantos (<0: no) */
void ahci_apagar(void);                  /* DISCO BIOS */
int  ahci_estado(u64 *v);                /* -> discos con AHCI, o -1 si esta apagado; v[4], ver ahci.c */
int  ahci_escrituras(int probar, u32 cfg);   /* DISCO AHCI ESCRIBE: -> discos que escriben por AHCI */
int  ahci_flush(struct blk *b);         /* que el disco vacie su cache (0 = bien, o no hay como pedirlo) */
extern char ahci_diag[200];              /* por que no engancho */
void blk_add(struct blk *b);            /* alta de un dispositivo (USB) */
int  blk_line(int i, char *out);
#ifdef __x86_64__
u32  reloj_utc(void);                    /* user.c: la hora de la placa en UTC, segundos desde 1970 */
int  reloj_utc_resta(void);              /* kernel.c: segundos que hay que restar al reloj de la placa para tener UTC */
#endif

/* mouse.c */
void mouse_init(void);
void mouse_byte(u8 b);
void mouse_raw_mode(int on);
int  mouse_raw_get(int *dx, int *dy);

/* ram.c: bancos de RAM de 32 MB */
void ram_init(void);
/* ---- mapa de la memoria alta, en un solo sitio ----
 * Debajo de los bancos hay zonas talladas a mano, cada una en el .c de su dueno. La suma de lo que
 * piden es MAS que el espacio que hay, asi que no se pisan solo porque los que no caben juntos nunca
 * corren juntos (DOOM y PLAY son de pantalla completa). Lo unico que SI crece segun la pantalla es el
 * pool de fb.c, y por eso tiene un techo propio: sin el, a 1920x1080 con varias ventanas abiertas las
 * superficies del escritorio se metian en DOOM.BIN, en BN.BIN y en el monticulo de iPXE.
 *
 *   0x0700000  NET.BIN (iPXE), hasta 0xF00000                  sys/net.c
 *   0x1000000  capas del framebuffer y superficies de ventanas  fb.c  <- hasta FB_POOL_TOP
 *   0x4000000  DOOM.BIN / BN.BIN (nunca a la vez)               sys/doomapp.c, sys/bnapp.c
 *   0x4100000  monticulo de las descargas de iPXE               tools/net/overlay/.../basicos.c
 *   0x4200000  monticulo, metadatos y WAD de DOOM               sys/doom.c
 *   0x6000000  copia de la pantalla de PLAY                     sys/play.c
 *   0x6400000  copia de la pantalla de DOOM                     sys/doom.c
 *   0x7000000  COSMOS.BIN (ventana, se queda residente)         sys/cosmosapp.c
 *   0x8000000  tablas y buffer de video de PLAY                 sys/play.c
 *   0xA000000  buffers de SAY (dentro del banco TIENDA)         sys/say.c
 *   RAM_BANK_BASE  bancos de 32 MB que reparte el kernel        ram.c (K->ram)
 *
 * Lo que pida un banco con K->ram nunca choca con nada de arriba: eso es lo que hay que usar en el
 * codigo nuevo en vez de anadir otra direccion fija a esta lista. */
#define FB_POOL_TOP   0x4000000ull      /* fb.c no reparte de aqui para arriba (empieza DOOM/BN/iPXE) */
#define RAM_BANK_BASE 0x9000000ull      /* ram.c reparte de aqui al final de la RAM */

u64  ram_api(int op, u64 a, unsigned n, const char *who);
u64  ram_alloc_alto(unsigned n, const char *who);   /* RAM_ALLOC desde arriba: deja los bancos bajos para DMA */
int  ram_line(int i, char *out);
/* perf.c: PERFIL */
void perf_tick(u64 rip, u64 cs, int cpu);
void perf_bios(u64 ms);
int  perf_start(void);
int  perf_line(int i, int n_top, char *out);
int  ram_ok(u64 addr);

/* fd.c - descriptores de archivo (ver kapi.h: O_*, SEEK_*, FDERR_*) */
int fd_open(const char *spec, int mode);
int fd_read(int fd, void *buf, int n);
int fd_write(int fd, const void *buf, int n);
int fd_seek(int fd, int off, int whence);
int fd_close(int fd);

/* user.c: ring 3 (programas ELF con su espacio de direcciones y NPA) */
int  user_run(const char *spec, const char *args);   /* 0 bien, <0 error */
int  npa_line(int i, char *out);
void user_inline(int on);                   /* 1 = el siguiente programa de ring 3 escribe en esta consola */

/* task.c: tareas cooperativas */
void task_yield(void);
int  task_others_ready(void);            /* task.c: hay otra tarea lista (para el reloj) */
void task_preempt(void);
void irq_init(void);                     /* irq.c: interrupciones, reloj a 1000 Hz, preempcion */
int  irq_active(void);
void cpu_idle(void);                     /* espera la siguiente interrupcion (hlt) */
u64  irq_bios_enter(void);
void irq_bios_leave(u64 st);
void irq_shutdown(void);
extern char g_tienda[16];               /* el ultimo programa de la tienda en 0x9000000 (RUNBIN): para la pantalla de error */
extern volatile u64 irq_ticks;           /* milisegundos desde irq_init() (solo 64 bits) */
long task_api(int op, void (*fn)(void *), void *arg, const char *name);
int  task_line(int i, char *out);
unsigned plat_ms_now(void);             /* kernel.c */

/* kbd.c */
void kbd_poll(void);
int  kbd_getc(void);
int  kbd_esc(void);
void kbd_esc_again(void);
int  kbd_inkey(void);
int  kbd_rawin(int op, int *a, int *b);     /* entrada cruda (ver kapi.h) */
void kbd_inject(u8 c);
int  kbd_readline(char *buf, int max);
void kbd_set_blink(u64 cycles);
#define KB_ES 0
#define KB_LA 1
#define KB_US 2
#define KB_COUNT 3
void kbd_set_layout(int l);
int  kbd_get_layout(void);
const char *kbd_layout_name(int l, int longname);

/* pci.c */
u32 pci_read32(int bus, int dev, int fn, int off);
void pci_write32(int bus, int dev, int fn, int off, u32 v);
int pci_find(int class, int sub, int prog, int nth, int *bus, int *dev, int *fn);
int pci_stop_dma(void);                 /* apaga el DMA de todo (menos pantalla y puentes): antes de BASHTERM */
void *map_mmio(u64 phys, u32 size);   /* mmio.c */
const char *ram_owner(u64 addr, u64 *start);   /* ram.c */
void ram_tienda_reset(void);                    /* ram.c: suelta el candado de 0x9000000 (tras un fallo) */
long bin_api(int op, const char *spec, const void *buf, unsigned len, const char *owner, unsigned long long *out);   /* binload.c */
/* vgpu.c: virtio-gpu (QEMU -vga virtio): cualquier resolucion */
int  vgpu_present(void);
int  vgpu_active(void);
void vgpu_pref(int *w, int *h);                 /* lo que pide la ventana de QEMU */
void vgpu_tick(void);                           /* irq.c, cada ms */
void vgpu_dirty(int x, int y, int w, int h);    /* pixeles reales que cambiaron */
void vgpu_raw(int on);                          /* un programa pinta directo a pantalla completa */
void vgpu_flush_now(void);                      /* la imagen entera ya (pantalla de error) */
int  vgpu_set_mode(int w, int h);               /* 0 = bien, -1 no hay, -2 sin RAM, -3 no se pudo */
void delay_ms(int ms);                /* kernel.c */
void plat_sleep(int ms);
unsigned int plat_seed(void);            /* kernel.c: semilla con el reloj y el TSC */

/* ---- consolas virtuales (F1 = BASIC de anillo 0, F2 = BASIC de anillo 3) ---- */
int  kbd_vc_req(void);                   /* que consola se pidio: 0, 1 o -1 si ninguna */
extern void (*g_vc_tick)(void);          /* lo pone kernel.c: atiende el cambio desde el sondeo del teclado */
int  vga_vc_open(void);                  /* prepara la consola del BASIC de anillo 3 */
void vga_vc_select(int which);           /* 0 = la del kernel, 1 = la de anillo 3 */
int  vga_vc_current(void);
int  vga_vc_ready(void);
int  user_suspended(void);               /* user.c: hay procesos de anillo 3 vivos y en pausa */
int  user_resume(void);                  /* les devuelve el turno hasta que acaben o se vuelva a F1 */
void user_leave(void);                   /* F1 estando el anillo 3 delante: que ceda */

/* ---- superficie de graficos del BASIC de anillo 3 (un byte por pixel, 255 = transparente) ---- */
int      vga_gfx3_setup(u8 *buf, int *w, int *h);
unsigned vga_gfx3_bytes(void);
void     vga_gfx3_blit(int x, int y, int w, int h);
void usb_probe(void);
void atapi_probe(void);               /* atapi.c: lectoras ATAPI IDE */                 /* usb.c: da de alta las unidades USB con blk_add() */
int pci_line(int i, char *out);

/* sysinfo.c */
void sysinfo_print(void);

#endif
