# El logo de BASIC-OS

<p align="center"><img src="logo-bos.png" alt="Logo de BASIC-OS" width="256"></p>

Una B morada dentro de una ventana del sistema, con el cursor esperando arriba a la izquierda, sobre el fondo de
estrellas y con el borde de la pantalla. Aprobado el 23 de diciembre de 2026 (quinta versión).

| Archivo | Para qué |
|---|---|
| `docs/logo-bos.svg` | el original, editable en Inkscape |
| `docs/logo-bos.png` | 512 × 512: README y releases |
| `docs/logo-bos-32.png` | favicon y sitios chicos, dibujado pixel por pixel |
| `icons/bos.icb` | icono de 16 × 16 del sistema (se ve a 48 × 48 en el escritorio) |

El logo de antes (`docs/logo.png` y `tools/deskart/b1.png`) ya no se usa y se quitó en la 0008.

La pantalla de arranque, animada: [`bos-arranque.gif`](bos-arranque.gif) y [`bos-arranque-navidad.gif`](bos-arranque-navidad.gif).

## Colores

| Parte | Color |
|---|---|
| Interior de la ventana | `#352879` (azul C64, índice 6) |
| Borde de la pantalla | `#6C5EB5` (azul claro C64, índice 14) |
| Barra de título | `#7B5ACA` a `#352879` |
| Marco y botones | `#A2A2A9` |
| Botón de cerrar | `#9B6758` |
| La B | `#C3B6FF` a `#8A74F5`, canto `#5A45BD` |
| Cursor y estrellas | `#FFFFFF` |

## Cómo usarlo

- De 64 pixeles para arriba, el logo completo. A 32, `logo-bos-32.png`. A 16, el `.icb`.
- El botón **INICIO** lleva su propia versión de 18 × 18 (`INICIO` en `tools/deskart/deskart.py`), dibujada a mano.
- No estirarlo, no girarlo ni cambiarle los colores.

## Dónde está puesto

- [x] README.
- [x] Hub: favicon y encabezado de sus páginas (`/logo.png`).
- [x] Botón INICIO y menú: `sys/deskart.h`, que genera `python3 tools/deskart/deskart.py` desde `logo-bos.svg`.
- [ ] `icons/bos.icb` entra solo a `/SYS` como `BOS.ICB` (el Makefile toma todos los `icons/*.icb`). Falta usarlo en
      una ventana ACERCA DE.
- [x] Pantalla de arranque: la ventana la dibuja `vga.c` con rectángulos; la B y el gorro salen de `splash_logo.h`, que
      genera `python3 tools/mksplash.py`. El gorro sale del 24 de noviembre al 1 de enero (`es_navidad` en `kernel.c`).
- [x] El cubo B 3D y la pantalla del fondo COMPUTADORA (64 × 64, también en `sys/deskart.h`).
- [x] `BASICOS.PNG` y `LOGOGIRA.GIF` de `/FONDOS`: `python3 tools/deskart/fondos.py`.
- [ ] Versión alargada, con "BASIC-OS" a un lado.
