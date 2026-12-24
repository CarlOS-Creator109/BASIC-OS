<p align="center"><img src="docs/logo-bos.png" alt="BASIC-OS" width="200"></p>

# PC BASIC

Un sistema operativo de **64 bits** (modo largo x86-64) sin base existente -- sin Linux,
sin libc, sin GRUB -- escrito en C y ensamblador, que arranca directo a un intérprete de
BASIC. Video gráfico VESA (framebuffer lineal) en la **resolución más alta que soporte el monitor**, texto blanco sobre
azul y paleta de 16 colores al estilo C64.

```
BIOS -> boot.asm (512 B) -> stage2.asm (modo real) -> entry.asm (32 -> 64 bits) -> kmain() en C -> BASIC
```

Al arrancar muestra los datos reales de la máquina:

```
PC BASIC 0008 (64-BIT)

CPU:   AMD TURION(TM) II P520 DUAL-CORE MOBILE @ 2300 MHZ
RAM:   7616 MB
VIDEO: 800X600, 32-BIT COLOR

NUCLEOS: 2 EN MODO AYUDANTES  (PARA CAMBIARLO: NUCLEOS; ESC AL ARRANCAR = UNO)

38911 BASIC BYTES FREE

READY.
```

## Novedades de la 0008

La **0008** es la release final (23 de diciembre de 2026). Notas para descargar y probar:
[`docs/RELEASE-0008.md`](docs/RELEASE-0008.md); lista completa en [`docs/NOVEDADES.md`](docs/NOVEDADES.md).

- **BOSFS**, la mejora de BFS y el sistema de archivos por defecto: atributos (`ATTR`, `FIND`), fechas, sumas y volúmenes que
  crecen. Los discos BFS siguen funcionando. Ver [`docs/BOSFS.md`](docs/BOSFS.md).
- **Purple Display**, la pantalla de error nueva (`CRASH 6` la enseña). Ver [`docs/PURPLE-DISPLAY.md`](docs/PURPLE-DISPLAY.md).
- **Certificados estrictos** en BN: si no sabe con quién habla, no se conecta. Excepciones con `BN "confiar ..."`.
- **`DISCO AHCI ESCRIBE`**, **logo nuevo**, temas **98BOS** y **98BOS2**, fondo **W98** y zona horaria (`ZONA`).

## Novedades de la 0007

La **0007** salió el 19 de diciembre de 2026 y sigue a la 0654 (que cuenta como la 0006). Notas para
descargar y probar: [`docs/RELEASE-0007.md`](docs/RELEASE-0007.md); lista completa en
[`docs/NOVEDADES.md`](docs/NOVEDADES.md).

- **Python** (MicroPython en anillo 3): `PYTHON` y `PYTHON "HOLA.PY"`. Ver [`docs/PYTHON.md`](docs/PYTHON.md).
- **Ventanas desde Ruby** (`WTK.ventana`). Ver [`docs/RUBY-WTK.md`](docs/RUBY-WTK.md).
- **Kit de desarrollo** (`make sdk`, `BOS-SDK-0007.tar.gz`): hacer programas sin el árbol entero. Ver
  [`tools/sdk/LEEME.md`](tools/sdk/LEEME.md).
- **MIDI.APP**, **disco por AHCI** (`DISCO AHCI`), **TCP que se queda abierto** en anillo 3 (`NC.ELF`), COSMOS sigue
  redirecciones.
- **Archivos en el escritorio y en ARCHIVOS** (carpetas, renombrar, borrar, arrastrar), **CONFIG con pestañas** (teclado,
  red, núcleos, fecha y hora), fondos **GALAXIA**, **AURORA**, **TÚNEL** y **ANDROMEDA.JPG**.
- El C64 emula en el segundo núcleo, BASIC ~17 % más rápido, **ERROR GRAVE con nombres de función**, kapi 24.
- Arreglos del foro: la X de C64/DOOM, tildes con varios núcleos, Wikipedia en COSMOS.

## Novedades de la 0654

La **0654** es la release final (17 de diciembre de 2026), después de dos pre-releases. Lleva tres versiones en el
nombre (la 4, la 5 y la 6) porque se comió las tres de golpe. Notas para descargar y probar:
[`docs/RELEASE-0654.md`](docs/RELEASE-0654.md).

**Release final (desde la Pre-Release 2):**

