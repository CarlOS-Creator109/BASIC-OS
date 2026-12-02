# BASIC-OS: descripción técnica e historia del desarrollo

1 de diciembre de 2026 · Carlos

## Resumen

BASIC-OS (nombre interno PC BASIC, versión V1.3) es un sistema operativo de 64 bits hecho desde cero en C y ensamblador, sin Linux, sin GRUB y sin libc ajena, que arranca directo a un intérprete de BASIC al estilo Commodore 64. Corre en PCs con BIOS legacy y, sobre todo, en QEMU con KVM; también tiene una versión de 32 bits que corre en el navegador con v86 (basicos-bos.web.app).

Hoy el sistema tiene escritorio con ventanas y tareas, pila de red propia con HTTPS, tienda de programas con un hub en Render, su propio sistema de archivos (BFS), audio, una libc con capa POSIX y tres ports grandes: DOOM, FFmpeg (MPLAY) y el navegador NetSurf, este último en ventana y como paquete de la tienda. Desde el 1 de diciembre de 2026 maneja cualquier resolución en QEMU gracias a un driver propio de virtio-gpu.

| Dato | Valor |
| --- | --- |
| Autor | Carlos (COS-Mods) |
| Lenguajes | C (gnu17) y NASM |
| Arquitecturas | x86-64 (principal) y x86 de 32 bits (v86/web) |
| Licencia | GPL-2.0-or-later |
| Repositorio | github.com/CarlOS-Creator109/BASIC-OS |
| Hub de programas | basic-os.onrender.com |
| Máquinas de prueba | QEMU/KVM en la Sony Vaio (Turion II P520) y la Dell OptiPlex 390 |

## Arquitectura

El arranque es una cadena de cuatro piezas propias: la BIOS carga `boot.asm` (512 bytes), este carga `stage2.asm`, que en modo real elige el modo de video VBE, lee el mapa de memoria E820 y deja todo en la *bootinfo* (dirección 0x6000); `entry.asm` pasa a modo protegido y luego a modo largo (64 bits) con paginación de 2 MB, y salta a `kmain()` en C. La versión de 32 bits usa `entry32.asm` y `thunk32.asm` en su lugar.

El kernel corre todo en anillo 0 con identidad entre dirección virtual y física. Para volver a la BIOS (discos por INT 13h) usa un *thunk* que baja a modo real y regresa; después reactiva SSE.

```
+-------------------------------+   +-------------------------------------+
| Programas de la tienda (.BIN) |   | Módulos del sistema (.APP en /SYS)  |
| NetSurf, MPLAY, juegos...     |   | Escritorio, PKG, FORO, COSMOS, ...  |
| con la libc propia, 0x9000000 |   | BN.BIN: red propia con TLS 1.3      |
+---------------+---------------+   +------------------+------------------+
                |                                      |
                v                                      v
+--------------------------------------------------------------------------+
|        KAPI (kapi.h): tabla de funciones del kernel con versión          |
+------------------------------------+-------------------------------------+
                                     v
+--------------------------------------------------------------------------+
| Kernel (anillo 0)                                                        |
|  +--------------------+  +--------------------------+  +---------------+ |
|  | BASIC y consola    |  | Drivers                  |  | Memoria y     | |
|  | intérprete C64     |  | VBE, virtio-gpu, PS/2,   |  | tareas        | |
|  | SAVE, LOAD, LETRA, |  | audio, discos, BFS, FAT, |  | bancos 32 MB, | |
|  | MONITOR            |  | ext4, USB                |  | reloj 1 kHz   | |
|  +--------------------+  +--------------------------+  +---------------+ |
+------------------------------------+-------------------------------------+
                                     v
+--------------------------------------------------------------------------+
|     PC con BIOS legacy o QEMU/KVM (e1000, Intel HDA, virtio-gpu)         |
+--------------------------------------------------------------------------+
```

Los programas nunca tocan el kernel directamente: todo pasa por la KAPI, y solo los drivers del kernel hablan con el hardware.

### Mapa de memoria

