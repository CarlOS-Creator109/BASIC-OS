# BASIC-OS 0008

**C64-UnixLike:** arranca como una Commodore (`READY.`, BASIC, colores del C64) y por dentro tiene procesos, pipes, shell y permisos como un Unix.

La **0008** trae un sistema de archivos nuevo, **BOSFS** (BoFS para los amigos), la pantalla de error morada, certificados que se revisan en serio, escritura por AHCI, logo nuevo y un tema noventero. Si algo falla, abre un issue con lo que hiciste, en qué máquina (o QEMU) y una foto de la pantalla.

> **Antes de instalarla:** las pruebas se hicieron en QEMU. BOSFS, la escritura por AHCI y la Purple Display todavía no se han probado en muchas PCs de verdad. Pruébala primero en una USB o en un disco que no te importe borrar, y no guardes en ella la única copia de algo importante.

## Qué bajar

| Archivo | Qué es |
|---|---|
| `basic-os-0008-super.img.xz` | **El BOS completo** (descomprimido: 516 MB). Menú de arranque con la versión de 64 y la de 32 bits, escritorio, C64, DOOM, COSMOS, MIDI, Python, red, BASHTERM (Linux). Es el que hay que bajar. |
| `basic-os-0008-live.iso.xz` | **ISO live**: arranca desde CD, USB (también con Ventoy) o `-cdrom` en QEMU y corre entero en RAM. `INSTALL` lo pasa a un disco. |
| `basic-os-0008-bos-kernel.img.xz` | **BOS Kernel**: el kernel solo, sin el BASIC dentro; arranca `init` en ring 3. |
| `basic-os-0008-disquete-64.img` / `-32.img` | Los disquetes de 1.44 MB (el de 32 bits corre en v86, en el navegador). |
| `BOS-SDK-0008.tar.gz` | **Kit de desarrollo**: para hacer programas para el sistema. |
| `SHA256SUMS` | Sumas para comprobar las descargas. |

```
xz -d basic-os-0008-super.img.xz
qemu-system-x86_64 -machine pc -enable-kvm -smp 2 -m 4096 -drive file=basic-os-0008-super.img,format=raw,if=ide,index=0 -device e1000,netdev=n0 -netdev user,id=n0 -device intel-hda -device hda-duplex -vga virtio -boot c
```

Sin KVM quita `-enable-kvm` (va más lento). En una PC de verdad (BIOS legacy / CSM): `sudo dd if=basic-os-0008-super.img of=/dev/sdX bs=4M conv=fsync` (**borra la USB**).

## Si vienes de la 0007

- **Tus discos BFS siguen funcionando**, leer y escribir. Nada los convierte solo.
- Para pasar uno a BOSFS sin perder archivos: arranca la 0008 desde ese disco, `INSTALL`, elige el mismo disco y Enter. Lo reescribe entero: haz copia antes y no lo apagues a la mitad.
- La 0007 y las anteriores no reconocen un disco BOSFS.
- Un servidor tuyo con certificado hecho en casa ya no abre de una: acéptalo con `BN "confiar miserver.local:8443"`.

## Lo nuevo

**Disco**
- **BOSFS**, la mejora de BFS y el sistema de archivos por defecto. Atributos como los de BeOS/Haiku y grupos como los de XFS; además fechas, sumas CRC32C en los metadatos y volúmenes que crecen al agrandar la partición. Ver [`docs/BOSFS.md`](BOSFS.md).
- **Atributos**: `ATTR "F","AUTOR","CARLOS"` los pone y `FIND "AUTOR=CAR*"` busca archivos por ellos.
- **`DISCO AHCI ESCRIBE`**: también escribe directo a los discos SATA. Está apagado hasta que lo pidas.

**Seguridad**
- **Certificados de verdad**: rechaza los vencidos, los que todavía no valen y los que no firma una autoridad conocida. Si no sabe con quién habla, no se conecta.

**Cuando algo truena**
- **Purple Display**: pantalla morada que dice en español qué pasó, en qué función y desde dónde. Se puede ver con `CRASH 6` (solo root). Ver [`docs/PURPLE-DISPLAY.md`](PURPLE-DISPLAY.md).

**Escritorio**
- **Logo nuevo** y pantalla de arranque nueva, con gorro rojo del 24 de noviembre al 1 de enero.
- **Temas 98BOS** (`TEMA 4`) y **98BOS2** (`TEMA 5`, o en CONFIG), y fondo **W98**. El 98BOS2 cambia todo de una: ventanas, marco, fondo y nombres de los iconos.
- El **anillo de la pantalla** cambia de color con el tema y con los fondos.
- **Zona horaria**: `ZONA` o CONFIG → FECHA Y HORA.

**Arreglos**
- Los mensajes largos de la pantalla de arranque se salían por la derecha.
- El título de una ventana sin foco casi no se leía.
- Al cambiar de tema con un fondo quieto, la barra y los marcos se quedaban con los colores de antes.

Lista completa: [`docs/NOVEDADES.md`](NOVEDADES.md).

## Lo que se sabe que falta

- El BASIC de **32 bits lee BOSFS pero no escribe** en él (`?READ ONLY DISK`), así que ahí PKG no puede instalar programas. Para usarlo con disco: `INSTALL` y la opción 2 (BFS).
- Solo en 64 bits: Python, TCP de anillo 3, AHCI, atributos, Purple Display, `ZONA` y varios núcleos.
- Una conexión TCP abierta a la vez en anillo 3, y sin TLS en esos sockets (para HTTPS: BN y COSMOS).
- Sin drivers de GPU propios (VBE o virtio-gpu 2D), sin Wi-Fi ni USB 3.

Créditos: Tux es de Larry Ewing (lewing@isc.tamu.edu), hecho con The GIMP. Las Open ROMs del C64 son del proyecto MEGA65 (LGPL 3). MicroPython (MIT) y mruby (MIT). La foto de Andrómeda (ANDROMEDA.JPG) es de NASA/Swift/Stefan Immler (GSFC) y Erin Grand (UMCP). Licencias de todo lo de terceros en [`LICENSES.md`](../LICENSES.md).
