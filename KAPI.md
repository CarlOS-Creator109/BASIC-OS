# Kapi — la ABI de BASIC-OS

**Kapi** es la interfaz entre el kernel y los módulos (apps de ventana, programas de pantalla
completa, drivers, BN, DOOM…). Un módulo **no enlaza con el kernel**: todo lo que necesita lo recibe
por una tabla de punteros, el `struct kapi`. Esa tabla es la única puerta al sistema.

```c
#include "kapi.h"

int mod_main(const struct kapi *K)
{
    K->print("hola\n");
    return MOD_OK;
}
```

El kernel carga el módulo (PCBM plano o ELF, ver `ELF-LOADER.md`), y llama a `mod_main(&kapi)`.
Dentro no hay libc: nada de `printf`, `malloc`, `memcpy`… solo `K`. Si necesitas memoria, pídela con
`K->ram`. Si necesitas copiar bytes, escribe tu propio bucle.

**Versión actual: `KAPI_VER 21`** (campo `K->ver`). Los campos se agregan al final entre versiones;
los viejos no se mueven, así que un módulo viejo sigue cargando. Comprueba `K->ver >= N` antes de usar
algo de una versión nueva.

| Versión | Qué agregó |
|---|---|
| 7 | `K->ram`: bancos de RAM de 32 MB |
| 8 | `K->task`: tareas |
| 9 / 10 | `K->fsop`: escribir en BFS / también en FAT16 y FAT32 |
| 11 | `K->f_open`... : archivos por descriptor |
| 12 | tamaño de la consola, BREAK desde fuera, más teclas (`KEY_HOME`...) |
| 13 | `K->binload`: programas reubicables en RAM dinámica |
| 14 | `K->cursor_shape` |
| 15 | `K->stream` ops 6-9: audio por procesos (IPA) |
| 16 | `K->wm_keys`: teclas crudas en una ventana |
| 17 | `K->handoff_prep`: dejar la máquina quieta antes de saltar a Linux |
| 18 | `RAM_TIENDA`: candado de la zona fija 0x9000000 |
| 19 | `K->wtk` (WTK en el kernel) y `K->gui_active` |
| 20 | `K->pal_set` (colores 67-254) y `K->net_state` |
| 21 | `K->cpu`: varios núcleos |
| 22 | `K->app_arg`: abrir un archivo con una aplicación |

**Varios núcleos (v21).** Con el modo SMP (`NUCLEOS SMP`), las tareas de un programa pueden correr al mismo tiempo en
núcleos distintos. Las llamadas a `K` son seguras desde cualquier núcleo (pasan por el candado del kernel), pero los datos
de tu programa que compartan dos tareas ya no se turnan solos: protégelos tú (`__atomic_*` de gcc, o una bandera).

## Programas reubicables: `K->binload` *(v13)*

`long binload(int op, const char *spec, const void *buf, unsigned len, const char *owner, unsigned long long *out)`

Carga un `.BIN` de la tienda (PCBM enlazado a 0x9000000) en bancos de RAM dinámica, como un ELF PIE. Solo funciona si el
`.BIN` lleva la tabla de reubicación que añade `tools/mkreloc`; si no, devuelve 1 y hay que usar el camino viejo (0x9000000).

| `op` | Qué hace |
|---|---|
| 0 | Carga. `spec` = ruta de archivo, o `buf`/`len` = imagen ya en memoria. `owner` = nombre que sale en `RAM`. Devuelve `0` listo (`out[0]`=base, `out[1]`=bytes, `out[2]`=entrada para llamar con `K`), `1` = `.BIN` viejo sin tabla, `<0` = `MODERR_*`. |
| 1 | Libera: mata las tareas del programa (`TASK_KILLRANGE`) y devuelve sus bancos. `out[0]`/`out[1]` = base/bytes. |
| 2 | Adopta una ventana: dado el `wapp` de `wm_take()` (en `buf`), devuelve otro `wapp` cuyo `stop` termina las tareas, llama al `stop` del programa y libera los bancos. Úsalo cuando `mod_main` devuelve `MOD_WINAPP`. |

Límites: la base debe quedar bajo 2 GB (los inmediatos son de 32 bits con signo, `-mcmodel=small`), máximo 64 bancos de 32 MB.
Dentro del programa no cambia nada: `__mod_base` marca su inicio y la libc arma su heap a partir de ahí.

## Forma del puntero: `K->cursor_shape` *(v14)*

`void cursor_shape(int shape)`: `0` flecha, `1` ↔ (borde derecho), `2` ↕ (borde de abajo), `3` esquina diagonal. El escritorio la usa al pasar sobre
el borde o la esquina de una ventana redimensionable y mientras se arrastra; un programa de pantalla completa puede usarla para sus propias zonas.
Los punteros de redimensionar tienen el punto caliente en el centro; la flecha, en la punta.

## Audio por procesos: `K->stream` ops 6-9 *(v15)*

Cada programa tiene su propio flujo (su tasa y su ganancia) y el kernel los mezcla; abrir o parar el tuyo no le quita el
sonido a los demás. Cada flujo lleva un IPA (Identificación de Proceso de Audio): `00000` es el sistema, los programas
salen de `00001` en adelante. `op 0` ahora devuelve tu IPA (`> 0`; `0` = no hay tarjeta).

| `op` | Qué hace |
|---|---|
| 6 | Ponerle nombre a tu flujo (`data` = texto de hasta 11 letras). Devuelve tu IPA. |
| 7 | Para un gestor (MEZCLA): copia en `data` (`struct audio_ipa *`) la fila `n` (0 = el sistema). `1` si existe. |
| 8 | Cambiar la ganancia de otro: `data` = `unsigned[2] { ipa, 0..16 }` (0 = mudo). `1` si lo encontró. |
| 9 | Tu IPA (`0` si no tienes flujo abierto). |