| Zona | Uso |
| --- | --- |
| 0x6000 | bootinfo: resolución, framebuffer, máscaras de color, E820 |
| 0x70000–0x7FFFF | tablas de páginas (PML4 en 0x70000, PDPT en 0x71000) |
| hasta 0xF00000 | módulos de `/SYS` (.APP), cada uno en su dirección fija |
| 0x1000000 | capas y superficies del escritorio |
| 0x4000000 | BN.BIN (la pila de red) |
| 0x7000000 | COSMOS.BIN |
| 0x9000000–0xB000000 | banco TIENDA: el programa de la tienda (.BIN) que esté corriendo |
| 0xB000000 | banco SISTEMA (listas de PKG, buzones, aviso `binwin` en 0xB2F0000) |
| 0xD000000 | banco TAREAS (pilas de 1 MB por tarea) |
| 0x11000000 en adelante | bancos libres de 32 MB que se reparten con `K->ram` |

### Bancos de RAM ("salto de RAM")

Toda la RAM arriba de 0x9000000 se reparte en bancos de 32 MB con nombre (TIENDA, SISTEMA, TAREAS, LIBC, BN, VIDEO...). Un programa pide uno o varios seguidos con `RAM_ALLOC` y los devuelve con `RAM_FREE`; el comando `RAM` los lista. Así PKG, MPLAY, NetSurf y la red pueden estar vivos al mismo tiempo sin pisarse. La RAM arriba de 1 GB también se mapea al arrancar.

### Programas y módulos

- **Módulos de sistema (.APP)** en el directorio `/SYS` de la imagen, enlazados cada uno a su dirección; el kernel los carga con `K->exec`. Hay un cargador ELF para módulos de terceros (`ELF-LOADER.md`).
- **Programas de la tienda (.BIN)**: formato PCBM (cabecera con magia 0x4D424350), enlazados a 0x9000000 con `mod.ld`. Pueden traer icono (`BIN_ICON`) y constructores de C (`.init_array`).
- Todos reciben un puntero a la **KAPI** (`struct kapi`), la tabla de funciones del kernel.

## Kernel y drivers

Casi todo el hardware se maneja con drivers propios; la BIOS solo se usa para leer y escribir discos por INT 13h y para elegir el modo VBE al arrancar.

| Área | Archivos | Qué hace |
| --- | --- | --- |
| Video VBE | `vga.c`, `fb.c` | Framebuffer lineal de 16, 24 o 32 bits; consola con letra de 8x16 escalable (`LETRA`), 16 colores tipo C64, capas del escritorio y el "hueco" de video (`K->overlay`) para programas a todo color |
| Video virtio-gpu | `vgpu.c` | En QEMU, cualquier resolución (comando `MONITOR`). Presta un banco de RAM como imagen y manda a QEMU solo lo que cambió, hasta 40 veces por segundo |
| Teclado y ratón | `kbd.c`, `mouse.c` | PS/2, distribuciones con `KEYB` (incluida español de España), modo crudo por scancodes (`K->rawin`) para juegos |
| Discos | `blk.c`, `bios.c`, `atapi.c`, `cd.c`, `fd.c` | INT 13h para leer y escribir, CD por ATAPI, disquete |
| Sistemas de archivos | `bfs.c`, `ext4.c`, `fs.c` | BFS (propio, base FAT32 con revisión de sectores al arrancar), FAT16/32 y ext4 de lectura |
| USB | `usb.c` | EHCI para memorias USB (solo lectura) |
| Audio | `hda.c`, `ac97.c`, `audio.c` | Intel HDA y AC97; el sonido se alimenta desde la interrupción del reloj |
| PCI y MMIO | `pci.c`, `mmio.c` | Recorrido del bus y mapeo de BARs sin caché, incluso arriba de 4 GB (direcciones de 48 bits) |
| Interrupciones | `irq.c` | IDT, PIT a 1 kHz, pantalla de "ERROR GRAVE" con registros y pila |
| Tareas | `task.c` | Multitarea cooperativa más apropiativa: el reloj puede interrumpir el código de programas (a partir de 0x9000000) y guarda SSE con `fxsave` |
| Módulos | `module.c`, `elfmod.c`, `sys.c` | Carga de .APP, .BIN y ELF |

El kernel activa SSE (CR4.OSFXSR) para que los programas compilados con GCC normal puedan usar punto flotante; el propio kernel se compila con `-mgeneral-regs-only`. Al arrancar lee un sector de ajustes (LBA 514) con la distribución de teclado, el tamaño de letra y la resolución guardados.

## El intérprete BASIC y la consola

