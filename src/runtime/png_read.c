/* Minimal PNG reader: zlib inflate (RFC 1950/1951) and the five PNG row filters. */
#include "png_read.h"
#include "u8file.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- inflate */
typedef struct {
    const uint8_t *in; size_t n, pos;
    uint32_t bits; int nb;
    uint8_t *out; size_t cap, len;
    int err;
} Inf;

static int getbit(Inf *s, int k) {
    while (s->nb < k) {
        if (s->pos >= s->n) { s->err = 1; return 0; }
        s->bits |= (uint32_t)s->in[s->pos++] << s->nb; s->nb += 8;
    }
    int v = (int)(s->bits & ((1u << k) - 1));
    s->bits >>= k; s->nb -= k;
    return v;
}

typedef struct { uint16_t count[16], sym[320]; } Huff;

static void build(Huff *h, const uint8_t *len, int n) {
    uint16_t offs[16];
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0;
    offs[1] = 0;
    for (int i = 1; i < 15; i++) offs[i + 1] = (uint16_t)(offs[i] + h->count[i]);
    for (int i = 0; i < n; i++) if (len[i]) h->sym[offs[len[i]]++] = (uint16_t)i;
}
static int decode(Inf *s, const Huff *h) {
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; l++) {
        code |= getbit(s, 1);
        int count = h->count[l];
        if (code - count < first) return h->sym[index + (code - first)];
        index += count; first += count; first <<= 1; code <<= 1;
    }
    s->err = 1;
    return 0;
}
static void put(Inf *s, uint8_t b) {
    if (s->len >= s->cap) { s->err = 1; return; }
    s->out[s->len++] = b;
}
static const uint16_t lbase[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
static const uint8_t lext[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
static const uint16_t dbase[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
static const uint8_t dext[30] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };

static void codes(Inf *s, const Huff *lh, const Huff *dh) {
    for (;;) {
        int sym = decode(s, lh);
        if (s->err) return;
        if (sym < 256) { put(s, (uint8_t)sym); continue; }
        if (sym == 256) return;
        sym -= 257;
        if (sym >= 29) { s->err = 1; return; }
        int len = lbase[sym] + getbit(s, lext[sym]);
        int ds = decode(s, dh);
        if (ds >= 30) { s->err = 1; return; }
        size_t dist = dbase[ds] + (size_t)getbit(s, dext[ds]);
        if (dist > s->len || s->len + len > s->cap) { s->err = 1; return; }
        uint8_t *o = s->out + s->len;
        const uint8_t *from = o - dist;
        for (int i = 0; i < len; i++) o[i] = from[i];
        s->len += len;
        if (s->err) return;
    }
}
static int inflate_zlib(const uint8_t *in, size_t n, uint8_t *out, size_t cap) {
    if (n < 2) return 0;
    Inf s = { in, n, 2, 0, 0, out, cap, 0, 0 };
    static Huff fl, fd; static int fixed_ready;
    if (!fixed_ready) {
        uint8_t l[288];
        for (int i = 0; i < 144; i++) l[i] = 8;
        for (int i = 144; i < 256; i++) l[i] = 9;
        for (int i = 256; i < 280; i++) l[i] = 7;
        for (int i = 280; i < 288; i++) l[i] = 8;
        build(&fl, l, 288);
        for (int i = 0; i < 30; i++) l[i] = 5;
        build(&fd, l, 30);
        fixed_ready = 1;
    }
    int last;
    do {
        last = getbit(&s, 1);
        int type = getbit(&s, 2);
        if (type == 0) {
            s.bits = 0; s.nb = 0;
            if (s.pos + 4 > s.n) return 0;
            unsigned len = s.in[s.pos] | s.in[s.pos + 1] << 8;
            s.pos += 4;
            if (s.pos + len > s.n || s.len + len > s.cap) return 0;
            memcpy(s.out + s.len, s.in + s.pos, len);
            s.pos += len; s.len += len;
        } else if (type == 1) {
            codes(&s, &fl, &fd);
        } else if (type == 2) {
            int hlit = getbit(&s, 5) + 257, hdist = getbit(&s, 5) + 1, hclen = getbit(&s, 4) + 4;
            static const uint8_t ord[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
            uint8_t cl[19] = { 0 }, lens[320] = { 0 };
            for (int i = 0; i < hclen; i++) cl[ord[i]] = (uint8_t)getbit(&s, 3);
            Huff ch; build(&ch, cl, 19);
            int i = 0;
            while (i < hlit + hdist && !s.err) {
                int sym = decode(&s, &ch);
                if (sym < 16) lens[i++] = (uint8_t)sym;
                else {
                    int rep, val = 0;
                    if (sym == 16) { if (!i) return 0; val = lens[i - 1]; rep = 3 + getbit(&s, 2); }
                    else if (sym == 17) rep = 3 + getbit(&s, 3);
                    else rep = 11 + getbit(&s, 7);
                    if (i + rep > hlit + hdist) return 0;
                    while (rep--) lens[i++] = (uint8_t)val;
                }
            }
            Huff lh, dh;
            build(&lh, lens, hlit); build(&dh, lens + hlit, hdist);
            codes(&s, &lh, &dh);
        } else return 0;
        if (s.err) return 0;
    } while (!last);
    return s.len == cap;
}

/* ---------------------------------------------------------------- PNG */
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

uint32_t *png_read_argb(const char *path, int *pw, int *ph) {
    FILE *f = u8fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *d = malloc((size_t)n);
    if (!d || fread(d, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(d); return NULL; }
    fclose(f);
    uint32_t *res = NULL;
    uint8_t *z = NULL, *raw = NULL;
    if (n < 33 || memcmp(d, "\x89PNG\r\n\x1a\n", 8)) goto done;
    uint32_t w = 0, h = 0; int depth = 0, ctype = 0, interlace = 0;
    uint8_t pal[256][4]; memset(pal, 255, sizeof pal);
    size_t zn = 0, zcap = 0;
    for (long p = 8; p + 12 <= n;) {
        uint32_t len = be32(d + p);
        const uint8_t *t = d + p + 4, *c = d + p + 8;
        if (p + 12 + (long)len > n) goto done;
        if (!memcmp(t, "IHDR", 4)) { w = be32(c); h = be32(c + 4); depth = c[8]; ctype = c[9]; interlace = c[12]; }
        else if (!memcmp(t, "PLTE", 4)) { for (uint32_t i = 0; i < len / 3 && i < 256; i++) { pal[i][0] = c[3 * i]; pal[i][1] = c[3 * i + 1]; pal[i][2] = c[3 * i + 2]; } }
        else if (!memcmp(t, "tRNS", 4) && ctype == 3) { for (uint32_t i = 0; i < len && i < 256; i++) pal[i][3] = c[i]; }
        else if (!memcmp(t, "IDAT", 4)) {
            if (zn + len > zcap) { zcap = (zn + len) * 2; uint8_t *nz = realloc(z, zcap); if (!nz) goto done; z = nz; }
            memcpy(z + zn, c, len); zn += len;
        } else if (!memcmp(t, "IEND", 4)) break;
        p += 12 + len;
    }
    if (!w || !h || w > 16384 || h > 16384 || depth != 8 || interlace) goto done;
    int ch = ctype == 6 ? 4 : ctype == 2 ? 3 : ctype == 4 ? 2 : 1;
    if (ctype != 0 && ctype != 2 && ctype != 3 && ctype != 4 && ctype != 6) goto done;
    size_t stride = (size_t)w * ch, rawn = (stride + 1) * h;
    raw = malloc(rawn);
    if (!raw || !inflate_zlib(z, zn, raw, rawn)) goto done;
    /* unfilter in place */
    for (uint32_t y = 0; y < h; y++) {
        uint8_t *row = raw + y * (stride + 1) + 1, *prev = y ? raw + (y - 1) * (stride + 1) + 1 : NULL;
        int ft = row[-1];
        for (size_t i = 0; i < stride; i++) {
            int a = i >= (size_t)ch ? row[i - ch] : 0, b = prev ? prev[i] : 0, c = (prev && i >= (size_t)ch) ? prev[i - ch] : 0;
            int v;
            switch (ft) {
            case 0: v = 0; break;
            case 1: v = a; break;
            case 2: v = b; break;
            case 3: v = (a + b) >> 1; break;
            case 4: { int pp = a + b - c, pa = abs(pp - a), pb = abs(pp - b), pc = abs(pp - c);
                      v = (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c); break; }
            default: goto done;
            }
            row[i] = (uint8_t)(row[i] + v);
        }
    }
    res = malloc((size_t)w * h * 4);
    if (!res) goto done;
    for (uint32_t y = 0; y < h; y++) {
        const uint8_t *row = raw + y * (stride + 1) + 1;
        uint32_t *o = res + (size_t)y * w;
        for (uint32_t x = 0; x < w; x++) {
            const uint8_t *q = row + x * ch;
            uint32_t r, g, b, a = 255;
            switch (ctype) {
            case 6: r = q[0]; g = q[1]; b = q[2]; a = q[3]; break;
            case 2: r = q[0]; g = q[1]; b = q[2]; break;
            case 4: r = g = b = q[0]; a = q[1]; break;
            case 3: r = pal[q[0]][0]; g = pal[q[0]][1]; b = pal[q[0]][2]; a = pal[q[0]][3]; break;
            default: r = g = b = q[0]; break;
            }
            o[x] = a << 24 | r << 16 | g << 8 | b;
        }
    }
    *pw = (int)w; *ph = (int)h;
done:
    free(d); free(z); free(raw);
    return res;
}