## Teclas crudas en una ventana: `K->wm_keys` *(v16)*

`int wm_keys(int on)`: el callback `key()` de una ventana solo recibe caracteres, y un carácter no dice cuándo sueltas la
tecla. Con `wm_keys(1)` (normalmente en `start()`), mientras la ventana tenga el foco, `key()` recibe además scancodes:
`WK_RAW | scancode` al pulsar, `WK_RAW | WK_UP | scancode` al soltar, más `WK_E0` en las teclas extendidas (flechas,
Ctrl derecho...). `WK_SC(k)` saca el scancode. Los caracteres siguen llegando igual. `wm_keys(0)` lo apaga. Con WTK:
`wt_keys(1)` y llegan por `wt_on_key`.

## Entregar la máquina a otro sistema: `K->handoff_prep` *(v17)*

`int handoff_prep(void)`: deja la máquina quieta justo antes de saltar a otro sistema (BASHTERM, Tiny Core). Calla el
sonido, apaga el DMA (bit "bus master" de PCI) de todo menos la pantalla y los puentes, y devuelve el PIC y el reloj a
como los dejó la BIOS. Después de esto BOS ya no atiende nada. Devuelve cuántos dispositivos tenían el DMA encendido.

## Un trabajo en otro núcleo sin esperar: `CPU_FONDO` y `CPU_LISTO` *(0007)*

```c
long r = K->cpu(CPU_FONDO, fn, arg, 0);   /* 1 = mandado, 0 = ya hay uno (de quien sea), -1 = no hay otro nucleo */
...                                       /* sigues con lo tuyo */
if (K->cpu(CPU_LISTO, 0, 0, 0)) { ... }   /* 1 = ya acabo (o no habia nada) */
K->cpu(CPU_LISTO, 0, 0, 1);               /* esperar a que acabe (y cancelarlo si nadie lo habia tomado) */
```

Como `CPU_RUN`, `fn(arg, 0)` solo calcula sobre su memoria: nada de `K->`. La diferencia es que quien lo manda no
espera, así que el escritorio sigue en el núcleo 0 mientras otro núcleo calcula. Hay uno solo en todo el sistema: si
`CPU_FONDO` devuelve 0 o -1, hazlo tú mismo. **Antes de cerrar la ventana o de tocar lo que `fn` está escribiendo**,
`CPU_LISTO` con espera. El C64 lo usa para emular el cuadro siguiente mientras se pinta el actual (pinta desde una
copia, porque el otro núcleo escribe en la imagen a la vez).

## Bancos desde arriba: `K->ram(RAM_ALTO, 0, n, "NOMBRE")`

Como `RAM_ALLOC`, pero busca los `n` bancos seguidos desde arriba de la RAM. Sirve para préstamos grandes que no deben
quitarle a BN los dos bancos seguidos bajo 1 GB que necesita la tarjeta de red (la caché de disco y el montículo de
COSMOS lo usan). Un kernel anterior devuelve 0: hay que tener un plan B.

## El candado de la zona fija: `K->ram(RAM_TIENDA, ...)` *(v18)*

La zona `0x9000000-0xB000000` (banco "TIENDA") es fija: ahí van los `.BIN` de los de antes (sin tabla RLOC), ahí baja
PKG, ahí arman FORO e IA sus envíos y ahí carga PLAY un video. Antes cada uno solo miraba el aviso de `sys/binwin.h` y
se podían pisar. Ahora el kernel lleva quién la tiene, y quien la use la toma antes y la suelta al terminar:

| llamada | qué hace |
|---|---|
| `K->ram(RAM_TIENDA, 0, TND_TAKE, "NOMBRE")` | la toma; devuelve `0x9000000`, o `0` si la tiene otro (el mismo nombre otra vez vale) |
| `K->ram(RAM_TIENDA, 0, TND_FREE, "NOMBRE")` | la suelta si es suya (`who = 0` la suelta siempre) |
| `K->ram(RAM_TIENDA, 0, TND_OWNER, 0)` | quién la tiene: puntero a su nombre, o `0` |
| `K->ram(RAM_TIENDA, (u64)"DE", TND_GIVE, "A")` | se la pasa de `DE` a `A` (PKG abre la ventana de un `.BIN` viejo y se va) |

`sys/tienda.h` trae `tienda_take/free/owner/give`, que no hacen nada con un kernel viejo. Si la zona está tomada,
RUNBIN da `?PROGRAM AREA IN USE ERROR`, PKG dice quién la usa, y el escritorio avisa en la terminal en vez de cargar
encima. **Lo normal es no necesitarla**: un programa reubicable (tabla RLOC o ELF PIE) va a sus propios bancos y
nunca toca la zona fija. Desde 0654 todo lo de `store/` es reubicable: MPLAY y su plugin, MRUBY/IRB/RUBY, BCC y lo que
BCC compila, y los .BIN de bas2bin (empaquetados y nativos).

**Zona roja (64 bits).** FFmpeg, dav1d, musl y mruby se compilan con gcc normal y usan los 128 bytes de debajo de
`rsp` sin moverlo. Como corren en el anillo 0, el procesador dejaba ahí el marco de cada interrupción del reloj. Desde
0654 las IRQ entran por una pila IST de paso que copia el marco 128 bytes más abajo antes de seguir: los programas
compilados sin `-mno-red-zone` ya no se rompen al azar.

## WTK en el kernel: `K->wtk` *(v19)*

