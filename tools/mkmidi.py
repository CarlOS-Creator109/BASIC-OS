#!/usr/bin/env python3
"""mkmidi.py - arma DRUNKEN.MID, el ejemplo de MIDI.APP: "The Drunken Sailor" (tradicional, dominio publico)
con melodia (flauta), bajo, acordes (cuerdas) y bateria. Uso: python3 tools/mkmidi.py SALIDA.MID"""
import sys, struct

DIV = 96                      # ticks por negra
def vlq(n):
    b = [n & 0x7F]
    n >>= 7
    while n:
        b.insert(0, 0x80 | (n & 0x7F)); n >>= 7
    return bytes(b)

def pista(eventos, nombre=None):
    """eventos: (tick, bytes). Devuelve el bloque MTrk."""
    ev = []
    if nombre:
        nb = nombre.encode()
        ev.append((0, b'\xff\x03' + vlq(len(nb)) + nb))
    ev += eventos
    ev.sort(key=lambda e: (e[0], 0 if e[1][0] & 0xF0 == 0x80 else 1))
    out, t0 = b'', 0
    for t, d in ev:
        out += vlq(t - t0) + d
        t0 = t
    out += b'\x00\xff\x2f\x00'
    return b'MTrk' + struct.pack('>I', len(out)) + out

N = {'C':0,'D':2,'E':4,'F':5,'G':7,'A':9,'B':11}
def nota(s):                  # "A4", "C#5"
    n = N[s[0]]; i = 1
    if s[i] == '#': n += 1; i += 1
    return 12 * (int(s[i:]) + 1) + n

# melodia en re dorico, 2/4 a corcheas: (nota, octavos)
estrofa = [
 ('A4',2),('A4',1),('A4',1),('A4',2),('A4',1),('A4',1),('A4',2),('D4',2),('F4',2),('A4',2),
 ('G4',2),('G4',1),('G4',1),('G4',2),('G4',1),('G4',1),('G4',2),('C4',2),('E4',2),('G4',2),
 ('A4',2),('A4',1),('A4',1),('A4',2),('A4',1),('A4',1),('A4',2),('B4',2),('C5',2),('D5',2),
 ('C5',2),('A4',2),('G4',2),('E4',2),('D4',4),('D4',4),
]
coro = [
 ('A4',4),('A4',2),('A4',2),('A4',2),('D4',2),('F4',2),('A4',2),
 ('G4',4),('G4',2),('G4',2),('G4',2),('C4',2),('E4',2),('G4',2),
 ('A4',4),('A4',2),('A4',2),('A4',2),('B4',2),('C5',2),('D5',2),
 ('C5',2),('A4',2),('G4',2),('E4',2),('D4',4),('D4',4),
]
O = DIV // 2                  # un octavo
mel, t = [], 0
for parte in (estrofa, coro, estrofa, coro):
    for n, d in parte:
        mel.append((t, bytes([0x90, nota(n), 100]))); mel.append((t + d * O - 6, bytes([0x80, nota(n), 0])))
        t += d * O
fin = t
# acordes: Dm Dm C C Dm Dm C(Am) Dm, un compas (4 octavos) cada uno, x8 compases por parte
prog = ['Dm','Dm','C','C','Dm','Dm','C','Dm']
ac = {'Dm':['D3','F3','A3'], 'C':['C3','E3','G3']}
baj = {'Dm':'D2', 'C':'C2'}
acor, bajo, bat = [], [], []
nc = fin // (4 * O)
for c in range(nc):
    a = prog[c % 8]; t0 = c * 4 * O
    for n in ac[a]:
        acor.append((t0, bytes([0x91, nota(n), 60]))); acor.append((t0 + 4 * O - 4, bytes([0x81, nota(n), 0])))
    for k, n in enumerate([baj[a], baj[a][0] + '3']):
        tt = t0 + k * 2 * O
        bajo.append((tt, bytes([0x92, nota(n), 95]))); bajo.append((tt + 2 * O - 8, bytes([0x82, nota(n), 0])))
    for k in range(4):        # bombo en 1 y 3, caja en 2 y 4, charles en cada octavo
        tt = t0 + k * O
        bat.append((tt, bytes([0x99, 42, 50]))); bat.append((tt + 10, bytes([0x89, 42, 0])))
        dr = 36 if k % 2 == 0 else 38
        bat.append((tt, bytes([0x99, dr, 110]))); bat.append((tt + 20, bytes([0x89, dr, 0])))
    if c % 8 == 7:            # platillo al acabar cada parte
        bat.append((t0 + 4 * O, bytes([0x99, 49, 90]))); bat.append((t0 + 4 * O + 30, bytes([0x89, 49, 0])))

conf = [(0, b'\xff\x51\x03' + struct.pack('>I', 300000)[1:]),        # 200 negras por minuto
        (0, bytes([0xC0, 73])), (0, bytes([0xC1, 48])), (0, bytes([0xC2, 33])),
        (0, bytes([0xB1, 7, 80])), (0, bytes([0xB0, 10, 64])), (0, bytes([0xB1, 10, 40])), (0, bytes([0xB2, 10, 80]))]
pistas = [pista(conf, 'The Drunken Sailor'), pista(mel, 'Melodia'), pista(acor, 'Acordes'),
          pista(bajo, 'Bajo'), pista(bat, 'Bateria')]
data = b'MThd' + struct.pack('>IHHH', 6, 1, len(pistas), DIV) + b''.join(pistas)
open(sys.argv[1] if len(sys.argv) > 1 else 'DRUNKEN.MID', 'wb').write(data)
