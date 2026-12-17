#!/usr/bin/env python3
"""rbsong2prg.py - pasa una cancion .rbsong (GemTunes / CTTS / FTTS) a un programa de C64 que la toca con el SID.

    python3 rbsong2prg.py cancion.rbsong SALIDA.PRG [--sid SALIDA.SID] [--voces acordeon,voz,bajo] [--titulo "..."]

Sale un .PRG (LOAD y RUN, o F9 en el C64 de BOS) que muestra la letra mientras suena, y si se pide un .SID (PSID v2)
con la misma musica, para reproductores de SID. El SID tiene 3 voces: se toman las 3 primeras pistas (o las de
--voces, en ese orden). Cada pista a su voz:
    square -> pulso al 50%   triangle/sine/hexagon -> triangulo   saw -> sierra   noise/tambores -> ruido
    voz_<idioma>_<silaba> -> sierra por el filtro pasa-bajos (el SID no habla: canta la melodia) y la silaba se
                             escribe en pantalla cuando suena (karaoke)
El volumen de cada nota (0-255) va al nivel de sostenido del ADSR. Los acordes (a+b) tocan la primera nota.
El reproductor corre a 200 pasos por segundo con el timer A de la CIA2 (sin interrupciones: no depende del KERNAL),
asi que $0.08 de una base de 0.25 s son justo 4 pasos; el timer B cuenta los pasos, y si escribir la letra tarda mas
de uno, el bucle se pone al dia en vez de atrasarse. Cualquier tecla lo para y vuelve al BASIC.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from asm6502 import Asm  # noqa: E402

PAL_CLOCK = 985248
TICK_HZ = 200
TIMER = PAL_CLOCK // TICK_HZ - 1                       # 4925: la CIA cuenta hasta 0 inclusive
DRUMS = ('kick', 'snare', 'hihat', 'tom', 'crash', 'ride', 'clap')


def parse(path):
    """-> (pistas en orden, base): cada pista = lista de (tiempo_ini, dur, hz, vol, flag, estrofa_nueva)"""
    base = 0.25
    tracks, order, cur, nueva = {}, [], None, False
    for raw in open(path, encoding='utf-8'):
        line = raw.strip()
        if line.startswith('#!'):
            k, _, v = line[2:].partition('=')
            if k.strip().lower() in ('base', 'p_base'):
                base = float(v.strip().replace(',', '.'))
            continue
        if line.startswith('#'):
            if cur is not None and line.startswith('# ---'):
                nueva = True
            continue
        for i, ch in enumerate(line):                   # comentario al final: espacio + #
            if ch == '#' and i > 0 and line[i - 1] in ' \t':
                line = line[:i].strip()
                break
        if not line:
            continue
        if line.startswith('def ') or line.startswith('def\t'):
            name = line[4:].strip()
            if name not in tracks:
                tracks[name] = []
                order.append(name)
            cur, nueva = tracks[name], False
            continue
        if line == 'end':
            cur = None
            continue
        if cur is None:
            continue
        if line.startswith('$'):
            cur.append(('rest', base * float(line[1:]), 0, 0, '', False))
            continue
        if line[0] in 'rR' and (len(line) == 1 or line[1] == '-'):
            cur.append(('rest', base * (2 if '#' in line else 1), 0, 0, '', False))
            continue
        if 'hz-' not in line:
            print('aviso: no entiendo', line, file=sys.stderr)
            continue
        fpart, rest = line.split('hz-', 1)
        hz = float(fpart.split('+')[0])
        vpart, _, flags = rest.partition('v')
        vol = min(255.0, max(0.0, float(vpart)))
        mul, sost, wf = None, False, 'square'
        for t in flags.split('-'):
            if not t:
                continue
            if t == '#':
                sost = True
            elif t.startswith('$'):
                mul = float(t[1:])
            else:
                wf = t.lower()
        dur = base * (mul if mul is not None else (2 if sost else 1))
        cur.append(('note', dur, hz, vol, wf, nueva))
        nueva = False
    return [(n, tracks[n]) for n in order], base


def onda(flag):
    if flag.startswith('voz_'):
        return 0x20, True
    if flag in ('triangle', 'sine', 'hexagon'):
        return 0x10, False
    if flag == 'saw':
        return 0x20, False
    if flag in ('noise', 'noiseshort') or flag in DRUMS:
        return 0x80, False
    return 0x40, False


def silaba(flag):
    """voz_en_drun -> 'DRUN'  (el idioma va antes del primer _)"""
    body = flag[4:]
    if '_' in body:
        body = body.split('_', 1)[1]
    s = body.replace('_', ' ').upper()
    return ''.join(c for c in s if 32 <= ord(c) < 96) or None


def eventos(track, total_ticks):
    """-> (eventos, forma de onda, lleva letra). evento = [flo, fhi, ticks, flags, silaba]"""
    out, t, tick0 = [], 0.0, 0
    wave, letra = 0x40, False
    for kind, dur, hz, vol, flag, nueva in track:
        t += dur
        tick1 = int(round(t * TICK_HZ))
        n = tick1 - tick0
        tick0 = tick1
        if n <= 0:
            continue
        if kind == 'rest':
            out.append([0, 0, n, 2, None, False])
            continue
        w, l = onda(flag)
        wave, letra = w, letra or l
        fn = min(0xFFFF, int(round(hz * 16777216 / PAL_CLOCK)))
        sus = max(1, min(15, int(round(vol / 255 * 0.8 * 15 + 0.49))))
        out.append([fn & 0xFF, fn >> 8, n, sus << 4, silaba(flag) if flag.startswith('voz_') else None, nueva])
    used = sum(e[2] for e in out)
    if used < total_ticks:
        out.append([0, 0, total_ticks - used, 2, None, False])
    # notas de mas de 255 pasos: se parten y los pedazos siguen sin volver a atacar (bit 0)
    final = []
    for e in out:
        n = e[2]
        first = True
        while n > 0:
            k = min(255, n)
            f = e[3] if first else (e[3] | 1)
            final.append([e[0], e[1], k, f, e[4] if first else None, e[5] if first else False])
            n -= k
            first = False
    # soltar el gate 2 pasos antes si sigue otra nota (si no, dos notas iguales seguidas sonarian como una)
    for i, e in enumerate(final):
        nxt = final[i + 1] if i + 1 < len(final) else None
        if not (e[3] & 2) and nxt is not None and not (nxt[3] & 3) and e[2] > 3:
            e[3] |= 4
    return final, wave, letra


def build(song, out_prg, out_sid, voces, titulo):
    pistas, base = parse(song)
    if voces:
        por_nombre = dict(pistas)
        try:
            pistas = [(v, por_nombre[v]) for v in voces]
        except KeyError as e:
            sys.exit('no hay pista %s (hay: %s)' % (e, ', '.join(n for n, _ in parse(song)[0])))
    pistas = pistas[:3]
    if not pistas:
        sys.exit('la cancion no tiene pistas')
    total = max(int(round(sum(x[1] for x in tr) * TICK_HZ)) for _, tr in pistas)

    sil_ids, sil_list = {}, []
    datos = []
    for name, tr in pistas:
        ev, wave, letra = eventos(tr, total)
        col = 0                                         # columna en pantalla: la silaba que no cabe pasa abajo
        for e in ev:
            s = e[4]
            if s:
                if e[5] or col + len(s) > 38:
                    s = '\r' + s
                    col = 0
                col += len(s.lstrip('\r')) + 1
                if s not in sil_ids:
                    sil_list.append(s)
                    sil_ids[s] = len(sil_list)
                e[4] = sil_ids[s]
            else:
                e[4] = 0
        datos.append((name, ev, wave, letra))
    if len(sil_list) > 255:
        sys.exit('demasiadas silabas distintas (%d, maximo 255)' % len(sil_list))
    while len(datos) < 3:
        datos.append(('nada', [[0, 0, total if total < 256 else 255, 2, 0, False]], 0x10, False))

    titulo = (titulo or os.path.splitext(os.path.basename(song))[0]).upper()[:39]
    filtro = next((i for i, d in enumerate(datos) if d[3]), -1)

    a = Asm(0x0801)
    # 10 SYS2061
    a.word('$080b'); a.word(10); a.byte(0x9E); a.text('2061', 0); a.word(0)
    # ---------------- programa (RUN) ----------------
    a.label('main')
    a.op('sei')
    a.op('lda', '#1'); a.op('sta', 'letras')
    a.op('lda', '#0'); a.op('sta', '$d020'); a.op('sta', '$d021')
    a.op('ldx', '#0')
    a.label('msg'); a.op('lda', 'cabecera,x'); a.op('beq', 'msgfin'); a.op('jsr', '$ffd2'); a.op('inx'); a.op('bne', 'msg')
    a.label('msgfin')
    a.op('jsr', 'init')
    # CIA2: el timer A da los pasos (200 por segundo) y el timer B los cuenta. Asi, si algo tarda mas de un paso
    # (escribir una silaba que desplaza la pantalla), el bucle se pone al dia en vez de perder pasos y atrasarse.
    a.op('lda', '#$7f'); a.op('sta', '$dd0d')
    a.op('lda', '#<%d' % TIMER); a.op('sta', '$dd04'); a.op('lda', '#>%d' % TIMER); a.op('sta', '$dd05')
    a.op('lda', '#$ff'); a.op('sta', '$dd06'); a.op('sta', '$dd07')
    a.op('lda', '#$51'); a.op('sta', '$dd0f')           # B: cuenta los pasos de A, desde $FFFF
    a.op('lda', '#$11'); a.op('sta', '$dd0e')           # A: continuo
    a.op('lda', '$dd06'); a.op('sta', 'ultimo')
    a.op('lda', '#0'); a.op('sta', '$dc00')
    a.label('suelta'); a.op('lda', '$dc01'); a.op('cmp', '#$ff'); a.op('bne', 'suelta')   # esperar a que suelten RETURN
    a.label('bucle')
    a.op('lda', '$dd06'); a.op('cmp', 'ultimo'); a.op('beq', 'bucle')          # todavia no hay paso nuevo
    a.op('sta', 'ahora')
    a.op('sec'); a.op('lda', 'ultimo'); a.op('sbc', 'ahora'); a.op('sta', 'pasos')   # B baja: los que pasaron
    a.op('lda', 'ahora'); a.op('sta', 'ultimo')
    a.label('ponte')
    a.op('jsr', 'play'); a.op('dec', 'pasos'); a.op('bne', 'ponte')
    a.op('lda', '$dc01'); a.op('cmp', '#$ff'); a.op('beq', 'bucle')
    # salir: silencio, CIA2 parada, devolver el teclado al KERNAL
    a.op('lda', '#0'); a.op('sta', '$d418'); a.op('sta', '$dd0e'); a.op('sta', '$dd0f')
    a.op('ldx', '#0')
    a.label('call'); a.op('lda', 'adios,x'); a.op('beq', 'callfin'); a.op('jsr', '$ffd2'); a.op('inx'); a.op('bne', 'call')
    a.label('callfin')
    a.op('lda', '#$ff'); a.op('sta', '$dc00')
    a.op('cli'); a.op('rts')

    # ---------------- init (tambien la del .SID) ----------------
    a.label('init')
    a.op('lda', '#0'); a.op('ldx', '#24')
    a.label('limpia'); a.op('sta', '$d400,x'); a.op('dex'); a.op('bpl', 'limpia')
    for v in range(3):
        o = v * 7
        a.op('lda', '#$01'); a.op('sta', '$%04x' % (0xD405 + o))       # ataque 2 ms, decaimiento 24 ms
        a.op('lda', '#$00'); a.op('sta', '$%04x' % (0xD402 + o))       # pulso al 50%
        a.op('lda', '#$08'); a.op('sta', '$%04x' % (0xD403 + o))
    if filtro >= 0:
        a.op('lda', '#0'); a.op('sta', '$d415')
        a.op('lda', '#$50'); a.op('sta', '$d416')                      # corte ~3.7 kHz
        a.op('lda', '#$%02x' % (0x40 | (1 << filtro))); a.op('sta', '$d417')
        a.op('lda', '#$1f')
    else:
        a.op('lda', '#$0f')
    a.op('sta', '$d418')
    # el .SID usa la CIA1 (la que programa el reproductor): 200 Hz
    a.op('lda', '#<%d' % TIMER); a.op('sta', '$dc04'); a.op('lda', '#>%d' % TIMER); a.op('sta', '$dc05')
    a.label('rebobina')
    for v in range(3):
        a.op('lda', '#<pista%d' % v); a.op('sta', 'plo+%d' % v)
        a.op('lda', '#>pista%d' % v); a.op('sta', 'phi+%d' % v)
        a.op('lda', '#0'); a.op('sta', 'rem+%d' % v)
    a.op('rts')

    # ---------------- play: un paso (1/200 s) ----------------
    a.label('play')
    a.op('ldx', '#0')
    a.label('voz')
    a.op('lda', 'rem,x'); a.op('beq', 'nuevo')
    a.op('dec', 'rem,x')
    a.op('lda', 'rem,x'); a.op('cmp', '#2'); a.op('bne', 'sig1')
    a.op('lda', 'flg,x'); a.op('and', '#4'); a.op('beq', 'sig1')
    a.op('ldy', 'soff,x'); a.op('lda', 'onda,x'); a.op('sta', '$d404,y')       # soltar el gate antes de la siguiente
    a.label('sig1'); a.op('jmp', 'sig')                                           # (los saltos cortos no llegan a sig)
    a.label('nuevo')
    a.op('lda', 'plo,x'); a.op('sta', '$fb'); a.op('lda', 'phi,x'); a.op('sta', '$fc')
    a.op('ldy', '#2'); a.op('lda', '($fb),y'); a.op('bne', 'hay')
    a.op('jsr', 'rebobina'); a.op('rts')                                           # fin: otra vez desde el principio
    a.label('hay')
    a.op('sec'); a.op('sbc', '#1'); a.op('sta', 'rem,x')
    a.op('ldy', '#3'); a.op('lda', '($fb),y'); a.op('sta', 'flg,x')
    a.op('ldy', '#0'); a.op('lda', '($fb),y'); a.op('sta', 't0')
    a.op('iny'); a.op('lda', '($fb),y'); a.op('sta', 't1')
    a.op('ldy', '#4'); a.op('lda', '($fb),y'); a.op('sta', 'tsil')
    a.op('clc'); a.op('lda', 'plo,x'); a.op('adc', '#5'); a.op('sta', 'plo,x')
    a.op('bcc', 'nocar'); a.op('inc', 'phi,x')
    a.label('nocar')
    a.op('lda', 'flg,x'); a.op('and', '#1'); a.op('bne', 'sig')                   # continuacion: nada que tocar
    a.op('ldy', 'soff,x')
    a.op('lda', 'flg,x'); a.op('and', '#2'); a.op('beq', 'nota')
    a.op('lda', 'onda,x'); a.op('sta', '$d404,y'); a.op('jmp', 'sig')             # silencio: gate abajo
    a.label('nota')
    a.op('lda', 'flg,x'); a.op('and', '#$f0'); a.op('ora', '#$02'); a.op('sta', '$d406,y')   # sostenido + relajacion 48 ms
    a.op('lda', 't0'); a.op('sta', '$d400,y'); a.op('lda', 't1'); a.op('sta', '$d401,y')
    a.op('lda', 'onda,x'); a.op('ora', '#1'); a.op('sta', '$d404,y')
    a.op('cpx', '#0'); a.op('bne', 'letra')
    a.op('lda', 't1'); a.op('sta', '$d020')                                       # el borde cambia con la melodia
    a.label('letra')
    a.op('lda', 'tsil'); a.op('beq', 'sig')
    a.op('lda', 'letras'); a.op('beq', 'sig')
    a.op('stx', 'tx')
    a.op('ldy', 'tsil'); a.op('lda', 'sillo,y'); a.op('sta', '$fd'); a.op('lda', 'silhi,y'); a.op('sta', '$fe')
    a.op('ldy', '#0')
    a.label('sil'); a.op('lda', '($fd),y'); a.op('beq', 'silfin'); a.op('sty', 'ty'); a.op('jsr', '$ffd2')
    a.op('ldy', 'ty'); a.op('iny'); a.op('bne', 'sil')
    a.label('silfin'); a.op('lda', '#32'); a.op('jsr', '$ffd2')
    a.op('ldx', 'tx')
    a.label('sig')
    a.op('inx'); a.op('cpx', '#3'); a.op('beq', 'listo'); a.op('jmp', 'voz')
    a.label('listo'); a.op('rts')

    # init del .SID: sin letra (no hay pantalla)
    a.label('sidinit'); a.op('lda', '#0'); a.op('sta', 'letras'); a.op('jmp', 'init')

    # ---------------- datos ----------------
    a.label('soff'); a.byte(0, 7, 14)
    a.label('onda'); a.byte(*[d[2] for d in datos])
    for nm in ('plo', 'phi', 'rem', 'flg'):
        a.label(nm); a.byte(0, 0, 0)
    for nm in ('t0', 't1', 'tsil', 'tx', 'ty', 'letras', 'ultimo', 'ahora', 'pasos'):
        a.label(nm); a.byte(0)
    nombres = ' / '.join(d[0].upper() for d in datos[:len(pistas)])
    a.label('cabecera')
    a.text('\x93\x05' + titulo + '\r' + ('SID: ' + nombres)[:39] + '\r(UNA TECLA PARA SALIR)\r\r\x9e', 0)
    a.label('adios'); a.text('\x9a\r\r', 0)
    a.label('sillo'); a.byte(0, *['<s%d' % i for i in range(1, len(sil_list) + 1)])
    a.label('silhi'); a.byte(0, *['>s%d' % i for i in range(1, len(sil_list) + 1)])
    for i, s in enumerate(sil_list, 1):
        a.label('s%d' % i); a.text(s, 0)
    for v, d in enumerate(datos):
        a.label('pista%d' % v)
        for e in d[1]:
            a.byte(e[0], e[1], e[2], e[3], e[4])
        a.byte(0, 0, 0, 0, 0)

    code = a.build()
    if 0x0801 + len(code) > 0xA000:
        sys.exit('la cancion no cabe en la memoria del C64 (%d bytes)' % len(code))
    prg = bytes([0x01, 0x08]) + code
    open(out_prg, 'wb').write(prg)
    print('%s: %d bytes, %.1f s, %d pasos, voces: %s, %d silabas' %
          (out_prg, len(prg), total / TICK_HZ, total, nombres, len(sil_list)))

    if out_sid:
        def campo(s):
            b = s.encode('latin-1', 'replace')[:31]
            return b + bytes(32 - len(b))
        h = bytearray()
        h += b'PSID' + (2).to_bytes(2, 'big') + (0x7C).to_bytes(2, 'big')
        h += (0).to_bytes(2, 'big')                                  # direccion: los 2 primeros bytes de los datos
        h += a.labels['sidinit'].to_bytes(2, 'big') + a.labels['play'].to_bytes(2, 'big')
        h += (1).to_bytes(2, 'big') + (1).to_bytes(2, 'big')         # 1 cancion, empieza en la 1
        h += (1).to_bytes(4, 'big')                                  # velocidad: timer de la CIA (la pone init)
        h += campo(titulo) + campo('BASIC-OS (rbsong2prg)') + campo('')
        h += (0x0014).to_bytes(2, 'big')                             # flags: PAL, 6581
        h += bytes([0, 0]) + (0).to_bytes(2, 'big')
        assert len(h) == 0x7C
        open(out_sid, 'wb').write(bytes(h) + prg)
        print('%s: PSID v2, init $%04X, play $%04X (200 Hz)' % (out_sid, a.labels['sidinit'], a.labels['play']))


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description='rbsong -> PRG (y .SID) para el C64')
    ap.add_argument('cancion')
    ap.add_argument('prg')
    ap.add_argument('--sid')
    ap.add_argument('--voces', help='pistas a usar, separadas por comas (maximo 3)')
    ap.add_argument('--titulo')
    o = ap.parse_args()
    build(o.cancion, o.prg, o.sid, o.voces.split(',') if o.voces else None, o.titulo)
