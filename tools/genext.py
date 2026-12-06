#!/usr/bin/env python3
# genext.py - genera font_ext.h: cirilico, kanas y las texturas propias.
# Uso: python3 tools/genext.py   (desde pc-basic/)
#
# Bancos (el indice de glifo en la celda es de 16 bits):
#   0x000-0x0FF  CP437 de la BIOS       (no se toca)
#   0x100-0x1FF  fuente del logo        (font_bos.h)
#   0x200-0x27F  cirilico
#   0x300-0x3AB  hiragana, DOBLE ANCHO: cada kana son dos glifos seguidos (izquierda y derecha)
#   0x3B0-0x463  katakana, igual
#   0x500-0x53F  texturas propias: ladrillo, piedra, metal, cables y rayos
#
# Los kanas ocupan dos celdas porque a 8 pixeles de ancho se amontonan y no se distinguen los
# trazos. A 16 quedan con aire, que es como se ven en cualquier terminal de verdad.
from PIL import Image, ImageDraw, ImageFont

DEJA = "/usr/share/fonts/truetype/dejavu/DejaVuSansCondensed-Bold.ttf"
CJK  = "/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc"

def rasterizar(ch, ruta, px_lista, umbral=110):
    for px in px_lista:
        im = Image.new("L", (28, 32), 0)
        d = ImageDraw.Draw(im)
        try:    f = ImageFont.truetype(ruta, px)
        except Exception: return None
        d.text((2, 2), ch, font=f, fill=255)
        bb = im.getbbox()
        if not bb: continue
        rec = im.crop(bb)
        if rec.width > 8 or rec.height > 16:
            if px == px_lista[-1]:
                rec = rec.resize((min(8, rec.width or 1), min(16, rec.height or 1)))
            else:
                continue
        cel = Image.new("L", (8, 16), 0)
        cel.paste(rec, ((8 - rec.width)//2, max(0, min(16 - rec.height, 13 - rec.height + 2))))
        out = [sum((0x80 >> x) for x in range(8) if cel.getpixel((x, y)) > umbral) for y in range(16)]
        if any(out): return out
    return None

bancos = {}

# ---- cirilico: 0x200 mayusculas, 0x240 minusculas ----
for i in range(32):                       # А-Я  (U+0410..U+042F)
    g = rasterizar(chr(0x410 + i), DEJA, (16, 15, 14))
    if g: bancos[0x200 + i] = g
bancos_e = rasterizar("Ё", DEJA, (16, 15, 14))
if bancos_e: bancos[0x220] = bancos_e
for i in range(32):                       # а-я  (U+0430..U+044F)
    g = rasterizar(chr(0x430 + i), DEJA, (16, 15, 14))
    if g: bancos[0x240 + i] = g
g = rasterizar("ё", DEJA, (16, 15, 14))
if g: bancos[0x260] = g

# ---- kanas a doble ancho: 16x16 partido en dos celdas de 8x16 ----
def ancho(ch, umbral=95):
    """Rasteriza a 16x16 y devuelve (mitad izquierda, mitad derecha), 16 bytes cada una."""
    for px in (16, 15, 14):
        im = Image.new("L", (40, 36), 0)
        d = ImageDraw.Draw(im)
        try:    f = ImageFont.truetype(CJK, px)
        except Exception: return None
        d.text((4, 4), ch, font=f, fill=255)
        bb = im.getbbox()
        if not bb: continue
        rec = im.crop(bb)
        if rec.width > 14 or rec.height > 14:
            if px != 14: continue
            rec = rec.resize((min(14, rec.width), min(14, rec.height)))
        cel = Image.new("L", (16, 16), 0)   # un pixel de aire a cada lado
        cel.paste(rec, ((16 - rec.width)//2, (16 - rec.height)//2 + 1))
        izq, der = [], []
        for y in range(16):
            a = sum((0x80 >> x) for x in range(8) if cel.getpixel((x, y)) > umbral)
            b = sum((0x80 >> x) for x in range(8) if cel.getpixel((8 + x, y)) > umbral)
            izq.append(a); der.append(b)
        if any(izq) or any(der): return izq, der
    return None

for i in range(0x56):                     # ぁ..ゖ (U+3041..U+3096)
    r = ancho(chr(0x3041 + i))
    if r: bancos[0x300 + i*2], bancos[0x300 + i*2 + 1] = r
for i in range(0x5A):                     # ァ..ヺ (U+30A1..U+30FA)
    r = ancho(chr(0x30A1 + i))
    if r: bancos[0x3B0 + i*2], bancos[0x3B0 + i*2 + 1] = r

# ---- texturas propias, dibujadas a mano ----
# Cada una son 16 filas de 8 bits. Las parejas "A" y "B" estan pensadas para superponerse
# cuando la terminal tenga capas: A pone los ladrillos y B tapa los huecos que faltan.
def pat(*filas): return [int(f.replace('.','0').replace('#','1'), 2) for f in filas]

tex = {
 0x500: pat("########","#......#","#......#","#......#","########","...##...","...##...","...##...",
            "########","#......#","#......#","#......#","########","##...##.","##...##.","########"),  # ladrillo A
 0x501: pat("........",".######.",".######.",".######.","........","..####..","..####..","..####..",
            "........",".######.",".######.",".######.","........","..##.##.","..##.##.","........"),  # ladrillo B (relleno)
 0x502: pat("########","#.#..#.#","##..##.#","#..##..#","#.#..#.#","##..#.##","#..##..#","#.#..#.#",
            "##..##.#","#..#..##","#.##.#.#","##..#..#","#..##.##","#.#..#.#","##..##.#","########"),  # piedra
 0x503: pat("########","#......#","#.####.#","#.#..#.#","#.#..#.#","#.####.#","#......#","########",
            "########","#......#","#.####.#","#.#..#.#","#.#..#.#","#.####.#","#......#","########"),  # metal con remaches
 0x504: pat("........","........","........","........","........","########","########","........",
            "........","########","########","........","........","........","........","........"),  # cable horizontal
 0x505: pat("..####..","..####..","..####..","..####..","..####..","..####..","..####..","..####..",
            "..####..","..####..","..####..","..####..","..####..","..####..","..####..","..####.."),  # cable vertical
 0x506: pat("........","........","........","........","........","..#####.","..#####.","..##....",
            "..##....","..#####.","..#####.","..####..","..####..","..####..","..####..","..####.."),  # cable esquina
 0x507: pat("......##",".....##.","....##..","...##...","..#####.","...##...","..##....",".##.....",
            "#####...","..##....","...##...","....##..",".....##.","......##","........","........"),  # rayo
 0x508: pat("...##...","..####..","..####..","...##...","........","..#..#..",".#....#.","#......#",
            "#......#",".#....#.","..#..#..","........","...##...","..####..","..####..","...##..."),  # chispa
 0x509: pat("##.##.##",".##.##.#","##.##.##",".##.##.#","##.##.##",".##.##.#","##.##.##",".##.##.#",
            "##.##.##",".##.##.#","##.##.##",".##.##.#","##.##.##",".##.##.#","##.##.##",".##.##.#"),  # rejilla
}
bancos.update(tex)

with open("font_ext.h", "w") as f:
    f.write("""/* font_ext.h - glifos propios mas alla de los 256 de la BIOS. Lo genera tools/genext.py.
 *
 *   0x200-0x27F  cirilico (0x200 mayusculas, 0x240 minusculas)
 *   0x300-0x3AB  hiragana, doble ancho: dos glifos seguidos por kana
 *   0x3B0-0x463  katakana, igual
 *   0x500-0x53F  texturas: ladrillo, piedra, metal, cables, rayos
 *
 * Una entrada en cero = ese glifo no existe y se dibuja el de la BIOS en su lugar.
 */
#ifndef FONT_EXT_H
#define FONT_EXT_H

#define GF_EXT_LO 0x200
#define GF_EXT_HI 0x540

static const u8 font_ext[GF_EXT_HI - GF_EXT_LO][16] = {
""")
    for k in sorted(bancos):
        f.write("    [0x%03X - GF_EXT_LO] = {%s},\n" % (k, ",".join("0x%02X" % b for b in bancos[k])))
    f.write("};\n\n#endif\n")
print("glifos:", len(bancos))
