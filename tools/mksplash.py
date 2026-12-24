#!/usr/bin/env python3
"""mksplash.py - arma splash_logo.h: las piezas del logo de la pantalla de arranque (vga.c). GPL-2.0-or-later.

    python3 tools/mksplash.py            (necesita Pillow)

La ventana del logo (docs/logo-bos.svg) la dibuja vga.c con rectangulos; aqui van solo las dos piezas con curvas, en
una cuadricula de 400 x 400 y comprimidas por rachas (clase << 6 | largo, de izquierda a derecha y sin partir renglones):
la B (clases 0 nada, 1 B) y el gorro de Navidad (0 nada, 1 rojo, 2 rojo oscuro, 3 blanco)."""
import math, os
from PIL import Image, ImageDraw

S = 4                                                   # se dibuja 4 veces mas grande y se reduce
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'splash_logo.h')

def curva(p0, p1, p2, p3, n=24):
    return [tuple((1-t)**3*a + 3*(1-t)**2*t*b + 3*(1-t)*t*t*c + t**3*d for a, b, c, d in zip(p0, p1, p2, p3))
            for t in (i / n for i in range(1, n + 1))]

def contorno(cmds):
    pts = []
    for c in cmds:
        pts += [c] if len(c) == 2 else curva(pts[-1], *c)
    return pts

# la B del logo, en sus coordenadas (200 x 300); despues se inclina 10 grados y se lleva a su sitio
B = [contorno([(0,0),(115,0),((175,0),(200,35),(200,75)),((200,110),(182,135),(152,145)),((190,155),(212,182),(212,220)),
               ((212,270),(178,300),(115,300)),(0,300)]),
     contorno([(62,55),(62,112),(105,112),((128,112),(138,100),(138,83)),((138,65),(128,55),(105,55))]),
     contorno([(62,168),(62,245),(108,245),((135,245),(148,230),(148,206)),((148,182),(135,168),(108,168))])]
K = 400 / 512
def lugar(p):
    x, y = p
    return ((x - math.tan(math.radians(10)) * y + 188) * K, (y + 124) * K)

def pieza(dibuja):
    im = Image.new('L', (400 * S, 400 * S), 0)
    dibuja(ImageDraw.Draw(im))
    # reducir: en cada cuadro de S x S gana la clase que mas aparece
    src, w = im.tobytes(), 400 * S
    out = []
    for y in range(400):
        f = []
        for x in range(400):
            n = [0] * 4
            for j in range(S):
                for v in src[(y*S+j)*w + x*S:(y*S+j)*w + x*S + S]: n[v] += 1
            f.append(max(range(4), key=lambda c: n[c]))
        out.append(f)
    ys = [y for y in range(400) if any(out[y])]
    xs = [x for x in range(400) if any(f[x] for f in out)]
    x0, x1, y0, y1 = min(xs), max(xs) + 1, min(ys), max(ys) + 1
    rle = []
    for f in out[y0:y1]:
        x = x0
        while x < x1:
            n = 1
            while x + n < x1 and f[x + n] == f[x] and n < 63: n += 1
            rle.append(f[x] << 6 | n)
            x += n
    return x0, y0, x1 - x0, y1 - y0, rle

def dib_b(d):
    for i, c in enumerate(B):
        d.polygon([(x * S, y * S) for x, y in map(lugar, c)], fill=0 if i else 1)

def dib_gorro(d):
    def e(p): return [(x * S, y * S) for x, y in p]
    def bola(x, y, r, c): d.ellipse([(x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S], fill=c)
    d.polygon(e(contorno([(132,92),((136,58),(160,24),(196,20)),((226,18),(252,34),(268,66)),((252,58),(238,58),(228,62)),
                          (236,84)])), fill=1)                              # la tela, con la punta caida a la derecha
    d.polygon(e(contorno([(228,62),((218,48),(204,42),(190,44)),((206,50),(214,66),(218,87)),(236,84)])), fill=2)   # el doblez
    for i in range(41):                                                     # la orilla de peluche
        t = i / 40
        bola(128 + 114 * t, 97 - 10 * t, 9.5 + 1.2 * math.sin(i * 1.55), 3)
    bola(270, 72, 12, 3)                                                    # la bolita

def tabla(nom, rle):
    s = 'static const unsigned char %s[%d] = {\n' % (nom, len(rle))
    for i in range(0, len(rle), 28): s += ' ' + ','.join(map(str, rle[i:i+28])) + ',\n'
    return s + '};\n'

b, g = pieza(dib_b), pieza(dib_gorro)
sinq = [round(127 * math.sin(i * math.pi / 128)) for i in range(65)]
with open(OUT, 'w') as f:
    f.write('/* GENERADO por tools/mksplash.py (piezas del logo de la pantalla de arranque). No editar a mano. */\n')
    f.write('#define SPL_W 400\n#define SPL_H 400\n')
    for n, p in (('B', b), ('G', g)):
        f.write('#define SPL_%sX %d\n#define SPL_%sY %d\n#define SPL_%sW %d\n#define SPL_%sN %d\n' % (n, p[0], n, p[1], n, p[2], n, len(p[4])))
    f.write('static const signed char spl_sinq[65] = {' + ','.join(map(str, sinq)) + '};\n')
    f.write(tabla('spl_b', b[4]) + tabla('spl_g', g[4]))
print('splash_logo.h: B %d bytes, gorro %d bytes' % (len(b[4]), len(g[4])))
