# Licencias

## Codigo propio de BASIC-OS

El codigo propio (kernel, `sys/`, `apps/`, `hub/`, herramientas) es software libre bajo la **GNU GPL version 2 o posterior (GPL-2.0-or-later)**.
El texto completo esta en `LICENSE`. Puedes usarlo, estudiarlo, modificarlo y redistribuirlo bajo esas condiciones.

```
BASIC-OS - sistema operativo con intérprete de BASIC
Copyright (C) COS-Mods (Carlos)

This program is free software; you can redistribute it and/or modify it under the terms of the GNU General Public
License as published by the Free Software Foundation; either version 2 of the License, or (at your option) any later version.
This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
```

"o posterior" es a proposito: asi tu codigo se puede combinar con codigo GPL-3.0 (como los formantes de espeak-ng de `SAY.APP`).

**Lo que declara cada archivo hoy.** La mayoria del codigo propio dice GPL-2.0-or-later, pero estos archivos,
tambien propios, llevan GPL-3.0-or-later en su cabecera:

```
version.h  bfs.h  bfs.c  ext4.c  sys/say.c
tools/mkbfs.c  tools/mkbvc.c  tools/bvcplay.c
tools/bas2bin/{b2b.c,b2b.h,main.c,rt_native.c,rt_pack.c}
tools/cosmos/{cosmosmm.c,cmsave.c,libc.c}
```

De esos, `sys/say.c` tiene motivo (los formantes de espeak-ng, ver la tabla de abajo). Los demas no documentan
ninguno. La consecuencia practica es que la **imagen combinada** (que lleva `bfs.c` y `version.h` dentro del
kernel) queda bajo GPL-3.0-or-later, no bajo GPL-2.0-or-later: GPL-2.0-or-later + GPL-3.0-or-later se combinan
como GPL-3.0-or-later. Dos salidas, las dos validas, y es decision del autor:

- **Dejarlo asi** y decir en el README que el sistema se distribuye bajo GPL-3.0-or-later, salvo los
  componentes de terceros de la tabla.
- **Poner GPL-2.0-or-later** en esos archivos (menos `sys/say.c`), que es la licencia que este documento declara
  para el proyecto. Como son codigo propio, el autor puede hacerlo:

  ```
  sed -i "s/GPL-3\.0-or-later/GPL-2.0-or-later/" version.h bfs.h bfs.c ext4.c \
      tools/mkbfs.c tools/mkbvc.c tools/bvcplay.c tools/bas2bin/*.c tools/bas2bin/*.h \
      tools/cosmos/cosmosmm.c tools/cosmos/cmsave.c tools/cosmos/libc.c
  ```

Lo que **no** conviene es que el documento diga una cosa y los archivos otra, que es como estaba.
Nota aparte: `tools/net/overlay/include/mii.h` es GPL-2.0-only (viene de Linux) y su propia cabecera ya avisa
que es incompatible con GPLv3; eso solo afecta a `NET.BIN`, que se distribuye aparte.
Los programas que la gente sube al hub (`store/`, `liberty/`) son de sus autores y llevan la licencia que ellos pongan.

## Componentes de terceros

Este repo incluye o usa:

