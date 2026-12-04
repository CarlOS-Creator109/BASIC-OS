# JavaScript en BASIC-OS: DUK y QJS

Dos motores de JavaScript como programas de la tienda (`.BIN` reubicables), compilados con `tools/bos-gcc`:

| programa | motor | tamano | lenguaje |
|---|---|---|---|
| `DUK.BIN` | Duktape 2.7 | 244 KB | ES5.1 (+ trozos de ES6), muy pequeno y rapido de arrancar |
| `QJS.BIN` | QuickJS (Bellard) | 571 KB | ES2023: modulos, BigInt, async/await, clases, regex modernas |

```
DUK                       prueba rapida
DUK archivo.js            corre HD0.1:/archivo.js
DUK -e "print(6*7)"       evalua una cadena (entre comillas dobles: la linea se parte por espacios)
QJS archivo.js            igual; al terminar corre las promesas pendientes
```

Las dos definen `print()` y `console.log/error`. QuickJS va sin Atomics (necesitan pthreads) y sin `quickjs-libc`
(procesos, senales, dlopen): solo el motor.

## Construirlos

```
make libc tools/mkreloc          # una vez
tools/js/build.sh                # baja Duktape y QuickJS de GitHub a tools/js/work y deja store/DUK.BIN y store/QJS.BIN
```

## Probarlos sin arrancar BASIC-OS

`tools/bosrun` (`gcc -O1 -I. -o tools/bosrun tools/bosrun.c`) carga un `.BIN` en Linux con un Kapi minimo
(consola, tiempo, bancos de RAM con mmap). No tiene sistema de archivos, asi que ahi se usa `-e`:

```
tools/bosrun store/QJS.BIN -e "console.log(2n**64n)"
```

## Lo que hubo que agregar a la libc

`setjmp.h` (con los builtins de GCC), `localtime_r`, `gmtime_r`, `difftime`, `strptime` (por ahora sin interpretar),
`tm_gmtoff`/`tm_zone`, `malloc_usable_size`, `alloca`, `cbrt`, `sinh/cosh/tanh`, `asinh/acosh/atanh`, `expm1`, `log1p`,
`lrint/llrint/rint/nearbyint`. `libc_boot` ya no toca CR0/CR4 fuera de ring 0. `bos-gcc` enlaza ahora `libgcc`.

## JavaScript dentro de NetSurf

`NETSURF.BIN` lleva Duktape (el que trae NetSurf) y el pegamento DOM <-> JS que genera `nsgenbind`: `<script>`, `getElementById`,
`createElement`, `innerHTML`, eventos... `enable_javascript` viene encendido. Con `tools/netsurf/build.sh` (necesita ademas
`flex`, `bison` y `m4`). Prueba hecha en QEMU: una pagina con un script que calcula `fib(15)` y crea 3 elementos de lista.
Pesa unos 2.75 MB, mas que el limite de 2 MB de la tecla S de PKG: se sube con `git push` a `store/`.

## Descargas en NetSurf (`tools/netsurf/bos_download.c`)

Todo lo que NetSurf no sabe mostrar (tipo `application/octet-stream`, video...) se baja y se guarda en el disco; el resultado sale en la
barra de estado:

| lo que baja | donde queda |
|---|---|
| `.BVC` (`/videos/get/X.BVC` del hub) | `HD0.1:/VIDEOS/` y se reproduce con PLAY a pantalla completa (modo `MEM:`, como COSMOS) |
| `.MP4 .MKV .MP3 ...` | `HD0.1:/VIDEOS/` (MPLAY) |
| programa PCBM (`/get/X.BIN` del hub) | `HD0.1:/APPS/`: sale con su icono en el escritorio |
| lo demas | `HD0.1:/DOWNLOADS/` |

En discos FAT el nombre se acorta a 8.3 conservando la extension. Maximo 24 MB por peticion (lo que admite BN).