El kit de ventanas (`sys/wtk.h`: botones, cajas, listas, lienzos, menús) vive una sola vez en el kernel
(`wtkcore.c`). Un programa que hace `#include "sys/wtk.h"` recibe solo envoltorios y su propio estado
(`struct wt_inst`), y cada `wt_*` llama por `K->wtk`. DEMOWIN pasó de 19.9 KB a 4.2 KB, todos los programas se ven
igual y un arreglo en WTK les llega sin recompilarlos. Para correr en kernels anteriores a la v19, pon
`#define WTK_EMBED` antes del include y el código se compila dentro del programa, como antes. Con un kernel viejo y
sin `WTK_EMBED`, `wt_window` avisa en vez de abrir la ventana.

**WTK 2** (`K->wtk->ver >= 2`, misma kapi 19): `wt_slider` (deslizador), `wt_radio` (opción de un grupo),
`wt_textview` / `wt_textsrc` (texto largo de solo lectura con barra), `wt_move` (mover un control, para repartir en
`on_resize`), `wt_list_icons` (icono por renglón; lo que va tras un `\t` en un renglón sale a la derecha), `wt_ctx`
(la `wctx` de la ventana) y la bandera `WT_MOVES` (con `wt_anchor`: el lienzo recibe el ratón sin botones). Con un
kernel de WTK 1 estas llamadas no hacen nada. `struct wt_inst` no cambia de tamaño: los programas de WTK 1 siguen
abriendo igual. CALC, MEZCLA, ARCHIVOS y PONG ya están hechos con WTK.

## Paleta y estado de la red *(v20)*

```c
int (*pal_set)(int first, int n, const unsigned *rgb);   /* colores 67-254, rgb = 0xRRGGBB -> cuantos puso */
int (*net_state)(int op, unsigned v);                    /* op 0 -> bit 1 tarjeta, bit 2 IP; op 1 = avisar IP */
```

Los colores 0-15 son los de la C64 y 16-66 los del tema. `pal_set` llena 67-254, que antes eran una copia de la cara
del tema; lo que se pone ahí sobrevive a los cambios de tema. El escritorio pone un cubo de color de 6x6x5
(67-246: `67 + r*30 + g*5 + b`, con r y g de 0 a 5 y b de 0 a 4) y 8 colores fijos (247-254: el logo y la
computadora del fondo). Así cualquier ventana puede pintar con esos colores mientras el escritorio está abierto
(`crgb()` en `sys/gui_fx.h` da el más cercano).

`net_state(0, 0)` dice si hay tarjeta de red y si alguien ya consiguió IP por DHCP (BN lo avisa con
`net_state(1, ip)`). Lo usa el icono de red de la barra.

## Varios núcleos: `K->cpu` *(v21)*

```c
long (*cpu)(int op, void (*fn)(void *, int), void *arg, int n);
K->cpu(CPU_COUNT, 0, 0, 0)      /* cuántos núcleos trabajan (1 si es uno solo o el sistema de 32 bits) */
K->cpu(CPU_MODE, 0, 0, 0)       /* SMP_UNO, SMP_AYUDANTES o SMP_TODO (ver docs/NUCLEOS.md) */
K->cpu(CPU_SELF, 0, 0, 0)       /* en qué núcleo corre quien pregunta */
K->cpu(CPU_RUN, fn, arg, n)     /* fn(arg, i) para i = 0..n-1, repartido entre todos los núcleos */
```

`CPU_RUN` vuelve cuando se acabaron los `n` pedazos. El núcleo que llama también trabaja, así que con un solo
núcleo es un `for` normal. Reglas para `fn`:

- **Solo calcula.** No llama a `K->...`, no espera teclas ni duerme: corre en núcleos que no tienen el kernel.
- Cada `i` escribe en su propia memoria (sus filas, su trozo del arreglo). Lo que lee de todos no cambia mientras dura.
- Si ya hay otro trabajo repartido en marcha, este corre entero en el núcleo que llamó (no se espera ni se traba).

Ejemplo, pintar por franjas (es lo que hace el escritorio con los fondos, ver `sys/gui_plug.h`):

```c
struct job { u8 *pix; int w, h, n; };
static void franja(void *a, int i)
{
    struct job *j = a;
    int y0 = j->h * i / j->n, y1 = j->h * (i + 1) / j->n, x, y;
    for (y = y0; y < y1; y++)
        for (x = 0; x < j->w; x++)
            j->pix[y * j->w + x] = (u8)(x ^ y);
}
...
j.n = K->ver >= 21 ? (int)K->cpu(CPU_COUNT, 0, 0, 0) * 3 : 1;
if (K->ver >= 21) K->cpu(CPU_RUN, franja, &j, j.n);
else for (i = 0; i < j.n; i++) franja(&j, i);
```

En modo SMP, además, las tareas (`K->task(TASK_NEW, ...)`) corren en cualquier núcleo a la vez; cada llamada a
`K->...` pasa por el candado del kernel, así que un programa no tiene que hacer nada especial. Lo que sí: dos tareas
tuyas que tocan los mismos datos ahora pueden correr al mismo tiempo de verdad.

## Abrir un archivo con una aplicación: `K->app_arg` *(v22)*

```c
const char *(*app_arg)(const char *set);
K->app_arg("HD0:C64/DRUNKEN.SID")   /* quien lanza: deja el argumento (hasta 127 letras) */
const char *a = K->app_arg(0);      /* la aplicación: lo recoge y lo borra; 0 si no había */
```

Desde una ventana basta `c->launch("C64.APP HD0:C64/DRUNKEN.SID")`: el escritorio guarda lo que va después del espacio y
abre (o trae al frente) `C64.APP`. Como la aplicación puede estar ya abierta, lo normal es mirar `app_arg(0)` en cada
`frame()`, no solo al arrancar. ARCHIVOS lo usa para abrir `.SID` y `.PRG` con el emulador de C64.

## Configuración del sistema: `K->tema`, `K->monitor`, `K->vgpu` *(v23)*

