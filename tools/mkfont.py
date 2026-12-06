#!/usr/bin/env python3
# mkfont.py - empaqueta font_bos.h y font_ext.h en FONT.BIN, que el kernel carga de /SYS.
# Uso: python3 tools/mkfont.py   (desde pc-basic/)
#
# Las fuentes son datos, no codigo: dentro del kernel ocupaban ~18 KB de binario y dejaban la
# build de 32 bits sin aire. En un archivo aparte se cargan al arrancar, caben en las dos
# arquitecturas, y se pueden cambiar sin recompilar nada.
#
# Formato (todo little-endian):
#   "BOSF"            4 bytes
#   u16 nbloques
#   por bloque:  u16 lo, u16 n     -> siguen n*16 bytes, los glifos de lo..lo+n-1
import re, struct, sys

def leer(ruta, patron, base=0):
    try:    txt = open(ruta).read()
    except FileNotFoundError: return {}
    out = {}
    for m in re.finditer(patron, txt):
        out[int(m.group(1), 16) + base] = [int(x, 16) for x in m.group(2).split(',')]
    return out

glifos = {}
glifos.update(leer("font_bos.h", r'\[0x([0-9A-F]{2})\] = \{([^}]*)\}', base=0x100))
glifos.update(leer("font_ext.h", r'\[0x([0-9A-F]{3}) - GF_EXT_LO\] = \{([^}]*)\}'))
if not glifos:
    sys.exit("no encontre font_bos.h ni font_ext.h; corre antes genfont.py y genext.py")

# agrupar en bloques de indices seguidos, para no guardar huecos
ids = sorted(glifos)
bloques, ini, ant = [], ids[0], ids[0]
for g in ids[1:]:
    if g != ant + 1:
        bloques.append((ini, ant)); ini = g
    ant = g
bloques.append((ini, ant))

cuerpo = b""
for lo, hi in bloques:
    n = hi - lo + 1
    cuerpo += struct.pack("<HH", lo, n)
    for g in range(lo, hi + 1):
        cuerpo += bytes(glifos.get(g, [0]*16))

with open("FONT.BIN", "wb") as f:
    f.write(b"BOSF" + struct.pack("<H", len(bloques)) + cuerpo)
print("FONT.BIN: %d glifos en %d bloques, %d bytes" % (len(glifos), len(bloques), 6 + len(cuerpo)))