- **Commodore 64** (icono C64, tecla K): emulador con CPU 6510, VIC-II, CIAs y **SID con sonido**; carga `.PRG` y
  reproduce `.SID` (con voces y osciloscopio). `rbsong2prg.py` convierte canciones `.rbsong` a `.PRG`/`.SID`. Ver
  [Commodore 64](#commodore-64-c64).
- **Rendimiento**: el BASIC va unas 3 veces más rápido, **caché de disco** de 32 MB (`CACHE`), y `PERFIL`, `MEDIR` y
  `TIMER` para medir. Ver [`docs/RENDIMIENTO.md`](docs/RENDIMIENTO.md).
- **`~` y `~/DESKTOP`**: `~` es la raíz del disco del sistema; `CD`, `LS`, `MKDIR` y `RMDIR` entienden rutas relativas y
  `..`, y lo que hay en `~/DESKTOP` sale como icono en el escritorio. Ver [`~`, la carpeta actual y
  `~/DESKTOP`](#-la-carpeta-actual-y-desktop).
- **La terminal del escritorio es la del sistema** (TTY1/TTY2: mismo intérprete, misma carpeta, mismo prompt).
- **CONFIG**: tema de colores (ya se guarda), fondo y **resolución con virtio-gpu** sin salir del escritorio; desde la
  0007 también teclado, red, núcleos y fecha y hora, en pestañas.
- `super-basicos.img` mide **512 MB** (antes 1 GB). Arreglado: COSMOS y NetSurf volvieron a bajar del hub.
- Kapi 23 ([`KAPI.md`](KAPI.md)).

**Pre-Release 2:**

- **Varios núcleos**: `NUCLEOS` elige entre AYUDANTES (de serie), SMP y UNO. Ver [`docs/NUCLEOS.md`](docs/NUCLEOS.md).
- **Escritorio nuevo**: botón INICIO, programas anclados, icono de red, iconos que se arrastran, clic derecho, fondos con imagen
  (PNG, JPG, BMP, GIF animado) y los fondos **B 3D**, **MAR** y **COMPUTADORA** (`FONDOFX.ELF`, en todos los núcleos). Ver
  [Entorno de ventanas](#entorno-de-ventanas-v12).
- **ISO live** (`make live`), **sockets en ring 3** (AF_UNIX, TCP y DNS por BN), **WTK 2** en CALC, MEZCLA, ARCHIVOS y PONG.
- **Todo lo de la tienda es reubicable**, **DOOM en ventana**, **BCC** preinstalado y **bos-gcc**.
- Kapi 21 ([`KAPI.md`](KAPI.md)).

**Pre-Release 1:**

- **Kit de desarrollo** (0007): `make sdk` arma `build-sdk/BOS-SDK-0008.tar.gz`, para hacer programas (C con ventanas,
  C estándar, Linux con musl, Ruby, Python) sin tener todo el árbol. Ver [tools/sdk/LEEME.md](tools/sdk/LEEME.md).
- **Python** (0007): `PYTHON` (interactivo) y `PYTHON "HOLA.PY"`, con MicroPython 1.24.1 en anillo 3 (`/BIN/PYTHON.ELF`):
  archivos, `json`, `re`, `math`, `socket` por BN... Ver [docs/PYTHON.md](docs/PYTHON.md).
- **Ruby**: `IRB` (Ruby interactivo) y `RUBY "PROG.RB"` con mruby 3.3 y el módulo `BOS` (la kapi en Ruby). Ver [Ruby](#ruby-mruby--irb--módulo-bos).
- **PKG**: paquetes comprimidos `.PKG` (tar.gz), dependencias y metapaquetes dentro del propio `.BIN` (`BIN_META`). Ver [Tienda](#tienda-de-programas-pkg--hub).
- **Audio por procesos (IPA)** y el gestor **MEZCLA**, al estilo de pavucontrol. Ver [Audio por procesos](#audio-por-procesos-ipa-y-mezcla).
- **Ventanas**: el foco sigue al ratón, un clic sube la ventana, y las ventanas reciben teclas crudas (pulsar y soltar).
- **DOOM y COSMOS** ahora son ELF (memoria dinámica en bancos); el `.BIN` queda de respaldo.
- **BASHTERM** arranca Linux también desde el escritorio (antes el escritorio pisaba el kernel recién cargado).
- **BN**: TLS con certificados ECDSA P-384 y hasta 4 reintentos ante un 404/5xx o si no conecta. Las descargas de COSMOS y NetSurf muestran su avance.
- **EEGS**: los mensajes secretos de la pantalla de la B ondeando (`EEGS LISTA` los escribe).
- Las imágenes grandes (`make super`, `make bfs`) traen **todo `store/` preinstalado en `/APPS`**.

Lista completa: [`docs/NOVEDADES.md`](docs/NOVEDADES.md).

## Compilar y probar

Requiere `gcc`, `nasm`, `ld`, `objcopy`, `python3` y `make`. En Arch:

```
sudo pacman -S --needed nasm gcc make python qemu-system-x86
```

```
make            # genera pc-basic.img (disquete de 1.44 MB) y la de 32 bits
make run        # la arranca en QEMU (qemu-system-x86_64)
make test       # prueba el intérprete en el host (con sanitizers), sin arrancar el SO
make super      # super-basicos.img: el BOS completo (64 y 32 bits, BOSFS de 512 MB con /APPS, /BIN, /FONDOS...)
make boskernel  # bos-kernel.img: el kernel solo, con init en ring 3
make live       # basicos-live.iso: arranca desde CD/USB y corre en RAM
tools/release.sh   # deja en release/ lo que se sube a GitHub (con la version de version.h)
```

La salida es corta, al estilo de Linux (`  CC      kernel.o`); `make V=1` la da completa. Se puede compilar en paralelo:
`make clean && make -j3 && make -j3 super`. Para probar varios núcleos: `qemu-system-x86_64 -smp 2 ...`.

En QEMU hay que usar `qemu-system-x86_64` (o `-cpu qemu64`): `qemu-system-i386` emula una CPU
de 32 bits y PC BASIC se detiene con "SE NECESITA CPU DE 64 BITS".

### En hardware real (solo BIOS legacy / CSM)

```
sudo dd if=pc-basic.img of=/dev/sdX bs=512 conv=fsync    # CUIDADO: sdX es el USB
```

Necesita una CPU con x86-64. El teclado se lee por sondeo del controlador PS/2: el de una
laptop suele funcionar; uno USB solo si la BIOS tiene emulación de teclado legacy.

**Video:** `stage2.asm` recorre todos los modos VBE de la BIOS (16, 24 y 32 bits) y elige el de mayor
área que quepa en el monitor. La resolución nativa se lee del EDID (INT 10h AX=4F15h). Si la BIOS no da
EDID se limita a 1024x768, que cualquier monitor acepta; si la BIOS rechaza un modo, prueba el siguiente.
En pantallas de 1600 px de ancho o más el texto se dibuja al doble (o triple desde 2880 px). Si no hay
ningún modo VBE usable, cae a texto VGA de 80x25.

## Versión de 32 bits (ARCH=32)

El mismo código se compila también para **x86 de 32 bits** (modo protegido plano, sin paginación). Sirve para CPUs
i686 y para emuladores de 32 bits como **v86**, que corre en el navegador.

```
make            # PC BASIC de 64 bits  -> pc-basic.img
make 32         # PC BASIC de 32 bits  -> pc-basic32.img  (se arma en build32/, no pisa los .o de 64 bits)
make run32      # la arranca en qemu-system-i386
```

Qué cambia en 32 bits: `entry32.asm` (GDT plana, sin PAE/LME), `thunk32.asm` (INT 13h desde modo protegido), `lib32.c`
(división de 64 bits, sin libgcc), `map_mmio` sin paginación (`mmio.c`) y `u64` ahora es `unsigned long long` en ambas.
El banner dice `(32-BIT)` o `(64-BIT)`.

No van en la imagen de 32 bits (necesitan modo largo): `BASHTERM.APP`, `TINYCORE.APP` (arrancan Linux de 64 bits),
`NET.APP` (iPXE de 64 bits) y `DOOM.APP` (motor de 64 bits). El resto (escritorio, PONG, CALC, FILES, YAAI, PLAY, SAY,
PKG, INSTALL) se compila para 32 bits.

## Estructura

| Archivo | Qué hace |
|---|---|
| `boot.asm` | Sector de arranque: carga `stage2` (0x7E00) y el kernel (0x10000) |
| `stage2.asm` | Modo real: mapa de RAM (E820), copia la fuente 8x16 de la BIOS, elige el modo VBE, A20, GDT, modo protegido. Deja todo en `bootinfo` (0x6000) |
| `entry.asm` | Comprueba CPUID, arma la paginación (identidad 1 GB + framebuffer como write-combining vía PAT) y salta a 64 bits |
| `linker.ld` | Kernel enlazado en `0x10000`; falla si el bss y la pila pasan de `0x300000` (donde se carga GUI.SYS) |
| `kernel.c` | `kmain()`, capa de plataforma (`plat_*`) y las direcciones mágicas del C64 |
| `vga.c` | Consola: dibuja la fuente en el framebuffer (o usa texto 80x25), paleta C64, códigos PETSCII, solo redibuja celdas que cambian |
| `sysinfo.c` | CPU (CPUID), MHz (TSC calibrado con el PIT), RAM (E820) y video para el banner |
| `audio.c` / `ac97.c` / `hda.c` | Motor de audio (voces, baterías, anillo DMA) y los drivers AC'97 e Intel HDA |
| `atapi.c` / `cd.c` | Lectoras de CD IDE (ATAPI por PIO) y reproducción de CD-DA (TOC + READ CD) |
| `sys.c` / `module.c` / `kapi.h` / `mod.ld` | Lectura de `/SYS` y cargador de módulos con su tabla de funciones |
| `sys/` + `icons/` + `tools/mksys.py` | `GUI.SYS`, `PONG/CALC/FILES.APP`, `pong.bas` y los `.icb`: van a `/SYS` de la imagen, no al kernel |
| `mouse.c` | Ratón PS/2 por sondeo; `vga_mouse()` (vga.c) dibuja el cursor, selecciona y pega |
| `pci.c` | Enumeración PCI (puertos 0xCF8/0xCFC) para el comando `PCI` y los futuros drivers |
| `store.c` / `thunk.asm` | Directorio y ranuras de SAVE/LOAD sobre sectores crudos; `thunk.asm` salta de modo largo a modo real para usar INT 13h |
| `bios.c` / `blk.c` | INT 13h desde modo largo; lista de discos `FDn/HDn/CDn/USBn` (`DRIVES`) |
| `fs.c` | Discos: BOSFS y BFS (lee y escribe; el de 32 bits, BOSFS solo lo lee), FAT16/32 (lee y escribe, nombres largos), FAT12, EXT2/3/4 e ISO9660 (solo lectura) |
| `ext4.c` | Lector de EXT2/3/4 (extents, bloques indirectos, carpetas htree) |
| `usb.c` / `mmio.c` | Driver EHCI + almacenamiento masivo (BOT/SCSI); `map_mmio` mapea registros sin caché |
| `hda.c` | Audio Intel HDA: CORB/RIRB, descubre la ruta pin→DAC y reproduce un tono por DMA |
| `task.c` | Tareas (`K->task`, comando `TAREAS`): pila y registros por tarea, cambio en `kbd_poll()` o por el reloj (preempción) |
| `irq.c` | interrupciones: IDT, TSS (pila IST), PIC, PIT a 1000 Hz, `hlt` al esperar, preempción de tareas, pantalla de error, BIOS con su PIC/IVT |
| `smp.c` / `smpt.asm` | Varios núcleos: ACPI MADT, INIT + SIPI (trampolín en 0x7000), modos AYUDANTES/SMP, `K->cpu`, candado grande del kernel y las puertas de la tabla K |
| `bmg.c` | BMG, motor de juegos de BASIC: sprites con fondo guardado, `FRAME`, `HIT`; `KEYDOWN` sale de `kbd.c` |
| `tools/bmg/` | juegos de ejemplo en BASIC para la tienda (`cometas.bas` -> `store/COMETAS.BIN`, `make juegos`) |
| `bosfs.c`, `bosfs.h` | BOSFS, el sistema de archivos por defecto desde la 0008, la mejora de BFS (ver `docs/BOSFS.md`) |
| `bfs.c`, `bfs.h` | BFS, el anterior sistema de archivos de BASIC-OS (kernel y `tools/mkbfs`): bloques de 64 bits, nombres largos, tramos, diario |
| `ram.c` | Bancos de RAM de 32 MB (`K->ram`, comando `RAM`) y mapeo de toda la RAM sobre 1 GB |
| `kbd.c` | Teclado PS/2 (set 1) con tres distribuciones: ES (España), LA (latinoamericana) y US. Se elige al arrancar con las flechas o con `KEYB`; sin teclas muertas. Letras en MAYÚSCULAS; Shift o Bloq Mayús = minúsculas. Cursor parpadeante |
| `lib.c` | `memset`, `memcpy`, `memmove`, `memcmp`, `strlen` |
| `tools/cosmos/` + `sys/cosmosapp.c` | Navegador COSMOS: motor MM de Cosmos Browser (`html.c`, `layout.c`), libc mínima, pintado y red (`cosmosmm.c`) → `COSMOS.BIN` en la partición FAT; `COSMOS.APP` lo carga |
| `basic.c` | El intérprete de BASIC (sin dependencias de hardware) |
| `tools/c64/` + `sys/c64app.c` + `sys/c64launch.c` | Emulador de C64: núcleo portable (`c64.c`), prueba en Linux (`c64test.c`), Open ROMs (`roms/`), PRG de ejemplo (`prg/`) → `C64.ELF` en la partición; `C64.APP` lo carga |
| `tools/mplay/` | MPLAY.BIN: reproductor en ventana con FFmpeg + capa Linux (syscalls de musl sobre la kapi); `av1/` = plugin MPLAYAV1.BIN (dav1d) |
| `sys/binicon.h` | icono de escritorio dentro de un `.BIN` de la tienda |
| `sys/wtk.h` | WTK: kit de ventanas (botones, cajas, listas, menús...) para apps y programas de la tienda |
| `sys/gui.c` | GUI.SYS, el escritorio: ventanas, barra de tareas, menú INICIO, iconos, `DESK.CFG` |
| `sys/gui_fx.h` / `sys/fondofx.c` | Fondos B 3D, MAR y COMPUTADORA (motor 3D con enteros); `fondofx.c` los compila como `FONDOFX.ELF` (-O2, SSE2) |
| `sys/gui_plug.h` / `sys/gui_wall.h` / `sys/guiimg.c` | Carga de `FONDOFX.ELF` y dibujo por franjas; fondos con imagen (PNG/JPG/BMP/GIF con `stb_image`) |
| `tools/deskart/` | Arte del escritorio: el logo y Tux pasados a la paleta (`deskart.h`), los fondos de `/FONDOS` y `fxtest.c` (prueba los fondos en Linux) |
| `sys/binwin.h` | aviso compartido de "programa de la tienda con ventana abierta" |
| `sys/foro.c` | FORO.APP: foro de texto (lista de hilos, leer, responder y abrir hilos por el hub) |
| `sys/fatw.h` | dónde guardan PKG, BCC y COSMOS: busca el disco del sistema y escribe en `HDn.1:/APPS/` con `K->fsop` (BFS, FAT16 o FAT32) |
| `sys/binmeta.h` | ficha de un `.BIN` (`BIN_META`): descripción, dependencias (`Dependences:`) y metapaquetes (`Contains:`) |
| `sys/inflate.h` | descompresor gzip con límites y CRC-32, para los paquetes `.PKG` |
| `sys/mezcla.c` | MEZCLA.APP: gestor de audio por procesos (IPA), con volumen por programa |
| `tools/ruby/` | paquete RUBY: mruby 3.3 sobre la capa Linux de MPLAY, `IRB.BIN`, `MRUBY.BIN`, el módulo `BOS` (`mruby-bos/`) y el metapaquete `RUBY.BIN` |
| `tools/mkpkg.sh` / `tools/hubsync.sh` | arman paquetes `.PKG` y ponen en el hub los paquetes recién compilados |
| `tools/bcc/` | BCC, el compilador de C: `bcc.c` (+ `bcc_pp.c`, `bcc_parse.c`, `bcc_gen.c`), la biblioteca en `lib/`, `bccos.c` = BCC.BIN, `bcc_host.c` = versión de Linux, `bccrun.c` = corre un .BIN en Linux |
| `sys/pkg.c` | PKG.APP: tienda de paquetes (lista, descarga por HTTPS, SHA-256, ejecuta `.BIN`, carga `.BAS`, desempaqueta `.PKG`, instala dependencias; **S** sube paquetes al hub) |
| `sys/install.c` | INSTALL.APP: instala el sistema en otro disco o en el mismo USB (particion + FAT16 "BASIC-OS FS") |
| `sys/doomapp.c` / `sys/doom.c` | DOOM: `DOOM.APP` (en /SYS) carga `DOOM.BIN` (motor PureDOOM + pantalla/teclado/raton) de la partición FAT; ver sección DOOM |
| `test/` | Arnés que compila `basic.c` en el host y compara salidas |

## Comentario del Dev

"BASIC-OS: un kernel propio que corre dentro de un emulador dentro de un contenedor dentro de ChromeOS, 
y que en caliente se convierte en Linux. Si eso no es una matrioshka, no sé qué lo es."
(Nomura referencia)

## El BASIC

Enteros de 32 bits, variables `A`-`Z`, hasta 304 líneas. Mensajes de error al estilo
clásico (`?SYNTAX  ERROR IN 10`, `BREAK IN 20`, ...). **ESC** interrumpe un programa.

**Comandos:** `RUN [n]`, `LIST`, `NEW`, `CLS`, `HELP`, `REBOOT`, `EEGS` (`EEGS LISTA`)

**Sentencias:** `PRINT` (o `?`), `LET`, `IF cond THEN línea|sentencia`, `IF cond GOTO n`, `GOTO`,
`GOSUB`, `RETURN`, `FOR`/`TO`/`STEP`, `NEXT`, `INPUT ["texto";] A[,B...]`, `REM` (o `'`), `END`,
`STOP`, `COLOR fg[,bg]`, `POKE dir,valor`, `SLEEP ms`. Varias sentencias por línea con `:`.
`INPUT A$` y `A$ = ...` funcionan con cadenas.

**Gráficos** (coordenadas lógicas, origen arriba a la izquierda; `XMAX`/`YMAX` dan el máximo):
`PLOT x,y[,c]`, `LINE x1,y1,x2,y2[,c]`, `BOX x1,y1,x2,y2[,c[,relleno]]`, `CIRCLE x,y,r[,c]`.
El color `c` es del C64 (0-15); sin él se usa el color del texto. Los gráficos se dibujan sobre la pantalla:
el texto tapa los píxeles de su celda y `CLS` o el scroll los borran.
**Juegos (BMG):** `SPRITE DEF/ROW/COPY/OFF`, `SPRITE n,x,y`, `FRAME [fps]`, `HIT(a,b)`, `KEYDOWN(k)` (ver [BMG](#bmg-motor-de-juegos-para-basic-basic-os-motor-game)).

**Guardar y cargar:** `SAVE "nombre"`, `LOAD "nombre"`, `DIR`, `SCRATCH "nombre"` (o `DELETE`). Los programas se
guardan como texto en una zona reservada de la propia imagen de arranque (sectores 512 a 2759 de la imagen,
hasta 28 programas de 40 KB), así que **solo escribe en el USB desde el que arrancaste**, nunca en otros
discos. El kernel vuelve un instante a modo real para llamar a la BIOS (INT 13h, `thunk.asm`). Si vuelves a
grabar la imagen con `dd`, lo guardado se borra.

**Hardware:** `PCI` lista los dispositivos PCI (bus:dev.fn, ID de fabricante:dispositivo, tipo y marca): es la base para los drivers.

**Ratón** (PS/2, como la consola de los BSD): aparece un cursor de bloque sobre el texto. Arrastra con el
botón izquierdo para seleccionar (se copia al soltar) y pulsa el botón derecho o el central para pegar en la
línea de comandos. Los programas pueden leer `MOUSEX`, `MOUSEY` (mismas coordenadas que `PLOT`) y `MOUSEB`
(1 = izquierdo, 2 = derecho, 4 = central). Un ratón USB solo funciona si la BIOS lo emula como PS/2.

**Discos** (`DRIVES` los lista): disqueteras `FD0..`, discos ATA/SATA/IDE `HD0..` (por la BIOS, INT 13h con
EDD), lectoras de CD y memorias USB `CD0..`/`USB0..` (driver propio EHCI + mass storage, solo lectura).
Se leen BOSFS, BFS, FAT12/16/32 (con nombres largos), EXT2/3/4 e ISO9660; se escriben BOSFS, BFS, FAT16 y FAT32 (ver
[Sistemas de archivos](#sistemas-de-archivos-bfs-fat32-ext4)):
`DIR "HD0:"`, `DIR "CD0:CARPETA"`, `TYPE "HD0:LEEME.TXT"`, `LOAD "HD1.2:PROG.BAS"` (`HDn.m` = partición m).
Cualquier nombre con `:` va a esos discos; sin `:` sigue siendo SAVE/LOAD en el USB de arranque.
USB: solo controladores EHCI (USB 2.0); dispositivos lentos/rápidos pasan al controlador compañero, que no
tiene driver; tampoco xHCI (USB 3).

**Sonido:** el motor de audio (`audio.c`) mezcla hasta 8 voces sobre un anillo DMA de 64 KB y lo manda por
Intel HDA o por AC'97 (la que haya; `AUDIO` dice cuál). Sin tarjeta, `BEEP` y las ondas usan el altavoz del PC.
- `BEEP [ms[,hz]]` (por defecto 200 ms, 880 Hz; espera a que termine).
- `SOUND onda,hz,ms` con onda = `SINE` (`SENOIDAL`), `SQUARE`, `TRIANGLE` (`TRIANGULE`), `SAW`. **No espera**:
  vuelve de inmediato y el sonido sigue mientras tu programa corre (se pueden sumar varias voces).
- `SOUND KICK,hz,ms` bombo, `SOUND SNARE,hz,ms` caja, `SOUND HIHAT,ms` charles (si no pones hz/ms usa valores por defecto).
- `SOUND DRUMKIT,hz,tipo,ms` batería automática: `hz` = tono del bombo, `tipo` 0 rock, 1 disco, 2 hip hop,
  3 drum and bass, `ms` = cuánto dura (el patrón se repite). Ej.: `SOUND DRUMKIT,60,1,8000`.
- `SOUND OFF` corta todo; `SNDWAIT` espera a que acaben las voces (ESC corta).
Las voces se alimentan desde el sondeo del teclado y las esperas (sin interrupciones): si el programa se queda
mucho tiempo sin tocar el teclado (un bucle larguísimo sin `INKEY$`) el sonido puede entrecortarse.

**CD de audio:** `CDTOC` lista las pistas, `CDPLAY [n]` toca desde la pista `n` hasta el final (por la tarjeta
de sonido; no hace falta cable analógico), `CDSTOP`, `CDEJECT`, `CDSTAT`; las funciones `CDTRACK` y `CDTIME`
dan la pista y los segundos. Lee los sectores crudos (READ CD) de lectoras ATAPI IDE (puertos clásicos, modo
IDE/compatible) o USB y remuestrea de 44.1 a 48 kHz. En QEMU no se puede probar con un disco real (solo con datos).

**Escritorio:** `DESKTOP` abre el escritorio gráfico (mismo azul de fondo) con iconos `.icb` de bloques de color:
Terminal (vuelve a BASIC; ESC también), Pong, Calculadora y Archivos. Clic o T/P/C/F. El explorador lista las
unidades y `SYS:`, entra en carpetas FAT/ISO, abre `.BAS` en BASIC, `.ICB` como imagen y el resto como texto.
`EXEC "PONG.APP"` abre una app sin pasar por el escritorio. `LOAD ""` carga un Pong de texto (`PONG.BAS`);
luego `RUN`, W/S mueven. `LOCATE col,fila` mueve el cursor de texto.

**/SYS:** el escritorio, las apps, los iconos y el Pong de texto **no están en el kernel**: son archivos dentro
de la imagen (sectores 312-511 y, si no cabe, 2760-2879; de solo lectura), que el kernel carga como módulos (`GUI.SYS`, `*.APP`) con
una tabla de funciones (`kapi.h`). `DIR "SYS:"` los lista. Se arman con `tools/mksys.py` al construir la imagen.
**Iconos `.icb`** (ICono de BASIC-OS): texto; primera línea `ICB`, luego una fila por línea con un dígito hex por
bloque (color del C64 0-F) y `.` para transparente (hasta 24x24). Pon el tuyo en `icons/` y se incluye.

**Expresiones:** `+ - * / % MOD`, `= <> < > <= >=` (verdadero = -1), `AND OR XOR NOT`, `&HFF`.
**Funciones numéricas:** `ABS SGN SQR RND(n) PEEK(dir) FRE(0) LEN(a$) ASC(a$) VAL(a$) XMAX YMAX`.
**Cadenas:** variables `A$`-`Z$` (hasta 127 caracteres), `"literal"`, concatenación con `+`,
comparación (`= <> < > <= >=`) y `CHR$ STR$ LEFT$ RIGHT$ MID$(a$,i[,n]) INKEY$`.

### Colores y pantalla

- Colores con los números del C64 (0-15): `POKE 53280,c` borde, `POKE 53281,c` fondo,
  `POKE 646,c` color del texto, o `COLOR fg,bg`. Por defecto: texto 1 (blanco), fondo 6 (azul),
  borde 14 (azul claro).
- Códigos de control con `CHR$`: `147` limpiar, `19` home, `17/145/29/157` cursor,
  `18/146` reverso, y los colores `5 28 30 31 144 156 158 159 129 149 150 151 152 153 154 155`.
- Los números se imprimen con espacio inicial y final.

```basic
10 PRINT CHR$(147);CHR$(158);"HOLA DESDE 64 BITS"
20 FOR C=0 TO 15:POKE 53280,C:FOR T=1 TO 300:NEXT T:NEXT C
```

## Notas y límites

- `POKE`/`PEEK` acceden a memoria física directa (hasta 1 GB): un `POKE` mal puesto puede colgar la máquina.
- La memoria se reparte así: código del kernel desde 0x10000, bss y pila desde 0x100000 (hasta 0x300000 como mucho: `linker.ld` lo revisa), módulos de `/SYS` desde 0x300000 (GUI.SYS) y 0x400000 (apps; `make` imprime el mapa), y arriba los bancos de RAM de 32 MB.
- Los programas viven en RAM. `SAVE`/`LOAD` sin `:` van a las ranuras del disco de arranque; con `HDn.m:/ruta` se guardan en cualquier disco BFS, FAT16 o FAT32 que vea la BIOS (EXT4, CD y USB nativo son de solo lectura).
- Aún no hay arreglos (`DIM`), `^` ni números de punto flotante.

## Entorno de ventanas (V1.2)

`DESKTOP` abre el escritorio **encima** de la consola (no la reemplaza; `SALIR`/ESC regresa con el texto intacto).

- Ventanas movibles, **redimensionables** (bordes/esquina), maximizar y cerrar.
- **Barra de tareas (0654):** botón **INICIO** con la B (todos los programas, FONDO DE PANTALLA, ORDENAR ICONOS, SALIR DEL
  ESCRITORIO), programas **anclados** (clic derecho en la barra para anclar o quitar), un botón por ventana, el **icono de red**
  (verde = con IP, amarillo = tarjeta sin IP, gris = sin tarjeta) y la hora.
- **Iconos:** se arrastran a donde quieras (un clic sin moverlos los abre); clic derecho para abrir o anclar. Clic derecho en el
  escritorio: fondo y ordenar iconos. Todo (fondo, imagen, anclados y lugar de cada icono) se guarda en `HD0.1:/DESK.CFG`.
- **Foco (0654):** el teclado va a la ventana que está bajo el ratón (se marca en la barra de tareas) y un clic la pone encima de las
  demás. Foco y orden de apilado son cosas distintas: puedes escribir en una ventana de atrás sin subirla.
- **Teclas crudas (kapi 16):** una ventana que llama `K->wm_keys(1)` (o `wt_keys(1)` con WTK) recibe, mientras tiene el foco, cada
  tecla al pulsarla y al soltarla (`WK_RAW | scancode`, con `WK_UP` y `WK_E0`), además de los caracteres de siempre. Es lo que
  necesita un juego para saber cuánto tiempo tienes apretada una tecla.
- **Terminal en ventana** (TTY1 y TTY2): es el mismo intérprete que la consola del sistema, con la misma carpeta actual y
  el mismo prompt (`~` / `basic@os READY #:`), como una terminal de Linux sobre la misma shell. El WM sigue vivo mientras
  corre el programa.
- **CONFIG** (icono del engrane, tecla O): **tema** de colores (se pone al momento y queda guardado en el disco; también
  con `TEMA n`), **fondo** del escritorio y **resolución** con virtio-gpu (QEMU `-vga virtio`): al aplicar, el escritorio
  se cierra, el kernel hace `MONITOR` (también se guarda) y el escritorio vuelve a abrirse solo con la pantalla nueva.
  Desde la 0007 va en **pestañas**: PANTALLA (lo de antes), **TECLADO** (ES, LA o US al momento y guardado, con una caja
  para probarlo), **RED** (si hay tarjeta y la IP; PEDIR IP corre `BN` en una terminal y PROBAR resuelve un nombre),
  **NÚCLEOS** (cuántos trabajan, el modo de ahora y el del próximo arranque) y **FECHA Y HORA** (el reloj de la placa en
  vivo, y se puede poner: hora `HH:MM` y fecha `DD/MM/AAAA`). TECLADO, RED y NÚCLEOS necesitan el sistema de 64 bits.
  Ojo: QEMU pone el reloj de la placa en **UTC** (en México, 6 horas más): pon tu zona con `ZONA -6`. Si usas `-rtc base=localtime`, escribe `ZONA LOCAL`.
- Apps (módulos `.APP` en /SYS): PONG, CALC, FILES. Atajos sin ventana enfocada: T/P/C/F/B.
- **Fondos** (INICIO → FONDO DE PANTALLA, clic derecho en el escritorio, o tecla B): liso (la terminal de abajo nunca se ve),
  azul, plasma, estrellas, barras, fuego, cubo, y desde la 0654 **B 3D** (el de serie: el cubo con la B del sistema y estrellas),
  **MAR** (atardecer con un barquito) y **COMPUTADORA** (una compu de los 80 que se prende y muestra el escritorio, la B y a Tux).
  Desde la 0007: **GALAXIA** (una espiral inclinada que gira, como Andrómeda), **AURORA** (aurora boreal con rayos sobre
  montañas) y **TÚNEL** (el túnel de las demos), y la foto **ANDROMEDA.JPG** en `/FONDOS`.
  Estos tres salen de `/SYS/FONDOFX.ELF` (gcc -O2 con SSE2), se pintan por franjas en todos los núcleos y solo se repinta lo que
  se mueve; sin el ELF (o en 32 bits) se usa la copia de GUI.SYS.
- **Fondos con imagen:** PNG, JPG, BMP y GIF animado de la carpeta `FONDOS` de cualquier disco (la imagen trae `BASICOS.PNG` y
  `LOGOGIRA.GIF`). Se escalan para cubrir la pantalla y se pasan a la paleta con tramado (`stb_image`, `sys/guiimg.c`).
- Requiere ~48 MB de RAM (pool de capas en 0x1000000).

### Framebuffers / capas
| FB | Uso |
|----|-----|
| FB0 | texto de la terminal (consola principal) |
| FB1 | área de dibujo de programas (PLOT) sobre el kernel |
| FB2, FB3 | libres para que las apps dibujen sobre sí mismas |

Más una capa interna del escritorio entre FB1 y FB2. Índices 0-15 (paleta C64), 255 = transparente. API de módulos: `K->layer(n)`, `K->dirty()`, `K->flush()`.

### ABI de módulos (kapi v2)
Cabecera `PCBM`, fin, `mod_main`, dirección base. Bases: GUI.SYS 0x300000 y las apps desde 0x400000 (la tabla está en `module.c`; los módulos ELF se reubican solos). Una app con ventana llama `K->wm_publish(&wapp)` y devuelve `MOD_WINAPP`; no se puede usar con `EXEC` fuera del escritorio.

### Pantalla de carga
Al arrancar muestra "BOS. BASIC OS": gabinete de torre beige amarillento con tornillos, chapas, rejilla, bahía de disquete y una barra de carga por segmentos. Mientras se ve, la consola no dibuja; al terminar aparece el texto normal.

## YAAI (You Are An Idiot)
Programa de broma: un video convertido a texto (120x45 caracteres, 12.5 cuadros/s, glifos elegidos comparando cada celda 8x16 con la fuente VGA) y su audio en ADPCM IMA de 4 bits a 8 kHz. Escribe `YAAI` (o `EXEC "YAAI.APP"`) con `yaai.img` puesto como segundo disquete (FD1). Necesita pantalla de al menos 120x45 caracteres (1024x768 o más), ≥ 32 MB de RAM y tarjeta HDA/AC'97 para el sonido; ESC sale.
- `YAAI.APP` (módulo de /SYS, base 0x580000) lee `FD1:YAAI.DAT`, descomprime el video (inflate propio) y usa los ms de audio ya sonados como reloj.
- Kernel: `K->pcm_play/pcm_stop/pcm_ms` (flujo PCM mezclado en el anillo DMA) y `K->vid` (video de texto), `K->print`.
- `tools/yaai/enc.py` y `pack.py` regeneran `YAAI.DAT` desde un video; `tools/mkfat12.py` arma el disquete.
- Los módulos que no son `GUI.SYS` ya no abren el escritorio al ejecutarse con `EXEC`.

## BashTerminal (Linux sobre PC BASIC)
`BASHTERM` carga un **kernel Linux 6.12 real** y su initramfs (bash 5.2 + busybox, estáticos) desde la partición FAT del mismo disco/USB y **le entrega la máquina**: misma RAM (mapa E820), CPU, pantalla (el framebuffer VBE que ya dejó PC BASIC) y el mismo disco, que Linux monta en `/mnt`. Es un traspaso: no hay vuelta a PC BASIC sin reiniciar. Así Linux no desperdicia nada: es PC BASIC arrancando Linux, "linux-like".
- Imagen: `pc-basic-linux.img` (32 MiB, se arranca como disco duro/USB). LBA 0-4095 = PC BASIC (boot, kernel, /SYS, SAVE); partición 1 FAT16 `BASICOS` desde LBA 4096 con `BZIMAGE` e `INITRD.GZ`; lo demás es espacio libre que ven los dos sistemas.
- `sys/bashterm.c` (BASHTERM.APP, base 0x450000): pide sus propios bancos de RAM (`K->ram`), lee ahí BZIMAGE, copia el núcleo a otro banco y carga INITRD.GZ detrás de `init_size`, arma `boot_params` (E820, `screen_info` VLFB, línea de comandos), pone una GDT con `__BOOT_CS=0x10`/`__BOOT_DS=0x18` y salta a `startup_64` (entrada de 64 bits +0x200). Necesita ~64 MB de RAM; con poca RAM usa las direcciones fijas de antes (16 y 32 MB).
- **Desde el escritorio (0654):** antes BASHTERM cargaba Linux en 16-64 MB, donde viven las ventanas y el fondo del escritorio; el
  escritorio seguía pintando encima del kernel recién cargado y la máquina se reiniciaba al saltar. Ahora usa bancos que no son de
  nadie más, y justo antes de saltar llama a `K->handoff_prep()` (kapi 17): calla el sonido, apaga el DMA de los dispositivos
  (sonido, USB, red) y deja el PIC y el reloj como los dejó la BIOS.
- Linux: tinyconfig + fbcon/vesafb, teclado PS/2 y USB HID, EHCI/OHCI/UHCI/xHCI, AHCI/PIIX/PATA, usb-storage, VFAT. Consola serie en ttyS0 (debug) y tty0.
- En Linux: teclado latinoamericano por defecto (`kmap us` / `kmap la`), `poweroff`, `reboot`, `/mnt` = el USB/IMG.
- Receta para regenerarlo: `tools/linux/` (`build.sh`, `kernel.frag`, `init`) y `tools/mkbashimg.c` (`cc -O2 -o tools/mkbashimg tools/mkbashimg.c`).
- QEMU: `qemu-system-x86_64 -drive format=raw,file=pc-basic-linux.img,if=ide -m 128`
- USB: `sudo dd if=pc-basic-linux.img of=/dev/sdX bs=4M conv=fsync` (¡borra el USB!).

### Tiny Core Linux (CorePlus) sobre PC BASIC
`TINYCORE` hace lo mismo que `BASHTERM` pero con **Tiny Core 17.1 CorePlus (x86, 32 bits)** como instalación "frugal" en la partición FAT: `BOOT/VMLINUZ` + `BOOT/CORE.GZ` y las extensiones en `CDE/` (escritorio FLWM/JWM/IceWM/Fluxbox/Openbox, wifi con firmwares, instalador `tc-install`, gestor `tce`). PC BASIC hace de bootloader.
- `[EDITION=core|tinycore|coreplus] tools/linux/mktinycore.sh [salida.img] [MiB]` baja `<Edicion>-current.iso` (una imagen por edicion; por defecto CorePlus) de tinycorelinux.net y arma `pc-basic-tinycore.img` (384 MiB por defecto, dentro de la meta de 700 MB). Necesita aria2c (16 conexiones, reanuda si se corta: `aria2c -x16 -s16 -c`), bsdtar y un compilador de C (la FAT16 la escribe mkbashimg.c solo, ya no usa mtools ni dosfstools).
- Kernels de 32 bits: el módulo vuelve de modo largo a modo protegido sin paginación (GDT plana, `CR0.PG=0`, `EFER.LME=0`, `CR4.PAE=0`) y salta al inicio del núcleo protegido con `ESI = boot_params`. Los de 64 bits siguen usando la entrada `startup_64`.
- Opciones editables sin recompilar: `TINYCORE.CFG` / `BASHTERM.CFG` en la partición (`kernel=RUTA`, `initrd=RUTA`, `cmdline=TEXTO`). Por defecto Tiny Core arranca con `loglevel=3 cde showapps desktop=flwm_topside kmap=qwerty/la-latin1 waitusb=10 tz=CST6 host=basic-os`.

## Red propia (BN — BOS NET), en C puro, sin iPXE
`BN` (BOS NET) es la pila de red **nuestra**, escrita a mano (`tools/bn/bn.c`), sin nada de iPXE. Es un módulo PCBM
(`BN.BIN`, enlazado a 0x4000000) que `BN.APP` carga desde la partición, igual que `DOOM.BIN`. Recibe el `kapi` del kernel
y hace todo solo: escanea el bus PCI, mapea el BAR de la tarjeta con `map_mmio`, pone los anillos de descriptores en un
banco de RAM y **sondea** (el kernel no usa las interrupciones de la tarjeta).

Lo que ya hay:
- **Driver Intel e1000** (la tarjeta de QEMU, `8086:100E`, y parientes `100F/1010/1026/10D3/153A/10EA/1502`): reset, lee la
  MAC, anillos RX/TX, enviar y recibir tramas.
- **Ethernet + ARP** (resuelve y también contesta), **IPv4** con checksum, **UDP**, **ICMP** (ping).
- **DHCP** (IP, máscara, gateway, DNS), **DNS** (consulta tipo A, con compresión de nombres), **TCP** cliente (handshake,
  reenvíos, ventana, cierre) y **HTTP/1.1 GET**.

```
BN               o  BN "dhcp"               pide IP por DHCP y la muestra
BN "mac"                                    enciende la tarjeta y muestra su MAC
BN "ping 10.0.2.2"                          ping (ICMP)
BN "dns ejemplo.com"                        resuelve el nombre a IP
BN "get http://10.0.2.2:8080/hola.txt"      baja la página por HTTP y la muestra (hasta 4 KB en pantalla)
BN "get https://10.0.2.2:8443/"             igual pero por HTTPS, con TLS 1.3 propio y verificación de certificado
```

Probado en QEMU (`-nic user,model=e1000`): DHCP da 10.0.2.15, el ping responde 4/4, `dns example.com` devuelve su IP, y
`get` baja una página de un servidor HTTP con un **200 OK** y su cuerpo.

**Ojo con las mayúsculas:** BASIC pasa las cadenas a mayúsculas, así que una ruta como `/hola.txt` llega como `/HOLA.TXT`
(igual que en `NET`/iPXE). Para servidores que distinguen mayúsculas, usa Shift en la consola o nombres en mayúsculas.

**El plan — TLS propio (parte 3), por partes:**
- **3a (hecho):** los ladrillos de criptografía, en C puro (`tools/bn/crypto.c`), sin librerías: **SHA-256, HMAC-SHA256,
  HKDF** (el *key schedule* de TLS 1.3), **AES-128 y AES-128-GCM** (la suite `TLS_AES_128_GCM_SHA256`) y **X25519** (el
  intercambio de claves). Cada uno probado contra sus vectores oficiales (FIPS-197, RFC 4231/5869/7748, NIST GCM) con
  `make bn-crypto-test`.
- **3b (hecho):** el handshake **TLS 1.3** completo (`tools/bn/tls.c`): ClientHello/ServerHello, X25519, derivar las claves
  (key schedule con HKDF), descifrar y verificar el Finished del servidor, mandar el nuestro, y cifrar/descifrar los datos
  de aplicación con AES-128-GCM. Probado en Linux contra un servidor TLS 1.3 real (`make bn-tls-test`) **y dentro de QEMU**:
  `BN "get https://..."` hace el handshake y baja la página descifrada. Suite `TLS_AES_128_GCM_SHA256`, grupo X25519.
  (La verificación del certificado vino después, en la 3c.)
- **3c (hecho):** verificar el certificado, todo en C puro:
  - **X.509 / ASN.1 (DER)** (`tools/bn/x509.c`): parsea el cert, saca la clave pública, la firma, el emisor/sujeto y el SAN.
  - **Firmas:** **ECDSA P-256 y P-384** (aritmética propia de hasta 384 bits) y **RSA** (PKCS#1 v1.5 y PSS, con modexp de exponente
    público), más **SHA-384/512**. Con P-384 se verifican 116 de las 120 raíces del bundle de Mozilla. Probado con vectores (FIPS, RFC 6979) en `make bn-crypto-test`, y contra **certificados reales**
    (`make bn-x509-test`): parseo, cadena y nombre.
  - En el handshake BN verifica el **CertificateVerify** (la firma del servidor sobre el transcript), la **cadena** hasta una
    **raíz de confianza** y el **nombre del host**. Las raíces van en `HD0.1:/ROOTS.DER` (certs DER concatenados; `make roots`
    las saca de un bundle PEM). Si el cert no es de fiar, BN **cancela**. Si no hay `ROOTS.DER`, avisa (cifrado pero sin verificar).
  - Probado end-to-end: `tls.c`/`crypto.c` bajaron el HTML real de la Wikipedia del Commodore 64 por HTTPS **con el certificado
    verificado contra la raíz**, y rechazan una raíz equivocada. Y dentro de QEMU, `BN "get https://..."` con `ROOTS.DER` en el
    disco dice "certificado verificado".

## BNM (BOS Net Manager): la red pasa por aquí
`BNM` es el gestor de red: en vez de llamar a una pila concreta, la red pasa por BNM, que **decide**:
1. Si **BN da servicio** (hay tarjeta e1000 y DHCP responde), sirve la petición con BN (HTTP/HTTPS con TLS propio y verificado).
2. Si BN no da servicio (sin tarjeta, sin DHCP/enlace, o no pudo con esa petición), **pasa a iPXE** (`NET.BIN`) de reserva.
3. Si iPXE tampoco puede (no está `NET.BIN` o también falla), da `SIN CONEXION - Cable o Red?`.

```
BNM "get http://10.0.2.2:8080/x"      la baja por BN; si BN no puede, por iPXE; si no, error de conexión
BNM "get https://servidor/x"          igual, con TLS propio cuando va por BN
```
**Reintentos (0654):** si la conexión falla, o el servidor contesta 404 (solo en GET), 408, 425, 429 o 5xx (Render mientras despierta), BN/BNM vuelve a intentar hasta 4 veces en total,
esperando un poco más cada vez (ESC corta). Un 400/401/403 no se reintenta: no va a cambiar por insistir.
El fallback a iPXE usa el mismo buzón que PKG (`bosstash` -> memoria fija), así la respuesta vuelve igual. Probado en QEMU:
con tarjeta sirve por BN (`[BNM: servido por BN]`); con `-nic none` no hay BN ni iPXE y da `SIN CONEXION - Cable o Red?`.

**PKG y FORO ya pasan por BNM.** En vez de llamar a `NET` (iPXE) directo, PKG (lista y descarga de programas) y FORO (lista de
hilos y leer un hilo) llaman a BNM con `@bnm fetch <list|app> <url>`: BN baja la página y la deja en el mismo buzón `BSTH`
(`LIST_ADDR` / `APP_BASE`) que esperaban, con de-chunking para respuestas troceadas. Probado contra un hub local: PKG baja la
lista y un programa (`[BNM: 553 bytes por BN]`), verifica el SHA-256 y lo ejecuta; FORO baja la lista de hilos; todo por BN,
con iPXE de reserva automática. **Las subidas** (PKG `S`, FORO responder) siguen en iPXE por ahora (BN aún no hace POST).
**COSMOS** sigue en iPXE también: trocea URLs largas y cachea la config de red, así que su migración es aparte.

**BN es ahora la pila de red principal de BASIC-OS; iPXE queda de reserva.** BN hace DHCP, DNS, HTTP y HTTPS con TLS 1.3 propio
y verificado, todo en C puro. iPXE (`NET`) **no se borra**: se queda como respaldo por si BN no soporta algo todavía (una curva o
cifrado raro, Wi-Fi, o si falta `ROOTS.DER`). Lo que aún usa iPXE: **PKG, FORO y COSMOS** (el hub de Render y GitHub); migrarlos
a BN es la última costura pendiente. Todavía no hay Wi-Fi: BN es por cable / QEMU.

**Certificados (0008):** BN revisa fechas, nombre, firmas y que la cadena llegue a una autoridad de `ROOTS.DER`; si algo falla,
cancela y no pasa a iPXE. Un servidor tuyo con certificado propio se acepta una vez:
```
BN "confiar miserver.local:8443"     enseña la huella y pregunta (S/N); se guarda en /ETC/TLS.CFG
BN "olvidar miserver.local"          lo quita
```
Nota de seguridad honesta: falta la lista de revocación, y el generador de la clave efímera debería ser un CSPRNG más fuerte.
Para un SO casero está muy bien, pero no es OpenSSL.

## Red (NET) — iPXE, por ahora para HTTPS
`NET` carga `NET.BIN` (iPXE portado: drivers e1000/e1000e/rtl81xx/pcnet/virtio y muchos mas, TCP/IP, HTTP, **HTTPS**, DHCP, DNS, NTP, ping)
desde la particion FAT. Compilar con `tools/net/build.sh`; `mktinycore.sh` y `mkbashimg` lo incluyen si existe `tools/net/NET.BIN`.
`NET "dhcp;imgfetch -n x https://..."` ejecuta varios comandos separados por `;` (se para en el primero que falle). Dentro de BASIC las letras
salen en mayuscula: para minusculas en la cadena usa Shift (o escribe en la consola interactiva `NET`, donde es al reves).

**HTTPS** (hace falta para Render, GitHub...): `build.sh` embebe los certificados raiz del sistema (`/etc/ssl/certs/ca-certificates.crt`, 126 CAs de Mozilla;
`TRUST=otro.pem` usa otro paquete, `TRUST=none` los de fabrica de iPXE). Ademas, en `tools/net/overlay/interface/basicos/basicos.c`:
- **hora** del RTC (puertos CMOS 0x70/0x71): sin fecha correcta TLS rechaza todo certificado;
- **entropia** de respaldo (jitter del TSC en cada tic de 1024 Hz del RTC) para maquinas sin RDRAND, como el Turion II o QEMU `qemu64`;
- comando `bosstash <imagen> app|list`: copia lo bajado a memoria fija para `PKG`.
- comando `bospost <url>`: sube al hub (POST) lo que `PKG` dejó en memoria; necesita `tools/net/http-post.patch` (lo aplica `build.sh`).

> Resumen de las ultimas novedades: [`docs/NOVEDADES.md`](docs/NOVEDADES.md)

## Instalar (INSTALL)
`INSTALL` (o `EXEC "INSTALL.APP"`) copia BASIC-OS a otro disco, o al mismo USB del que arrancaste: primero carga todo
el sistema a la RAM y luego escribe.

1. Elige el disco destino (lo ves con `DRIVES`).
2. Elige el sistema de archivos:
   - **1) BOSFS** (Enter): la mejora de BFS: fechas, atributos, sumas, y crece si agrandas la partición. Ver
     [`docs/BOSFS.md`](docs/BOSFS.md).
   - **2) BFS**: el de antes. Usa todo el disco (10 GB, 1 TB...), nombres largos con carpetas, y no se rompe si
     se va la luz a media escritura. Ver [BFS](#bfs-el-sistema-de-archivos-de-basic-os).
   - **3) FAT32**: todo el disco (hasta 2 TB) con nombres largos; lo leen Linux (BASHTERM la monta en `/mnt`), Windows
     y cualquier otra computadora. No tiene diario: si se va la luz a media escritura pueden quedar clusters perdidos.
   - **4) FAT16**: el instalador viejo. Máximo ~2 GB y nombres 8.3.
3. Escribe el nombre del disco para confirmar (`HD1`). Se copian el arranque, el kernel, /SYS y todos los archivos
   (DOOM, COSMOS, NET.BIN, Linux, HUB.CFG, tus programas de `APPS`, `VIDEOS`...), se releen y se comparan. El sector de
   arranque se escribe al final: el disco solo arranca si todo llegó bien.

Solo se escriben discos que ve la BIOS (un USB de arranque sí; el USB nativo (EHCI) y los CD no). Se instala la versión con
la que arrancaste (desde la imagen super, la de 64 bits). Hace falta RAM para todo el sistema (QEMU: `-m 512`).
Probado en QEMU: un disco de 10 GB con BFS (arranca, PKG baja programas a `APPS/`, se cortó la máquina a media copia y el
disco quedó bien), FAT32 en un disco de 600 MB (arranca, guarda y `fsck.fat` lo da por bueno) y FAT16 en disco vacío y
en el mismo disco. **Pruébalo primero en una memoria USB, no en el SSD con tu Linux.**

> HTTPS con Render: Render manda la raiz "GTS Root R4" con firma cruzada de GlobalSign; iPXE solo reconoce raices por huella, asi que `tools/net/build.sh` aplica `x509-cross-signed-roots.patch` (acepta un certificado cuyo nombre y llave publica coinciden con una raiz de confianza). Probado en QEMU con una cadena igual a la de Render.

## BFS: el sistema de archivos de BASIC-OS
> Desde la 0008, los discos nuevos usan **BOSFS**, la mejora de BFS ([`docs/BOSFS.md`](docs/BOSFS.md)): ideas del sistema de
> archivos de BeOS/Haiku (atributos) y de XFS (grupos). Los discos BFS siguen funcionando igual, y los comandos son los mismos.

BFS (BASIC-OS File System, `bfs.h`/`bfs.c`) es el formato propio de BASIC-OS para discos. El mismo código va en el kernel y
en la herramienta de Linux `tools/mkbfs`.

- **Sin límite práctico de tamaño:** bloques de 4 KB con números de 64 bits. Un disco de 10 GB se usa entero.
- **Nombres largos** (hasta 255 bytes, UTF-8), con mayúsculas y minúsculas, y carpetas sin límite. Al buscar no importan las
  mayúsculas: BASIC escribe todo en mayúsculas y `LOAD "HD0.1:/JUEGOS/MI JUEGO.BAS"` encuentra `Mi juego.bas`.
- **Archivos por tramos (extents):** un video de 30 MB queda en uno o dos tramos seguidos (12 en el inodo y hasta 255 más).
- **Diario de metadatos:** cada operación (guardar, crear carpeta, borrar, renombrar) junta los bloques de control que cambia;
  primero escribe los datos, luego las copias al diario, luego la cabecera con su suma, y al final cada bloque a su lugar.
  Si se va la luz a la mitad, al montar se repite lo que quedó en el diario: queda lo viejo o lo nuevo, nunca un disco roto.
  `make bfs-test` lo prueba con miles de operaciones al azar y cortes simulados en cualquier punto, revisando todo después.
- **Partición tipo `0xB0`** en la tabla del MBR, desde el sector 4096 (antes van el arranque, el kernel y /SYS).

Desde BASIC (además de `DIR`, `TYPE`, `LOAD`, `PLAY`... que leen igual que en FAT):

| Comando | Qué hace |
|---|---|
| `SAVE "HD0.1:/JUEGOS/MI JUEGO.BAS"` | guarda el programa en el disco (sin `:` sigue yendo a las ranuras de `SAVE` de siempre) |
| `MKDIR "HD0.1:/JUEGOS"` | crea una carpeta (`RMDIR` la borra si está vacía) |
| `CP "HD0.1:/A.BVC","HD0.1:/VIDEOS/B.BVC"` | copia (el origen puede ser FAT, CD o BFS; el destino, BFS) |
| `MV "HD0.1:/A","HD0.1:/VIDEOS"` | renombra o mueve dentro del mismo disco (a una carpeta que existe: adentro) |
| `SCRATCH "HD0.1:/A"` (o `RM`) | borra un archivo o una carpeta vacía |

`DIR` de un disco BFS o FAT termina con los MB libres y el tipo. Los programas usan `K->fsop` (kapi v9: escribir, carpeta,
borrar, renombrar, espacio libre, dar formato; v10: también en FAT16/32); PKG, BCC y COSMOS guardan en `APPS/` y `VIDEOS/`
igual en BFS que en FAT. Los mismos comandos funcionan en discos FAT16/32.

Desde Linux (`tools/mkbfs`, lo compila `make`):

```sh
tools/mkbfs nuevo disco.img 10240 --arranque pc-basic.img   # disco de 10 GB que arranca BASIC-OS, todo BOSFS
tools/mkbfs meter disco.img ../video-prueba /VIDEOS         # una carpeta entera (o un archivo)
tools/mkbfs ls disco.img /VIDEOS
tools/mkbfs sacar disco.img /JUEGOS/MI\ JUEGO.BAS .          # sacar archivos o carpetas
tools/mkbfs mkdir | rm | mv | info | revisar disco.img ...
make bfs HUB_URL=https://... HUB_KEY=...                    # basic-os-bfs.img (BFS_MB=512) con DOOM, COSMOS, Linux, NET...
```

Lo que todavía no se puede: Linux (BASHTERM) arranca desde un disco BFS pero no lo monta en `/mnt` (sigue buscando una
partición FAT), y el escritorio aún no muestra nombres largos con acentos (la fuente es de 8 bits).

## Sistemas de archivos: BFS, FAT32, EXT4
BOSFS es el de por defecto (INSTALL y `make super`), pero se pueden usar los demás:

| | leer | escribir | dar formato (INSTALL / `FSOP_FORMAT`) |
|---|---|---|---|
| **BOSFS** (tipo 0xB0) | sí | sí, con diario (solo 64 bits) | sí (solo 64 bits) |
| **BFS** (tipo 0xB0) | sí | sí, con diario | sí |
| **FAT32** (tipo 0x0B/0x0C) | sí, nombres largos | sí, nombres largos | sí |
| **FAT16** (tipo 0x04/0x06/0x0E) | sí, nombres largos | sí, nombres largos | sí (máx. 2 GB) |
| **FAT12** (disquetes) | sí | no | no |
| **EXT2/3/4** (tipo 0x83) | sí: extents, bloques indirectos, carpetas htree, bloques de 1-4 KB | **no** | no |
| **ISO9660** (CD) | sí | no | no |

- **FAT:** al escribir se crean nombres largos (VFAT) con su nombre corto `NOMBRE~1.EXT`; los datos van primero, luego la FAT
  (todas sus copias) y al final la entrada de la carpeta. Se mantiene el FSInfo de FAT32. Las carpetas crecen solas; la raíz
  de FAT16 tiene 512 entradas fijas (cada nombre largo usa 2-3) y al llenarse da `?DISK FULL`. Probado contra `fsck.fat`:
  cientos de archivos con nombres largos, borrar, sobrescribir, mover carpetas, llenar la raíz.
- **EXT4 es de solo lectura** y así se queda: escribir ext4 bien (grupos, bitmaps, extents, htree, journal jbd2, sumas
  crc32c de metadatos) es un proyecto casi del tamaño de BFS, y un error rompería el Linux de alguien. Sirve para sacar
  archivos de una partición de Linux: `DIR "HD1.2:/home"`, `CP "HD1.2:/home/carlos/video.bvc","HD0.1:/VIDEOS/VIDEO.BVC"`.
  No lee discos con `inline_data`, `meta_bg`, cifrado o `casefold` (dice `?BAD FORMAT`).
- `make super SUPER_FS=fat` arma la partición compartida en FAT16 como antes (para que BASHTERM la vea en `/mnt`).

## Atajos para gente de UNIX/Linux
`LS` = `DIR`, `CAT`/`MORE`/`LESS` = `TYPE`, `RM` = `SCRATCH`, `CLEAR` = `CLS`, `MAN` = `HELP`, `LSBLK`/`DF` = `DRIVES`,
`LSPCI` = `PCI`, `PS` = `TAREAS`, `CPUS` = `NUCLEOS`. Aceptan el argumento sin comillas: `LS HD0.1:`, `CAT HD0.1:LEEME.TXT`, `RM JUEGO`. `UNIX` muestra la
tabla de equivalencias (para bash de verdad: `BASHTERM`).

### `~`, la carpeta actual y `~/DESKTOP`
`~` es la raíz del **disco del sistema** (la primera unidad que contesta: `HD0.1:`, `HD0:`, `HD1.1:`...). Ahí están
`APPS`, `BIN`, `HOME`... y **`DESKTOP`**. `CD`, `LS`, `MKDIR` y `RMDIR` entienden rutas sin unidad, desde la carpeta
actual: `CD DESKTOP`, `CD ..`, `CD /HOME/BOS`, `MKDIR JUEGOS`, `LS` (la carpeta actual; `LS HD1.1:` sigue igual).
`CD` a una carpeta que no existe da `?NO EXISTE ESA CARPETA`. Los listados empiezan con `..` (subir). `DIR` sin nada
sigue listando los programas guardados con `SAVE "NOMBRE"`.

**Lo que hay en `~/DESKTOP` sale en el escritorio**, como en Linux: una carpeta o un archivo nuevo ahí aparece como
icono (se vuelve a mirar cada 2 segundos) y un clic lo abre en ARCHIVOS (los `.SID` y `.PRG`, en el C64). Si el disco
no la tiene, el escritorio la crea.

**Archivos en el escritorio y en ARCHIVOS (0007):**
- **Clic derecho en el escritorio → NUEVA CARPETA**: crea `CARPETA` (o `CARPETA2`...) donde hiciste clic y deja el
  nombre marcado para escribir otro. Enter lo guarda, Esc lo deja como estaba.
- **Clic derecho en un archivo o carpeta del escritorio**: ABRIR, RENOMBRAR (se escribe sobre la etiqueta) y BORRAR
  (pregunta antes; no hay papelera y una carpeta tiene que estar vacía).
- **Arrastrar un icono del escritorio sobre una carpeta del escritorio** lo mete en ella.
- **ARCHIVOS** tiene CARPETA, RENOMBRAR y BORRAR abajo (BORRAR o Supr hay que pulsarlo dos veces). **Arrastra un
  renglón fuera de la ventana** y se copia a `~/DESKTOP` (sale en el escritorio; una carpeta se copia con todo lo de
  adentro). Soltarlo **sobre una carpeta de la lista** lo mueve ahí, y sobre `..` a la de arriba.

## Compilar BASIC a .BIN (bas2bin)
`tools/bas2bin` convierte un programa de PC BASIC en un `.BIN` de la tienda (módulo enlazado a 0x9000000) que PKG
ejecuta y que se puede subir al hub. Mismo código en Linux y dentro del sistema:

```
make bas2bin                                   # tools/bas2bin/bas2bin
tools/bas2bin/bas2bin JUEGO.BAS JUEGO.BIN      # nativo (por defecto)
tools/bas2bin/bas2bin -p JUEGO.BAS JUEGO.BIN   # empaquetado
```
Con líneas `REM ICONO "NOMBRE"` y `REM ICB ...` el `.BIN` sale con icono de escritorio (ver [BMG](#bmg-motor-de-juegos-para-basic-basic-os-motor-game)).
En el sistema: `PKG`, tecla **C**, el nombre de un programa guardado con `SAVE` o la ruta de un `.BAS`
(`HD0.1:DEMO.BAS`), y el modo. El `.BIN` queda en `HDn.1:/APPS/` y aparece en la lista; con **S** se sube.

- **Nativo:** traduce el BASIC a código x86-64 (unas 30 veces más rápido que el intérprete en bucles). Compila
  aritmética, `IF/GOTO/GOSUB/FOR/NEXT`, `PRINT`, `INPUT`, cadenas y sus funciones. Las sentencias que no conoce
  (`PLOT`, `SOUND`, `LOCATE`, `POKE`, `CLS`...) y funciones como `PEEK` o `XMAX` las calcula en nativo y se las
  pasa al intérprete ya con números (kapi 5: `basic_do`/`basic_eval`). Errores como `GOTO` a una línea que no existe
  o mezclar números y cadenas salen al compilar, no al correr. Solo PC BASIC de 64 bits.
- **Empaquetado:** el `.BIN` lleva el texto y lo corre el intérprete: todo el lenguaje, misma velocidad. Funciona
  también en 32 bits.

## Tienda de programas (PKG + hub)
`PKG` (o `EXEC "PKG.APP"`) baja por Ethernet y HTTPS la lista de programas de un **hub** (`hub/server.py`, pensado para Render, que a su vez los toma de la
carpeta `store/` de tu repo de GitHub), te deja elegir uno, comprueba su SHA-256 y lo ejecuta.
PKG guarda cada programa en `HDn.1:/APPS/` del disco del sistema (BFS, FAT16 o FAT32; lo escribe el kernel con `K->fsop`) y la próxima vez lo ejecuta desde el disco sin red (`+N` lo baja otra vez, `-N` lo borra).

**Buscar (cuando hay muchos paquetes):** la lista sale de 12 en 12 (las flechas, o `N` y `A`, cambian de página). `F texto` filtra por nombre o descripción (`F` solo quita el filtro), `T` lista las etiquetas con cuántos paquetes tiene cada una y `T juego` muestra solo esa. La etiqueta es el `[texto]` con que empieza la descripción al subir (`[juego] Mi juego`). Los números no cambian al filtrar: son los de la lista completa. Hasta 400 paquetes.

**Paquetes:** `NOMBRE.BIN` (módulo, se ejecuta), `NOMBRE.BAS` (programa BASIC en texto: PKG lo carga y sale; escribe `RUN`) o
`NOMBRE.PKG` (comprimido, ver abajo).

**Paquetes comprimidos `.PKG` (0654):** un `.PKG` es un tar.gz con uno o varios archivos (o un `.gz` de un solo `.BIN`). PKG comprueba su
SHA-256, lo guarda en `HDn.1:/.CACHEPKG/`, lo desempaqueta en `/APPS` y abre el `NOMBRE.BIN` que trae dentro. El kernel vacía
`/.CACHEPKG` en cada arranque (da igual si apagaste bien o se fue la luz). En la lista, `MPLAY.PKG` sale `[en disco]` si ya está
`/APPS/MPLAY.BIN`. Sirve para lo que no cabe en el hub tal cual y para bajar menos: MPLAY pasa de 6.7 MB a 2.5 MB.
`make pkgs` (`tools/mkpkg.sh --grandes`) arma un `.PKG` por cada `.BIN` de más de 2 MB; `tools/mkpkg.sh NOMBRE archivo...` arma uno a mano.

**Dependencias y metapaquetes (0654):** un `.BIN` puede llevar su ficha dentro (`sys/binmeta.h`):

```c
#include "sys/binmeta.h"
BIN_META("Description: [video] Reproductor de video\n"
         "Dependences: [mplayav1, netsurf]\n");
```

- `Dependences:` (o `Dependencies:`): PKG busca cada nombre en la lista del hub **por parecido** (sin importar mayúsculas ni extensión:
  `netsurf`, `NETSURF.BIN` y `Net-Surf` valen igual), instala lo que falte y después abre el programa.
- `Contains:` convierte el paquete en un **metapaquete**: PKG instala lo que nombra y no ejecuta nada (ejemplo: `RUBY.BIN` = `[mruby, irb]`).
- `Description:` sale como descripción por defecto al subirlo con **S**.
- `I 3 6 8` instala varios de una vez sin abrirlos y sigues en la tienda.
**Subir (tecla S en PKG):** escribe el nombre de un programa guardado con `SAVE` (se sube como `NOMBRE.BAS`) o la ruta de un
archivo de la partición (`HD0.1:APPS/MIAPP.BIN`), el nombre en el hub y una descripción. Viaja por HTTPS como POST a
`HUB/upload` (comando `bospost` de `NET.BIN`, máximo 2 MB desde BOS). El hub pide la clave `HUB_KEY`: ponla como segunda línea de
`HUB.CFG` (`make super HUB_URL=https://... HUB_KEY=...`) o PKG te la pregunta. Ojo: quien tenga una imagen con la clave puede subir.
Los programas son modulos PCBM enlazados a **0x9000000**; `make store` compila `apps/*.c` a `store/*.BIN`. Necesita ~180 MB de RAM (QEMU: `-m 256 -nic user,model=e1000`).
La direccion del hub va en `HUB.CFG` (`make pc-basic-doom.img HUB_URL=https://...`) o se escribe con la tecla `U`; no hay una por defecto a proposito.
Guia completa de despliegue y seguridad: [`hub/README.md`](hub/README.md).

**Publicar desde Linux:** el hub sirve la carpeta `store/` del repo, así que lo más simple es poner ahí los `.BIN`/`.PKG` y hacer `git push`.
También `tools/hubsync.sh` (con `HUB_URL` y `HUB_KEY` exportadas) compara `store/` con el hub, borra la versión vieja de lo que cambió y
sube la nueva; sube el `.PKG` en lugar de un `.BIN` de más de 2 MB y deja los metapaquetes al final. `--ver` solo muestra lo que haría y
`--todo` además borra del hub lo que ya no está en `store/`. Desde Linux el hub acepta subidas de hasta 16 MB.

### Programas reubicables (RAM dinámica, KAPI v13)
Los `.BIN` de la tienda ya no tienen que vivir en 0x9000000: el Makefile enlaza cada programa **dos veces** (a `0x9000000` y a `0x19000000`) y
`tools/mkreloc A.BIN B.BIN SALIDA.BIN` compara ambos: cada u32 que cambia exactamente `0x10000000` es una dirección. Esas posiciones se guardan
(LEB128) en una cola `RLOC` al final del `.BIN`. `binload.c` reserva bancos con `ram_api`, copia la imagen, suma el desplazamiento y pone a cero el bss.
Efectos: NetSurf, un juego y PKG pueden estar abiertos a la vez; al cerrar la ventana los bancos se liberan (míralo con `RAM`); un fallo muestra
el nombre del programa y la dirección para `addr2line`. Un `.BIN` viejo (sin cola) y un sistema viejo (que ignora la cola, está dentro del bss) siguen funcionando.
Para tus programas: `make store/NOMBRE.BIN` ya lo hace; para NetSurf, `tools/netsurf/build.sh`. Uso desde C: ver `K->binload` en [`KAPI.md`](KAPI.md).

## Rendimiento: PERFIL, MEDIR y la caché de disco
Para optimizar con números y no a ojo (64 bits). Todo explicado en [docs/RENDIMIENTO.md](docs/RENDIMIENTO.md).
- `PERFIL ON` … `PERFIL [n]`: perfilador por muestreo (1000 muestras por segundo y por núcleo). Dice en qué funciones
  se va el tiempo, cuánto dentro de la BIOS y cuánto en cada programa. Los nombres salen de `KSYMS.TXT`, que se arma al
  compilar (`tools/ksyms.py`).
- `MEDIR ["archivo"]`: disco (en frío y otra vez, comprobando que los datos sean iguales), memoria y BASIC.
- `CACHE [VACIAR|OFF|ON]`: la caché de disco. 32 MB de RAM para los discos fijos (HD*): lo que se lee seguido (carpetas,
  la FAT, los módulos) sale de la RAM. Escribe al disco al momento, así que nunca guarda algo distinto de él.
- `TIMER`: milisegundos desde el arranque, para medir tus programas (`T=TIMER: ... : PRINT TIMER-T`).
- `ATTR "F"[,"NOMBRE"[,"VALOR"]]` y `FIND "NOMBRE[=VALOR]"` (0008, discos BOSFS): lista, lee, pone o busca atributos. Ver [`docs/BOSFS.md`](docs/BOSFS.md).
- `DISCO AHCI ESCRIBE` (0008): lee y escribe los discos SATA por AHCI. `DISCO AHCI` solo lee; `DISCO BIOS` lo apaga.
- `CRASH 0|6|13|14` (0008, root, 64 bits): truena el sistema a propósito para ver la Purple Display. Se pierde lo que no guardaste.
- `ZONA [-6|5.5|5:30|UTC|LOCAL]` (0008): la zona horaria, guardada en el disco. `ZONA UTC` y `ZONA LOCAL` dicen cómo está el
  reloj de la placa: en UTC (QEMU, Linux) o en hora local (Windows). También en CONFIG → FECHA Y HORA.
- `DISCO [AHCI|BIOS]`: por dónde se lee el disco. `DISCO AHCI` lee los discos SATA directo por la controladora, con DMA
  (sin bajar a modo real ni parar los otros núcleos); solo engancha un disco si da los mismos datos que la BIOS, y las
  escrituras siguen por la BIOS. Queda guardado (al arrancar se vuelve a enganchar); `DISCO BIOS` lo apaga. En QEMU hace
  falta una controladora AHCI (`-machine q35`); con `-machine pc` el disco es IDE y sigue por la BIOS.

## Bancos de RAM ("salto de RAM", comando RAM)
La memoria alta se reparte en **bancos de 32 MB** a partir de `0x9000000`. Un programa pide N bancos seguidos y el kernel le da
los primeros que estén libres; si ya están ocupados salta a los siguientes, hasta que se acabe la RAM. Al terminar los devuelve.

- `RAM` (o `BANCOS`) en BASIC muestra el mapa: cuánta RAM hay, cuántos bancos están libres y quién tiene cada uno. Los huecos
  donde la BIOS dice que no hay RAM (por ejemplo el hueco PCI debajo de 4 GB) salen como `(SIN RAM)`.
- **Banco 0** (`0x9000000`) = `TIENDA`: el programa de la tienda que está corriendo. **Banco 1** (`0xB000000`) = `SISTEMA`: buzón de
  NET, lista de PKG, escritor FAT, tablas de PLAY y las tablas de página. Esos dos son fijos; del banco 2 en adelante se prestan.
- El kernel ahora mapea **toda** la RAM que reporta la BIOS (antes solo el primer GB), con páginas de 2 MB. `PEEK`/`POKE` también
  llegan ahí. En 32 bits el límite es lo que cabe debajo de 4 GB.
- Para los módulos: `K->ram(RAM_ALLOC, 0, n, "NOMBRE")` da la dirección del primer banco (0 si no hay), `K->ram(RAM_FREE, dir, 0, 0)`
  los devuelve, `RAM_FREEALL` devuelve todo lo de un dueño y `RAM_INFO` da el total, los libres, el tamaño y el final de la RAM (kapi v7).
  En C con BCC: `bos_ram(n)`, `bos_ram_free(p)` y `bos_ram_info(...)`.
- **MPLAY** ya pide sus bancos (hasta 1 GB, lo que haya libre; mínimo 64 MB) y los devuelve al cerrar, en vez de quedarse con toda la RAM.
- Lo siguiente: que PKG, FORO, COSMOS, PLAY y NET.BIN también pidan bancos (así se podrán usar mientras MPLAY está abierto) y que los
  `.BIN` traigan tabla de reubicación para correr en cualquier banco, no solo en el 0.

## Tareas y procesos (comando TAREAS)
BASIC-OS todavía no tiene procesos completos (cada programa con su memoria), pero ya tiene sus dos primeras capas:

- **El escritorio ya no se congela cuando una ventana tarda.** Si una ventana se queda trabajando (COSMOS bajando una página,
  por ejemplo) y mientras tanto el sistema revisa el teclado, el escritorio hace un "servicio anidado": mueve el ratón, pinta las
  demás ventanas y el fondo (MPLAY sigue reproduciendo, el cubo sigue girando). A la ventana ocupada no se le manda nada ni se deja
  cerrar hasta que termine, y mientras tanto no se abren programas nuevos (podrían pisar su memoria o la de NET).
- **Tareas en el kernel** (`task.c`, kapi v8): cada tarea tiene su pila (1 MB, de un banco de RAM `TAREAS`) y sus
  registros. La CPU cambia de tarea cada vez que alguien espera (el kernel llama a `task_yield()` desde `kbd_poll()`, que es lo que
  usan todos los bucles que esperan teclas, el escritorio e iPXE). `TAREAS` (o `PS`) en BASIC muestra la lista con su estado.
  `K->task(TASK_NEW, fn, arg, "NOMBRE")` crea una, `TASK_YIELD` cede la CPU, `TASK_SLEEP` duerme, `TASK_EXIT`/`TASK_KILL` terminan.
  Cuando un programa de la tienda se cierra, PKG y el escritorio terminan las tareas que dejó (su código se va a borrar).
- **Interrupciones y multitarea preemptiva** (`irq.c`, solo 64 bits). El kernel ya tiene IDT, TSS y el reloj (PIT) a 1000 Hz:
  - **La CPU descansa.** Los bucles que esperan (el cursor de BASIC, `SLEEP`, el escritorio, `FRAME`) hacen `hlt` hasta el siguiente
    milisegundo en vez de dar vueltas: QEMU pasa de ~98% de CPU a ~0% con BASIC esperando, y a ~7% jugando COMETAS.
  - **Preempción:** cada 10 ms, si la tarea está corriendo código de un programa (dirección >= 0x9000000) y hay otra lista, el reloj
    le quita la CPU aunque nunca ceda (se guardan todos los registros, también SSE con `fxsave`). El código del kernel no se interrumpe
    para cambiar de tarea ("candado grande"): así no hacen falta candados por todo el kernel. El reloj usa su propia pila (IST) para
    no pisar la zona roja de 128 bytes de los programas compilados con gcc (MPLAY).
  - **Las llamadas a la BIOS** (los discos que se leen por INT 13h) devuelven el PIC, el PIT y la tabla de interrupciones a como los
    espera la BIOS y luego los vuelven a poner; Linux (BASHTERM, Tiny Core) arranca igual que antes.
  - **Pantalla de error.** Una excepción (división entre cero, fallo de página, protección general...) ya no reinicia la máquina de
    golpe: sale una pantalla con el nombre de la excepción, RIP, RSP, registros, lo de arriba de la pila y si fue en un programa de la
    tienda; una tecla reinicia. Si pasa en el escritorio, primero vuelve a la consola para que se vea.
  - **El reloj del sistema** (`K->ms`, el ritmo del escritorio y del audio) sale del PIT, no del TSC: en CPUs AMD K10
    (Turion II, Athlon II, Phenom) el TSC se frena cuando el núcleo duerme (C1E), y con KVM eso trababa MPLAY y PLAY.
  - En 32 bits todo sigue como antes (sondeo, sin `hlt`).
- **En C con BCC:** `bos_tarea(funcion, arg, "NOMBRE")` (la función lleva `__callback`), `bos_ceder()`, `bos_dormir(ms)`,
  `bos_tarea_matar(n)`, `bos_tarea_actual()`. Con la preempción, una tarea que da vueltas sin ceder ya no traba a las demás
  (prueba: tres bucles que nunca ceden reciben 20 turnos cada uno en un segundo).
- **Varios núcleos (0654):** `NUCLEOS` lista los núcleos y elige el modo (se aplica al reiniciar). En AYUDANTES (de serie)
  los demás núcleos hacen cálculos repartidos (`K->cpu(CPU_RUN, ...)`); en SMP las tareas corren en cualquier núcleo a la vez, con
  un candado grande para el código del kernel, y `TAREAS` dice en qué núcleo va cada una. Ver [`docs/NUCLEOS.md`](docs/NUCLEOS.md).
- **Lo que sigue:** que los procesos de ring 3 corran también en los demás núcleos.

## BMG: motor de juegos para BASIC (BASIC-OS Motor Game)
`bmg.c` le da a BASIC sprites con fondo que se repone solo, cuadros a ritmo fijo, choques y teclas apretadas. Funciona a pantalla
completa y dentro de una terminal del escritorio.

| Instrucción | Qué hace |
|---|---|
| `SPRITE DEF n, ancho, alto [, zoom]` | define el sprite `n` (0-31), hasta 32x32; `zoom` 1-4 lo dibuja más grande (con 2, un 16x16 ocupa 32x32) |
| `SPRITE ROW n, fila, "0011.."` | una fila del dibujo: un dígito hex por pixel = color del C64 (0-F); `.` o espacio = transparente |
| `SPRITE COPY destino, origen` | copia el dibujo (varios enemigos iguales) |
| `SPRITE n, x, y` | lo pone en `x,y` (se ve en el siguiente `FRAME`) |
| `SPRITE OFF n` / `SPRITE OFF` | lo quita (o todos) |
| `FRAME [fps]` | dibuja los sprites donde quedaron y espera al siguiente cuadro (30 por segundo, o los que digas). Lo que había debajo de cada sprite se guarda y se repone al moverlo: el fondo de `PLOT`/`LINE`/`BOX` no se borra |
| `HIT(a, b)` | -1 si los sprites `a` y `b` se tocan (pixel a pixel, lo transparente no cuenta), 0 si no |
| `KEYDOWN(k)` | -1 si la tecla está apretada **ahora** (para mover sin esperar la repetición): `k` = `ASC` de la letra, 32 espacio, 13 Enter, 145/17/157/29 flechas arriba/abajo/izquierda/derecha, 256+n = scancode n |

`RUN` borra los sprites de la corrida anterior y `CLS` olvida lo que había debajo. Lo guardado y los dibujos ampliados van en un banco
de RAM `BMG` (se pide la primera vez). Un juego típico:

```basic
10 SPRITE DEF 0,8,8,2
20 FOR N=0 TO 7:SPRITE ROW 0,N,"..1111..":NEXT N
30 X=100
40 IF KEYDOWN(157) THEN X=X-4
50 IF KEYDOWN(29) THEN X=X+4
60 SPRITE 0,X,200:FRAME:GOTO 40
```

**COMETAS** (`tools/bmg/cometas.bas`, `store/COMETAS.BIN`) es el juego de ejemplo: flechas para mover la nave, espacio para disparar,
3 vidas y sube de nivel cada 100 puntos. Se baja con PKG y aparece en el escritorio con su icono; con doble clic corre en una terminal.
`make juegos` lo vuelve a compilar.

**Juegos de BASIC con icono.** bas2bin ahora mete un icono de escritorio en el `.BIN` si el programa trae estas líneas (el intérprete
las ignora porque son `REM`):

```basic
1 REM ICONO "COMETAS"
2 REM ICB ......CCCC......
3 REM ICB ....CCFFFFCC....
...
```

`REM ICONO` es el nombre bajo el icono y cada `REM ICB` una fila del dibujo (igual que un `.ICB`: dígito hex = color, `.` = nada;
16x16 queda bien). Funciona con `tools/bas2bin/bas2bin` en Linux y con la tecla **C** de PKG. Cuando el escritorio abre un `.BIN` de
bas2bin, lo corre en una terminal (como si escribieras `RUN`); mientras corre no se abre otro programa de la tienda encima.

## Teclado (KEYB)
Al arrancar, después de la pantalla de carga, aparece un menú para elegir el teclado con las **flechas** y **Enter**:
**ES** (España, el de siempre), **LA** (latinoamericano) o **US** (Estados Unidos). Sale marcado el que elegiste la última vez y,
si no tocas nada, arranca solo con ese en 8 segundos. La elección se guarda en el disco de arranque (sector 514, el hueco libre
entre el directorio de `SAVE` y sus datos), así que se recuerda al apagar; desde un CD solo dura hasta reiniciar.

Para cambiarlo después: `KEYB` (abre el mismo menú), o directo `KEYB ES`, `KEYB LA`, `KEYB US`. Afecta a todo: BASIC, el escritorio,
FORO, COSMOS y los programas de la tienda. Todavía no hay teclas muertas (los acentos con ´ salen como apóstrofo).

## Foro de texto (FORO + hub + GitHub)
`FORO` (o `EXEC "FORO.APP"`) es un foro de texto que usa el mismo hub que PKG. El hub guarda cada hilo como un archivo
`foro/NNNNNN.txt` del repo de GitHub (un commit por mensaje), así que no necesita base de datos y todo queda a la vista en GitHub.

- **Leer:** la lista muestra los hilos con más actividad primero (12 por página, flechas o `+` / `-` para cambiar de página).
  Escribe el número para leer un hilo; se pausa cada pantalla (Enter sigue, Q sale).
- **Escribir:** `N` = hilo nuevo (título y mensaje), y dentro de un hilo `R` = responder. El mensaje se escribe en un editor de
  pantalla completa: el texto **pasa solo al siguiente renglón** (se corta por palabras), **Enter** hace un renglón nuevo (se pueden
  dejar renglones en blanco), **Retroceso** puede volver al renglón de arriba, **TAB envía** y **ESC dos veces** descarta. Abajo siempre
  se ve un contador `[312/1400]` que se pone rojo cerca del límite. La ñ, ¿, ¡ y º del teclado se mandan como UTF-8 (en GitHub y en
  el cliente SDL se ven bien). Tu nombre se pide una vez por sesión. Se usa la clave de `HUB.CFG` (2a línea), la misma de PKG.
- **Límites del hub:** 1500 letras por mensaje, 60 mensajes por hilo, 500 hilos, un mensaje cada 15 s y 20 por hora por conexión.
  Como la consola solo pinta ASCII, el hub quita los acentos al mandarlo al sistema (en GitHub se guarda el texto original).
- **Moderar:** borra o edita el archivo del hilo en GitHub; con el webhook el hub lo nota al instante.
- **Desde Linux (cliente SDL):** `make tools/forosdl` y `tools/forosdl` (usa `https://basic-os.onrender.com`; otro hub: `tools/forosdl https://mi-hub...`).
  Ventana con la lista de hilos, lectura con rueda del ratón, y escribir con acentos y ñ (`Ctrl+Enter` envía). Necesita SDL2, SDL2_ttf,
  una fuente monoespaciada y el programa `curl` (Arch: `sudo pacman -S sdl2 sdl2_ttf ttf-dejavu curl`). La clave la busca en
  `~/BASIC-OS/hub.key`, en `HUB.CFG` o en `BASICOS_HUB_KEY`, o te la pide; tu nombre y la clave se guardan en `~/.config/basicos-foro.cfg`.
  En GitHub el texto queda con acentos; la consola de BASIC-OS los ve sin acento. Los renglones largos se parten a 78 letras.
- Variables del hub: `FORO=0` lo apaga, `FORO_PATH` (carpeta, `foro`), `FORO_KEY` (si no, usa `HUB_KEY`), `FORO_OPEN=1`
  (escribir sin clave), `FORO_MIN_GAP` y `FORO_PER_HOUR`.

## Ventanas para los programas (WTK)
`sys/wtk.h` es el **kit de ventanas** de BASIC-OS: el programa declara sus controles y WTK los dibuja y atiende el teclado, el ratón
y el cambio de tamaño. Es una cabecera, así que sirve igual para las apps de `/SYS` y para los programas de la tienda (`.BIN`).

| Control | Función | Avisa (callback) |
|---|---|---|
| Etiqueta | `wt_label(x, y, texto)` | — |
| Botón | `wt_button(x, y, w, h, texto, cb)` | al pulsarlo (clic, Enter o Espacio) |
| Casilla | `wt_check(x, y, texto, &valor, cb)` | al marcarla o desmarcarla |
| Caja de texto | `wt_input(x, y, w, buffer, tamaño, cb)` | con Enter (lo escrito siempre está en el buffer) |
| Lista | `wt_list(x, y, w, h, renglones, n, &seleccion, cb)` | al cambiar la selección y con Enter o doble clic (`wt_ev`) |
| Barra de progreso | `wt_progress(x, y, w, h, &valor, maximo)` | — |
| Marco con título | `wt_box(x, y, w, h, titulo)` | — |
| Lienzo | `wt_canvas(x, y, w, h, dibujar, clic)` | clic y arrastre con coordenadas del lienzo |
| Menú | `wt_menu(titulo, opciones, n, cb)` | con el número de opción |

- **Anclas** (`wt_anchor(id, ...)`): `WT_FILLW` / `WT_FILLH` estiran hasta el borde, `WT_RIGHT` / `WT_BOTTOM` pegan el control a la derecha o abajo.
- **Más:** `wt_text`, `wt_color`, `wt_show`, `wt_enable`, `wt_items`, `wt_focus`, `wt_msg` (aviso con botón OK; el texto se parte solo),
  `wt_title`, `wt_close`, `wt_on_tick` (~60 veces por segundo), `wt_on_key`, `wt_on_close`, `wt_on_resize`, `wt_background`.
- **Teclado:** Tab cambia de control, flechas en listas y menús, Enter/Espacio pulsan. En las cajas, sin Shift = minúsculas.
- **Abrir la ventana:** `mod_main` hace `K = k;` y `return wt_window("Titulo", ancho, alto, redimensionable, armar);`, donde `armar()` crea los controles.
  El ejemplo completo es `apps/demowin.c` (`DEMOWIN.BIN` en la tienda): menú, caja de texto, lista de colores, lienzo para pintar con el ratón y barra animada.

**Programas de la tienda con ventana.** Si un `.BIN` devuelve `MOD_WINAPP`, PKG le pasa su ventana al escritorio. Desde la consola,
el escritorio se abre solo con esa ventana (lo mismo pasa con `EXEC "COSMOS.APP"` o cualquier app de ventana); desde una terminal del escritorio aparece al lado.
Mientras esa ventana está abierta, su código ocupa la memoria de la tienda (0x9000000), así que PKG, FORO, COSMOS y PLAY esperan
a que la cierres (`sys/binwin.h`). Solo puede haber un programa de la tienda con ventana a la vez.

## BCC: compilador de C (BASIC-OS COMPILER C)
BCC compila C a programas `.BIN` de la tienda, para portar programas sin reescribirlos en BASIC. Escribe el código x86-64
directo (sin ensamblador ni enlazador) y trae su propia biblioteca de C, así que un `.c` normal con `printf`, `malloc`, `strcpy`,
`fopen`... compila tal cual. Hay dos versiones del mismo compilador:

- **Dentro de BASIC-OS:** `store/BCC.BIN` (paquete de la tienda). Se corre desde PKG, pide el archivo (`HD0.1:/SRC/HOLA.C`), lo compila
  (unos 50 ms en QEMU) y guarda `HD0.1:/APPS/HOLA.BIN`; luego sale en la lista de PKG con su número. Los `#include "x.h"` se buscan en
  la misma carpeta del `.c`. Necesita ~180 MB de RAM (como PKG). Todavía no hay un editor de texto en el sistema: el `.c` se copia a la
  partición desde Linux: `super-basicos.img` ahora es BOSFS (`tools/mkbfs mkdir super-basicos.img /SRC` y
  `tools/mkbfs meter super-basicos.img hola.c /SRC`; encuentra la partición solo); con `make super SUPER_FS=fat` es FAT y se
  usa mtools: la FAT empieza en el byte 6291456
  (`mmd -i super-basicos.img@@6291456 ::/SRC` la primera vez y `mcopy -i super-basicos.img@@6291456 hola.c ::/SRC/HOLA.C`); en
  `pc-basic-doom.img` y `completo64.img` empieza en 2097152.
- **En Linux:** `make bcc` hace `tools/bcc/bcc` y `tools/bcc/bccrun`. `tools/bcc/bcc hola.c -o HOLA.BIN` da el mismo `.BIN`, y
  `tools/bcc/bccrun HOLA.BIN` lo corre en Linux (imita la consola, el teclado y los archivos) para probar sin arrancar el sistema.
  `make bcc-test` compila las pruebas de `tools/bcc/tests/` con gcc y con BCC y compara las salidas.

**Qué entiende:** `char`/`short`/`int`/`long` con y sin signo, `_Bool`, punteros, arreglos (también de varias dimensiones), `struct`,
`union`, `enum`, `typedef`, punteros a función, funciones variádicas (`stdarg.h`), `static`, `goto`, `switch`, valores iniciales con
`{...}` y `.campo =`, cadenas en UTF-8 (se ven bien en la consola: `printf("Año ñandú")`), y el preprocesador completo
(`#include`, `#define` con argumentos, `#`, `##`, `__VA_ARGS__`, `#if`/`#elif`/`#ifdef`, `#pragma once`).
**Todavía no:** `float`/`double`, pasar o devolver `struct` por valor (usa punteros), campos de bits y literales compuestos.
Los errores salen como `HOLA.C:12: error: falta un ';' antes de esto`.

**Biblioteca** (todos los encabezados estándar son el mismo, `lib/bcc.h`): `stdio` (`printf` y familia con `%d %u %x %o %c %s %p`, ancho,
precisión y `l`/`h`; `puts`, `getchar`, `fgets`, `scanf`/`sscanf` simples, `fopen`/`fgets`/`fread`/`fseek` **solo para leer**),
`stdlib` (`malloc`/`free`/`realloc`/`calloc`, `atoi`, `strtol`, `qsort`, `bsearch`, `rand`, `exit`), `string.h` completo, `ctype.h`,
`assert.h`, `time.h` (`clock`, `time` en segundos desde el arranque). Lo que se escribe en la consola sale sin Shift en minúsculas
(como en FORO). Solo entra al `.BIN` lo que el programa usa (un "hola mundo" pesa ~11 KB).

**Para BASIC-OS** (`#include <bos.h>`): `bos_basic("CIRCLE 100,100,50,7")` ejecuta cualquier sentencia de BASIC (así se dibuja:
`PLOT`, `LINE`, `BOX`, `CIRCLE`, `COLOR`, `LOCATE`, `CLS`, `SOUND`...), `bos_eval("XMAX", &w)` evalúa una expresión, `bos_key()` espera
una tecla, `bos_inkey()` sin esperar, `bos_esc()`, `bos_ms()`, `bos_sleep(ms)`, `bos_sound(...)`, `bos_mouse(&x, &y, &b)`,
`bos_read_file(...)`. Ejemplos en `tools/bcc/ejemplos/` (`hola.c`, `adivina.c`, `dibujo.c`).

**Cómo está hecho:** convención de llamada propia (argumentos en la pila de 8 en 8 bytes, resultado en `rax`), así `stdarg` es trivial;
para llamar al kernel está la intrínseca `__kcall(__KO_campo, ...)` (convención SysV sobre `struct kapi`), y una función marcada
`__callback` recibe argumentos SysV (para pasarle funciones al kernel). Cada programa tiene su propia pila de 1 MB en su `.bss` (la del
kernel es de 32 KB) y el montón va del final del programa hasta 0xB000000. La biblioteca está escrita en C (`lib/bcclib.c`) y viaja dentro
del compilador (`mklib.py` la convierte en `bcclib.h`); se compila junto con cada programa. El analizador sigue el estilo de chibicc.

## MPLAY: video con FFmpeg (paquete opcional de la tienda)
`MPLAY.BIN` es un reproductor de video hecho con **FFmpeg 7.1** que corre dentro de BASIC-OS como una **ventana del escritorio**,
con su propio **icono**. Se instala desde `PKG` (queda en `APPS` del disco) y desde ahí aparece el icono MPLAY en el escritorio.

- **Ventana:** lista de los videos que encuentra en los discos (en la raíz y en la carpeta `VIDEOS`). Barra con Abrir,
  reproducir/pausa, −10 s / +10 s, barra de avance (clic para saltar), tiempo y volumen. La ventana se puede mover y agrandar.
- **Teclas:** Espacio = pausa, ← / → = −10 / +10 s, ↑ / ↓ = volumen, A = abrir otro. Un clic en el video también pausa.
- **A todo color:** con la ventana activa, MPLAY le pide al kernel un "hueco" en el escritorio (`K->overlay`, kapi 6) y pinta el
  video directo en la pantalla. Sin foco se ve en los 16 colores del escritorio, con tramado.
- **Formatos:** MP4/MOV, MKV/WebM, AVI, OGG, FLV, MPEG-TS/PS, y audio suelto MP3, WAV, FLAC, AAC.
  **Video:** H.264, H.265 (HEVC), MPEG-4, MPEG-1/2, VP8, VP9, Theora, MJPEG, y AV1 con el plugin. **Audio:** AAC, MP3, MP2, Vorbis, Opus, FLAC, AC-3, PCM.
- **Plugin AV1 (`MPLAYAV1.BIN`):** va aparte, porque es otra librería (dav1d, ~1.9 MB). Se baja con `PKG` como cualquier paquete
  y MPLAY lo carga solo cuando un video es AV1 (YouTube manda AV1 muy seguido). Sin el plugin, MPLAY avisa y deja oír el audio.
  Los plugins siguen `tools/mplay/plugin.h`: un `.BIN` enlazado en 0xAA00000 que devuelve una tabla de funciones (abrir, mandar, sacar cuadros…).
- **RAM:** el archivo se carga entero en memoria. MPLAY pide bancos de RAM al kernel (hasta 1 GB de lo que esté libre, mínimo 64 MB) y
  los devuelve al cerrar; el video tiene que caber en eso con unos 60 MB de sobra (en QEMU usa `-m 512` o más).
- **Cómo funciona:** FFmpeg se compila con **musl** como si fuera para Linux. `tools/mplay/linux.c` es una capa de "Linux falso":
  `SYSCALL` cae en ella y traduce lo que pide musl a la kapi (`write` a la consola, `mmap` a sus bancos de RAM, `clock_gettime` a `K->ms`).
  En modo ventana musl se queda "residente": cada callback entra con `bos_enter()` y corre en una pila propia de 4 MB (la del kernel es de 32 KB).
- **Iconos para programas de la tienda:** cualquier `.BIN` puede traer su icono con `BIN_ICON("NOMBRE", "ICB\n...")` (`sys/binicon.h`).
  El escritorio mira la carpeta `APPS` y pone un icono por cada uno; con un clic lo carga y, si devuelve `MOD_WINAPP`, abre su ventana.
- **Compilar:** `make mplay` y `make mplayav1` (la primera vez bajan y compilan FFmpeg y dav1d; necesitan `musl-gcc`, `nasm`, `git`,
  y para dav1d `meson` y `ninja`). Salen `store/MPLAY.BIN` (~7 MB) y `store/MPLAYAV1.BIN`; `make pkgs` los junta en `store/MPLAY.PKG`
  (~3.4 MB), que es lo que se publica en el hub: PKG lo desempaqueta y deja los dos en `/APPS`.

## Navegador COSMOS (Minimal Motor de Cosmos Browser)
Icono **COSMOS** en el escritorio (tecla **N**) o `EXEC "COSMOS.APP"` desde BASIC. Es una **ventana** del escritorio (se puede mover,
maximizar y cambiar de tamaño: la página se vuelve a maquetar al ancho nuevo).

- **Motor:** el *Minimal Motor (MM)* de Cosmos Browser (COS-Mods): `html.c` (HTML + CSS: selectores, cascada, variables, `@media`, `calc()`)
  y `layout.c` (bloques, líneas, listas, tablas, flex/grid básico) **tal cual**, copiados en `tools/cosmos/`. Lo que en Linux hacen `gfx.c`,
  `net.c` y `main.c` está en `tools/cosmos/cosmosmm.c`: texto con la fuente 8x16 del sistema (CP437, acentos y ñ incluidos; títulos grandes a 2x/3x,
  negrita con doble trazo), colores `#RRGGBB` al más cercano de los 16 del C64 (los fondos pálidos se tramean con dos colores) y corrección de
  contraste para que el texto siempre se lea. `libc.c` es la libc mínima que pide el motor (malloc con listas libres en un montón de 27 MB que se
  vacía de golpe al cambiar de página, `snprintf`, `strtod`...). El motor usa `float`: se compila con SSE2 y lo enciende en cada llamada (como SAY).
- **Red:** carga `NET.BIN` (iPXE) por su cuenta y le pasa `dhcp; set u0 ...; imgfetch ${u0}${u1}...; bosstash` (la URL va troceada en variables de
  iPXE, así no hay límite de 160 letras). HTTP y HTTPS (los mismos certificados que PKG). La salida de iPXE se guarda y aparece en la página de error.
  La primera página hace `dhcp` y COSMOS anota la configuración que dio; las siguientes la reusan sin esperar al DHCP (si la red
  cambió, vuelve a hacer `dhcp` sola). La barra de estado dice cuánto tardó la red y cuánto la página.
- **Archivos locales:** escribe `HD0.1:PAGINA.HTM` (o `USB0.1:...`) en la barra.
- **Barra:** `<` atrás · `>` adelante · `R` recargar · casa = inicio. Si escribes palabras sueltas (sin punto) se buscan en DuckDuckGo Lite;
  `algo.com` se abre como `https://algo.com`; `10.x`/`192.168.x`/`localhost` como `http://`.
- **Teclas:** **Enter** ir · **Tab** al siguiente campo de la página · con la página activa, empezar a escribir abre una dirección nueva ·
  **↑ ↓** desplazar · **Espacio** página siguiente · **←** o **Retroceso** atrás · **→** adelante. Ratón: clic en enlaces (la barra de estado
  muestra a dónde van), clic/arrastre en la barra de desplazamiento.
- **Videos:** un enlace a un `.BVC` no se abre como página: COSMOS lo baja (hasta 32 MB) y lo reproduce `PLAY` a pantalla completa;
  al terminar vuelves a la misma página. El hub tiene su lista en `https://TU-HUB/videos` (también en la página de inicio de COSMOS).
- **Formularios:** clic en un campo de texto (o **Tab** desde la página/barra, que salta al primer campo y luego al siguiente) y se
  escribe ahí, con borde azul y cursor; **Enter** envía el formulario (como GET: `accion?nombre=valor&...`, igual que un navegador).
  Las casillas (`checkbox`/`radio`) se marcan con un clic; un `<select>` cambia a la siguiente opción con cada clic; el botón de enviar
  también funciona. Los `<textarea>` aceptan Enter como salto de línea. Así ya se puede buscar en FrogFind o DuckDuckGo Lite desde la página.
  Los formularios con `method=post` se mandan como GET (iPXE solo sabe pedir con GET desde COSMOS).
- **No hay (todavía):** JavaScript, imágenes, hojas de estilo externas (`<link rel=stylesheet>`), POST y scroll horizontal.
  iPXE no entrega las páginas de error del servidor (404...), solo dice que falló.
- **Imagen:** `COSMOS.BIN` (~110 KB, enlazado a 0x7000000; montón 0x7400000-0x8F00000) va en la partición FAT de `pc-basic-doom.img`,
  `pc-basic-video.img` y `super-basicos.img`, junto a `NET.BIN`. Necesita ~180 MB de RAM por `bosstash` (QEMU: `-m 256 -nic user,model=e1000`).
  Solo 64 bits. Para probar sin internet: `python3 -m http.server 8000` en el host y en COSMOS `10.0.2.2:8000/`.

## MIDI (MIDI.APP)
Reproductor de archivos `.MID` (General MIDI, tipo 0 y 1), icono MIDI del escritorio o tecla **I**. Se abre con doble clic
en un `.MID` de ARCHIVOS, o eligiendo una canción de la lista (los `.MID` de `/MUSICA`; trae **The Drunken Sailor** de
ejemplo, armado por `tools/mkmidi.py`). Espacio = pausa.

El sonido es **síntesis propia, sin bancos de sonido** (`sys/midisyn.h`): cada familia de instrumentos General MIDI tiene
su onda (seno, triángulo, sierra, cuadrada o pulso) y su envolvente, y el canal 10 es la batería (bombo y toms con un seno
que baja, caja y platillos con ruido). Entiende volumen, expresión, pan, el pedal de sostenido y el pitch bend; 24 voces.
Sale por el flujo de audio del kernel a 22050 Hz (en MEZCLA aparece como `MIDI`). La ventana muestra el instrumento y el
nivel de cada uno de los 16 canales. Para probar el sintetizador en Linux: `gcc -O2 -I sys tools/miditest.c -o miditest`
y `./miditest CANCION.MID salida.wav`.

## Commodore 64 (C64)
Icono **C64** en el escritorio (tecla **K**). Un emulador de Commodore 64 propio, en una ventana que se puede agrandar (escala entera, sin
deformar). Igual que DOOM, el motor vive en la partición como `C64.ELF` (~29 KB) y `C64.APP` lo carga en bancos prestados. Solo 64 bits.

- **Núcleo** (`tools/c64/c64.c`, sin libc): CPU 6510 completa (pasa la prueba funcional de Klaus Dormann, también con los opcodes
  ilegales comunes y el modo decimal), bancos por el puerto $01, VIC-II por línea (PAL, 312 líneas: badlines, modos texto/multicolor/
  bitmap/ECM, sprites con expansión, multicolor, prioridad y choques, IRQ de raster, bordes de 38/40 columnas), las dos CIAs
  (teclado, joystick, temporizadores, reloj TOD, NMI y RESTORE).
- **SID** (`tools/c64/c64sid.c`, solo enteros): 3 voces con triángulo, sierra, pulso, ruido y sus combinaciones, sync, ring,
  bit TEST, ADSR con los tiempos del chip y su curva exponencial, filtro de 12 dB (pasa-bajos, banda, altos, resonancia),
  voz 3 apagable y volumen. Cada escritura suena en el ciclo en que se hizo. Sale por el flujo de audio del kernel a
  44100 Hz (en MEZCLA aparece como **C64**).
- Se prueba en Linux sin BOS: `cc -O2 tools/c64/c64.c tools/c64/c64test.c -o c64test && ./c64test PRG "run\n" 100`
  (capturas `.ppm` y el sonido en `/tmp/c64.wav`).
- **Música propia para el SID:** `tools/c64/rbsong2prg.py CANCION.rbsong SALIDA.PRG [--sid SALIDA.SID] [--voces a,b,c]` pasa una
  canción de GemTunes/CTTS/FTTS a un programa de C64 con su propio reproductor (200 pasos por segundo con la CIA2, sin
  depender del KERNAL) y, si se pide, a un `.SID` (PSID v2). square → pulso, triangle → triángulo, saw → sierra, ruido y
  tambores → ruido, y `voz_<idioma>_<sílaba>` → sierra por el filtro con la letra en pantalla (karaoke). Ensambla con
  `tools/c64/asm6502.py`, un ensamblador de 6502 mínimo en Python. De ejemplo: `DRUNKEN.PRG` y `DRUNKEN.SID`
  (*What shall we do with the drunken sailor*, `tools/c64/canciones/`).
- **ROMs:** `/C64/ABIERTAS` trae las [Open ROMs de MEGA65](https://github.com/MEGA65/open-roms) (libres, LGPL). Ojo: su BASIC
  todavía está incompleto (no tiene FOR ni cuentas con operadores: sale `?NOT IMPLEMENTED ERROR`). Los juegos en código máquina
  van bien. Si copias los **originales** a `/C64` como `BASIC.ROM` (8 KB), `KERNAL.ROM` (8 KB) y `CHARGEN.ROM` (4 KB), se usan
  esos y el título de la ventana deja de decir OPEN ROMS.
- **Programas:** los `.PRG` de `/C64` de cualquier disco. **F9** los lista: Enter carga y teclea `RUN` solo (o `SYS dirección` si no es
  BASIC). Trae `BARRAS.PRG` (`tools/c64/mkbarras.py`) y `DRUNKEN.PRG` de ejemplo. Doble clic en ARCHIVOS también los abre.
- **Reproductor de .SID** (`tools/c64/c64psid.c`): PSID v1-v4 y RSID. Con F9 (o doble clic en un `.SID` en ARCHIVOS) la ventana
  pasa a reproductor: título, autor, canción, tiempo, las tres voces (onda, nota, envolvente) y un osciloscopio. **←/→**
  canción, **Espacio** pausa, **Esc** vuelve al C64. Las PSID llaman a `play` a 50 Hz o al ritmo que dejó su `init` en la CIA1;
  las que van por interrupción (play = 0 y RSID) corren en el C64 entero. En Linux: `./c64test X.SID [canción] [segundos]`.
- **Teclas:** posicionales como en VICE (letras, números, Enter, Retroceso = DEL); los símbolos se escriben como en tu teclado (ES/LA/US)
  y se traducen. Flechas = cursores · **Esc** RUN/STOP · **Tab** C= · **Ctrl** izq. CTRL · **Inicio** CLR/HOME · **RePág** RESTORE ·
  **F1-F8** las del C64 · teclado numérico **8 4 6 2** + **0**/**5**/**Ctrl der.** = joystick · **F10** puerto 1/2 · **F11** reset.
  Cada cambio entra en una cola y se aplica al ritmo al que el C64 mira el teclado, así que tecleo rápido o pegado no se pierde.

## DOOM
Icono **DOOM** en el escritorio (tecla **D**) o `EXEC "DOOM.APP"` desde BASIC. Corre **a pantalla completa**, sin ventana: escribe directo
en el framebuffer VBE (color real de 16/24/32 bits, escalado a 4:3 centrado) y devuelve la pantalla **exactamente como estaba**
(escritorio con sus ventanas, o consola de texto) al salir.

- **Motor:** [PureDOOM](https://github.com/Daivuk/PureDOOM) (código fuente de id Software, una sola cabecera) sin libc ni coma flotante. Ocupa ~0.4 MB, no cabe en `/SYS`:
  vive en la partición como `DOOM.ELF` (ELF64 PIE, 0654: su montón, el WAD y las partidas van en bancos de RAM pedidos con `K->ram`)
  y `DOOM.APP` solo lo carga. Si no hay `DOOM.ELF` usa `DOOM.BIN` (PCBM enlazado a 0x4000000, el de antes). COSMOS igual: `COSMOS.ELF` primero, `COSMOS.BIN` de respaldo. El WAD se lee
  entero a RAM (0x5400000) y **se queda en caché**: la segunda vez que abres DOOM en la misma sesión entra al instante.
- **Imagen:** `make pc-basic-doom.img` (necesita `tools/doom/PureDOOM.h` y un WAD; trae el shareware `doom1.wad`). Si pones un `DOOM.WAD`/`DOOM2.WAD` en la
  partición FAT se usa ese. Los nombres deben ser 8.3. Detalles en `tools/doom/README.txt`.
- **RAM:** ~100 MB libres (el motor reserva 12 MB de zona + heap + WAD). En QEMU usa `-m 128`.
- **Teclas:** flechas = mover/girar · **Ctrl** disparar · **Espacio** abrir/usar · **Shift** correr · **Alt** esquivar · 1-7 armas · **Tab** mapa ·
  **Esc** menú · **F11** alterna WASD (W/S avanzar, A/D esquivar; ojo: con WASD activo los trucos `idkfa`... no funcionan) · **F12** salir al instante.
  Salir también con el menú de Doom (Esc, Quit Game, Y). Ratón PS/2: mover = girar, botón izq. = disparar.
- **Sonido:** al arrancar Doom muestra si hay tarjeta y suena un pitido de prueba (880 Hz). Efectos por la tarjeta Intel HDA o AC'97 (la que detecte `AUDIO`), mezclados con el motor de audio del kernel. Sin tarjeta, Doom corre mudo y oculta las opciones de sonido.
  **Música:** la sintetiza `sys/mussyn.h`, el `chip.c` de DoomProject (osciladores de 8 bits, ruido LFSR de NES, ADSR y bateria de CTTS) pasado a enteros; las tablas salen de `tools/gen_mustab.py` -> `sys/mustab.h`. PureDOOM avisa por `BASICOS_MUS_*` (parche en `tools/doom/PureDOOM.h`) y Doom junta musica + efectos a 22050 Hz. Sin guardar partidas (el FS es de solo lectura para el WAD).
- **Cambios en el kernel:** `K->rawin()` (kapi v3): entrada cruda de scancodes set 1 y ratón (`kbd.c`, `mouse.c`); mientras está activa el kernel no interpreta ni
  el teclado ni el ratón, así que el escritorio no se entera de nada. `gui.c`: icono DOOM, iconos en varias columnas si no caben, y al volver de un módulo de
  pantalla completa reactiva el gancho del escritorio y lo repinta. `K->stream()` (`audio.c`): cola de audio estéreo s16 (11025 Hz por defecto; `stream(4,0,hz)` la cambia) que la aplicación empuja y el kernel remuestrea
  a 48 kHz y suma a las voces (latencia ~100-150 ms).


## Video (PLAY, formato .BVC)
Formato propio con gracia: **cada cuadro se dibuja del centro hacia afuera**, en circulos, y no por filas desde el borde. Los pixeles van guardados en ese orden
(`dx^2+dy^2` creciente), con ordenes de "pixeles nuevos" / "pixeles sin cambio" entre cuadros. Si la maquina va justa, lo que queda sin actualizar es el borde y no
el centro. El primer cuadro se revela despacio desde el centro. Audio: **PCM de 8 bits** sin signo, mono, intercalado cuadro por cuadro; sale por la tarjeta HDA/AC'97
(`K->stream`) y marca el reloj del video; sin tarjeta el reloj es el del sistema.
- Convertir (necesita `ffmpeg`): `make tools/mkbvc` y `tools/mkbvc entrada.mp4 salida.bvc [-w 240] [-h 180] [-f 20] [-r 11025] [-g] [-t 10]` (`-g` = gris de 8 bits, ideal para Bad Apple; maximo 640x480).
- **Videos en el hub (página `/videos`):** cada video va en dos formas, `NOMBRE.BVC` para **PLAY** y `NOMBRE.MP4` para
  **MPLAY**, en la carpeta `videos/` del repo (`NOMBRE.TXT` = descripción). En COSMOS, un clic en el `.BVC` lo baja y lo reproduce;
  un clic en el `.MP4` lo guarda en `HD0.1:/VIDEOS/` (escritor FAT de PKG, `tools/cosmos/cmsave.c`) y MPLAY ya lo muestra en su lista.
  Para prepararlos: `make videos VIDEOS=../video-prueba` toma todos los videos de esa carpeta y deja en `videos/` los `.BVC`, `.MP4`
  y `.TXT` con nombres cortos sacados del título (el cirílico se pasa a letras latinas: `Служить России` -> `SLUZHITR`). Cada archivo
  tiene que pesar 32 MB o menos: si el `.BVC` no cabe se reconvierte más chico, y un MP4 de más de 32 MB se recomprime a 480p.
  Los `.BVC` ya hechos no se repiten. `BVCOPTS="-w 320 -h 240"` cambia la conversión.
- Imagen: `make pc-basic-video.img VIDEO=salida.bvc`. En BASIC: `PLAY "SALIDA.BVC"` (o `EXEC "PLAY.APP"` para `VIDEO.BVC`). **Espacio** = pausa, **ESC** = salir.
- **Videos del hub:** el hub sirve los `.BVC` de la carpeta `videos/` del repo en `/videos`; en COSMOS un clic los reproduce (ver COSMOS).
  Para publicar uno: `tools/mkbvc entrada.mp4 NOMBRE.BVC` (nombre 8.3, hasta 32 MB) y súbelo a `videos/` con git, con `NOMBRE.TXT` como descripción.
- El archivo se carga entero a RAM (desde 0x8800000): en QEMU usa `-m 512` o mas. Formato completo en la cabecera de `sys/play.c`.
- Probado en QEMU (con y sin Intel HDA); no probado en hardware real.
- **Depurar en Linux sin reiniciar:** `make tools/bvcplay` (necesita SDL2: `sudo pacman -S sdl2`) y `tools/bvcplay video.bvc`. Espacio = pausa, flechas = cuadro a cuadro (izq/der) o ±5 s (arriba/abajo),
  `b` = simula una maquina lenta (`--budget 3000`: solo se pintan 3000 pixeles por cuadro, del centro hacia afuera), `r` = repite la revelacion del primer cuadro.
  `tools/bvcplay video.bvc --info [-v]` verifica el archivo y da estadisticas (bytes y % de pixeles nuevos por cuadro); `--dump N cuadro.ppm` guarda un cuadro.

## Voz (SAY, TTS por formantes)

`SAY "hola mundo"` habla el texto. Es un port de **FTTS** (el sintetizador de formantes estilo Klatt de Carlos, `ftts.c`) a un módulo de
`/SYS` sin libc: reglas de pronunciación del español → fonemas X-SAMPA → duraciones, acento, entonación y transiciones → fuente glotal +
cascada de resonadores F1..F5 + ruido paralelo → `K->stream()` (HDA o AC'97) a 22050 Hz. No necesita archivos de datos: los formantes
que `ftts.c` lee de espeak-ng (es-419) van incrustados (tabla `OV[]` de `sys/say.c`). La salida es prácticamente la de `ftts`
(correlación de envolvente 0.99 contra el binario de escritorio, mismo texto y voz).

```
SAY "hola mundo, esto es una prueba."       SAY A$              (cualquier expresión de cadena, máx. 127 caracteres)
SAY "@TEXTO.TXT"                            lee un archivo (UTF-8 o CP437; se busca en USB0.1:, HD0.1:, ...), hasta 64 KB
SAY                                         modo conversación: una frase por línea, línea vacía o ESC = salir
SAY "-v f -r 1.3 buenos dias"               opciones antes del texto
```

| opción | efecto |
|---|---|
| `-v m\|f\|c\|o\|w\|r` | voz: hombre (por defecto), mujer, niño, ogro, susurro, robot |
| `-r N` | velocidad (0.3 .. 4, por defecto 1) |
| `-p HZ` | tono base |
| `-l es\|ja\|xs` | idioma: español, japonés (romaji) o X-SAMPA directo |
| `-x` | muestra los fonemas y cuánto tardó la síntesis |

Los números se leen en voz alta (`25`, `1.250`, `3,5`, `-4`), y `% + = @ &` también. ESC corta la voz. Requiere tarjeta de audio (HDA / AC'97).

Detalles técnicos:
- El kernel se compila con `-mgeneral-regs-only` (sin SSE). `SAY.APP` se compila con SSE2 (`sys/say.o` tiene su propia regla en el Makefile) y
  **activa SSE por su cuenta** (CR0.EM/TS = 0, CR4.OSFXSR y OSXMMEXCPT = 1, MXCSR con flush-to-zero) al arrancar y antes de cada frase, porque
  una llamada a la BIOS (`thunk`) deja CR4 sin esos bits. Solo usa SSE2 (nada de SSSE3/SSE4: corre en un Turion II).
- Sin libm: `sin/cos/exp` son polinomios; sin libc: cadenas y memoria propias.
- Memoria: segmentos en 0xA000000, texto en 0xA200000, audio en 0xA900000 (necesita ≥ 192 MB de RAM). Se sintetiza por frases y se
  reproduce por tandas de ~25 s para que empiece a hablar enseguida.
- kapi: `K->stream(5, 0, g)` fija la ganancia del flujo (1..16; 6 por defecto, pensada para los efectos de Doom). SAY usa 1 y muestras a escala completa.
- La consola entrega MAYÚSCULAS: las opciones no distinguen caso. En el texto da igual.

## Ruby (mruby + IRB + módulo BOS)

Ruby dentro de BASIC-OS: **mruby 3.3** compilado con musl y corriendo sobre la misma capa Linux que MPLAY (`tools/mplay/linux.c`).
Se instala con PKG como el **metapaquete `RUBY`**, que trae `MRUBY.BIN` e `IRB.BIN` (~800 KB cada uno); en `make super` ya vienen en `/APPS`.

```
IRB                         Ruby interactivo
RUBY "HOLA.RB uno dos"      corre un programa .rb (lo que sigue al nombre llega a ARGV)
RUNBIN "HD0.1:/APPS/MRUBY.BIN","HD0.1:/HOME/BOS/HOLA.RB"     lo mismo, a mano
```

- **IRB:** cada línea se evalúa al pulsar Enter y se ve el resultado (`=> 42`). Las variables se quedan de una línea a otra, un
  `def`/`if`/`do` sin cerrar pide más líneas (el prompt cambia a `*`), las flechas recorren el historial y `_` es el último resultado.
  `exit`, `quit` o ESC salen. En IRB las letras van **como en una PC** (sin Shift minúsculas), al revés que en BASIC.
- **RUBY** busca el `.rb` tal cual, en `HD0.1:/HOME/BOS/`, en la raíz y en `/APPS/`. `HOLA.RB` (en `/HOME/BOS` de la imagen) es el ejemplo.
- **Lo que trae:** el núcleo de Ruby más Array/Hash/String/Enumerable extendidos, Set, Fiber, Enumerator (y lazy), Struct, Data, Time,
  Random, `pack`/`unpack`, `sprintf`/`format`, Math, Rational, Complex, `eval`, Method y metaprogramación.
- **Módulo `BOS`** (la kapi vista desde Ruby, `tools/ruby/mruby-bos/`):

| Llamada | Qué hace |
|---|---|
| `BOS.basic "CLS"` / `BOS.eval "6*7"` | ejecuta una sentencia de BASIC / evalúa una expresión (→ 42) |
| `BOS.cls`, `BOS.locate f, c`, `BOS.color t, f`, `BOS.beep` | atajos sobre BASIC |
| `BOS.read ruta` / `BOS.write ruta, texto [, true]` | lee un archivo entero / lo escribe (con `true`, añade al final) |
| `BOS.dir "HD0.1:/"` | `[[nombre, bytes, carpeta?], ...]` |
| `BOS.mkdir`, `BOS.remove`, `BOS.rename a, b`, `BOS.exist?`, `BOS.lines` | más archivos |
| `BOS.poll`, `BOS.getkey`, `BOS.key`, `BOS.esc?`, `BOS.input "?"` | teclado (`BOS.key` da `"a"` o `:up`, `:esc`...); `gets` también funciona |
| `BOS.ms`, `BOS.sleep ms`, `BOS.sound tipo, hz, arg, ms` | tiempo y sonido |
| `BOS.screen`, `BOS.text_size`, `BOS.mouse`, `BOS.ram`, `BOS.drives`, `BOS.info` | la máquina |
| `BOS.exec "PONG.APP"`, `BOS.args`, `BOS::VERSION`, `BOS::KAPI`, `BOS::KEY_UP`... | módulos, argumentos y constantes |

- **Ventanas (0007):** el módulo `WTK` abre una ventana del escritorio con botones, listas, casillas, cajas de texto,
  deslizadores, menús y un lienzo para dibujar, desde un `.RB` que corre en una TERMINAL. Ejemplo: `RUBY "VENTANA.RB"`.
  Todo en [docs/RUBY-WTK.md](docs/RUBY-WTK.md).

```ruby
WTK.ventana("HOLA", 320, 120) do |v|
  e = v.etiqueta 10, 10, "HOLA DESDE RUBY"
  v.boton(10, 40, 120, 26, "CLIC") { v.texto(e, "YA") }
end
```

- **Compilar:** `make ruby` (necesita `musl-gcc`, `ruby` y `rake`; Arch: `sudo pacman -S musl ruby ruby-rake`). La primera vez baja mruby
  3.3.0 a `tools/ruby/mruby`. Salen `store/MRUBY.BIN`, `store/IRB.BIN` y `store/RUBY.BIN`.
- **Todavía no:** no hay `File`/`IO` de Ruby (usa `BOS.read`/`BOS.write`) y un bucle infinito no se corta con ESC.

## Audio por procesos (IPA) y MEZCLA

Cada programa que abre un flujo de audio (`K->stream`) tiene el suyo, con su tasa y su ganancia, y el kernel los mezcla: abrir o cerrar
uno ya no le quita el sonido a los demás (antes DOOM callaba a MPLAY). Cada flujo lleva un **IPA** (Identificación de Proceso de Audio)
de cinco cifras: `00000` es el sistema (BEEP, SOUND, el CD, los `.BVC` de PLAY) y los programas salen de `00001` en adelante.

**MEZCLA** (icono en el escritorio) es el gestor, al estilo de pavucontrol: una fila por proceso con su nombre, IPA, frecuencia, un
medidor de pico y una barra de volumen de 0 a 16 que se arrastra con el ratón (0 = mudo). Teclado: arriba/abajo cambia de fila,
izquierda/derecha el volumen, M silencia, 0-9 pone un volumen fijo. No para ni reinicia ningún flujo: solo cambia su ganancia.
Para los programas: `K->stream` ops 6-9 (kapi 15: ponerle nombre al flujo, leer las filas, cambiar la ganancia de otro, mi IPA).

## Licencia

Codigo propio: **GPL-2.0-or-later** (ver `LICENSE`). Los componentes de terceros (iPXE, espeak-ng, PureDOOM, doom1.wad, Linux/Tiny Core)
conservan su licencia: detalle en `LICENSES.md`.
