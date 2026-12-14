"""asm6502.py - ensamblador de 6502 minimo para las herramientas del C64 de BASIC-OS (sin dependencias).

    from asm6502 import Asm
    a = Asm(0x0810)
    a.label('loop'); a.op('lda', '$d012'); a.op('sta', '$d020'); a.op('jmp', 'loop')
    a.byte(1, 2, 3); a.word('loop'); a.text('HOLA', 0)
    codigo = a.build()            # dos pasadas: las etiquetas pueden usarse antes de definirse

Modos (por la forma del operando): implicito/acumulador, #imm, zp, zp,x, zp,y, abs, abs,x, abs,y, (zp,x), (zp),y,
(abs) para JMP, y relativo en los saltos. 'etiqueta+3', '<etiqueta' (byte bajo) y '>etiqueta' (alto) valen.
Una etiqueta sin valor en la primera pasada se toma como absoluta (3 bytes); las constantes de pagina cero se dan
como numero o con a.equ() antes de usarlas.
"""

OPS = {
    'adc': {'imm': 0x69, 'zp': 0x65, 'zpx': 0x75, 'abs': 0x6D, 'absx': 0x7D, 'absy': 0x79, 'indx': 0x61, 'indy': 0x71},
    'and': {'imm': 0x29, 'zp': 0x25, 'zpx': 0x35, 'abs': 0x2D, 'absx': 0x3D, 'absy': 0x39, 'indx': 0x21, 'indy': 0x31},
    'asl': {'acc': 0x0A, 'zp': 0x06, 'zpx': 0x16, 'abs': 0x0E, 'absx': 0x1E},
    'bit': {'zp': 0x24, 'abs': 0x2C},
    'cmp': {'imm': 0xC9, 'zp': 0xC5, 'zpx': 0xD5, 'abs': 0xCD, 'absx': 0xDD, 'absy': 0xD9, 'indx': 0xC1, 'indy': 0xD1},
    'cpx': {'imm': 0xE0, 'zp': 0xE4, 'abs': 0xEC},
    'cpy': {'imm': 0xC0, 'zp': 0xC4, 'abs': 0xCC},
    'dec': {'zp': 0xC6, 'zpx': 0xD6, 'abs': 0xCE, 'absx': 0xDE},
    'eor': {'imm': 0x49, 'zp': 0x45, 'zpx': 0x55, 'abs': 0x4D, 'absx': 0x5D, 'absy': 0x59, 'indx': 0x41, 'indy': 0x51},
    'inc': {'zp': 0xE6, 'zpx': 0xF6, 'abs': 0xEE, 'absx': 0xFE},
    'jmp': {'abs': 0x4C, 'ind': 0x6C},
    'jsr': {'abs': 0x20},
    'lda': {'imm': 0xA9, 'zp': 0xA5, 'zpx': 0xB5, 'abs': 0xAD, 'absx': 0xBD, 'absy': 0xB9, 'indx': 0xA1, 'indy': 0xB1},
    'ldx': {'imm': 0xA2, 'zp': 0xA6, 'zpy': 0xB6, 'abs': 0xAE, 'absy': 0xBE},
    'ldy': {'imm': 0xA0, 'zp': 0xA4, 'zpx': 0xB4, 'abs': 0xAC, 'absx': 0xBC},
    'lsr': {'acc': 0x4A, 'zp': 0x46, 'zpx': 0x56, 'abs': 0x4E, 'absx': 0x5E},
    'ora': {'imm': 0x09, 'zp': 0x05, 'zpx': 0x15, 'abs': 0x0D, 'absx': 0x1D, 'absy': 0x19, 'indx': 0x01, 'indy': 0x11},
    'rol': {'acc': 0x2A, 'zp': 0x26, 'zpx': 0x36, 'abs': 0x2E, 'absx': 0x3E},
    'ror': {'acc': 0x6A, 'zp': 0x66, 'zpx': 0x76, 'abs': 0x6E, 'absx': 0x7E},
    'sbc': {'imm': 0xE9, 'zp': 0xE5, 'zpx': 0xF5, 'abs': 0xED, 'absx': 0xFD, 'absy': 0xF9, 'indx': 0xE1, 'indy': 0xF1},
    'sta': {'zp': 0x85, 'zpx': 0x95, 'abs': 0x8D, 'absx': 0x9D, 'absy': 0x99, 'indx': 0x81, 'indy': 0x91},
    'stx': {'zp': 0x86, 'zpy': 0x96, 'abs': 0x8E},
    'sty': {'zp': 0x84, 'zpx': 0x94, 'abs': 0x8C},
}
IMP = {'brk': 0x00, 'clc': 0x18, 'cld': 0xD8, 'cli': 0x58, 'clv': 0xB8, 'dex': 0xCA, 'dey': 0x88, 'inx': 0xE8,
       'iny': 0xC8, 'nop': 0xEA, 'pha': 0x48, 'php': 0x08, 'pla': 0x68, 'plp': 0x28, 'rti': 0x40, 'rts': 0x60,
       'sec': 0x38, 'sed': 0xF8, 'sei': 0x78, 'tax': 0xAA, 'tay': 0xA8, 'tsx': 0xBA, 'txa': 0x8A, 'txs': 0x9A,
       'tya': 0x98}
