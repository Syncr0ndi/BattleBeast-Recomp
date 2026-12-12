"""Summarise an HD survey run: fallback pixels per frame (S lines) and contact sheets of the
worst captured frames (fallback shown magenta). usage: survey.py <dir with A.log, A/, ...> <out>"""
import os, sys
from PIL import Image, ImageDraw

src, out = sys.argv[1], sys.argv[2]
for n in sorted(x[:-4] for x in os.listdir(src) if x.endswith('.log')):
    fb = {}
    for l in open(f'{src}/{n}.log'):
        if l.startswith('S '):
            _, f, t, v = l.split()
            fb[int(f)] = (int(t), int(v))
    shots = sorted(int(f[3:8]) for f in os.listdir(f'{src}/{n}') if f.startswith('hd_'))
    if not shots:
        continue
    vals = [fb.get(f, (0, 0))[1] for f in shots]
    print(f'{n}: {len(fb)} frames; fallback per frame: median {sorted(v for _, v in fb.values())[len(fb) // 2]}, '
          f'max {max(v for _, v in fb.values())} px of 307200')
    # worst shots, at least 60 frames apart
    picked = []
    for f in sorted(shots, key=lambda f: -fb.get(f, (0, 0))[1]):
        if all(abs(f - p) >= 60 for p in picked):
            picked.append(f)
        if len(picked) == 12:
            break
    sheet = Image.new('RGB', (4 * 320, 3 * 260), (30, 30, 30))
    d = ImageDraw.Draw(sheet)
    for k, f in enumerate(sorted(picked)):
        im = Image.open(f'{src}/{n}/hd_{f:05d}.png').convert('RGB').resize((320, 240))
        x, y = (k % 4) * 320, (k // 4) * 260
        sheet.paste(im, (x, y))
        t, v = fb.get(f, (0, 0))
        d.text((x + 4, y + 242), f'frame {f}  t {t / 1000:.0f}s  fallback {v}', fill=(255, 255, 0))
    sheet.save(f'{out}_{n}.png')
