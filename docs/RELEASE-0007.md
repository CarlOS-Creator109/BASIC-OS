# BASIC-OS 0007

**C64-UnixLike:** arranca como una Commodore (`READY.`, BASIC, colores del C64) y por dentro tiene procesos, pipes, shell y permisos como un Unix.

La **0007** sigue a la 0654 (que cuenta como la 0006). Es de las actualizaciones más grandes: disco por AHCI, MIDI, Python, ventanas desde Ruby, TCP de verdad en anillo 3, archivos en el escritorio, CONFIG con pestañas, fondos nuevos y un **kit de desarrollo** para hacer programas sin el árbol entero. Si algo falla, abre un issue con lo que hiciste, en qué máquina (o QEMU) y una foto de la pantalla; si sale **ERROR GRAVE**, ahora dice en qué función pasó: la foto ayuda mucho.

## Qué bajar

| Archivo | Qué es |
|---|---|
| `basic-os-0007-super.img.xz` | **El BOS completo** (descomprimido: 512 MB). Menú de arranque con la versión de 64 y la de 32 bits, escritorio, C64, DOOM, COSMOS, MIDI, Python, red, BASHTERM (Linux). Es el que hay que bajar. |
| `basic-os-0007-live.iso.xz` | **ISO live**: arranca desde CD, USB (también con Ventoy) o `-cdrom` en QEMU y corre entero en RAM. `INSTALL` lo pasa a un disco. |
| `basic-os-0007-bos-kernel.img.xz` | **BOS Kernel**: el kernel solo, sin el BASIC dentro; arranca `init` en ring 3. |
| `basic-os-0007-disquete-64.img` / `-32.img` | Los disquetes de 1.44 MB (el de 32 bits corre en v86, en el navegador). |
| `BOS-SDK-0007.tar.gz` | **Kit de desarrollo**: para hacer programas para el sistema (ver abajo). |
| `SHA256SUMS` | Sumas para comprobar las descargas. |

```
xz -d basic-os-0007-super.img.xz
qemu-system-x86_64 -machine pc -enable-kvm -smp 2 -m 4096 -drive file=basic-os-0007-super.img,format=raw,if=ide,index=0 -device e1000,netdev=n0 -netdev user,id=n0 -device intel-hda -device hda-duplex -vga virtio -boot c
```

Es lo que uso yo: 2 núcleos, 4 GB, red e1000, sonido (intel-hda) y virtio-gpu. Sin KVM quita `-enable-kvm` (va más lento). Para la hora local agrega `-rtc base=localtime` (si no, QEMU pone el reloj en UTC). Segundo disco para guardar cosas: `qemu-img create -f qcow2 disco10g.qcow2 10G` y `-drive file=disco10g.qcow2,format=qcow2,if=ide,index=1`. En una PC de verdad (BIOS legacy / CSM): `sudo dd if=basic-os-0007-super.img of=/dev/sdX bs=4M conv=fsync` (**borra la USB**).

## Lo nuevo

**Lenguajes y programas**
- **Python**: MicroPython 1.24.1 en anillo 3. `PYTHON` abre el interactivo y `PYTHON "HOLA.PY"` corre un programa (busca en la carpeta actual y en `/HOME/BOS`). Trae archivos, `json`, `re`, `math`, `random`, `time`, `asyncio` y `socket`. Ejemplos `HOLA.PY`, `ADIVINA.PY` y `WEB.PY`. Ver [`docs/PYTHON.md`](PYTHON.md).
- **Ventanas desde Ruby**: con `WTK.ventana("HOLA", 320, 200) { |v| ... }` un `.RB` abre una ventana del escritorio con botones, listas, casillas, cajas de texto, deslizadores, menús y un lienzo para dibujar. Ejemplo `VENTANA.RB`. Ver [`docs/RUBY-WTK.md`](RUBY-WTK.md).
- **Kit de desarrollo** (`BOS-SDK-0007.tar.gz`, o `make sdk`): cabeceras, libc, `bos-gcc`, `mkbfs` y ejemplos que ya funcionan. Trae una ventana con WTK (`MIDEMO`, que sale con su icono en el escritorio), C con `main()`, un programa de Linux con musl, y Ruby, Python y BASIC. `make && make meter IMG=... && make probar IMG=...`.
- **MIDI**: reproductor de `.MID` (General MIDI, tipo 0 y 1) con síntesis propia, sin bancos de sonido; muestra los 16 canales con su nivel. Doble clic en un `.MID` o tecla I en el escritorio; trae The Drunken Sailor en `/MUSICA`.

