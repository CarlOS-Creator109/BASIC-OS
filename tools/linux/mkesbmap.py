#!/usr/bin/env python3
"""mkesbmap.py - es.bmap (teclado de Espana) para BashTerminal, a partir de la.bmap con las teclas que cambian.
Formato de busybox loadkmap: "bkeymap" + 256 banderas + 128 u16 por cada tabla presente (0 normal, 1 shift, 2 altgr).
Valores: caracter latin1 tal cual; 0x400+n = tecla muerta (0 grave, 1 aguda, 2 circunflejo, 4 dieresis); 0 = nada."""
import struct, sys
src, dst = sys.argv[1], sys.argv[2]
d = open(src, "rb").read()
assert d[:7] == b"bkeymap"
flags = d[7:263]
maps, off = {}, 263
for i, f in enumerate(flags):
    if f:
        maps[i] = list(struct.unpack("<128H", d[off:off + 256])); off += 256
o = ord
ES = {   # scancode: (normal, shift, altgr)
    0x02: (o('1'), o('!'), o('|')), 0x03: (o('2'), o('"'), o('@')), 0x04: (o('3'), 0xB7, o('#')),
    0x05: (o('4'), o('$'), o('~')), 0x06: (o('5'), o('%'), 0), 0x07: (o('6'), o('&'), 0xAC),
    0x08: (o('7'), o('/'), 0), 0x09: (o('8'), o('('), 0), 0x0A: (o('9'), o(')'), 0), 0x0B: (o('0'), o('='), 0),
    0x0C: (o("'"), o('?'), 0), 0x0D: (0xA1, 0xBF, 0),
    0x10: (o('q'), o('Q'), 0),
    0x1A: (0x400, 0x402, o('[')), 0x1B: (o('+'), o('*'), o(']')),
    0x27: (0xF1, 0xD1, 0), 0x28: (0x401, 0x404, o('{')), 0x29: (0xBA, 0xAA, o('\\')),
    0x2B: (0xE7, 0xC7, o('}')), 0x33: (o(','), o(';'), 0), 0x34: (o('.'), o(':'), 0), 0x35: (o('-'), o('_'), 0),
    0x56: (o('<'), o('>'), 0),
}
for sc, vals in ES.items():
    for m, v in zip((0, 1, 2), vals):
        maps[m][sc] = v
out = b"bkeymap" + bytes(flags)
for i, f in enumerate(flags):
    if f:
        out += struct.pack("<128H", *maps[i])
open(dst, "wb").write(out)
print("es.bmap:", len(out), "bytes")