```c
int (*tema)(int n, char *nombre, int max);  /* n >= 0: pone el tema n y lo guarda; -1: solo pregunta. -> cuantos hay */
int (*monitor)(const char *arg);            /* "1280,720", "AUTO" o "BIOS": pedir otra resolucion; (0) -> 1 si hay pedido */
int (*vgpu)(void);                          /* 0 = no hay virtio-gpu, 1 = hay pero se usa VBE, 2 = activa */
```

La resolución no se puede cambiar con el escritorio abierto (todas sus capas son del tamaño de la pantalla). Por eso
`monitor(arg)` solo deja el pedido: el escritorio lo ve, se cierra, `DESKTOP` aplica `MONITOR arg` y lo vuelve a abrir.
Es lo que usa CONFIG. El escritorio también entiende `c->launch("!FONDO n")` para cambiar el fondo.

## Ajustes de CONFIG: más operaciones de `K->net_state` *(v24, solo 64 bits)*

La 0007 no agrega funciones a la tabla (el kernel de 32 bits no tiene sitio): en 64 bits `ver` vale 24 (26 desde la 0008) y `net_state`
acepta estas operaciones además de 0 y 1. En 32 bits `ver` sigue en 23.

| op | Hace |
| --- | --- |
| 2 | La IP que consiguió BN (orden de red; 0 = todavía no hay). |
| 3 | El teclado puesto: 0 = ES, 1 = LA, 2 = US. |
| 4 | Pone el teclado `v` y lo guarda en el disco (0 bien, -1 no se pudo guardar). Sin imprimir nada. |
| 5 | El modo de núcleos guardado para el próximo arranque (`SMP_UNO`, `SMP_AYUDANTES`, `SMP_TODO`). |
| 6 | Guarda el modo `v` (se usa al reiniciar), como `NUCLEOS UNO/AYUDANTES/TODO`. |
| 7 | *(v25)* La zona horaria: minutos respecto a UTC, con signo (-360 = centro de México). |
| 8 | *(v25)* Guarda la zona `v` (de -720 a 840; -1 si no vale o no se pudo guardar). |
| 9 | *(v25)* 1 si el reloj de la placa está en hora local, 0 si está en UTC. |
| 10 | *(v25)* Guarda eso mismo (`v` = 0 o 1). |
| 11 | *(v25)* La hora en UTC: segundos desde 1970 (conviértela a `unsigned`). |
| 12 | *(0008, también en 32 bits)* Color del anillo de la pantalla con el escritorio abierto: `0xRRGGBB`, o `0xFFFFFFFF` para el del tema. Un `POKE 53280` manda sobre él; al salir del escritorio se olvida. |

Para mostrar la hora: lee el reloj de la placa y, si la operación 9 da 0, súmale la 7.

## Códigos de retorno de `mod_main`

| Valor | Significado |
| --- | --- |
| `MOD_OK` (0) | Terminó; vuelve al escritorio o la consola. |
| `MOD_WINAPP` (2) | Era una app de ventana: la publicaste con `wm_publish()` (ver más abajo). |

---

## Pantalla y gráficos

Coordenadas **lógicas** como en `PLOT`; cada píxel lógico son 1×1, 2×2 o 3×3 píxeles reales según la
pantalla. Colores = índices del C64 (0–15); 255 = transparente en las capas. Texto 8×16 con la fuente
VGA en `FONT_ADDR` (16 bytes por carácter, 256 caracteres).

| Función | Qué hace |
| --- | --- |
| `int scr_w(void)` / `int scr_h(void)` | Ancho/alto lógicos. `0` si no hay modo gráfico. |
| `unsigned char *layer(int n)` | Puntero a una capa de framebuffer. `0`=FB0 terminal, `1`=FB1 dibujo de programas, `2`/`3`=libres encima de todo, `4`=plano del escritorio. Cada capa mide `scr_w()×scr_h()` bytes. |
| `void dirty(int x,int y,int w,int h)` | Marca esa zona como repintar. |
| `void flush(void)` | Pinta lo marcado en pantalla. |
| `void *pool(unsigned *bytes)` | Memoria libre para superficies (deja el tamaño en `*bytes`). |
| `void cursor(int on)` | Enciende/apaga el cursor de texto. |
| `int col(void)` | Columna del cursor de texto en la consola actual. *(v6)* |
| `int overlay(int op,int *r)` | Hueco de video a todo color en el escritorio que el compositor no pisa. `op 0`=poner (`r`=x,y,w,h lógicos → regresa el rect en píxeles reales), `1`=quitar, `2`=ya pinté. Solo uno a la vez; quítalo al perder el foco. *(v6)* |

---

## Entrada

| Función | Qué hace |
| --- | --- |
| `int poll(void)` | Tecla pendiente o `0`. De paso atiende el ratón y el audio. Devuelve ASCII/CP437, o `KEY_UP/DOWN/LEFT/RIGHT`. *(v12)* También `KEY_HOME`, `KEY_END`, `KEY_PGUP`, `KEY_PGDN` y `KEY_DEL` (códigos 130–134: la consola no los pinta e `INPUT` los ignora). Ctrl+letra llega como 1–26. |
| `void mouse(int *x,int *y,int *btn)` | Posición y botones del ratón (`BTN_LEFT/RIGHT/MIDDLE`). |
| `int esc(void)` | `1` si se pulsó ESC desde la última vez. |
| `void esc_raise(void)` *(v12)* | Pide un BREAK como si se pulsara ESC. El escritorio lo usa cuando cierras con la X una ventana que está corriendo BASIC (por ejemplo COMETAS). |
| `int rawin(int op,int *a,int *b)` | Entrada cruda para juegos a pantalla completa (scancodes set 1 y ratón sin pasar por el escritorio). `op 0`=activar, `1`=desactivar, `2`=siguiente scancode (make/break con prefijos E0/E1) o `-1`, `3`=ratón (`*a`=dx, `*b`=dy acumulados; devuelve botones). |

