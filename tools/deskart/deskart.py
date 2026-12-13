#!/usr/bin/env python3
# Genera sys/deskart.h: el logo de BASIC-OS y Tux ya pasados a la paleta del escritorio.
#   python3 tools/deskart/deskart.py        (necesita Pillow y rsvg-convert)
# La paleta: 0-15 los colores de la C64, 67-246 un cubo de color 6x6x5 (R,G,B), 247-254 colores fijos
# (los del logo y los de la computadora del fondo). 255 = transparente. Tiene que cuadrar con gui_fx.h.
# Tux: Larry Ewing (lewing@isc.tamu.edu) con The GIMP; version SVG de Simon Budig y Garrett LeSage.
import os, subprocess, sys
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', '..', 'sys', 'deskart.h')

C64 = [(0,0,0),(255,255,255),(136,57,50),(103,182,189),(139,63,150),(85,160,73),(64,49,141),(191,206,114),
       (139,84,41),(87,66,0),(184,105,98),(80,80,80),(120,120,120),(148,224,137),(120,105,196),(159,159,159)]
SPECIAL = [(53,40,121),(109,88,214),(108,94,181),(214,204,170),(180,170,138),(140,130,104),(90,80,70),(30,30,40)]

pal = {}
for r in range(6):
    for g in range(6):
        for b in range(5):
            pal[67 + r*30 + g*5 + b] = (r*255//5, g*255//5, b*255//4)
for i, c in enumerate(SPECIAL):
    pal[247 + i] = c
for i, c in enumerate(C64):
    pal[i] = c

def near(c, allowed=None):
    best, bi = 1 << 30, 0
    for i, p in pal.items():
        if allowed and i not in allowed:
            continue
        d = (c[0]-p[0])**2*3 + (c[1]-p[1])**2*4 + (c[2]-p[2])**2*2
        if d < best:
            best, bi = d, i
    return bi

def conv(im, w, h, alpha_cut=110, allowed=None):
    im = im.convert('RGBA').resize((w, h), Image.LANCZOS)
    out = []
    for y in range(h):
        for x in range(w):
            r, g, b, a = im.getpixel((x, y))
            out.append(255 if a < alpha_cut else near((r, g, b), allowed))
    return out

def emit(f, name, w, h, px):
    f.write('static const unsigned char %s[%d * %d] = {\n' % (name, w, h))
    for y in range(h):
        f.write('    ' + ','.join(str(v) for v in px[y*w:(y+1)*w]) + ',\n')
    f.write('};\n#define %s_W %d\n#define %s_H %d\n\n' % (name.upper(), w, name.upper(), h))

logo = Image.open(os.path.join(HERE, 'b1.png'))
logo_cols = {247, 248, 249}
# la B sola (sin "BASIC" ni "os") para el boton de inicio: se recorta al centro
bonly = logo.crop((60, 40, 340, 360))
tux_png = os.path.join(HERE, 'tux.tmp.png')
subprocess.check_call(['rsvg-convert', '-w', '216', os.path.join(HERE, 'Tux.svg'), '-o', tux_png])
tux = Image.open(tux_png)
os.remove(tux_png)

with open(OUT, 'w') as f:
    f.write('/* GENERADO por tools/deskart/deskart.py: no editar a mano.\n'
            ' * Logo de BASIC-OS (b1.png) y Tux (Larry Ewing con The GIMP; SVG de Simon Budig y Garrett LeSage)\n'
            ' * en la paleta del escritorio (ver gui_fx.h). 255 = transparente. */\n\n')
    emit(f, 'art_bstart', 18, 18, conv(bonly, 18, 18, allowed=logo_cols))
    emit(f, 'art_logo', 64, 64, conv(logo, 64, 64, allowed=logo_cols))
    emit(f, 'art_tux', 36, 42, conv(tux, 36, 42))
    emit(f, 'art_tux_big', 54, 64, conv(tux, 54, 64))
print('escrito', OUT)