**Red y disco**
- **TCP que se queda abierto** en anillo 3: `connect`, `write` al momento, `read` con lo que haya llegado y `poll`/`select` que despiertan cuando llega algo. Sirve para chats, IRC y telnet, no solo para HTTP. Nuevo `/BIN/NC.ELF` (un netcat).
- **COSMOS sigue redirecciones** (301, 302, 303, 307 y 308): `es.wikipedia.org/wiki/mexico` llega a México.
- **Disco por AHCI** (`DISCO AHCI`): lee los discos SATA directo por la controladora, con DMA, sin pasar por la BIOS. Funciona con la imagen super y queda guardado.

**Escritorio**
- **Archivos de verdad**:
  - Clic derecho en el escritorio → NUEVA CARPETA.
  - En un icono de `~/DESKTOP`: RENOMBRAR (se escribe sobre la etiqueta) y BORRAR (con pregunta).
  - Arrastrar un icono sobre una carpeta lo mete ahí.
  - ARCHIVOS gana CARPETA, RENOMBRAR y BORRAR. Arrastrar un renglón fuera de la ventana lo copia al escritorio, y soltarlo sobre una carpeta de la lista lo mueve.
- **CONFIG con pestañas**:
  - PANTALLA: tema, fondo y monitor.
  - TECLADO: ES, LA o US, guardado.
  - RED: tarjeta, IP, PEDIR IP y PROBAR.
  - NÚCLEOS: cuántos hay, el modo de ahora y el del próximo arranque.
  - FECHA Y HORA: el reloj de la placa en vivo, y se puede poner.
- **Fondos nuevos**: **GALAXIA**, **AURORA** y **TÚNEL**, animados en todos los núcleos, y la foto **ANDROMEDA.JPG** en `/FONDOS`.
- **El C64 emula en el segundo núcleo** (con 2 o más) mientras el escritorio sigue en el primero.

**Sistema**
- **ERROR GRAVE con nombres de función**: dice en qué función pasó (`EN:`) y de dónde venía (`VENIA DE:`).
- **BASIC otro ~17 % más rápido**.
- **Kapi 24** (64 bits): ajustes de teclado, red y núcleos para CONFIG por `K->net_state`. Ver [`KAPI.md`](../KAPI.md).

**Arreglos** (varios del foro, gracias al admin por probar):
- La X ya cierra el C64 y DOOM: un clic corto se perdía entre dos cuadros.
- Con 2 núcleos o más, las tildes (á, é, ñ, ¿, ¡) salían en blanco en COSMOS: el arranque de los núcleos pisaba la fuente.
- Wikipedia ya no reinicia la máquina: COSMOS se quedaba sin memoria y escribía en la dirección 0.
- Abrir dos apps de ventana a la vez (MEZCLA, C64, CONFIG...) podía pisar el código de la otra: ahora cada una tiene su ranura.
- Clic derecho en un archivo del escritorio daba el menú de los programas.
- Con la tienda entera instalada, los iconos de `/APPS` después del doceavo no salían.

Lista completa: [`docs/NOVEDADES.md`](NOVEDADES.md).

## Lo que se sabe que falta

- Las escrituras al disco siguen por la BIOS (AHCI solo lee).
- Una conexión TCP abierta a la vez en anillo 3; las demás van en modo pregunta-respuesta. Sin TLS en los sockets de anillo 3 (para HTTPS: BN y COSMOS).
- Una ventana por programa de Ruby. Python todavía no tiene ventanas.
- Al renombrar en ARCHIVOS, lo que escribes se agrega al nombre que ya está (hay que borrarlo primero).
- Python, el TCP nuevo, AHCI, las pestañas TECLADO/RED/NÚCLEOS de CONFIG, varios núcleos y ERROR GRAVE con nombres: solo en 64 bits.
- Sin drivers de GPU propios (VBE o virtio-gpu 2D), sin Wi-Fi ni USB 3.

Créditos: Tux es de Larry Ewing (lewing@isc.tamu.edu), hecho con The GIMP. Las Open ROMs del C64 son del proyecto MEGA65 (LGPL 3). MicroPython (MIT) y mruby (MIT). La foto de Andrómeda (ANDROMEDA.JPG) es de NASA/Swift/Stefan Immler (GSFC) y Erin Grand (UMCP). Licencias de todo lo de terceros en [`LICENSES.md`](../LICENSES.md).