---

## Tiempo

| Función | Qué hace |
| --- | --- |
| `unsigned ms(void)` | Milisegundos desde el arranque. |
| `void sleep(int ms)` | Espera ese tiempo (sigue atendiendo el sistema). |
| `void set_tick(void (*fn)(void))` | Registra una función que se llama ~60 veces/s desde cualquier espera del kernel. |
| `unsigned seed(void)` | Una semilla para azar. |

---

## Audio

| Función | Qué hace |
| --- | --- |
| `void sound(int kind,int hz,int arg,int ms)` | Nota/efecto con las voces del kernel. `kind` = `SND_SINE/SQUARE/TRIANGLE/SAW/KICK/HIHAT/SNARE/DRUMKIT/OFF`. |
| `int pcm_play(const void *adpcm,unsigned samples,unsigned rate)` | Reproduce ADPCM IMA 4 bits mono. `0` si no hay tarjeta. |
| `void pcm_stop(void)` | Corta el PCM. |
| `unsigned pcm_ms(void)` | Ms de PCM que ya sonaron. |
| `int stream(int op,const void *data,unsigned n)` | Audio en vivo estéreo s16 intercalado (11025 Hz por defecto), mezclado por la tarjeta. `op 0`=iniciar (`1` ok / `0` sin tarjeta), `1`=empujar `n` cuadros (devuelve cuántos entraron), `2`=parar, `3`=cuadros en cola, `4`=tasa (`n`=Hz), `5`=ganancia 1..16. |

---

## Archivos, discos y ejecución

Las rutas son tipo `"HD0.1:/CARPETA/ARCHIVO"`.

| Función | Qué hace |
| --- | --- |
| `int dir(const char *spec,kapi_dircb cb)` | Lista una carpeta; llama `cb(name,size,isdir)` por entrada. |
| `int read(const char *spec,char *buf,int max,unsigned *total)` | Lee un archivo a `buf` (hasta `max`); deja el tamaño real en `*total`. |
| `int exec(const char *name)` | Carga un módulo de `/SYS` y devuelve el código de su `mod_main`. |
| `int blk(const char *name,int op,u64 lba,unsigned n,void *buf)` | Disco crudo por nombre (`"HD0"`, `"USB0"`…). `op 0`=leer `n` sectores desde `lba`, `1`=escribir (solo discos de la BIOS), `2`=tamaño en sectores, `3`=banderas (1=arranque, 2=escribible). `0` ok, `-1` no existe. |
| `int fsop(int op,const char *spec,const void *data,u64 size,const char *spec2)` | Escribir en el FS (BFS; v10 también FAT16/32). `op`=`FSOP_WRITE/MKDIR/REMOVE/RENAME/SPACE/KIND/FORMAT`. `0` ok; `<0` error (`-7` solo lectura, `-8` sin espacio, `-9` ya existe, `-2` no existe, `-5` error de disco…). *(v9/v10)* |
| `int saved(const char *name,char *buf,int max)` | Copia el texto de un programa BASIC guardado con `SAVE`. Lo usa PKG para subir al hub. *(v4)* |
| `int drive_line(int i,char *out)` | Línea `i` de la lista de unidades (para menús de archivos). |

---

## El intérprete de BASIC

| Función | Qué hace |
| --- | --- |
| `int load_basic(const char *text,int n)` | Reemplaza el programa BASIC en memoria. |
| `void basic_run(const char *line)` | Ejecuta una línea como si se hubiera escrito. |
| `int basic_busy(void)` | `1` si BASIC está ocupado. |
| `int basic_do(const char *stmt)` | Ejecuta una sentencia sin imprimir `READY` ni tocar el programa en curso. `0` ok, `-1` error. *(v5, para binarios de bas2bin)* |
| `int basic_eval(const char *expr,int *val)` | Evalúa una expresión y deja el resultado en `*val`. *(v5)* |

---

## Consolas de texto (ventanas de terminal)

Cada consola tiene su plano de texto y su plano de `PLOT`.

| Función | Qué hace |
| --- | --- |
| `int con_attach(id,txt,gfx,stride,cols,rows,cb,user)` | Crea/engancha una consola con sus búferes. |
| `void con_detach(int id)` | La quita. |
| `void con_resize(int id,int cols,int rows)` | La redimensiona. |
| `void con_putc(int id,int ch)` | Escribe un carácter. |
| `void con_select(int id)` | A qué consola va la salida de BASIC. |
| `void con_cursor(int id,int on)` | Cursor de esa consola. |
| `void con_size(int *cols,int *rows)` *(v12)* | Columnas y filas de la consola de texto actual. Para programas de pantalla completa (EDITOR); cambia con `LETRA`. |

---

## Memoria

| Función | Qué hace |
| --- | --- |
| `u64 ram(int op,u64 a,unsigned n,const char *who)` | Bancos de RAM de 32 MB ("salto de RAM"). `RAM_ALLOC` (`n` bancos seguidos → dirección o `0`), `RAM_FREE` (`a`=dirección), `RAM_FREEALL` (`who`=dueño), `RAM_INFO` (`n`: 0 total, 1 libres, 2 tamaño, 3 fin de RAM). *(v7)* |
| `void *map_mmio(u64 phys,unsigned size)` | Mapea un BAR de PCI (sin cache) en 0..4 GB. `NULL` si no se puede. **Esta es la que usan los drivers de hardware.** |
| `void *pool(unsigned *bytes)` | Ver *Pantalla*: memoria libre para superficies. |

---

## Tareas cooperativas *(v8)*

