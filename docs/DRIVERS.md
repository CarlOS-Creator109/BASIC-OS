# Drivers: qué escribir, qué portar y qué dejar

## Lo que ya hay

Discos SATA por AHCI (leer y escribir), video VBE y virtio-gpu, audio Intel HDA y AC'97, USB 2 (EHCI) con memorias, lectoras ATAPI, teclado y ratón PS/2, red
Intel e1000 en BN, y las demás tarjetas por iPXE de reserva.

## AHCI también escribe (0008)

`DISCO AHCI` lee por AHCI, como en la 0007. `DISCO AHCI ESCRIBE` además escribe, y queda guardado. No viene encendido.

- Antes de encenderlo hace una prueba. En el disco de arranque cambia el sector de la configuración por AHCI, lo lee por la
  BIOS y lo deja como estaba. En los demás discos reescribe un sector con lo mismo que tenía.
- Si una escritura falla, avisa del error y no la repite por la BIOS: no se sabe cuánto llegó. Ese disco vuelve a la BIOS.
- `FLUSH CACHE EXT` se manda en los puntos que pide el diario de BOSFS, también si se escribe por la BIOS.

Probado en QEMU, también con la imagen super. **Falta la Vaio y la Dell**, primero con un disco sin datos importantes.

## Escribir o portar

| Hardware | Qué conviene | Por qué |
|---|---|---|
| NVMe, xHCI | escribirlo | norma pública: un driver sirve para casi todas las PCs, y QEMU los emula |
| Tarjetas de red | portar de un BSD | cada marca es distinta y está llena de excepciones |
| Wi-Fi | dejarlo para el final | firmware, WPA y un subsistema entero |
| GPU AMD, Intel, NVIDIA | dejarlo para el final | enorme; VBE y virtio-gpu alcanzan por ahora |

La primera tarjeta de red a portar será la de la Vaio o la de la Dell, porque se puede probar de verdad. Para saber
cuáles son: `lspci -nnk`.

## Portar con una capa

Un driver de FreeBSD u OpenBSD llama a funciones de su kernel: memoria para DMA, interrupciones, candados, esperas. En
vez de reescribir cada driver, se hace **una** capa que traduzca esas funciones a las de BOS. El primero cuesta mucho y
los siguientes poco.

- Un solo sistema de origen para red. Mezclar dos es mantener dos capas.
- Cada driver, un módulo aparte, para no recompilar el kernel. `DRIVER-EJEMPLO.c` es el punto de partida.

## Hardware que no tenemos

- `HWINFO`: guarda en un archivo los IDs PCI, la CPU, la memoria y los errores de arranque, sin datos personales, para
  que la gente lo mande. `PCI` ya enumera las tarjetas.
- Los drivers sin probar dicen `SIN PROBAR` al cargar.
- Un driver de disco sin probar **nunca escribe**.

## Licencias

| Licencia | ¿Entra en BASIC-OS? |
|---|---|
| MIT, ISC, BSD de 2 y 3 cláusulas (Haiku, los BSD, SerenityOS) | sí, conservando el aviso |
| GPL-2.0-or-later | sí |
| GPL-2.0-only (gran parte de Linux) | solo si nada en el mismo binario es GPL-3.0: hoy `bfs.c` y `version.h` lo son |
| BSD de 4 cláusulas (la de la publicidad) | no, salvo que el autor sea la Universidad de California, que la retiró |

Se revisa la cabecera **de cada archivo**, no solo la del proyecto. Lo que entra se anota en `LICENSES.md` con su origen
y su commit, y la cabecera original se queda:

```c
/* (aviso original completo, sin tocar)
 *
 * Adaptado para BASIC-OS por Carlos (COS-Mods), 2026.
 */
```
