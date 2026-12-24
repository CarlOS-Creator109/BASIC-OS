/* kapi.h - interfaz entre el kernel y los modulos de /SYS (escritorio y apps)
 *
 * Los modulos son binarios planos enlazados a una direccion fija (ver mod.ld). El kernel los
 * carga desde "SYS:" y llama a mod_main(&api). No pueden enlazar con el kernel: todo lo que
 * necesitan lo reciben por esta tabla de punteros.
 *
 * Pantalla: coordenadas logicas (como PLOT); cada pixel logico es de 1x1, 2x2 o 3x3 pixeles
 * reales segun la pantalla. Los colores son indices del C64 (0-15) y 255 = transparente en las
 * capas. El texto es de 8x16 con la fuente VGA que esta en FONT_ADDR.
 *
 * Capas de framebuffer (layer()):  0 = FB0 terminal por defecto   1 = FB1 dibujo de programas
 *   2 = FB2 y 3 = FB3 libres para los programas, encima de todo   4 = plano del escritorio
 * Cada capa mide scr_w() x scr_h() bytes. Despues de dibujar se avisa con dirty() y se pinta con flush().
 *
 * Aplicaciones de ventana: un .APP con struct wapp. mod_main() la entrega con wm_publish() y
 * devuelve MOD_WINAPP; el escritorio crea la ventana y llama a sus funciones.
 */
#ifndef KAPI_H
#define KAPI_H

#define KAPI_VER 23
#define FONT_ADDR 0x6800            /* fuente 8x16: 16 bytes por caracter, 256 caracteres */

/* tipos de SOUND (los usa tambien el kernel) */
#define SND_SINE     0
#define SND_SQUARE   1
#define SND_TRIANGLE 2
#define SND_SAW      3
#define SND_KICK     4
#define SND_HIHAT    5
#define SND_SNARE    6
#define SND_DRUMKIT  7
#define SND_OFF      8

#define RAM_ALLOC   0
#define RAM_FREE    1
#define RAM_FREEALL 2
#define RAM_INFO    3
#define RAM_ALTO    6   /* como RAM_ALLOC pero desde arriba de la RAM (deja abajo lo que necesita BN); un kernel viejo da 0 */
#define RAM_TIENDA  5   /* v18: candado de la zona fija 0x9000000-0xB000000 ("TIENDA"). n = TND_*; who = quien */
#define TND_FREE    0   /*   la suelta (solo si es de who; who = 0 la suelta siempre) -> 0 */
#define TND_TAKE    1   /*   la toma para who -> 0x9000000, o 0 si la tiene otro (mismo who: vale, ya es suya) */
#define TND_OWNER   2   /*   quien la tiene -> puntero al nombre (como u64), o 0 si esta libre */
#define TND_GIVE    3   /*   pasa la zona de a (puntero a nombre, como u64) a who; si no era de a no hace nada -> 0 bien */

#define TASK_NEW       0
#define TASK_YIELD     1
#define TASK_SLEEP     2
#define TASK_EXIT      3
#define TASK_KILL      4
#define TASK_KILLRANGE 5
#define TASK_SELF      6

/* Una fila del gestor de audio (K->stream op 7): un proceso con sonido. ipa 0 = el sistema. */
#ifndef AUDIO_IPA_DEF
#define AUDIO_IPA_DEF
struct audio_ipa { unsigned ipa, rate, cola, pico; int gain; char nom[12]; };
#endif
#define TASK_COUNT     7

/* K->cpu() (v21): los nucleos del procesador (smp.c) */
#define CPU_COUNT      0                    /* -> cuantos nucleos trabajan (1 si es uno solo) */
#define CPU_MODE       1                    /* -> SMP_UNO, SMP_AYUDANTES o SMP_TODO */
#define CPU_SELF       2                    /* -> numero del nucleo donde corre quien pregunta */
#define CPU_RUN        3                    /* fn(arg, i) para i = 0..n-1 repartido entre todos; vuelve al acabar */
#define CPU_FONDO      4                    /* 0007: fn(arg, 0) en OTRO nucleo, sin esperar -> 1 mandado, 0 ocupado
                                             * (ya hay uno), -1 no hay otro nucleo (hazlo tu). Solo calcula, como CPU_RUN */