| Función | Qué hace |
| --- | --- |
| `long task(int op,void (*fn)(void*),void *arg,const char *name)` | `TASK_NEW` (`fn,arg,name` → número), `TASK_YIELD`, `TASK_SLEEP` (`arg`=ms), `TASK_EXIT`, `TASK_KILL` (`arg`=número), `TASK_KILLRANGE` (`fn`=desde, `arg`=hasta), `TASK_SELF`, `TASK_COUNT`. |

Con un núcleo, las tareas se turnan: cambian al ceder (`TASK_YIELD`, esperar una tecla, dormir) y, si corren código de
un programa, el reloj les quita la CPU cada 10 ms. En modo SMP (v21) corren en paralelo en los demás núcleos; la tarea 0
(BASIC, el escritorio, ring 3) se queda siempre en el núcleo 0. El comando `TAREAS` dice en qué núcleo corre cada una.

---

## Video de texto a pantalla completa

| Función | Qué hace |
| --- | --- |
| `int vid(int op,const unsigned char *chars,int w,int h)` | `op 0`=iniciar (`cols\|filas<<16`), `1`=cuadro, `2`=fin. |

---

## Archivos por descriptor *(v11)*

El modelo de E/S de Unix: cada descriptor lleva **su propia posición**, así que se lee y escribe por
tramos y te puedes mover con `f_seek`. Es la base sobre la que después se pueden construir pipes y
redirección. Para cargar un archivo entero de un golpe sigue estando `read`.

| Función | Qué hace |
| --- | --- |
| `int f_open(const char *spec,int mode)` | Abre y devuelve el descriptor, o un `FDERR_*`. `mode` = `O_RD`/`O_WR`/`O_RDWR`, más `O_NEW` (crear o vaciar) y `O_APP` (escribir al final). |
| `int f_read(int fd,void *buf,int n)` | Lee hasta `n` bytes desde la posición actual. `0` = fin de archivo. |
| `int f_write(int fd,const void *buf,int n)` | Escribe `n` bytes en la posición actual. |
| `int f_seek(int fd,int off,int whence)` | Mueve la posición. `whence` = `SEEK_SET`/`SEEK_CUR`/`SEEK_END`. Devuelve la posición nueva. |
| `int f_close(int fd)` | Cierra y vuelca al disco si hubo cambios. |

Errores: `FDERR_BADF` (-1), `FDERR_NOENT` (-2), `FDERR_MANY` (-3), `FDERR_NOMEM` (-4),
`FDERR_BIG` (-5, por ahora 4 MB por descriptor), `FDERR_IO` (-6).

> Por dentro, hoy, al abrir se trae el archivo entero a un banco de RAM y al cerrar se vuelca,
> porque `fs.c` todavía no sabe leer desde un offset. La **interfaz** ya es la definitiva: el día
> que el sistema de archivos lea por tramos se cambia `fd.c` por dentro y ningún programa se entera.

---

## La libc de verdad (`libc/`)

Además de los helpers de `sys/libc.h`, ahora hay una **libc con nombres estándar**: `malloc`, `printf`,
`fopen`, `strtol`, `qsort`... en `libc/include/` (`stdio.h`, `stdlib.h`, `string.h`, `strings.h`, `ctype.h`,
`errno.h`, `assert.h`, `inttypes.h`, `limits.h`, `time.h`, `sys/types.h`) y `libc/libc.o`. Sirve para portar
código C ajeno **sin editarlo**: la `libwapcaplet` de NetSurf compila y da los mismos resultados que con glibc.

Un programa de la tienda con `main()` de verdad (ver `apps/holac.c`):

```c
#include <stdio.h>
#include <bos.h>
#include "mod_head.h"
int main(int argc, char **argv) { printf("hola, %d argumentos\n", argc); return 0; }
BOS_MAIN(main)
```

Se agrega a `STORECAPPS` en el Makefile y sale con `make store`. `exit()` funciona desde cualquier
profundidad, `atexit` también, y al terminar se cierran los `FILE` y se devuelve la memoria.
El heap usa primero lo que sobra del banco TIENDA tras el programa (como BCC), así que un programa normal
no gasta otro banco. Sin coma flotante (`%f` no se formatea): los módulos van con `-mgeneral-regs-only`.

**POSIX mínimo** (para portar código de Unix): `unistd.h` (`read`, `write`, `lseek`, `close`, `pread`, `pwrite`,
`unlink`, `access`, `sleep`, `usleep`...), `fcntl.h` (`open` con `O_CREAT`, `O_TRUNC`, `O_APPEND`, `O_EXCL`),
`sys/time.h` (`gettimeofday`), y en `time.h` `clock_gettime` y `nanosleep`. Los descriptores 0, 1 y 2 son la
entrada (vacía) y la consola; del 3 en adelante son los descriptores del kernel. Los relojes cuentan desde el arranque.

Con esto compilan **sin editar** las bibliotecas de NetSurf: wapcaplet, parserutils, hubbub, libcss, libdom (HTML),
nsutils, nsgif y nsbmp (`make netsurf`, ver `tools/netsurf/build.sh`). Sus ejemplos dan lo mismo que con glibc.

**Más libc** (paso 2 de NetSurf): `sscanf`, `stat`/`fstat`/`mkdir`, carpetas (`opendir`/`readdir`), `iconv` (UTF-8,
ASCII, Latin-1, UCS-4), `getopt`/`getopt_long`, `strftime`/`ctime`, `zlib.h` con descompresor propio (`inflate`, y
`gzopen` lee `.gz`), `signal`, `setlocale` y las cabeceras de red (solo tipos). **Rutas de Unix:** `"/X/Y"` se busca en
`HD0.1:/X/Y` (cámbialo con `libc_set_root("HD1.1:")`). **`math.h`** está en `libc/libm.o`, que se compila con SSE: solo
para programas compilados también con SSE. Desde ahora el kernel deja SSE encendido al arrancar (y tras cada llamada a
la BIOS). `libc_console(0)` hace que `printf`/`stderr` no pinten en la pantalla (programas gráficos) y guarda lo escrito.

