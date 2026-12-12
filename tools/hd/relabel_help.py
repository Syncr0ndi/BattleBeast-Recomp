"""Relabel the help screen's key assignments for the enhanced layout.
Letters are taken from the picture's own move list (same typeface), cut out of the 4x art with a
soft alpha edge, scaled, recoloured where needed and placed over a rebuilt background.
usage: python tools/hd/relabel_help.py <original 1x png> <upscaled 4x png> <out 1x> <out 4x>"""
import sys
import numpy as np
import cv2
from PIL import Image

src1, src4, out1, out4 = sys.argv[1:5]
I4 = np.asarray(Image.open(src4).convert('RGB')).astype(np.float32)
I1 = np.asarray(Image.open(src1).convert('RGB')).astype(np.float32)


def lum(a):
    return (a[..., 0] * 3 + a[..., 1] * 6 + a[..., 2]) / 10


# donors at 1x: (x, y_top, w, h) of a capital in the move list (cap height 9)
DON = {'W': (101, 301, 13, 9), 'H': (101, 316, 11, 9), 'G': (458, 316, 10, 9), 'D': (102, 361, 9, 9),
       'S': (458, 361, 8, 9), 'A': (272, 376, 10, 9), 'L': (101, 481, 9, 9), 'K': (189, 481, 11, 9)}


