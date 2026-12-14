# mkbarras.py - arma prg/BARRAS.PRG: barras de colores que bajan (raster) hasta que pulses una tecla.
# Ensamblador de dos pasadas minimo, para no depender de ningun ensamblador de 6502.
import sys
def asm(org, prog):
    labels, out = {}, []
    for pasada in (0, 1):
        pc, out = org, []
        for it in prog:
            if isinstance(it, str) and it.endswith(':'):
                labels[it[:-1]] = pc; continue
            op, *args = it
            b = [op]
            for a in args:
                if isinstance(a, tuple):            # ('rel', etiqueta) / ('abs', etiqueta)
                    kind, name = a
                    v = labels.get(name, 0)
                    if kind == 'rel': b.append((v - (pc + 2)) & 0xFF if pasada else 0)
                    else: b += [v & 0xFF, v >> 8]
                elif a > 0xFF: b += [a & 0xFF, a >> 8]
                else: b.append(a)
            out += b; pc += len(b)
    return bytes(out), labels
texto = b"\x93\x05 BASIC-OS C64: BARRAS DE RASTER\r\r PULSA UNA TECLA PARA SALIR\r\x00"
code = [
    (0x78,),                            # SEI
    (0xA2, 0x00),                       # LDX #0
    'msg:', (0xBD, ('abs', 'texto')),   # LDA texto,X
    (0xF0, ('rel', 'go')),              # BEQ go
    (0x20, 0xFFD2),                     # JSR CHROUT
    (0xE8,),                            # INX
    (0xD0, ('rel', 'msg')),             # BNE msg
    'go:', (0xA9, 0x00), (0x8D, 0xDC00),   # todas las columnas del teclado
    'loop:', (0xAD, 0xD012),            # LDA raster
    (0xD0, ('rel', 'nocnt')),           # en la linea 0: avanzar el contador
    (0xE6, 0xFB),                       # INC $FB
    'nocnt:', (0x18,), (0x65, 0xFB),    # CLC / ADC $FB
    (0x4A,), (0x4A,), (0x4A,),          # LSR x3: una barra cada 8 lineas
    (0x8D, 0xD020), (0x8D, 0xD021),     # borde y fondo
    (0xAD, 0xDC01), (0xC9, 0xFF),       # alguna tecla?
    (0xF0, ('rel', 'loop')),
    (0xA9, 0x0E), (0x8D, 0xD020), (0xA9, 0x06), (0x8D, 0xD021),
    (0x58,), (0x60,),                   # CLI / RTS
    'texto:',
]
basic = bytes([0x0B, 0x08, 0x0A, 0x00, 0x9E]) + b"2061" + bytes([0, 0, 0])
cod, lab = asm(0x080D, code)
prg = bytes([0x01, 0x08]) + basic + cod + texto
open(sys.argv[1], 'wb').write(prg)
print(len(prg), "bytes")