#define CPU_LISTO      5                    /* 0007: -> 1 si el de CPU_FONDO ya acabo (o no habia), 0 si sigue.
                                             * n != 0: esperar a que acabe (y cancelarlo si nadie lo habia tomado) */
#define SMP_UNO        1
#define SMP_AYUDANTES  2
#define SMP_TODO       3

/* v9: K->fsop: escribir en discos BFS (el sistema de archivos de BASIC-OS). spec = "HD0.1:/CARPETA/ARCHIVO".
 * v10: tambien FAT16 y FAT32 (con nombres largos); EXT4, CD y FAT12 son de solo lectura.
 * 0 = bien; < 0 = error (-7 solo lectura, -8 sin espacio, -9 ya existe, -10 carpeta no vacia,
 * -11 nombre no valido, -2 no existe, -5 error del disco) */
#define FSOP_WRITE     0    /* data[size] -> crea o reemplaza el archivo */
#define FSOP_MKDIR     1
#define FSOP_REMOVE    2    /* archivo o carpeta vacia */
#define FSOP_RENAME    3    /* spec2 = ruta nueva (mismo disco) */
#define FSOP_SPACE     4    /* data = unsigned long long[2]: bytes libres y totales */
#define FSOP_KIND      5    /* data = char[8]: "BFS", "FAT16"... del disco de spec */
#define FSOP_FORMAT    6    /* spec = "HD1.1:", data = etiqueta; segun el tipo en el MBR: 0xB0 BFS (con spec2 = "BOSFS",
                               BOSFS: v26), 0x0B/0x0C FAT32, 0x04/0x06/0x0E FAT16 (max 2 GB) */
/* v26 (64 bits): atributos de un archivo, solo en BOSFS. Texto UTF-8; el nombre, hasta 63 letras sin espacios ni '='.
 * -12 = no tiene ese atributo, -13 = ese disco no guarda atributos */
#define FSOP_ATTR_GET  7    /* spec2 = nombre, data[size] = donde dejarlo (sin 0 al final) -> largo del valor */
#define FSOP_ATTR_SET  8    /* spec2 = nombre, data[size] = valor; size 0 lo quita */
#define FSOP_ATTR_LIST 9    /* data[size] <- "NOMBRE=VALOR\n" de cada uno -> bytes (puede ser mas que size) */
#define FSOP_ATTR_COPY 10   /* copia los de spec a spec2 -> cuantos; -13 = tenia, y el destino no los guarda */
#define FSOP_FIND      11   /* spec = "HD0.1:", spec2 = "NOMBRE" o "NOMBRE=VALOR" (* = lo que sea) -> data[size] con una ruta por renglon */

/* v11: descriptores de archivo (f_open/f_read/f_write/f_seek/f_close). Cada descriptor lleva su
 * propia posicion, como en Unix: es la base para despues tener pipes y redireccion. */
#define O_RD    0
#define O_WR    1
#define O_RDWR  2
#define O_NEW   4                   /* crear o vaciar el archivo */
#define O_APP   8                   /* empezar a escribir al final */

#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

#define FDERR_BADF  -1              /* descriptor no valido / modo equivocado */
#define FDERR_NOENT -2              /* no existe */
#define FDERR_MANY  -3              /* demasiados abiertos */
#define FDERR_NOMEM -4              /* sin banco de RAM */
#define FDERR_BIG   -5              /* no cabe (por ahora 4 MB por descriptor) */
#define FDERR_IO    -6              /* fallo al escribir al cerrar */

#define BTN_LEFT   1
#define BTN_RIGHT  2
#define BTN_MIDDLE 4

/* teclas que devuelve poll() ademas de ASCII/CP437 */
#define KEY_UP    145
#define KEY_DOWN  17
#define KEY_LEFT  157
#define KEY_RIGHT 29
/* (kapi 12) teclas de edicion. 128-159 la consola no las pinta y INPUT las ignora */
#define KEY_HOME  130
#define KEY_END   131
#define KEY_PGUP  132
#define KEY_PGDN  133
#define KEY_DEL   134

typedef void (*kapi_dircb)(const char *name, unsigned int size, int isdir);

