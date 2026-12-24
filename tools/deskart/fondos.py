#!/usr/bin/env python3
# Genera los fondos de ejemplo que van en /FONDOS de la imagen: BASICOS.PNG (el logo) y LOGOGIRA.GIF (animado).
import io, os, math, random, subprocess
from PIL import Image, ImageDraw
HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, 'FONDOS')
os.makedirs(OUT, exist_ok=True)
def logo(n):                                            # docs/logo-bos.svg a n x n, con las esquinas transparentes
    return Image.open(io.BytesIO(subprocess.check_output(['rsvg-convert', '-w', str(n), os.path.join(HERE, '..', '..', 'docs', 'logo-bos.svg')]))).convert('RGBA')
DARK = (53, 40, 121)

# 1) fondo fijo: degradado morado con el logo al centro
W, H = 1280, 800
im = Image.new('RGB', (W, H))
d = ImageDraw.Draw(im)
for y in range(H):
    k = y / H
    d.line([(0, y), (W, y)], fill=(int(30 + 30 * k), int(20 + 22 * k), int(70 + 60 * k)))
lg = logo(440)
im.paste(lg, ((W - 440) // 2, (H - 440) // 2 - 20), lg)
im.save(os.path.join(OUT, 'BASICOS.PNG'))

# 2) GIF animado: el logo que late sobre estrellas (320x200, 24 cuadros)
W, H, N = 320, 200, 24
random.seed(7)
stars = [(random.randrange(W), random.randrange(H), random.choice([1, 1, 2])) for _ in range(70)]
frames, grande = [], logo(512)
for i in range(N):
    f = Image.new('RGB', (W, H), DARK)
    d = ImageDraw.Draw(f)
    for (x, y, s) in stars:
        x2 = (x - i * s * 2) % W
        d.rectangle([x2, y, x2 + s - 1, y + s - 1], fill=(200, 200, 255) if s > 1 else (130, 120, 200))
    sz = int(124 + 14 * math.sin(i / N * 2 * math.pi))
    b = grande.resize((sz, sz), Image.LANCZOS)
    f.paste(b, ((W - b.width) // 2, (H - b.height) // 2), b)
    frames.append(f.convert('P', palette=Image.ADAPTIVE, colors=64))
frames[0].save(os.path.join(OUT, 'LOGOGIRA.GIF'), save_all=True, append_images=frames[1:], duration=70, loop=0)
print('listo:', os.listdir(OUT))
