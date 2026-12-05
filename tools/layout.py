#!/usr/bin/env python3
"""layout.py - revisa el mapa de memoria de los modulos de /SYS. GPL-2.0-or-later.

Cada modulo (GUI.SYS y los .APP) se enlaza a una direccion fija y el kernel lo carga ahi tal cual,
poniendo a cero su bss (ver module.c). Las apps de ventana pueden estar abiertas a la vez, asi que
si el bss de una llega hasta donde se carga otra, la segunda le borra las variables a la primera y
el sistema se corrompe sin dar ningun error.

Esto lo revisa antes de armar la imagen: si dos modulos se pisan, o uno invade una zona reservada,
la compilacion falla en vez de dar una imagen que se rompe sola al usarla.

Uso:  python3 tools/layout.py sys/GUI.SYS sys/PONG.APP ...
      python3 tools/layout.py --tabla sys/*.APP      (solo muestra el mapa, nunca falla)
"""
import struct
import sys
import os

MAGIC = 0x4D424350                      # 'PCBM'
MOD_MAX = 0x70000                       # module.h: tamano maximo de un modulo con su bss
MOD_MIN_BASE = 0x300000                 # module.c no carga nada por debajo de aqui

# zonas que NO son de los modulos de /SYS: si el bss de uno entra aqui, se pisan
RESERVADO = [
    (0x000000, 0x300000, "kernel, pila y buffers del kernel"),
    (0x700000, 0xF00000, "NET.BIN (iPXE), ver sys/net.c"),
    (0x1000000, 0x4000000, "capas del framebuffer y superficies de ventanas (fb.c, hasta FB_POOL_TOP)"),
]


def leer(path):
    with open(path, "rb") as f:
        d = f.read(16)
    if len(d) < 16:
        return None, "el archivo mide menos que la cabecera"
    magic, end, entry, base = struct.unpack("<IIII", d)
    if magic != MAGIC:
        return None, "no empieza con la firma PCBM"
    return (base, end, entry, os.path.getsize(path)), None


def main(argv):
    solo_tabla = "--tabla" in argv
    files = [a for a in argv[1:] if not a.startswith("--")]
    if not files:
        print("layout.py: no me pasaron ningun modulo", file=sys.stderr)
        return 2

    mods, errores, omitidos = [], [], []
    for p in files:
        datos, err = leer(p)
        if err:
            omitidos.append(os.path.basename(p))      # pong.bas, iconos...: no son modulos
            continue
        base, end, entry, fsize = datos
        mods.append((base, end, entry, fsize, os.path.basename(p)))
    mods.sort()

    print("  MODULO        BASE       FIN BSS     SPAN     HUECO")
    for i, (base, end, entry, fsize, name) in enumerate(mods):
        hueco = "-" if i + 1 >= len(mods) else hex(mods[i + 1][0] - end)
        print("  %-12s  %-10s %-10s %-8s %s"
              % (name, hex(base), hex(end), hex(end - base), hueco))

    for base, end, entry, fsize, name in mods:
        if base % 0x1000:
            errores.append("%s: su base %s no esta alineada a 4 KB (module.c la rechaza)"
                           % (name, hex(base)))
        if base < MOD_MIN_BASE:
            errores.append("%s: su base %s esta por debajo de %s (module.c la rechaza)"
                           % (name, hex(base), hex(MOD_MIN_BASE)))
        if end - base > MOD_MAX:
            errores.append("%s: ocupa %s con su bss, mas que MOD_MAX (%s): el kernel lo rechaza"
                           % (name, hex(end - base), hex(MOD_MAX)))
        if end < base + fsize:
            errores.append("%s: el fin del bss (%s) queda antes del fin del archivo"
                           % (name, hex(end)))
        for ini, fin, que in RESERVADO:
            if base < fin and end > ini:
                errores.append("%s: %s-%s se mete en una zona reservada (%s-%s: %s)"
                               % (name, hex(base), hex(end), hex(ini), hex(fin), que))

    for i in range(len(mods) - 1):
        b1, e1, _, _, n1 = mods[i]
        b2, e2, _, _, n2 = mods[i + 1]
        if e1 > b2:
            errores.append("%s (%s-%s) SE PISA con %s (%s-%s): le borra %d bytes al cargarse"
                           % (n1, hex(b1), hex(e1), n2, hex(b2), hex(e2), e1 - b2))

    if omitidos:
        print("  (omitidos, no son modulos: %s)" % " ".join(omitidos))

    if errores and not solo_tabla:
        print("\nEl mapa de memoria de /SYS esta mal:", file=sys.stderr)
        for e in errores:
            print("  - " + e, file=sys.stderr)
        print("\nArreglalo en las lineas 'call APP' del Makefile (cada modulo necesita una ranura\n"
              "mas grande que su SPAN) y vuelve a compilar.", file=sys.stderr)
        return 1
    if errores:
        print("\n(%d problemas; no fallo porque me pasaron --tabla)" % len(errores))
    else:
        libre = RESERVADO[1][0] - mods[-1][1] if mods else 0
        print("\nMapa correcto: %d modulos, ninguno se pisa. Quedan %d KB libres antes de %s."
              % (len(mods), libre // 1024, hex(RESERVADO[1][0])))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