/* ---- aplicaciones de ventana ---- */
struct wctx {
    unsigned char *pix;             /* superficie de la zona interior: un indice de color por pixel */
    int stride;                     /* bytes por fila de la superficie */
    int w, h;                       /* tamano de la zona interior (cambia al redimensionar) */
    int sx, sy;                     /* posicion de la zona interior en la pantalla */
    int focus;                      /* 1 = es la ventana activa */
    void *priv;                     /* libre para la aplicacion */
    void *wm;                       /* del escritorio: no tocar */
    /* servicios del escritorio */
    void (*damage)(struct wctx *c, int x, int y, int w, int h);   /* repintar esa zona (coord. de la ventana) */
    void (*close)(struct wctx *c);
    void (*title)(struct wctx *c, const char *t);
    void (*launch)(const char *app);                              /* "TERMINAL" o un .APP */
    void (*run_basic)(const char *line);                          /* ejecuta en una terminal (la abre si hace falta) */
};

struct wapp {
    const char *title;
    int w, h;                       /* tamano inicial de la zona interior */
    int minw, minh;                 /* minimo al redimensionar */
    int resizable;
    void (*start)(struct wctx *c);
    void (*frame)(struct wctx *c);  /* unas 60 veces por segundo: animar y dibujar */
    void (*key)(struct wctx *c, int k);
    void (*mouse)(struct wctx *c, int x, int y, int btn, int prev);   /* coord. de la zona interior */
    void (*resize)(struct wctx *c); /* ya con c->w, c->h, c->pix nuevos */
    void (*stop)(struct wctx *c);
};

typedef void (*kapi_dirty_cb)(void *user, int x, int y, int w, int h);

