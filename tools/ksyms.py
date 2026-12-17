#!/usr/bin/env python3
"""ksyms.py - arma KSYMS.TXT: las funciones del kernel y de los modulos de /SYS con su direccion en memoria, para que
PERFIL diga en que funcion estaba la CPU. Una linea por funcion, "DIRECCION NOMBRE" en hexadecimal, ordenadas.
Los modulos son PIE y van a su ranura fija (la tabla mod_slot de module.c): su nombre lleva delante el del modulo.

    python3 tools/ksyms.py kernel.elf sys KSYMS.TXT
"""
import re
import subprocess
import sys


def funciones(elf, base=0, pre=''):
    out = subprocess.run(['nm', '-n', '--defined-only', elf], capture_output=True, text=True).stdout
    r = []
    for ln in out.splitlines():
        p = ln.split()
        if len(p) == 3 and p[1] in 'tTwW' and not p[2].startswith('.'):
            r.append((int(p[0], 16) + base, pre + p[2]))
    return r


def main():
    kernel, sysdir, salida = sys.argv[1:4]
    syms = funciones(kernel)
    slots = re.findall(r'\{\s*"([A-Z0-9_.]+)",\s*(0x[0-9A-Fa-f]+)\s*\}', open('module.c').read())
    for nombre, base in slots:
        try:
            syms += funciones('%s/%s' % (sysdir, nombre), int(base, 16), nombre.split('.')[0] + ':')
        except FileNotFoundError:
            pass
    syms.sort()
    with open(salida, 'w') as f:
        for a, n in syms:
            f.write('%x %s\n' % (a, n[:40]))
    print('%s: %d funciones' % (salida, len(syms)))


main()
