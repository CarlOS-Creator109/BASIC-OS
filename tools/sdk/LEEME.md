# Kit de desarrollo de BASIC-OS 0008

Todo lo que hace falta para hacer un programa para BASIC-OS **sin tener el árbol entero del sistema**: las cabeceras de
la API del kernel (`kapi.h`), el kit de ventanas (`sys/wtk.h`), una libc pequeña, `bos-gcc` (compila con el `gcc` de tu
Linux), `mkbfs` (mete archivos en la imagen del disco) y ejemplos que ya funcionan.

## Qué necesitas

- Linux de 64 bits con `gcc`, `binutils` (`ld`, `objcopy`, `nm`, `objdump`), `bash` y `make`.
- `qemu-system-x86_64` para probar.
- Una imagen del sistema: `super-basicos.img` de la release 0008 (te la pasa Carlos o se baja de la release).
- Opcional: `musl-gcc` para programas de anillo 3 (Arch: `sudo pacman -S musl`; Debian/Ubuntu: `sudo apt install musl-tools`).

## En 3 pasos

```sh
make                                   # compila los ejemplos de C
make meter IMG=../super-basicos.img    # los mete en la imagen (programas a /APPS y /BIN, ejemplos a /HOME/BOS)
make probar IMG=../super-basicos.img   # abre QEMU
```

En el sistema: escribe `DESKTOP` y en el escritorio sale el icono **MI DEMO**; dale clic.

> Haz una copia de la imagen antes de meterle cosas (`cp super-basicos.img prueba.img`). Si `tools/mkbfs` o
> `tools/mkreloc` no corren en tu Linux, `make herramientas` los compila desde `tools/src`.

## Cuatro maneras de hacer un programa

| Manera | Lenguaje | Qué puede hacer | Ejemplo |
|---|---|---|---|
| **Programa con ventana** (`.BIN`) | C, con `kapi.h` + WTK | ventanas en el escritorio, dibujo, sonido, archivos, red: todo el sistema | `ejemplos/c-ventana/MIDEMO.c` |
| **Programa de C estándar** (`.BIN`) | C con `main()`, `printf`, `malloc`, `fopen` | texto en la consola o terminal, archivos | `ejemplos/c-consola/HOLAC.c` |
| **Programa de Linux** (`.ELF`, anillo 3) | C (o lo que compile a Linux estático con musl) | lo normal de Unix: archivos, carpetas, tiempo, sockets, terminal | `ejemplos/anillo3/hola3.c` |
| **Script** | Ruby, Python o BASIC | Ruby hasta con ventanas (`WTK.ventana`) | `ejemplos/ruby`, `python`, `basic` |

Para una **demostración del sistema** lo mejor es la primera: es un programa nativo, sale con su propio icono en el
escritorio y usa el kit de ventanas del sistema. `MIDEMO.c` es una base completa (~200 líneas): menú, marco con datos
del sistema (versión, núcleos, RAM, pantalla, tiempo encendido), un lienzo animado con bolitas que rebotan (clic = una
más), sonido y botones. Cópialo y cámbialo.

### 1. Programa con ventana (C + WTK)

```c
#include "sys/wtk.h"
#include "mod_head.h"

static char nombre[32];
static void saludar(int id) { wt_msg("HOLA!"); }
static void armar(void)                       /* se llama cuando el escritorio abre la ventana */
{
    wt_label(8, 8, "TU NOMBRE:");
    wt_input(96, 6, 160, nombre, sizeof nombre, saludar);
    wt_button(8, 40, 100, 24, "SALUDAR", saludar);
}
int mod_main(const struct kapi *k) { K = k; return wt_window("HOLA", 320, 120, 1, armar); }
```

```sh
tools/bos-gcc hola.c -o HOLA.BIN
tools/mkbfs meter super-basicos.img HOLA.BIN /APPS
```

- **Controles de WTK** (todo explicado al principio de `sys/wtk.h`): `wt_label`, `wt_button`, `wt_input`, `wt_check`,
  `wt_radio`, `wt_list`, `wt_progress`, `wt_slider`, `wt_box`, `wt_textview`, `wt_canvas` (dibujas tú: `s_rect`,
  `s_text`, `s_px`... de `sys/ui.h`), `wt_menu`; y `wt_text`, `wt_anchor`, `wt_show`, `wt_enable`, `wt_msg`,
  `wt_on_tick` (cada cuadro), `wt_on_key`, `wt_close`.
- **Lo demás del sistema** va por `K` (ver `docs/KAPI.md`): `K->ms()`, `K->sleep(ms)`, `K->sound(SND_SQUARE, hz, 0, ms)`,
  `K->read(...)` y `K->fsop(...)` para archivos, `K->ram(...)` para memoria grande, `K->cpu(...)` para los núcleos...