REL = {'bcc': 0x90, 'bcs': 0xB0, 'beq': 0xF0, 'bmi': 0x30, 'bne': 0xD0, 'bpl': 0x10, 'bvc': 0x50, 'bvs': 0x70}


class Asm:
    def __init__(self, org):
        self.org = org
        self.items = []
        self.labels = {}
        self.consts = {}

    def equ(self, name, value):
        self.consts[name] = value

    def label(self, name):
        self.items.append(('label', name))

    def op(self, mn, arg=None):
        self.items.append(('op', mn.lower(), arg))

    def byte(self, *vals):
        self.items.append(('byte', vals))

    def word(self, *vals):
        self.items.append(('word', vals))

    def text(self, s, *extra):
        self.items.append(('byte', tuple(s.encode('latin-1')) + extra))

    def _val(self, e, final):
        e = e.strip()
        if e.startswith('<') or e.startswith('>'):
            v = self._val(e[1:], final)
            if v is None:
                return None
            return v & 0xFF if e[0] == '<' else (v >> 8) & 0xFF
        for sep in ('+', '-'):
            i = e.rfind(sep)
            if i > 0:
                a, b = self._val(e[:i], final), self._val(e[i + 1:], final)
                if a is None or b is None:
                    return None
                return a + b if sep == '+' else a - b
        if e.startswith('$'):
            return int(e[1:], 16)
        if e.startswith('%'):
            return int(e[1:], 2)
        if e[0].isdigit():
            return int(e, 0)
        if e in self.consts:
            return self.consts[e]
        if e in self.labels:
            return self.labels[e]
        if final:
            raise ValueError('etiqueta sin definir: ' + e)
        return None

    def _mode(self, mn, arg, final):
        """(modo, valor) segun la forma del operando"""
        if arg is None:
            return ('acc' if mn in ('asl', 'lsr', 'rol', 'ror') else 'imp'), 0
        a = arg.replace(' ', '')
        low = a.lower()
        if a.startswith('#'):
            v = self._val(a[1:], final)
            return 'imm', (v or 0) & 0xFF
        if low.startswith('(') and low.endswith(',x)'):
            return 'indx', self._val(a[1:-3], final) or 0
        if low.startswith('(') and low.endswith('),y'):
            return 'indy', self._val(a[1:-3], final) or 0
        if a.startswith('(') and a.endswith(')'):
            return 'ind', self._val(a[1:-1], final) or 0
        idx = ''
        if low.endswith(',x') or low.endswith(',y'):
            idx, a = low[-1], a[:-2]
        v = self._val(a, final)
        zp = v is not None and v < 0x100 and mn in OPS and ('zp' + idx) in OPS[mn]
        return ('zp' if zp else 'abs') + idx, (v or 0)

    def _pass(self, final):
        out, pc = [], self.org
        for it in self.items:
            if it[0] == 'label':
                self.labels[it[1]] = pc
                continue
            if it[0] == 'byte':
                b = [(self._val(str(v), final) if isinstance(v, str) else v) or 0 for v in it[1]]
                out += [x & 0xFF for x in b]
                pc += len(b)
                continue
            if it[0] == 'word':
                for v in it[1]:
                    x = (self._val(v, final) if isinstance(v, str) else v) or 0
                    out += [x & 0xFF, (x >> 8) & 0xFF]
                    pc += 2
                continue
            _, mn, arg = it
            if mn in IMP:
                b = [IMP[mn]]
            elif mn in REL:
                t = self._val(arg, final)
                d = 0 if t is None else t - (pc + 2)
                if final and not -128 <= d <= 127:
                    raise ValueError('salto demasiado lejos: %s %s' % (mn, arg))
                b = [REL[mn], d & 0xFF]
            else:
                mode, v = self._mode(mn, arg, final)
                if mode not in OPS[mn]:
                    raise ValueError('modo %s no vale para %s (%s)' % (mode, mn, arg))
                b = [OPS[mn][mode]]
                if mode in ('imm', 'zp', 'zpx', 'zpy', 'indx', 'indy'):
                    b.append(v & 0xFF)
                elif mode not in ('acc', 'imp'):
                    b += [v & 0xFF, (v >> 8) & 0xFF]
            out += b
            pc += len(b)
        return out

    def build(self):
        self._pass(False)
        self._pass(False)           # las etiquetas ya tienen su sitio
        return bytes(self._pass(True))