**NetSurf:** `make netsurf` deja `store/NETSURF.BIN`, **un solo archivo** (cabe en un paquete de PKG, < 2 MB): sus
recursos (Messages, CSS, welcome.html, imágenes) van comprimidos dentro y la libc los sirve como `/NETSURF/...`
(`libc_memfs`). Trae icono (`BIN_ICON`): puesto en la carpeta `APPS` (donde lo deja PKG, o
`tools/mkbfs meter super-basicos.img store/NETSURF.BIN /APPS/NETSURF.BIN`) sale en el escritorio y abre **en una
ventana**: NetSurf corre en su propia tarea (pila de 8 MB) y la ventana solo le pasa teclas y ratón y copia lo que
cambió; con foco pinta a todo color en el hueco de `K->overlay`, sin foco con los 16 colores del escritorio. Se puede
agrandar, maximizar y cerrar con la X (al cerrar se apaga la tarjeta de red y se devuelve toda la memoria). Desde la
consola sigue a pantalla completa: `RUNBIN "HD0.1:/APPS/NETSURF.BIN"` (o con `,"http://example.com/"`); F10 o Ctrl+Q
para salir. Ctrl+U vacía la barra de dirección. `http://` y `https://` van por BN (`tools/netsurf/bos_fetch.c`), con
redirecciones y formularios GET/POST; PNG y JPEG con `stb_image` (`bos_image.c`), GIF y BMP con libnsgif/libnsbmp.
Sin JavaScript. Funciona con 1 GB de RAM.

**Programas que siguen vivos en una ventana con su propia tarea** (como NetSurf): en vez de `BOS_MAIN`, `mod_main`
llama a `libc_boot(k)`, publica la ventana y devuelve `MOD_WINAPP`; la tarea llama a `libc_call_main(fn, argc, argv)`
(con `exit()` funcionando) y `stop()` de la ventana llama a `libc_fini()` (el escritorio ya quitó la tarea).
**Archivos dentro del programa:** `libc_memfs(tabla, n)` con `struct libc_mfile { path, data, len }`: `fopen`, `open`,
`stat`, `access` y `gzopen` los encuentran antes que el disco (solo lectura; `"/X/Y"` o `"HD0.1:/X/Y"`).
En una tarea que no es la 0, BN ya no llama a `K->poll` mientras espera paquetes (cede la CPU con `TASK_YIELD`): así
el escritorio no corre dentro de la tarea ni le roba teclas. El cursor del escritorio sobre el hueco de video ya no
deja rastro (el kernel guarda lo que tapa).

**Resolucion con virtio-gpu (QEMU `-vga virtio`):** comando `MONITOR` en la consola: sin argumento abre un menu
con flechas; tambien `MONITOR 1920,1080`, `MONITOR AUTO` (lo que pide la ventana de QEMU; con
`-device virtio-vga,xres=1920,yres=1080` en vez de `-vga virtio` se elige ese tamano) y `MONITOR BIOS` (volver a VBE
al reiniciar). Se guarda en el sector de ajustes y se aplica al arrancar. El driver (`vgpu.c`) presta un banco de RAM
("VIDEO") como imagen y el reloj se la manda a QEMU 40 veces por segundo: para los programas `bootinfo->fb` sigue
siendo un framebuffer normal de 32 bits (DOOM, NetSurf, MPLAY no cambian). Con `LETRA 1` el escritorio usa la pantalla
entera hasta 2048 de ancho logico. Sin virtio-gpu (PC de verdad) la resolucion la sigue eligiendo la BIOS.

**BN desde un programa:** `"@bnm raw 0x<direccion de struct bnraw>"` en `K->args` y `K->exec("BN.APP")` (ver
`tools/bn/bnraw.h`). BN deja la respuesta completa en tu buffer sin imprimir nada, y guarda en la estructura la IP del
DHCP, la MAC del gateway y el banco donde dejó la tarjeta andando: si los vuelves a pasar, la siguiente petición tarda
milisegundos en vez de un segundo. Al terminar manda `"@bnm raw-close 0x<struct>"` para apagar la tarjeta.

**malloc** usa listas libres por tamaño y fusión inmediata con los vecinos, y devuelve al sistema los bancos que quedan
vacíos. **printf** formatea `%f`, `%e` y `%g` si el programa enlaza `libc/libm.o`. **Constructores de C**
(`__attribute__((constructor))`) se ejecutan antes de `main` (`mod.ld` guarda `.init_array`).

**Correr un programa de la tienda desde el disco:** `RUNBIN "HD0.1:/X.BIN"` o `RUNBIN "HD0.1:/X.BIN","arg1 arg2"`
(los argumentos llegan a `argv`). Solo desde la consola: usa el mismo banco de RAM que el escritorio.

---

## La mini-libc (`sys/libc.h`)

Una cabecera que te deja escribir programas como en Unix en vez de llamar a `K->algo` a mano:

```c
#include "sys/ui.h"      // declara K
#include "sys/libc.h"
...
lc_init();                                     // una vez, antes de usar malloc
char *p = c_malloc(128);
int fd = c_open("HD0.1:/NOTAS.TXT", O_RDWR | O_NEW);
c_write(fd, "hola\n", 5);
c_close(fd);
c_printf("listo: %s (%d)\n", p, c_strlen(p));
c_free(p); lc_done();
```

- **Cadenas/memoria:** `c_strlen`, `c_strcmp`, `c_strncmp`, `c_strcpy`, `c_strlcpy`, `c_strcat`, `c_strchr`, `c_memcpy`, `c_memset`, `c_memcmp`, `c_atoi`, `c_itoa`
- **Memoria dinámica:** `lc_init` / `lc_done`, `c_malloc`, `c_calloc`, `c_free` (primer hueco que sirva, con fusión al liberar, sobre un banco del asignador)
- **Archivos:** `c_open`, `c_read`, `c_write`, `c_seek`, `c_close`, `c_fsize`
- **Salida:** `c_puts`, `c_putchar`, `c_printf` (`%d %u %x %s %c %%`)

