"""Turn the resources dumped by the boot test (BEAST_EXTRACT) into PNG files for upscaling.

Usage: python tools/hd/extract_images.py <dump dir> <out dir> [palette offset, default 10]

Every bitmap resource (type 1) of every resource library becomes
  <out>/<LIBRARY>/<index>.png      RGBA; colour 0 of a sprite is transparent
and <out>/manifest.csv lists library, index, width, height, origin x/y, kind (sprite/raw).
The images are the game's own art: they stay on the player's machine and are never published.

Bitmap layout (as loaded by the game's Resource library): a 20-byte header
  +0 header size (20)  +2 width  +4 stride  +6 height  +8 flags (8000h = run-length rows)
  +10 origin x  +12 origin y (signed)  +16 run-time pointer
then either stride*height pixels (bottom row first), or (flags 8000h) a table of height words, each the offset of a
row from the end of the header, and rows of: 0 end of row; 1..7Fh n copies of the next byte;
80h..FEh (~b) literal bytes; FFh a count byte, then that many literal bytes.
"""
import csv
import glob
import os
import struct
import sys
import zlib


def png(path, w, h, rgba):
    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    raw = b"".join(b"\0" + rgba[y * w * 4:(y + 1) * w * 4] for y in range(h))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def decode(d):
    hs, w, stride, h, flags = struct.unpack_from("<5H", d, 0)
    ox, oy = struct.unpack_from("<2h", d, 10)
    if hs != 20 or not w or not h or w > 4096 or h > 4096:
        return None
    px = bytearray(w * h)
    if flags & 0x8000:
        for y in range(h):
            o = 20 + struct.unpack_from("<H", d, 20 + 2 * y)[0]
            x = 0
            row = y * w
            while o < len(d):
                b = d[o]; o += 1
                if b == 0:
                    break
                if b < 0x80:
                    n, v = b, d[o]; o += 1
                    px[row + x:row + min(x + n, w)] = bytes([v]) * (min(x + n, w) - x)
                    x += n
                else:
                    if b == 0xFF:
                        n = d[o]; o += 1
                    else:
                        n = (~b) & 0xFF
                    lit = d[o:o + n]; o += n
                    k = min(n, w - x)
                    if k > 0:
                        px[row + x:row + x + k] = lit[:k]
                    x += n
            if x != w:
                return None
        kind = "sprite"
    else:
        if len(d) < 20 + stride * h:
            return None
        for y in range(h):                  # stored bottom-up, like a Windows DIB
            px[(h - 1 - y) * w:(h - y) * w] = d[20 + y * stride:20 + y * stride + w]
        kind = "raw"
    return w, h, ox, oy, kind, px


def main():
    src, out = sys.argv[1], sys.argv[2]
    pal_off = int(sys.argv[3]) if len(sys.argv) > 3 else 10   # the 236 colours sit at 10..245
    os.makedirs(out, exist_ok=True)
    rows = []
    bad = 0
    for lib in sorted(os.listdir(src)):
        ldir = os.path.join(src, lib)
        if not os.path.isdir(ldir):
            continue
        pd = open(os.path.join(ldir, "palette.bin"), "rb").read()
        pal = [(0, 0, 0)] * 256
        for i in range(236):
            r, g, b = pd[i * 4:i * 4 + 3]
            if pal_off + i < 256:
                pal[pal_off + i] = (r, g, b)
        odir = os.path.join(out, lib)
        os.makedirs(odir, exist_ok=True)
        for f in sorted(glob.glob(os.path.join(ldir, "*_t01.bin"))):
            idx = os.path.basename(f)[:4]
            r = decode(open(f, "rb").read())
            if not r:
                bad += 1
                print("could not decode", f)
                continue
            w, h, ox, oy, kind, px = r
            rgba = bytearray(w * h * 4)
            for i, v in enumerate(px):
                c = pal[v]
                rgba[i * 4:i * 4 + 4] = bytes((c[0], c[1], c[2], 0 if (v == 0 and kind == "sprite") else 255))
            png(os.path.join(odir, idx + ".png"), w, h, bytes(rgba))
            rows.append((lib, idx, w, h, ox, oy, kind))
        print(lib, sum(1 for x in rows if x[0] == lib), "images")
    with open(os.path.join(out, "manifest.csv"), "w", newline="") as f:
        cw = csv.writer(f)
        cw.writerow(["library", "index", "width", "height", "origin_x", "origin_y", "kind"])
        cw.writerows(rows)
    print(len(rows), "images,", bad, "not decoded")


if __name__ == "__main__":
    main()
