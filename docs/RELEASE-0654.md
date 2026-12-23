# BASIC-OS 0654

**C64-UnixLike:** arranca como una Commodore (`READY.`, BASIC, colores del C64) y por dentro tiene procesos, pipes, shell y permisos como un Unix.

Esta es la **release final de la 0654**, después de la Pre-Release 1 y la Pre-Release 2. Lleva tres versiones en el nombre (la 4, la 5 y la 6) porque se comió las tres de golpe. Si algo falla, abre un issue con lo que hiciste, en qué máquina (o QEMU) y una foto de la pantalla (si sale **ERROR GRAVE**, la foto con las direcciones ayuda mucho).

## Qué bajar

| Archivo | Qué es |
|---|---|
| `basic-os-0654-super.img.xz` | **El BOS completo** (descomprimido: 512 MB). Menú de arranque con la versión de 64 y la de 32 bits, escritorio, C64, DOOM, COSMOS, red, BASHTERM (Linux). Es el que hay que bajar. |
| `basic-os-0654-live.iso.xz` | **ISO live** (descomprimida: 160 MB): arranca desde CD, USB (también con Ventoy) o `-cdrom` en QEMU y corre entero en RAM. `INSTALL` lo pasa a un disco. |
| `basic-os-0654-bos-kernel.img.xz` | **BOS Kernel**: el kernel solo, sin el BASIC dentro; arranca `init` en ring 3 (BASIC3, shell, PKG...). |
| `basic-os-0654-disquete-64.img` / `-32.img` | Los disquetes de 1.44 MB (el de 32 bits corre en v86, en el navegador). |
| `SHA256SUMS` | Sumas para comprobar las descargas. |

```
xz -d basic-os-0654-super.img.xz basic-os-0654-live.iso.xz
qemu-system-x86_64 -machine pc -enable-kvm -smp 2 -m 4096 -drive file=basic-os-0654-super.img,format=raw,if=ide,index=0 -device e1000,netdev=n0 -netdev user,id=n0 -device intel-hda -device hda-duplex -vga virtio -boot c
qemu-system-x86_64 -machine pc -enable-kvm -smp 2 -m 4096 -cdrom basic-os-0654-live.iso -device e1000,netdev=n0 -netdev user,id=n0 -device intel-hda -device hda-duplex -vga virtio
```

Es lo que uso yo: 2 núcleos, 4 GB, red e1000, sonido (intel-hda) y virtio-gpu. Sin KVM (Windows, macOS o una VM sin
virtualización anidada) quita `-enable-kvm`; va más lento pero funciona. Para un segundo disco donde guardar cosas:
`qemu-img create -f qcow2 disco10g.qcow2 10G` y agrega `-drive file=disco10g.qcow2,format=qcow2,if=ide,index=1`.

Con `-vga virtio`, CONFIG puede cambiar la resolución desde el escritorio. En una PC de verdad (BIOS legacy / CSM): `sudo dd if=basic-os-0654-super.img of=/dev/sdX bs=4M conv=fsync` (**borra la USB**).

## Lo nuevo desde la Pre-Release 2

- **Commodore 64** (icono C64, tecla K): emulador en una ventana, con CPU 6510 (pasa la prueba de Klaus Dormann), VIC-II con sprites y raster, CIAs, teclado y joystick. Trae las Open ROMs de MEGA65, o usa tus ROMs originales si las pones en `/C64`. F9 carga los `.PRG`.
- **SID con sonido**: 3 voces, 4 ondas, ADSR, sync, ring y filtro; sale por el audio del sistema (en MEZCLA aparece como "C64").
- **Reproductor de `.SID`** (PSID y RSID) dentro del C64: título, autor, voces, nota de cada una y osciloscopio. Se abre con F9 o con doble clic en ARCHIVOS.
- **`rbsong2prg.py`**: una canción `.rbsong` pasa a `.PRG` y `.SID` con reproductor propio y la letra en pantalla. De ejemplo viene **The Drunken Sailor** (`DRUNKEN.PRG` / `DRUNKEN.SID`).
- **Rendimiento:**
  - El BASIC va **unas 3 veces más rápido**: las variables ya no se comparan contra todas las palabras clave, y `GOTO`/`GOSUB` buscan la línea con búsqueda binaria.
  - **Caché de disco** de 32 MB (`CACHE`): volver a leer lo mismo pasa de ~430 ms a ~3 ms en QEMU.
  - `PERFIL` (perfilador por muestreo, con nombres de función), `MEDIR` (disco, memoria y BASIC) y `TIMER` en el BASIC. Ver [`docs/RENDIMIENTO.md`](RENDIMIENTO.md).
- **`~` y `~/DESKTOP`**, como en Linux:
  - `~` es la raíz del disco del sistema.
  - `CD DESKTOP`, `CD ..`, `LS`, `MKDIR JUEGOS` y `RMDIR` trabajan desde la carpeta actual.
  - Lo que crees en `~/DESKTOP` sale como icono en el escritorio, y un clic lo abre.
  - Los listados (LS y ARCHIVOS) empiezan con `..` para subir.
- **La terminal del escritorio es la del sistema**: TTY1 y TTY2 usan el mismo intérprete, la misma carpeta actual y el mismo prompt que la consola.
- **CONFIG** (icono del engrane, tecla O):
  - **Tema de colores**: se aplica al momento y ahora queda guardado en el disco; también con `TEMA n`.
  - **Fondo** del escritorio.
  - **Resolución** con virtio-gpu: el escritorio se cierra, cambia la pantalla y vuelve solo.
- **`super-basicos.img` mide 512 MB** (antes 1 GB; la partición usa ~12 MB).
- **Arreglos:**
  - COSMOS y NetSurf no podían bajar del hub ("no hay tarjeta e1000" / "máximo 32 MB"): la caché de disco ocupaba la memoria baja que necesita la tarjeta de red.
  - En el C64, las CIA se paraban en las líneas malas del VIC; todo lo que usa timers, incluida la música, iba un 5 % lento.
  - Esc ya no cierra el escritorio si la ventana activa recibe teclas crudas (C64, DOOM).
- **Kapi 23**:
  - `K->app_arg` (v22): abrir un archivo con una aplicación.
  - `K->tema`, `K->monitor` y `K->vgpu` (v23).

Lista completa: [`docs/NOVEDADES.md`](NOVEDADES.md). Kapi: versión 23 ([`KAPI.md`](../KAPI.md)).

## Lo que se sabe que falta

- **AHCI propio** (disco por DMA sin pasar por la BIOS): el driver está escrito pero no entra en la 0654. La imagen super le presenta a la BIOS una imagen interior desplazada dentro del disco, y el driver todavía no sabe ese desplazamiento. Por ahora el disco va por la BIOS, con la caché.
- En modo SMP, los procesos de ring 3 y las apps de ventana del escritorio siguen corriendo en el núcleo 0; lo que va en paralelo son las tareas (como NetSurf) y los cálculos repartidos.
- Varios núcleos, la caché de disco, `PERFIL` y `MEDIR` solo en 64 bits.
- Sin drivers de GPU propios: la pantalla es VBE o virtio-gpu (2D).
- TCP en ring 3 es pregunta-respuesta (sirve para HTTP; no para conexiones que se quedan abiertas).
- Sin Wi-Fi ni USB 3 (xHCI): la red es por cable (e1000) y el USB nativo es EHCI.

Créditos: Tux es de Larry Ewing (lewing@isc.tamu.edu), hecho con The GIMP. Las Open ROMs del C64 son del proyecto MEGA65 (LGPL 3). Licencias de todo lo de terceros en [`LICENSES.md`](../LICENSES.md).
