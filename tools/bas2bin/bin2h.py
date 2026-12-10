#!/usr/bin/env python3
"""bin2h.py - mete los runtimes de bas2bin (rt_pack.bin, rt_native.bin) como arreglos de C en b2b_blobs.h.
uso: bin2h.py salida.h rt_pack.bin [rt_native.bin]   (sin rt_native.bin: PC BASIC de 32 bits, solo empaquetador)
Junto a cada X.bin tiene que estar X.hi.bin: el mismo runtime enlazado a 0x19000000. Lo que cambia entre los dos son
sus direcciones absolutas: van en X_rel[] (desplazamientos) para que bas2bin escriba .BIN reubicables (tabla RLOC)."""
import sys, struct
out = sys.argv[1]
names = [("b2b_rt_pack", sys.argv[2])] + ([("b2b_rt_native", sys.argv[3])] if len(sys.argv) > 3 else [])
BASE, DELTA = 0x9000000, 0x10000000

def rel(a, b, path):
    if len(a) != len(b):
        sys.exit("bin2h: %s y su .hi.bin no miden lo mismo" % path)
    offs, i = [], 0
    while i < len(a):
        if a[i] != b[i]:
            at = i - 3
            va, vb = struct.unpack("<I", a[at:at + 4])[0], struct.unpack("<I", b[at:at + 4])[0]
            if at < 0 or vb - va != DELTA or va < BASE or (offs and at < offs[-1] + 4):
                sys.exit("bin2h: %s: el byte 0x%x cambia pero no es una direccion" % (path, i))
            offs.append(at)
            i = at + 4
            continue
        i += 1
    return offs

with open(out, "w") as f:
    f.write("/* generado por tools/bas2bin/bin2h.py: no editar */\n#ifndef B2B_BLOBS_H\n#define B2B_BLOBS_H\n")
    if len(names) == 1:
        f.write("#define B2B_NO_NATIVE 1\n")
    for name, path in names:
        data = open(path, "rb").read()
        hi = open(path[:-4] + ".hi.bin", "rb").read()
        offs = rel(data, hi, path)
        f.write("static const unsigned char %s[%d] = {\n" % (name, len(data)))
        for i in range(0, len(data), 20):
            f.write("    " + ",".join(str(b) for b in data[i:i + 20]) + ",\n")
        f.write("};\nstatic const unsigned int %s_len = %d;\n" % (name, len(data)))
        f.write("static const unsigned int %s_rel[%d] = { %s };\n" % (name, max(1, len(offs)), ", ".join(str(o) for o in offs) or "0"))
        f.write("static const unsigned int %s_nrel = %d;\n" % (name, len(offs)))
    f.write("#endif\n")