Los nombres llevan `c_`/`lc_` para no chocar con el `memcpy`/`memset` del kernel. Ejemplo completo
en `apps/libcdemo.c`.

---

## Aplicaciones de ventana

Un `.APP` que quiere una ventana define un `struct wapp`, lo entrega con `wm_publish()` y devuelve
`MOD_WINAPP`; el escritorio crea la ventana y llama a los callbacks de la app.

```c
struct wapp {
    const char *title;
    int w, h;                 /* tamaño inicial de la zona interior */
    int minw, minh;           /* mínimo al redimensionar */
    int resizable;
    void (*start)(struct wctx *c);
    void (*frame)(struct wctx *c);   /* ~60 veces/s: animar y dibujar */
    void (*key)(struct wctx *c, int k);
    void (*mouse)(struct wctx *c, int x, int y, int btn, int prev);
    void (*resize)(struct wctx *c);  /* ya con c->w, c->h, c->pix nuevos */
    void (*stop)(struct wctx *c);
};
```

El `struct wctx` que recibe cada callback trae la superficie de la ventana (`pix`, `stride`, `w`, `h`),
su posición (`sx`, `sy`), si tiene el foco (`focus`), un `priv` libre para la app, y servicios del
escritorio: `damage(c,x,y,w,h)` (repintar), `close(c)`, `title(c,t)`, `launch(app)`,
`run_basic(line)`.

| Función | Qué hace |
| --- | --- |
| `void wm_publish(const struct wapp *app)` | Registra la app de ventana. |
| `const struct wapp *wm_take(void)` | La recoge (uso interno del escritorio). |

---

## Varios

| Campo | Qué es |
| --- | --- |
| `void print(const char *s)` | Escribe en la consola (fuera del escritorio). La más usada. |
| `const char *args` | Lo que el usuario escribió tras el comando (`NET "texto"` → `"texto"`; `""` si nada). |
| `unsigned ver` | Versión de la Kapi (ver arriba). |

---

## Constantes útiles

- **Sonido:** `SND_SINE`, `SND_SQUARE`, `SND_TRIANGLE`, `SND_SAW`, `SND_KICK`, `SND_HIHAT`, `SND_SNARE`, `SND_DRUMKIT`, `SND_OFF`
- **RAM:** `RAM_ALLOC`, `RAM_FREE`, `RAM_FREEALL`, `RAM_INFO`, *(v18)* `RAM_TIENDA` con `TND_TAKE`, `TND_FREE`, `TND_OWNER`, `TND_GIVE`
- **Tareas:** `TASK_NEW`, `TASK_YIELD`, `TASK_SLEEP`, `TASK_EXIT`, `TASK_KILL`, `TASK_KILLRANGE`, `TASK_SELF`, `TASK_COUNT`
- **FS:** `FSOP_WRITE`, `FSOP_MKDIR`, `FSOP_REMOVE`, `FSOP_RENAME`, `FSOP_SPACE`, `FSOP_KIND`, `FSOP_FORMAT`
- **Ratón:** `BTN_LEFT`, `BTN_RIGHT`, `BTN_MIDDLE`
- **Teclas:** `KEY_UP`, `KEY_DOWN`, `KEY_LEFT`, `KEY_RIGHT`, *(v12)* `KEY_HOME`, `KEY_END`, `KEY_PGUP`, `KEY_PGDN`, `KEY_DEL`
- **Núcleos (v21):** `CPU_COUNT`, `CPU_MODE`, `CPU_SELF`, `CPU_RUN`; modos `SMP_UNO`, `SMP_AYUDANTES`, `SMP_TODO`
- **Otros:** `FONT_ADDR` (fuente 8×16), `KAPI_VER`

---

## Escribir un módulo

1. Incluye `kapi.h`, escribe `int mod_main(const struct kapi *K)`.
2. Habla con el sistema solo por `K`. Sin libc.
3. Compílalo como ELF con `gcc` (ver `ELF-LOADER.md`) o como PCBM plano (ver `mod.ld`).
4. Un driver de hardware típico: `K->map_mmio()` para el BAR de PCI, lee/escribe registros, y expón
   lo tuyo por el `kapi` o por un archivo. (La red BN es el ejemplo vivo: driver e1000 con
   `map_mmio` + polling.)

Plantilla lista en `DRIVER-EJEMPLO.c`.

## Atributos de archivo (kapi 26, 64 bits)

Solo en discos BOSFS. Comprueba `K->ver >= 26` antes de usarlos; en 32 bits `ver` se queda en 23.

```c
char v[64];
K->fsop(FSOP_ATTR_SET, "HD0.1:/CANCION.SID", "FULANO", 6, "ARTISTA");         /* size 0 = quitarlo */
int n = K->fsop(FSOP_ATTR_GET, "HD0.1:/CANCION.SID", v, sizeof v, "ARTISTA"); /* largo; no pone el 0 final */
K->fsop(FSOP_ATTR_COPY, "HD0.1:/A", 0, 0, "HD0.1:/B");
n = K->fsop(FSOP_FIND, "HD0.1:", buf, sizeof buf, "ARTISTA=FUL*");            /* una ruta por renglón */
```

`-12` = no tiene ese atributo. `-13` = ese disco no guarda atributos (BFS, FAT, CD). `FSOP_ATTR_LIST` y `FSOP_FIND` devuelven los
bytes escritos; si no cabe, `LIST` devuelve cuánto haría falta y `FIND` se detiene.
