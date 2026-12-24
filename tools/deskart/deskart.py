#!/usr/bin/env python3
# Genera sys/deskart.h: el logo de BASIC-OS y Tux ya pasados a la paleta del escritorio.
#   python3 tools/deskart/deskart.py        (necesita Pillow y rsvg-convert)
# La paleta: 0-15 los colores de la C64, 67-246 un cubo de color 6x6x5 (R,G,B), 247-254 colores fijos
# (los del logo y los de la computadora del fondo). 255 = transparente. Tiene que cuadrar con gui_fx.h.
# Tux: Larry Ewing (lewing@isc.tamu.edu) con The GIMP; version SVG de Simon Budig y Garrett LeSage.
import io, os, subprocess, sys
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', '..', 'sys', 'deskart.h')

C64 = [(0,0,0),(255,255,255),(136,57,50),(103,182,189),(139,63,150),(85,160,73),(64,49,141),(191,206,114),
       (139,84,41),(87,66,0),(184,105,98),(80,80,80),(120,120,120),(148,224,137),(120,105,196),(159,159,159)]
SPECIAL = [(53,40,121),(166,149,250),(108,94,181),(214,204,170),(180,170,138),(140,130,104),(90,80,70),(30,30,40)]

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

# ---- el logo (docs/logo-bos.svg) a 64 x 64: para el cubo B 3D y la pantalla de la COMPUTADORA ----
def cubo(r, g, b): return 67 + r*30 + g*5 + b
CLARO, MEDIO, FUERTE, CANTO = cubo(4,4,4), 248, cubo(3,2,4), cubo(2,1,3)    # la B, de arriba abajo, y su canto
logo = Image.open(io.BytesIO(subprocess.check_output(['rsvg-convert', '-w', '512', os.path.join(HERE, '..', '..', 'docs', 'logo-bos.svg')]))).convert('RGBA')
fondo = Image.new('RGBA', logo.size, SPECIAL[2] + (255,))                   # sin esquinas transparentes: es la cara de un cubo
fondo.alpha_composite(logo)
# solo estos colores: con todo el cubo de color, los grises y el degradado salian manchados
logo_px = conv(fondo, 64, 64, allowed={0, 1, 10, 11, 12, 15, 247, 249, CLARO, MEDIO, FUERTE, CANTO})
logo_px = [247 if v == 0 and 7 < i // 64 < 56 and 6 < i % 64 < 58 else v for i, v in enumerate(logo_px)]   # la sombra de la B

# ---- el mismo logo a 18 x 18 para el boton INICIO, a mano: reducido no se distinguia ----
INICIO = """
aaaaaaaaaaaaaaaaag
attttttttttttaaxxg
attttttttttttaaxxg
addddddddddddddddg
adwwddccccccccdddg
adwwdoccccccccccdg
adwwdoccc.dddcccdg
addddommm.ddommmdg
addddommmmmmmmmddg
adddommmmmmmmmdddg
adddommm..ddommmdg
adddommm..ddommmdg
adddofff.dddofffdg
addofffffffffffddg
addoffffffffffdddg
addddddddddddddddg
addddddddddddddddg
gggggggggggggggggg
""".split()
TINTA = {'a': 15, 'g': 11, 't': cubo(2,1,3), 'x': 10, 'd': 247, '.': 247, 'w': 1, 'o': CANTO, 'c': CLARO, 'm': MEDIO, 'f': FUERTE}
assert len(INICIO) == 18 and all(len(f) == 18 for f in INICIO)
inicio_px = [TINTA[c] for f in INICIO for c in f]

tux_png = os.path.join(HERE, 'tux.tmp.png')
subprocess.check_call(['rsvg-convert', '-w', '216', os.path.join(HERE, 'Tux.svg'), '-o', tux_png])
tux = Image.open(tux_png)
os.remove(tux_png)

with open(OUT, 'w') as f:
    f.write('/* GENERADO por tools/deskart/deskart.py: no editar a mano.\n'
            ' * Logo de BASIC-OS (docs/logo-bos.svg) y Tux (Larry Ewing con The GIMP; SVG de Simon Budig y Garrett LeSage)\n'
            ' * en la paleta del escritorio (ver gui_fx.h). 255 = transparente. */\n\n')
    emit(f, 'art_bstart', 18, 18, inicio_px)
    emit(f, 'art_logo', 64, 64, logo_px)
    emit(f, 'art_tux', 36, 42, conv(tux, 36, 42))
    emit(f, 'art_tux_big', 54, 64, conv(tux, 54, 64))
print('escrito', OUT)