struct wtk_api;                     /* sys/wtk.h */
struct kapi {
    unsigned ver;
    int  (*scr_w)(void);                              /* 0 si no hay modo grafico */
    int  (*scr_h)(void);
    int  (*poll)(void);                               /* tecla pendiente o 0; atiende el raton y el audio */
    void (*mouse)(int *x, int *y, int *btn);
    unsigned (*ms)(void);                             /* milisegundos desde el arranque */
    void (*sleep)(int ms);
    void (*sound)(int kind, int hz, int arg, int ms);
    int  (*drive_line)(int i, char *out);
    int  (*dir)(const char *spec, kapi_dircb cb);
    int  (*read)(const char *spec, char *buf, int max, unsigned *total);
    int  (*exec)(const char *name);                   /* carga un modulo de /SYS y devuelve el codigo de mod_main */
    int  (*load_basic)(const char *text, int n);      /* reemplaza el programa BASIC en memoria */
    int  (*esc)(void);                                /* 1 si se pulso ESC desde la ultima vez */
    unsigned (*seed)(void);
    /* capas */
    unsigned char *(*layer)(int n);
    void (*dirty)(int x, int y, int w, int h);
    void (*flush)(void);
    void *(*pool)(unsigned *bytes);                   /* memoria libre para superficies */
    void (*cursor)(int on);
    /* consolas de texto con su plano de PLOT (ventanas de terminal) */
    int  (*con_attach)(int id, unsigned char *txt, unsigned char *gfx, int stride, int cols, int rows,
                       kapi_dirty_cb cb, void *user);
    void (*con_detach)(int id);
    void (*con_resize)(int id, int cols, int rows);
    void (*con_putc)(int id, int ch);
    void (*con_select)(int id);                       /* a que consola va la salida de BASIC */
    void (*con_cursor)(int id, int on);
    void (*basic_run)(const char *line);              /* ejecuta una linea como si se hubiera escrito */
    int  (*basic_busy)(void);
    void (*set_tick)(void (*fn)(void));               /* se llama ~60 veces/s desde cualquier espera del kernel */
    void (*wm_publish)(const struct wapp *app);
    const struct wapp *(*wm_take)(void);
    /* video de texto y audio PCM (modulos de pantalla completa, fuera del escritorio) */
    int  (*vid)(int op, const unsigned char *chars, int w, int h);   /* 0 = iniciar (cols|filas<<16), 1 = cuadro, 2 = fin */
    int  (*pcm_play)(const void *adpcm, unsigned samples, unsigned rate);   /* ADPCM IMA 4 bits mono; 0 = sin tarjeta */
    void (*pcm_stop)(void);
    unsigned (*pcm_ms)(void);                          /* ms de PCM que ya sonaron */
    void (*print)(const char *s);                      /* escribe en la consola (fuera del escritorio) */
    void *(*map_mmio)(unsigned long long phys, unsigned size);   /* mapea un BAR PCI (sin cache) en 0..4 GB; NULL si no se puede */
    const char *args;                                  /* NET "texto": la cadena que escribio el usuario ("" si no hay) */
    /* entrada cruda (juegos de pantalla completa, p.ej. DOOM): scancodes set 1 y raton sin pasar por el escritorio
     *   op 0 = activar (el kernel deja de interpretar teclado y raton), op 1 = desactivar,
     *   op 2 = siguiente scancode (make/break, con prefijos E0/E1) o -1 si no hay,
     *   op 3 = raton: *a = dx, *b = dy acumulados desde la ultima vez (dy hacia abajo), devuelve botones (1 izq, 2 der, 4 centro) */
    int  (*rawin)(int op, int *a, int *b);
    /* flujo de audio en vivo: estereo s16 intercalado a 11025 Hz, mezclado con las voces por la tarjeta HDA/AC'97
     *   op 0 = iniciar (devuelve el IPA, > 0; 0 = no hay tarjeta), op 1 = empujar n cuadros desde data (devuelve cuantos entraron),
     *   op 2 = parar el MIO, op 3 = cuadros en cola sin sonar todavia, op 4 = tasa (n = Hz), op 5 = ganancia 1..16 (n; 6 por defecto)
     * (ver 15) cada programa tiene su propio flujo, con su tasa y su ganancia, y el kernel los mezcla: abrir o
     * parar el tuyo ya no le quita el sonido a los demas. Cada uno lleva un IPA (Identificacion de Proceso de
     * Audio): 00000 es el sistema (BEEP, SOUND, CD, .BVC) y los programas salen de 00001 en adelante.
     *   op 6 = ponerle nombre al mio (data = texto de hasta 11 letras) -> devuelve mi IPA
     *   op 7 = para el gestor: copia en data (struct audio_ipa *) la fila n (0 = el sistema) -> 1 si existe
     *   op 8 = cambiar la ganancia de otro: data = unsigned[2] { ipa, 0..16 } (0 = mudo) -> 1 si lo encontro
     *   op 9 = mi IPA (0 si no tengo flujo abierto) */
    int  (*stream)(int op, const void *data, unsigned n);
    /* discos por nombre ("HD0", "USB0"...):  op 0 = leer n sectores desde lba, 1 = escribir (solo discos de la BIOS),
     *   op 2 = tamano en sectores, op 3 = banderas (1 = unidad de arranque, 2 = se puede escribir, 4 = copia en RAM de la ISO live). 0 = bien; -1 = no existe */
    int  (*blk)(const char *name, int op, unsigned long long lba, unsigned n, void *buf);
    /* (ver 4) programa BASIC guardado con SAVE (el almacen del disco de arranque): copia su texto a buf.
     *   Devuelve los bytes (<= max) o < 0 si no existe. Lo usa PKG para subir programas al hub. */
    int  (*saved)(const char *name, char *buf, int max);
    /* (ver 5) para los programas compilados con bas2bin (tools/bas2bin): ejecutar una sentencia o evaluar una expresion
     * del interprete sin imprimir READY y sin tocar el programa que este corriendo. 0 = bien, -1 = error (ya impreso). */
    int  (*basic_do)(const char *stmt);
    int  (*basic_eval)(const char *expr, int *val);
    int  (*col)(void);                                 /* columna del cursor de texto en la consola actual */
    /* (ver 6) hueco de video en el escritorio: la app pinta ahi directo en el framebuffer (a todo color) y el compositor
     * no lo pisa. op 0 = poner (r = x,y,w,h en coordenadas de pantalla logicas; vuelve con el rectangulo en pixeles reales),
     * op 1 = quitar, op 2 = ya pinte (redibuja el cursor encima). Solo una a la vez; quitalo al perder el foco. */
    int  (*overlay)(int op, int *r);
    /* v7: bancos de RAM de 32 MB ("salto de RAM", ver ram.c). op = RAM_ALLOC (n bancos seguidos -> direccion o 0),
     * RAM_FREE (a = direccion), RAM_FREEALL (who = dueno), RAM_INFO (n: 0 total, 1 libres, 2 tamano, 3 fin de RAM)
     * v18: RAM_TIENDA, el candado de 0x9000000: TODO el que use esa zona fija (un .BIN de los de antes, PKG al bajar,
     * FORO, PLAY, SAY...) la toma antes y la suelta al terminar. Si la tiene otro, NO la usa: asi nunca se pisan. */
    unsigned long long (*ram)(int op, unsigned long long a, unsigned n, const char *who);
    /* v8: tareas cooperativas (ver task.c). TASK_NEW fn, arg, nombre -> numero; TASK_YIELD; TASK_SLEEP arg = ms;
     * TASK_EXIT; TASK_KILL arg = numero; TASK_KILLRANGE fn = desde, arg = hasta; TASK_SELF; TASK_COUNT */
    long (*task)(int op, void (*fn)(void *), void *arg, const char *name);
    /* v9: escribir en BFS; v10: tambien FAT16/32 (ver FSOP_*) */
    int (*fsop)(int op, const char *spec, const void *data, unsigned long long size, const char *spec2);
    /* v11: descriptores de archivo, al estilo de Unix. Cada uno guarda su posicion, asi que se puede
     * leer/escribir por tramos y moverse con f_seek. Es la base del modelo de E/S que despues permite
     * pipes y redireccion. Para cargar un archivo entero de un golpe sigue estando K->read. */
    int (*f_open)(const char *spec, int mode);          /* -> descriptor o FDERR_* */
    int (*f_read)(int fd, void *buf, int n);            /* bytes leidos, 0 = fin */
    int (*f_write)(int fd, const void *buf, int n);     /* bytes escritos */
    int (*f_seek)(int fd, int off, int whence);         /* SEEK_SET/CUR/END -> posicion nueva */
    int (*f_close)(int fd);                             /* vuelca al disco si hubo cambios */
    /* v12: tamano de la consola de texto actual (columnas y filas), para programas de pantalla completa */
    void (*con_size)(int *cols, int *rows);
    /* v12: pide un BREAK como si se pulsara ESC (el escritorio lo usa al cerrar con la X una ventana que corre BASIC) */
    void (*esc_raise)(void);
    /* v13: programas de la tienda REUBICABLES (binload.c): cada .BIN con tabla de reubicacion va a sus propios bancos.
     *   op 0: carga spec (del disco) o buf/len (de memoria) con dueno owner -> out[0] = base, out[1] = bytes prestados,
     *         out[2] = mod_main. Devuelve 0 listo, 1 = .BIN de los de antes (va a 0x9000000), <0 = MODERR_*
     *   op 1: lo suelta: quita sus tareas y devuelve sus bancos (out[0] = base, out[1] = bytes)
     *   op 2: su mod_main dio MOD_WINAPP: buf = la struct wapp de K->wm_take(), out = lo de op 0. Devuelve (como long) una
     *         copia de la wapp para wm_publish/abrir la ventana; al cerrarla el kernel quita sus tareas y sus bancos solo */
    long (*binload)(int op, const char *spec, const void *buf, unsigned len, const char *owner, unsigned long long *out);
    /* v14: forma del puntero del raton: 0 flecha, 1 <-> (borde derecho), 2 ^v (borde de abajo), 3 esquina (diagonal) */
    void (*cursor_shape)(int shape);
    /* v16: teclas CRUDAS para la ventana. El callback key() de una ventana solo recibe caracteres, y un
     * caracter no dice cuando sueltas la tecla: con eso un juego no puede ni andar, porque no sabe cuanto
     * rato tienes pulsada la W. Un programa que las quiera lo pide con wm_keys(1) (normalmente en su
     * start()) y, MIENTRAS TENGA EL FOCO, su key() recibe ademas scancodes marcados con WK_RAW:
     *     k = WK_RAW | scancode            tecla pulsada
     *     k = WK_RAW | WK_UP | scancode    tecla soltada
     *     mas WK_E0 si venia con el prefijo de las teclas extendidas (flechas, Ctrl derecho...)
     * Los caracteres de siempre siguen llegando igual, asi que un programa puede usar los dos. Nadie
     * pierde el teclado: el escritorio sigue recibiendo lo suyo. wm_keys(0) lo apaga; devuelve como queda. */
    int (*wm_keys)(int on);
    /* v17: dejar la maquina quieta para entregarsela a otro sistema (BASHTERM, Tiny Core): calla el sonido,
     * apaga el DMA de los dispositivos (sonido, USB, red) y devuelve el PIC/PIT a como los dejo la BIOS.
     * Despues de esto BOS ya no atiende nada: solo se llama justo antes de saltar. Devuelve cuantos
     * dispositivos tenian el DMA encendido. */
    int (*handoff_prep)(void);
    /* v19: WTK, el kit de ventanas, vive en el kernel: sys/wtk.h trae solo envoltorios que llaman aqui (ver wtk.h) */
    const struct wtk_api *wtk;
    int (*gui_active)(void);                /* v19: 1 si el escritorio esta abierto (DOOM se abre en ventana) */
    /* v20: colores 67-254 de la paleta (los del tema son 0-66). rgb = 0xRRGGBB. Se quedan aunque cambie el tema.
     * El escritorio pone ahi un cubo de color de 6x6x5 para fondos con foto y degradados. Devuelve cuantos puso. */
    int (*pal_set)(int first, int n, const unsigned *rgb);
    /* v20: estado de la red para el escritorio. op 0 -> bit 1 = hay tarjeta, bit 2 = ya hay IP (DHCP);
     * op 1 = BN avisa su IP (v = IP en orden de red, 0 = sin red). */
    int (*net_state)(int op, unsigned v);
    /* v21: varios nucleos. CPU_RUN reparte fn(arg, i), i = 0..n-1, entre todos los nucleos (tambien el que llama) y
     * vuelve cuando se acabaron todos. fn SOLO calcula: no debe llamar a K ni esperar nada. Ver KAPI.md. */
    long (*cpu)(int op, void (*fn)(void *, int), void *arg, int n);
    /* v22: abrir un archivo con una aplicacion. Quien lanza deja el argumento (set = la ruta, hasta 127 letras) y la
     * aplicacion lo recoge con set = 0, que lo devuelve y lo borra (0 si no habia). launch("C64.APP HD0.1:/C64/X.SID")
     * del escritorio hace las dos cosas: guarda lo que va despues del espacio y abre C64.APP. */
    const char *(*app_arg)(const char *set);
    /* v23 (CONFIG): tema(n, nombre, max) pone el tema n (y queda guardado en el disco); n = -1 solo pregunta. Devuelve
     * cuantos temas hay (-1 si n no existe) y deja en nombre el del tema puesto.
     * monitor(arg) con arg = "1280,720", "AUTO" o "BIOS": pide cambiar la resolucion. El escritorio lo ve con
     * monitor(0) != 0 y se cierra; el kernel aplica MONITOR (se guarda en el disco) y vuelve a abrir el escritorio.
     * vgpu(): 0 = no hay virtio-gpu (la resolucion la elige la BIOS), 1 = hay pero se usa VBE, 2 = activa. */
    int (*tema)(int n, char *nombre, int max);
    int (*monitor)(const char *arg);
    int (*vgpu)(void);
};

/* teclas crudas de una ventana (ver wm_keys) */
#define WK_RAW  0x10000     /* esto es un scancode del teclado, no un caracter */
#define WK_UP   0x20000     /* se solto; sin esta bandera, se pulso */
#define WK_E0   0x40000     /* venia con el prefijo E0 (flechas, teclado numerico, Ctrl/Alt derechos) */
#define WK_SC(k) ((k) & 0xFF)

/* codigos de retorno de mod_main */
#define MOD_OK       0      /* volver al escritorio / consola */
#define MOD_TERMINAL 1      /* reservado */
#define MOD_WINAPP   2      /* era una aplicacion de ventana: ver wm_publish() */

#endif
