# BASIC-OS 0654 — Pre-Release 2

**C64-UnixLike:** arranca como una Commodore (`READY.`, BASIC, colores del C64) y por dentro tiene procesos, pipes, shell y permisos como un Unix.

Esta es una **pre-release**: es para probar. Si algo falla, abre un issue con lo que hiciste, en qué máquina (o QEMU) y una foto de la pantalla (si sale **ERROR GRAVE**, la foto con las direcciones ayuda mucho).

## Qué bajar

| Archivo | Qué es |
|---|---|
| `basic-os-0654-pre2-super.img.xz` | **El BOS completo** (descomprimido: 1 GB). Menú de arranque con la versión de 64 y la de 32 bits, escritorio, DOOM, COSMOS, red, BASHTERM (Linux). Es el que hay que probar. |
| `basic-os-0654-pre2-live.iso.xz` | **ISO live** (descomprimida: 160 MB): arranca desde CD, USB (también con Ventoy) o `-cdrom` en QEMU y corre entero en RAM. `INSTALL` lo pasa a un disco. |
| `basic-os-0654-pre2-bos-kernel.img.xz` | **BOS Kernel**: el kernel solo, sin el BASIC dentro; arranca `init` en ring 3 (BASIC3, shell, PKG...). |
| `basic-os-0654-pre2-disquete-64.img` / `-32.img` | Los disquetes de 1.44 MB (el de 32 bits corre en v86, en el navegador). |
| `SHA256SUMS` | Sumas para comprobar las descargas. |

```
xz -d basic-os-0654-pre2-super.img.xz basic-os-0654-pre2-live.iso.xz
qemu-system-x86_64 -drive format=raw,file=basic-os-0654-pre2-super.img -m 1024 -smp 2 -nic user,model=e1000
qemu-system-x86_64 -cdrom basic-os-0654-pre2-live.iso -m 1024 -smp 2 -nic user,model=e1000
```

En una PC de verdad (BIOS legacy / CSM): `sudo dd if=basic-os-0654-pre2-super.img of=/dev/sdX bs=4M conv=fsync` (**borra la USB**).

## Lo nuevo desde la Pre-Release 1

- **Varios núcleos.** BOS ya despierta los demás núcleos del procesador. Comando `NUCLEOS` (se aplica al reiniciar; **ESC al arrancar** = un solo núcleo esa vez):
  - **AYUDANTES** (de serie): el núcleo 0 es el sistema y los demás hacen cálculos repartidos (fondos del escritorio, la pantalla).
  - **SMP**: cualquier tarea en cualquier núcleo, con un candado grande del kernel. Ring 3, BusyBox, red y DOOM probados así.
  - **UNO**: como antes. Detalles: [`docs/NUCLEOS.md`](NUCLEOS.md).
- **Escritorio nuevo:** botón **INICIO** con la B, programas anclados (clic derecho en la barra), icono de red, iconos que se arrastran, clic derecho en iconos y en el escritorio, y todo se guarda en `DESK.CFG`.
- **Fondos:** **B 3D**, **MAR** y **COMPUTADORA** (una compu de los 80 que se prende, muestra el escritorio, la B y a Tux). Los tres salen de `FONDOFX.ELF` (gcc -O2 con SSE2), se pintan por franjas en todos los núcleos y solo se repinta lo que se mueve. Y **fondos con imagen**: PNG, JPG, BMP y GIF animado de la carpeta `FONDOS`.
- **ISO live** (`make live`): corre en RAM, se puede guardar mientras corre e `INSTALL` la pasa a un disco.
- **Sockets en ring 3:** AF_UNIX entre procesos, TCP y DNS por BN (`nslookup` y `wget` de BusyBox funcionan).
- **WTK 2:** CALC, MEZCLA, ARCHIVOS y PONG ya usan el kit de ventanas (deslizadores, visor de texto, listas con iconos).
- **Todo lo de la tienda es reubicable:** PKG, MPLAY, NetSurf, COMETAS, Ruby... pueden estar abiertos a la vez.
- **DOOM en ventana**, **IRB y RUBY en la terminal del escritorio** (ESC corta un `loop {}`), **BCC** preinstalado y **bos-gcc** para compilar C normal a `.BIN`.
- **NetSurf** ya no se congela con páginas llenas de imágenes (Invidious): caché más grande y la red ~50 veces más rápida en LAN.
- **Arreglos importantes:**
  - BN soltaba su memoria con la tarjeta de red todavía escribiendo por DMA (NetSurf abierto por PKG se caía).
  - El sonido podía escribir fuera de su anillo y pisar la tabla de discos (ERROR GRAVE al arrancar con KVM y varios núcleos).
  - La BIOS deja los demás núcleos dormidos donde se carga el kernel; ahora se congelan con un INIT al arrancar.
  - Las IRQ respetan la "zona roja" de 128 bytes: los videos AV1 (dav1d) y FFmpeg ya no se rompen al azar.
- **Compilar:** salida corta al estilo Linux (`CC kernel.o`; `make V=1` para la completa), y `linker.ld` avisa si el kernel crece hasta pisar el escritorio.

Lista completa: [`docs/NOVEDADES.md`](NOVEDADES.md). Kapi: versión 21 ([`KAPI.md`](../KAPI.md)).

## Lo que se sabe que falta

- En modo SMP, los procesos de ring 3 y las apps de ventana del escritorio siguen corriendo en el núcleo 0; lo que va en paralelo son las tareas (como NetSurf) y los cálculos repartidos.
- Varios núcleos solo en 64 bits; el sistema de 32 bits usa uno (y sus iconos del escritorio salen grises).
- Sin drivers de GPU propios: la pantalla es VBE o virtio-gpu (2D). Intel y Radeon, más adelante.
- TCP en ring 3 es pregunta-respuesta (sirve para HTTP; no para conexiones que se quedan abiertas).
- Desde BOS, PKG sube paquetes de hasta 2 MB.
- Sin Wi-Fi ni USB 3 (xHCI): la red es por cable (e1000) y el USB nativo es EHCI.

Créditos: Tux es de Larry Ewing (lewing@isc.tamu.edu), hecho con The GIMP. Licencias de todo lo de terceros en [`LICENSES.md`](../LICENSES.md).