def donor_alpha(ch):
    """alpha mask of a donor letter from the 4x art (tight crop) and the text colour"""
    x, y, w, h = DON[ch]
    p = 3
    X0, Y0, X1, Y1 = (x - p) * 4, (y - p) * 4, (x + w + p) * 4, (y + h + p) * 4
    P = I4[Y0:Y1, X0:X1]
    m = (lum(P) < 110).astype(np.uint8)
    # keep only the component(s) inside the letter box (neighbours in the word are cut away)
    n, lab, st, _ = cv2.connectedComponentsWithStats(m, connectivity=8)
    keep = np.zeros_like(m)
    for i in range(1, n):
        bx, by, bw, bh, area = st[i]
        cx = bx + bw / 2
        if p * 4 <= cx <= (p + w) * 4 and area > 30:
            keep[lab == i] = 1
    grow = cv2.dilate(keep, np.ones((9, 9), np.uint8))
    bg = cv2.inpaint(np.clip(P, 0, 255).astype(np.uint8), cv2.dilate(m, np.ones((9, 9), np.uint8)), 6,
                     cv2.INPAINT_TELEA).astype(np.float32)
    text = np.median(P[keep > 0], axis=0)
    d = bg - text
    a = ((bg - P) * d).sum(-1) / np.maximum((d * d).sum(-1), 1)
    a = np.clip(a, 0, 1) * (grow > 0)
    a[:, :p * 4 - 2] = 0                      # only this letter's own columns
    a[:, (p + w) * 4 - (3 if ch == 'G' else 0):] = 0
    ys, xs = np.nonzero(a > 0.02)
    a = a[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
    # cap height in the crop, from the solid core
    core = np.nonzero((a > 0.5).any(1))[0]
    return a, text, core.max() - core.min() + 1


def patchfill(img, boxes, k):
    """fill each box with panel texture copied from a nearby empty spot (dx, dy in 1x), matched in
    brightness to the box's surroundings and feathered at the edges"""
    out = img.copy()
    for (x, y, w, h, dx, dy) in boxes:
        X0, Y0, X1, Y1 = int(x * k), int(y * k), int((x + w) * k), int((y + h) * k)
        DX, DY = int(dx * k), int(dy * k)
        r = max(2, k)                              # ring width for the brightness match
        ring_t = np.concatenate([img[Y0 - r:Y0, X0:X1].reshape(-1, 3), img[Y1:Y1 + r, X0:X1].reshape(-1, 3),
                                 img[Y0:Y1, X0 - r:X0].reshape(-1, 3), img[Y0:Y1, X1:X1 + r].reshape(-1, 3)])
        src = img[Y0 + DY - r:Y1 + DY + r, X0 + DX - r:X1 + DX + r]
        ring_s = np.concatenate([src[:r].reshape(-1, 3), src[-r:].reshape(-1, 3), src[:, :r].reshape(-1, 3), src[:, -r:].reshape(-1, 3)])
        patch = src[r:-r, r:-r] + (np.median(ring_t, 0) - np.median(ring_s, 0))
        m = np.zeros((Y1 - Y0 + 2 * r, X1 - X0 + 2 * r), np.float32)
        m[r:-r, r:-r] = 1
        m = cv2.GaussianBlur(m, (0, 0), r / 2)[r:-r, r:-r]
        m = np.clip(m * 2, 0, 1)[..., None]
        out[Y0:Y1, X0:X1] = img[Y0:Y1, X0:X1] * (1 - m) + patch * m
    return out


def rebuild(img, boxes, k):
    """erase boxes (1x coords, inclusive padding) and fill them from the surroundings"""
    m = np.zeros(img.shape[:2], np.uint8)
    for (x, y, w, h) in boxes:
        m[int(y * k):int((y + h) * k), int(x * k):int((x + w) * k)] = 1
    return cv2.inpaint(np.clip(img, 0, 255).astype(np.uint8), m, 3 * k, cv2.INPAINT_TELEA).astype(np.float32)


def stamp(img, a, colour, k, left=None, cx=None, top=None, cy=None):
    """composite alpha a (already at this image's scale) in colour; position in 1x coords"""
    h, w = a.shape
    x0 = int(round(left * k)) if left is not None else int(round(cx * k - w / 2))
    y0 = int(round(top * k)) if top is not None else int(round(cy * k - h / 2))
    reg = img[y0:y0 + h, x0:x0 + w]
    reg[:] = reg * (1 - a[..., None]) + np.asarray(colour, np.float32) * a[..., None]
    return x0 + w        # right edge, in pixels


def scaled(ch, cap_px):
    a, text, cap = donor_alpha(ch)
    s = cap_px / cap
    nw, nh = max(1, int(round(a.shape[1] * s))), max(1, int(round(a.shape[0] * s)))
    return cv2.resize(a, (nw, nh), interpolation=cv2.INTER_AREA if s < 1 else cv2.INTER_CUBIC).clip(0, 1), text


def closing_quote(img, k, x, y, w, h):
    """cut the existing closing quote (1x box) as alpha, for moving it"""
    P = img[int(y * k):int((y + h) * k), int(x * k):int((x + w) * k)].copy()
    return P


def red_colour(img, k):
    R, G, B = img[..., 0], img[..., 1], img[..., 2]
    sub = (slice(int(125 * k), int(240 * k)), slice(int(240 * k), int(360 * k)))
    m = (R[sub] > B[sub] + 40) & (R[sub] > G[sub] + 40)
    return np.median(img[sub][m], axis=0)


def process(img, k):
    red = red_colour(img, k)
    # quotes: cut the closing quotes as image patches before erasing
    q1 = closing_quote(img, k, 215, 166, 8, 6)        # P1 line A, used for all four (same glyph)
    # erase: digits + closing quotes; red labels F C B V
    erase = [(206, 165, 17, 15), (205, 182, 18, 15), (497, 165, 17, 15), (497, 183, 17, 15),
             (296, 130, 13, 14), (249, 173, 14, 15), (338, 174, 14, 15), (293, 220, 14, 15)]
    shifts = [(22, 0), (22, 0), (20, 0), (20, 0), (-20, 0), (0, -20), (0, -20), (-20, 0)]
    img = patchfill(img, [b + d for b, d in zip(erase, shifts)], k)
    # Button-line letters: cap height 11 (1x), black, sitting on the old baseline
    for ch, left, top in (('G', 207, 167), ('H', 207, 184), ('K', 499, 167), ('L', 499, 185)):
        a, text = scaled(ch, 11 * k)
        right = stamp(img, a, text, k, left=left, top=top)
        # closing quote right after the letter
        qh, qw = q1.shape[:2]
        qx, qy = right + int(2 * k), int(round(top * k))
        bgq = img[qy:qy + qh, qx:qx + qw]
        lq = lum(q1); lbg = np.percentile(lq, 85); lt = lum(text[None, None, :])
        qa = np.clip((lbg - lq) / max(lbg - float(lt.ravel()[0]), 1), 0, 1)
        qa[qa < 0.08] = 0
        bgq[:] = bgq * (1 - qa[..., None]) + text * qa[..., None]
    # red direction labels: cap height 10, centred where the old ones were
    for ch, cx, cy in (('W', 302.5, 137), ('A', 256, 180.5), ('D', 345, 181.5), ('S', 300, 227.5)):
        a, _ = scaled(ch, 10 * k)
        stamp(img, a, red, k, cx=cx, cy=cy)
    return img


o4 = process(I4.copy(), 4)
o1 = process(I1.copy(), 1)
for o, path in ((o1, out1), (o4, out4)):
    rgba = np.dstack([np.clip(o, 0, 255).astype(np.uint8), np.full(o.shape[:2], 255, np.uint8)])
    Image.fromarray(rgba).save(path)
print('ok')