El BASIC (`basic.c`) es el shell del sistema: todo se escribe en el prompt `READY.`, con sintaxis y mensajes de error al estilo C64 (`?SYNTAX  ERROR IN 10`). Usa enteros de 32 bits, variables `A`–`Z` y `A$`–`Z$`, y programas de hasta 304 líneas; no tiene `DIM` ni punto flotante.

| Grupo | Comandos y funciones |
| --- | --- |
| Programa | `RUN`, `LIST`, `NEW`, `GOTO`, `GOSUB`, `FOR`/`NEXT`, `IF`/`THEN`, `INPUT`, `PRINT`, `POKE`/`PEEK` |
| Pantalla | `CLS`, `COLOR`, `LOCATE`, `LETRA`, `MONITOR`, `POKE 53280/53281/646` para colores del C64 |
| Gráficos y juegos | `PLOT`, `LINE`, `BOX`, `CIRCLE`, motor BMG: `SPRITE`, `FRAME`, `HIT`, `KEYDOWN` |
| Sonido | `BEEP`, `SOUND` (ondas, batería, `DRUMKIT`), `CDPLAY` y compañía, `SAY` (voz por formantes) |
| Archivos | `SAVE`, `LOAD`, `DIR`, `TYPE`, `DRIVES`, `SCRATCH`; rutas como `HD0.1:/APPS/X.BIN` |
| Sistema | `RAM`, `TAREAS`, `PCI`, `KEYB`, `LAG`, `STALL`, `EXEC "X.APP"`, `RUNBIN "X.BIN"`, `REBOOT` |
| Programas incluidos | `DESKTOP`, `PKG`, `FORO`, `COSMOS`, `INSTALL`, `PLAY`, `DOOM`, `BN`, `NET`, `BASHTERM`, `TINYCORE`, `YAAI` |

Los programas BASIC se pueden compilar a .BIN con `bas2bin` (modo nativo o empaquetador). La consola también existe dentro del escritorio como ventana de terminal, y los programas de texto funcionan en las dos.

## Escritorio, ventanas y la KAPI

El escritorio (`GUI.SYS`, `sys/gui.c`) es un módulo, no parte del kernel. Compone 5 capas de 16 colores en `fb.c` con un cursor propio y tiene iconos `.ICB`, barra de tareas, fondo animado (cubo 3D que mira al ratón, o liso) y ventanas que se mueven, redimensionan, maximizan y minimizan. Apps incluidas: Terminal, Pong, Calculadora, Archivos, Editor, DOOM, COSMOS, PKG, FORO, IA y más.

### Cómo un programa abre una ventana

1. El programa llena una `struct wapp` (título, tamaño, mínimos, y funciones `start`, `frame`, `key`, `mouse`, `resize`, `stop`).
2. Llama a `K->wm_publish(&app)` y su `mod_main` devuelve `MOD_WINAPP`.
3. El escritorio llama a `frame` unas 60 veces por segundo con una `struct wctx` (tamaño, posición, píxeles de 8 bits, foco).
4. Para video a todo color, el programa pide un hueco con `K->overlay` y pinta directo en el framebuffer mientras tenga el foco (así funcionan MPLAY y NetSurf).
5. Si el trabajo es largo, crea su propia tarea con `K->task(TASK_NEW, ...)` y la ventana solo pasa eventos y copia píxeles.

Los programas de la tienda con ventana dejan un aviso (`binwin`, en 0xB2F0000) para que nadie más use su banco de 0x9000000 mientras están abiertos. Hay una biblioteca de widgets (`sys/wtk.h`) para no dibujar todo a mano.

### La KAPI

La KAPI (`kapi.h`, documentada en `KAPI.md`) es la única interfaz entre programas y kernel: una tabla de punteros con versión (`K->ver`) que va creciendo sin romper lo anterior. Incluye consola (`print`, `poll`), archivos (`f_open`, `f_read`, `dir`, `fsop`), discos (`blk`), pantalla (`gfx`, `layer`, `overlay`, `scr_w`), entrada cruda (`rawin`), memoria (`ram`, `map_mmio`), tareas (`task`), audio, red y ventanas. La idea es que la comunidad escriba drivers y programas aprendiendo solo esta ABI.

## Red, hub, PKG y foro

