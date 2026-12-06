#!/usr/bin/env python3
# genfont.py - genera font_bos.h, la fuente del logo (negrita inclinada 8x16).
# Uso: python3 tools/genfont.py    (desde pc-basic/; necesita python-pillow y DejaVu)
from PIL import Image, ImageDraw, ImageFont
F = "/usr/share/fonts/truetype/dejavu/DejaVuSansCondensed-BoldOblique.ttf"

# CP437 -> Unicode (los 256). 0x00-0x1F son simbolos graficos en CP437; para la fuente
# alternativa solo nos interesan los imprimibles y los acentos: el resto cae al glifo de la BIOS.
cp437 = {}
for c in range(0x20, 0x7F):
    cp437[c] = chr(c)
alto = ("ÇüéâäàåçêëèïîìÄÅÉæÆôöòûùÿÖÜ¢£¥₧ƒ"
        "áíóúñÑªº¿⌐¬½¼¡«»")
for i, ch in enumerate(alto):
    cp437[0x80 + i] = ch

def rasterizar(ch, px):
    im = Image.new("L", (16, 24), 0)
    d = ImageDraw.Draw(im)
    f = ImageFont.truetype(F, px)
    d.text((1, 0), ch, font=f, fill=255)
    bb = im.getbbox()
    if not bb:
        return None
    # recortar y encajar en 8x16, pegado abajo con una linea base comun
    return im, bb

def glifo(ch):
    """Devuelve 16 bytes (8 bits de ancho) o None."""
    mejor = None
    for px in (16, 15, 14):
        im = Image.new("L", (24, 28), 0)
        d = ImageDraw.Draw(im)
        f = ImageFont.truetype(F, px)
        d.text((2, 2), ch, font=f, fill=255)
        bb = im.getbbox()
        if not bb: continue
        w, h = bb[2]-bb[0], bb[3]-bb[1]
        if w <= 8 and h <= 16:
            mejor = (im, bb, f, px); break
        mejor = (im, bb, f, px)
    if not mejor: return None
    im, bb, f, px = mejor
    # linea base: usar el ascender para que todas las letras se alineen
    asc, desc = f.getmetrics()
    cult = Image.new("L", (8, 16), 0)
    rec = im.crop(bb)
    if rec.width > 8 or rec.height > 16:
        rec = rec.resize((min(8, rec.width), min(16, rec.height)))
    # posicion vertical segun donde cae respecto a la linea base real
    base = 2 + asc                      # y de la linea base dentro de im
    top = bb[1] - (base - 13)           # 13 = linea base dentro de la celda 8x16
    if top < 0: top = 0
    if top + rec.height > 16: top = 16 - rec.height
    x = 0 if rec.width >= 8 else (8 - rec.width)//2
    cult.paste(rec, (x, top))
    out = []
    for y in range(16):
        b = 0
        for xx in range(8):
            if cult.getpixel((xx, y)) > 110:
                b |= 0x80 >> xx
        out.append(b)
    return out if any(out) else None

filas = []
hechos = 0
for c in range(256):
    g = None
    if c in cp437:
        g = glifo(cp437[c])
    if g is None:
        filas.append(None)
    else:
        filas.append(g); hechos += 1

with open("font_bos.h", "w") as f:
    f.write("""/* font_bos.h - la fuente del logo: negrita inclinada, 8x16, generada de DejaVu Sans Condensed
 * Bold Oblique con tools/genfont.py. Es un banco paralelo al CP437 de la BIOS: el indice es el
 * mismo caracter, y el bit 8 del glifo (0x100) es el que elige este banco en vez del de la BIOS.
 * Una fila de ceros = ese caracter no esta en esta fuente y se dibuja con el glifo normal.
 *
 * Se enciende y se apaga con Alt+B mientras escribes, o desde el codigo con vga_fuente().
 */
#ifndef FONT_BOS_H
#define FONT_BOS_H

""")
    f.write("static const u8 font_bos[256][16] = {\n")
    for c, g in enumerate(filas):
        if g is None:
            f.write("    [0x%02X] = {0},\n" % c if False else "")
        else:
            f.write("    [0x%02X] = {%s},\n" % (c, ",".join("0x%02X" % b for b in g)))
    f.write("};\n\n#endif\n")
print("glifos generados:", hechos)
