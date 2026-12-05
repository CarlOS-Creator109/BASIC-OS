#!/usr/bin/env python3
"""addinitrd.py INITRD.GZ ruta_dentro=archivo[:modo] ... - agrega (o reemplaza) archivos al initramfs sin rehacerlo:
pega al final otro cpio "newc" comprimido; Linux desempaca todos en orden y el ultimo gana."""
import gzip, os, sys, time
def ent(name, data, mode, ino):
    nb = name.encode() + b"\0"
    h = "070701" + "".join("%08X" % v for v in (ino, mode, 0, 0, 1, int(time.time()), len(data), 0, 0, 0, 0, len(nb), 0))
    b = h.encode() + nb
    b += b"\0" * (-len(b) % 4)
    b += data + b"\0" * (-len(data) % 4)
    return b
out, ino = b"", 900000
for a in sys.argv[2:]:
    name, src = a.split("=", 1)
    mode = 0o100644
    if ":" in src:
        src, m = src.rsplit(":", 1); mode = 0o100000 | int(m, 8)
    out += ent(name, open(src, "rb").read(), mode, ino); ino += 1
out += ent("TRAILER!!!", b"", 0, 0)
out += b"\0" * (-len(out) % 512)
with open(sys.argv[1], "ab") as f:
    f.write(gzip.compress(out, 9))
print("initrd: +%d archivos" % (len(sys.argv) - 2))