La red principal es **BN (BOS NET)**, una pila escrita a mano en C (`tools/bn/`) que vive en BN.BIN (0x4000000). iPXE (`NET.BIN`) se queda de respaldo, y **BNM** decide: primero BN, si no puede iPXE, y si tampoco, `SIN CONEXION - Cable o Red?`.

| Capa | Qué tiene BN |
| --- | --- |
| Tarjeta | Driver Intel e1000 y parientes (8086:100E, 10D3, 153A, 1502...), sondeo sin interrupciones, MAC leída de la EEPROM |
| Red | Ethernet, ARP, IPv4, UDP, ICMP, DHCP, DNS |
| Transporte | TCP cliente con reenvíos y ventana; HTTP/1.1 GET y POST, *chunked* |
| Seguridad | TLS 1.3 propio: SHA-256/384/512, HMAC, HKDF, AES-128-GCM, X25519, X.509, ECDSA P-256 y RSA (PKCS#1 v1.5 y PSS), cadena hasta `ROOTS.DER` y nombre del host |
| Modo crudo | `@bnm raw`: un programa pide una URL y recibe la respuesta completa en su buffer; guarda DHCP, MAC del gateway y la tarjeta encendida entre peticiones (unos 15 ms por petición en vez de 1 s) |

### El hub y la tienda

- **Hub** (`hub/server.py`, en Render): sirve `/list` y `/APP` y recibe subidas (`POST /upload`, formato `BOSUP 1`). Guarda los programas en el repo de GitHub, así sobreviven a los reinicios de Render. Desde el 1 de diciembre tiene `POST /delete` (siempre pide clave). Puede tener sub-tiendas (`/liberty`, `/plugins`) y un foro de texto.
- **PKG**: lista con búsqueda, páginas y etiquetas; baja, verifica el SHA-256, guarda en `HDn.1:/APPS/` y ejecuta. También sube programas (hasta 2 MB).
- **FORO**: foro de texto sobre el mismo hub con GitHub como almacén; tiene cliente SDL para Linux (`tools/forosdl`).
- **tools/hubadmin**: herramienta SDL para Linux que lista, borra y sube programas del hub con la clave del administrador.

La imagen que se reparte lleva la clave pública de la comunidad para que cualquiera pueda subir; la clave personal y el token de GitHub nunca van en imágenes.

## libc propia y ports

La libc (`libc/`) es lo que permite traer programas grandes escritos para Linux casi sin tocarlos: se compila con GCC normal contra `libc/include` (`-nostdinc`), se enlaza con `mod.ld` a 0x9000000 y sale un .BIN de la tienda.

| Parte | Qué trae |
| --- | --- |
| Arranque | `BOS_MAIN`/`libc_start`, constructores de C (`.init_array`), argumentos desde `K->args`, `exit()` con salto de vuelta; `libc_boot`/`libc_call_main`/`libc_fini` para programas que siguen vivos en una ventana |
| Memoria | `malloc` con etiquetas de frontera y 48 cubetas sobre bancos de 32 MB, que devuelve bancos vacíos al kernel |
| Archivos | `fopen`/`fread`, POSIX (`open`, `read`, `lseek`, `stat`, `opendir`, `mkdir`, `access`, `realpath`), rutas Unix (`/X` = `HD0.1:/X`) y archivos dentro del programa (`libc_memfs`) |
| Texto y números | `printf` completo con `%f %e %g` (redondeo exacto, 228 de 228 casos iguales a glibc), `strtod`, `sscanf`, `strftime`, `getopt_long`, `iconv` (UTF-8, Latin-1, UCS-4) |
| Matemáticas | `libm` en SSE: `sqrt`, `pow`, `exp`, `log`, `sin`/`cos`/`tan`, `atan2`, `fmod`... |
| Compresión | `inflate` y `gzopen`/`gzread` propios (13 de 13 pruebas iguales a gzip) |

### Los tres ports grandes

- **DOOM**: PureDOOM (código de id Software) a pantalla completa con color real, sonido por HDA/AC97 y música sintetizada; lee `doom1.wad` o un WAD propio.
- **MPLAY**: FFmpeg 7.1 compilado con musl y una capa de "Linux falso" (`tools/mplay/linux.c`) que traduce las llamadas al sistema a la KAPI. Ventana con video a todo color, H.264, H.265, VP9, AV1 (con el plugin `MPLAYAV1.BIN`), AAC, Opus y más.
- **NetSurf 3.11**: el navegador completo con sus bibliotecas (libcss, libdom, hubbub, libnsfb...), compilado con la libc propia. Tiene superficie propia para libnsfb (`bos_surface.c`), fetcher HTTP/HTTPS por BN con redirecciones y formularios GET/POST (`bos_fetch.c`), PNG y JPEG con stb_image (`bos_image.c`) y 4 parches pequeños. Sale como un solo `NETSURF.BIN` de 1.89 MB con sus recursos comprimidos dentro: cabe en un paquete de PKG, abre en ventana desde su icono (corre en su propia tarea con pila de 8 MB) o a pantalla completa con `RUNBIN`. Sin JavaScript.

Antes de NetSurf, el navegador del sistema es **COSMOS**: el *Minimal Motor* de Cosmos Browser (HTML y CSS propios de Carlos) en una ventana de 16 colores, con red por iPXE.

## Historia: de la base primitiva al punto actual

El proyecto pasó de un kernel que solo arrancaba a un intérprete de BASIC a un sistema con escritorio, red HTTPS propia, tienda y un navegador web real. Las etapas van en orden; las fechas antes de noviembre de 2026 no quedaron registradas.

| # | Etapa | Cuándo (aprox.) | Qué se hizo |
| --- | --- | --- | --- |
| 1 | Base primitiva | Antes de nov 2026 | Arranque propio (`boot.asm`, `stage2.asm`, `entry.asm`) a 64 bits, `kmain()`, framebuffer VBE, consola blanca sobre azul con colores del C64, intérprete BASIC de enteros, datos reales de CPU, RAM y video al arrancar. Se renombra a "PC BASIC" |
| 2 | Hardware y archivos | Antes de nov 2026 | Teclado y ratón PS/2, discos por INT 13h con `SAVE`/`LOAD` en la propia imagen, FAT12/16/32, EXT2/3/4, ISO9660, USB EHCI, audio HDA/AC97 con `SOUND`, CD de audio, `PCI` |
| 3 | Escritorio V1.2 | Antes de nov 2026 | `GUI.SYS` y apps como módulos en `/SYS`, iconos `.ICB`, Terminal, Pong, Calculadora, Archivos; KAPI v2; YAAI; BashTerminal y Tiny Core Linux encima del sistema |
| 4 | Juegos y multimedia | Antes de nov 2026 | DOOM con PureDOOM a pantalla completa (`K->rawin`, audio por stream); `PLAY` con el formato propio .BVC (cuadros del centro hacia afuera); voz `SAY` por formantes |
| 5 | Red por iPXE, hub e instalador | Nov 2026 | `NET.BIN` con HTTPS y raíces cruzadas, hub en Render, `PKG`, `INSTALL` con partición FAT16 "BASIC-OS FS", escritura de disco (`K->blk`) |
| 6 | 32 bits y la web | Nov 2026 | La misma base compila para 32 bits y corre en v86 en basicos-bos.web.app; `make super` arma una imagen con todas las variantes; `aictl` deja que una IA maneje BASIC-OS por QMP |
| 7 | Comunidad | Nov 2026 | GitHub como almacén del hub, foro de texto, `bas2bin`, PKG con búsqueda y páginas, clave comunitaria de subida, releases Main-0001 y Pre0002; difusión en fcuba.net (Nomura, primer programa subido por la comunidad) |
| 8 | Bases de un SO de verdad | 19–20 nov 2026 | Bancos de RAM ("salto de RAM"), tareas y procesos (`TAREAS`), BFS propio, ventanas que se redimensionan y minimizan, WTK, BMG, `KEYB`, COSMOS con el Minimal Motor, BCC (compilador de C), MPLAY con FFmpeg y plugin AV1 |
| 9 | Red propia BN | 20 nov 2026 en adelante | Driver e1000, ARP/IP/UDP/ICMP/DHCP, DNS, TCP, HTTP, TLS 1.3 propio con verificación de certificados, BNM; PKG y FORO pasan a BN; Release 0002 con BN como pila principal |
| 10 | Optimización | 26 nov 2026 | Audio alimentado desde la interrupción del reloj, medidor `LAG` y comando `STALL`, discos que no congelan el sistema, fondo del escritorio adaptativo, experimento IA.APP con Ollama en la Dell |
| 11 | libc potente y NetSurf | 27–30 nov 2026 | Capa POSIX, `malloc` nuevo, `%f` exacto, inflate propio, SSE encendido por el kernel; NetSurf 3.11 compilado completo, primero a pantalla completa y luego con red HTTPS por BN, PNG y JPEG (Carlos confirmó que funciona) |
| 12 | NetSurf en el escritorio y virtio-gpu | 1 dic 2026 | NetSurf como un solo .BIN con recursos dentro, en ventana con icono y como paquete de PKG; `tools/hubadmin` y `POST /delete` en el hub; driver virtio-gpu con el comando `MONITOR` (hasta 3840x2160 en QEMU), mapeo de BARs arriba de 512 GB, copia solo de lo que cambia, pantalla de error visible con virtio y limpieza del aviso de ventana al reiniciar |

## Herramientas y compilación

Todo se compila en Linux (Arch en la Vaio) con `gcc`, `nasm`, `ld`, `objcopy`, `python3` y `make`. El kernel usa `-std=gnu17 -ffreestanding -mgeneral-regs-only -mno-red-zone` y debe caber en `KSECT` sectores (hoy unos 132 KB de 150 KB).

| Comando | Qué produce |
| --- | --- |
| `make super HUB_URL=... HUB_KEY=...` | `super-basicos.img`: una imagen con 64 bits, 32 bits, DOOM, video, BFS y la configuración del hub |
| `make netsurf` | `store/NETSURF.BIN` (baja NetSurf 3.11, compila las bibliotecas y aplica los parches) |
| `make mplay`, `make mplayav1` | `store/MPLAY.BIN` y su plugin AV1 |
| `make libc` | `libc.o`, `inflate.o` y `libm.o` para los ports |
| `make tools/hubadmin`, `tools/forosdl` | herramientas SDL para Linux: administrar el hub y leer el foro |
| `tools/mkbfs` | meter o sacar archivos de una imagen BFS (`meter`, `mkdir`, `ls`) |
| `tools/bas2bin`, `tools/bcc` | compilar BASIC o C a .BIN |

El flujo de trabajo de Carlos: los tar.gz se descomprimen en `~/BASIC-OS/pc-basic` (donde compila) y en `~/BASIC-OS/repo` (el clon de GitHub), se hace commit y push, y se prueba en QEMU con KVM:

```
qemu-system-x86_64 -machine pc -enable-kvm -m 4096 -drive file=super-basicos.img,format=raw,if=ide,index=0 -drive file=disco10g.qcow2,format=qcow2,if=ide,index=1 -device e1000,netdev=n0 -netdev user,id=n0 -device intel-hda -device hda-duplex -vga virtio -boot c
```

## Limitaciones y pendientes

El límite más grande hoy es que todo corre en anillo 0: un programa que falla puede tumbar el sistema entero, como pasó con NetSurf en la Wikipedia del C64 (crash todavía sin reproducir; falta la captura de la pantalla de error).

**Limitaciones conocidas**

- Solo BIOS legacy; sin UEFI.
- Red solo por cable con e1000 (y lo que soporte iPXE); sin Wi-Fi. BN es síncrono: la página se congela mientras baja algo.
- TLS: falta revisar fechas de validez y revocación de certificados, y la curva P-384 propia.
- USB solo EHCI y de lectura; EXT4, CD y USB nativo son de solo lectura.
- virtio-gpu solo existe en QEMU; en la Vaio y la Dell reales la resolución la elige la BIOS.
- El BASIC no tiene `DIM` ni punto flotante; NetSurf no tiene JavaScript.

**Pendientes**

- [ ] Encontrar y arreglar el crash de NetSurf con la Wikipedia del C64 (con la captura y `addr2line`)
- [ ] `bos-gcc`: GCC normal con las banderas de BASIC-OS ya puestas, y después `./configure --host` para autotools
- [ ] ECDSA P-384 propio en BN
- [ ] BN asíncrono
- [ ] Anillo 3 y `SU` (programas fuera del kernel, rumbo a Unix-like)
- [ ] Pasar COSMOS de iPXE a BNM
- [ ] Medir `LAG` con el build de Carlos para ver dónde se traba
- [ ] Probar `INSTALL` en un USB real y escritura en USB nativo

**Ideas a más largo plazo:** Cosmos Lite y Cosmos Complete, sub-hubs Liberty y plugins con moderadores, ports a ARM o RISC-V, correr Linux encima como máquina virtual.