| Componente | Donde | Licencia |
|---|---|---|
| iPXE (NET.BIN se compila de el; los parches estan en `tools/net/overlay`) | `tools/net/` | GPL-2.0-or-later (algunas partes con UBDL). Si distribuyes `NET.BIN` ofrece tambien las fuentes (este repo + el commit de `tools/net/IPXE_REV`). |
| PureDOOM (parcheado) | `tools/doom/PureDOOM.h` | DOOM Source License de id Software / licencia de PureDOOM (Daivuk) |
| `doom1.wad` (DOOM shareware) | `tools/doom/` | Shareware de id Software: se puede redistribuir sin modificar, no vender. **No subas tu `DOOM.WAD` / `DOOM2.WAD` completos.** |
| Certificados raiz (se embeben en `NET.BIN`) | generados por `tools/net/build.sh` | Mozilla CA bundle (MPL-2.0) |
| FFmpeg 7.1 (libavformat, libavcodec, libswscale, libswresample, libavutil) dentro de `store/MPLAY.BIN` | se baja con `tools/mplay/build.sh` (la configuracion exacta esta ahi) | LGPL-2.1-or-later (sin partes GPL). MPLAY entero se distribuye bajo GPL-2.0-or-later con sus fuentes en este repo. |
| dav1d 1.5.1 (VideoLAN) dentro de `store/MPLAYAV1.BIN` | se baja con `tools/mplay/av1/build.sh` | BSD-2-Clause |
| musl libc (enlazada dentro de `store/MPLAY.BIN`, `store/MPLAYAV1.BIN`, `store/MRUBY.BIN`, `store/IRB.BIN` y los `.ELF` de `user/bin` como `PYTHON.ELF` y `NC.ELF`) | la del sistema (`musl-gcc`) | MIT |
| mruby 3.3.0 dentro de `store/MRUBY.BIN` e `store/IRB.BIN` (el IRB de `tools/ruby/main.c` sigue la forma de mirb) | se baja con `tools/ruby/build.sh` | MIT |
| Linux (BZIMAGE) y Tiny Core (INITRD) para BASHTERM/TINYCORE | `tools/linux/` | GPL-2.0 y las de cada paquete |
| FTTS (motor de voz de `sys/say.c`) y los formantes de espeak-ng (es-419) incrustados en su tabla `OV[]` | `sys/say.c` | codigo de FTTS: del autor; los valores de formantes vienen de espeak-ng (GPL-3.0-or-later), asi que `SAY.APP` se distribuye bajo GPL-3.0-or-later |
| Tux, el pingüino de Linux (en el fondo COMPUTADORA del escritorio, ya pasado a la paleta en `sys/deskart.h`) | `tools/deskart/Tux.svg` | Larry Ewing (lewing@isc.tamu.edu) lo dibujó con The GIMP; versión SVG de Simon Budig y Garrett LeSage. Se permite usarlo y modificarlo siempre que se dé crédito a Larry Ewing y a The GIMP. |
| Open ROMs de MEGA65 (BASIC, KERNAL y juego de caracteres libres para el C64), commit ad178dbe | `tools/c64/roms/` (van a `/C64/ABIERTAS` de la imagen) | LGPL-3.0-or-later (`tools/c64/roms/COPYING.LESSER`, aviso en `LICENCIA.TXT`). El emulador (`tools/c64/c64.c`, `sys/c64app.c`) es codigo propio y no los enlaza: los lee de disco, y se pueden cambiar por otros. |
| MicroPython 1.24.1 (Damien P. George y colaboradores) dentro de `user/bin/PYTHON.ELF` (`/BIN/PYTHON.ELF`), con musl | se baja con `tools/python/build.sh` | MIT |
| Foto de la galaxia de Andrómeda en ultravioleta, fondo `ANDROMEDA.JPG` (recortada y reescalada) | `tools/deskart/FONDOS/` | NASA/Swift/Stefan Immler (GSFC) y Erin Grand (UMCP). Imagen de NASA: se puede usar con crédito, sin que implique respaldo de NASA. |
| stb_image (Sean Barrett) para los fondos con imagen del escritorio (`sys/guiimg.c`) | `tools/netsurf/stb_image.h` | dominio público / MIT (a elegir) |

BCC (`tools/bcc/`, `store/BCC.BIN`) es codigo propio del proyecto (GPL-2.0-or-later). Su analizador sigue la forma de
chibicc de Rui Ueyama (MIT), pero no copia su codigo; la biblioteca de C (`tools/bcc/lib/`) tambien es propia.
Ojo: las partes de esa biblioteca que usa un programa quedan dentro de su `.BIN`, asi que hoy un programa compilado con
BCC se distribuye bajo la GPL. Si se quiere que la gente pueda usar otra licencia para sus programas, hay que agregar
una excepcion para la biblioteca (como la "GCC Runtime Library Exception"); todavia no esta puesta.
