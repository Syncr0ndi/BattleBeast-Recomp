"""The exe's own icon (our artwork, not the game's): a horned green pixel monster on a night tile.

Usage: python tools/make_icon.py   -> res/battlebeast.ico (16-256 px) and build/icon_preview.png
"""
import os
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
N = 32

SKY_T, SKY_B = (26, 14, 48), (92, 40, 90)
BODY, LIGHT, SHADE, OUTLINE = (124, 210, 64), (196, 246, 120), (60, 150, 52), (14, 30, 12)
HORN, HORN_D = (255, 214, 140), (214, 140, 70)
EYE, PUPIL, MOUTH, TOOTH = (255, 236, 90), (40, 10, 20), (90, 16, 40), (255, 255, 240)


def inside(x, y, cx, cy, rx, ry):
    return ((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2 <= 1.0


def main():
    px = [[None] * N for _ in range(N)]
    for y in range(N):
        for x in range(N):
            # head: a wide rounded block with a jaw
            if inside(x + 0.5, y + 0.5, 16, 18, 11.5, 10) or (6 <= x <= 25 and 18 <= y <= 27):
                c = BODY
                if inside(x + 0.5, y + 0.5, 13, 13, 6, 4):
                    c = LIGHT
                if y >= 25 or x <= 6 or x >= 25:
                    c = SHADE
                px[y][x] = c
            # horns
            for side in (-1, 1):
                hx = 16 + side * 9
                for k in range(-3, 6):
                    if y == 9 - k and abs(x - (hx + side * max(k, 0) // 2)) <= (2 if k < 3 else 1):
                        px[y][x] = HORN if k < 4 else HORN_D
    # angry eyes with brows
    for (ex, ey) in ((11, 16), (21, 16)):
        for y in range(ey - 2, ey + 2):
            for x in range(ex - 2, ex + 3):
                px[y][x] = EYE
        px[ey][ex] = px[ey - 1][ex] = PUPIL
    for k in range(5):
        px[12 + k // 2][8 + k] = OUTLINE                 # left brow slopes down to the middle
        px[12 + k // 2][24 - k] = OUTLINE
    # mouth with teeth
    for y in range(21, 26):
        for x in range(9, 23):
            px[y][x] = MOUTH
    for x in range(9, 23):
        if x % 3 != 2:
            px[21][x] = TOOTH
        if x % 4 == 0:
            px[25][x] = TOOTH
    # outline around the figure
    out = [row[:] for row in px]
    for y in range(N):
        for x in range(N):
            if px[y][x] is None:
                continue
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                xx, yy = x + dx, y + dy
                if not (0 <= xx < N and 0 <= yy < N) or px[yy][xx] is None:
                    out[y][x] = OUTLINE
                    break
    img = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    # rounded night tile behind the monster
    for y in range(N):
        t = y / (N - 1)
        sky = tuple(int(SKY_T[i] * (1 - t) + SKY_B[i] * t) for i in range(3))
        for x in range(N):
            corner = min(x, N - 1 - x) + min(y, N - 1 - y)
            if corner >= 2:
                img.putpixel((x, y), sky + (255,))
            if out[y][x] is not None:
                img.putpixel((x, y), out[y][x] + (255,))
    os.makedirs(os.path.join(ROOT, "res"), exist_ok=True)
    big = img.resize((256, 256), Image.NEAREST)
    sizes = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)]
    frames = [img.resize(s, Image.NEAREST if s[0] % 32 == 0 else Image.LANCZOS) for s in sizes]
    frames[-1].save(os.path.join(ROOT, "res", "battlebeast.ico"), format="ICO", sizes=sizes, append_images=frames[:-1])
    os.makedirs(os.path.join(ROOT, "build"), exist_ok=True)
    big.save(os.path.join(ROOT, "build", "icon_preview.png"))
    print("written res/battlebeast.ico")


if __name__ == "__main__":
    main()