- **Icono en el escritorio:** con `BIN_ICON("NOMBRE", "ICB\n...")` (`sys/binicon.h`, ver `MIDEMO.c`), un `.BIN` que esté
  en `/APPS` sale como icono. Sin icono se abre desde una TERMINAL: `RUNBIN "HD0.1:/APPS/HOLA.BIN"`.
- **Ficha:** `BIN_META("Description: ...\nVersion: 1\n")` (`sys/binmeta.h`) la lee PKG si lo subes a la tienda.
- Aquí **no hay libc**: nada de `printf` ni `malloc` (para texto, funciones chiquitas como `pon()` y `num()` de
  `MIDEMO.c`; para memoria, arreglos `static` o `K->ram`). Sin `float` salvo con `bos-gcc --sse`.

### 2. C estándar con `main()`

`bos-gcc` le pone solo la cabecera y el arranque; la libc del kit (`libc/`) habla con el sistema. `printf`, `puts`,
`malloc`, `free`, `fopen`/`fread`/`fwrite`, `snprintf`, `string.h`, `stdlib.h`... Con `-lm` hay `float`/`double` y
`math.h`. Rutas con unidad: `HD0.1:/TMP/X.TXT`.

```sh
tools/bos-gcc HOLAC.c -o HOLAC.BIN      # en el sistema: RUNBIN "HD0.1:/APPS/HOLAC.BIN"
```

Para portar algo con autotools: `CC=/ruta/al/kit/tools/bos-gcc ./configure --host=x86_64-bos`.

### 3. Programa de Linux (anillo 3)

BASIC-OS hace de Linux para programas estáticos de 64 bits: `musl-gcc -static-pie -Os hola3.c -o HOLA3.ELF`, se mete en
`/BIN` y se corre con `RUN3 "HD0.1:/BIN/HOLA3.ELF","ARGUMENTOS"`. Corre aislado (si truena, no tira el sistema).
Qué llamadas de Linux hay: `docs/RING3.md`. Así vienen BusyBox y Python.

### 4. Scripts

- **Ruby** (paquete RUBY de PKG; con `PREINST=todo` ya viene): `RUBY "VENTANA.RB"` desde una TERMINAL del escritorio
  abre una ventana con botones, listas y un lienzo. Todo en `docs/RUBY-WTK.md`.
- **Python** (MicroPython, viene en `/BIN`): `PYTHON "HOLA.PY"`, o `PYTHON` solo para el interactivo. `docs/PYTHON.md`.
- **BASIC** (el del sistema, estilo C64): `LOAD "HD0.1:/HOME/BOS/DEMO.BAS"` y `RUN`.

## Probar rápido

1. `make && make meter IMG=prueba.img && make probar IMG=prueba.img`
2. En BASIC: `DESKTOP`. Ahí: el icono **MI DEMO**; la **TERMINAL** (tecla T) para `RUNBIN`, `RUN3`, `RUBY`, `PYTHON`.
3. Si un programa truena, el sistema muestra **ERROR GRAVE** con el nombre de la función (y `addr2line` de lo que
   falló): guarda una foto y dile a Carlos.

## Qué hay en el kit

```
LEEME.md         esto
Makefile         make / make meter / make probar / make herramientas
probar.sh        QEMU con KVM, 2 núcleos, 4 GB, red, sonido y virtio
kapi.h           la API del kernel (struct kapi): lo que un programa le puede pedir al sistema
mod_head.h       la cabecera PCBM de los .BIN          version.h   PCB_VERSION ("0008")
sys/wtk.h        WTK, el kit de ventanas                sys/ui.h    dibujo (s_rect, s_text...) y colores
sys/binicon.h    icono de escritorio dentro del .BIN    sys/binmeta.h  ficha para PKG
lib.o, mod.ld    lo que se enlaza en cada .BIN          libc/       libc (libc.o, libm.o, include/)
tools/bos-gcc    el compilador (gcc + enlazado doble + tabla de reubicación)
tools/mkbfs      meter / sacar / ls / mkdir / rm en el disco (BOSFS o BFS) de la imagen
tools/mkreloc    lo usa bos-gcc                          tools/src/  fuentes de mkbfs y mkreloc
docs/            KAPI.md, RING3.md, RUBY-WTK.md, PYTHON.md
ejemplos/        c-ventana, c-consola, anillo3, ruby, python, basic
```

Los `.BIN` de este kit son para el sistema de **64 bits** (el normal de la 0008). Los de 32 bits necesitan el árbol
completo.
