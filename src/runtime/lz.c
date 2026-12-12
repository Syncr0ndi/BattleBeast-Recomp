/* LZ77 block codec with LZ4-style sequences: token (literal length << 4 | match length - 4),
 * extra length bytes of 255.., literals, 16-bit little-endian offset. The last sequence has
 * literals only. */
#include "lz.h"
#include <stdlib.h>
#include <string.h>

size_t lz_bound(size_t n) { return n + n / 255 + 32; }

static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint8_t *put_len(uint8_t *o, size_t len) {
    while (len >= 255) { *o++ = 255; len -= 255; }
    *o++ = (uint8_t)len;
    return o;
}

size_t lz_compress(const uint8_t *in, size_t n, uint8_t *out) {
    enum { HB = 16 };
    uint32_t *tab = calloc((size_t)1 << HB, sizeof(uint32_t));   /* position + 1 */
    uint8_t *o = out;
    size_t anchor = 0, i = 0;
    if (n >= 13) {
        size_t limit = n - 12;
        while (i < limit) {
            uint32_t v = rd32(in + i), h = (v * 2654435761u) >> (32 - HB);
            size_t cand = tab[h];
            tab[h] = (uint32_t)(i + 1);
            if (cand && i - (cand - 1) <= 65535 && rd32(in + cand - 1) == v) {
                size_t m = cand - 1, len = 4;
                while (i + len < n - 5 && in[m + len] == in[i + len]) len++;
                while (i > anchor && m > 0 && in[i - 1] == in[m - 1]) { i--; m--; len++; }
                size_t lit = i - anchor;
                uint8_t *tok = o++;
                *tok = (uint8_t)((lit >= 15 ? 15 : lit) << 4 | (len - 4 >= 15 ? 15 : len - 4));
                if (lit >= 15) o = put_len(o, lit - 15);
                memcpy(o, in + anchor, lit); o += lit;
                size_t off = i - m;
                *o++ = (uint8_t)off; *o++ = (uint8_t)(off >> 8);
                if (len - 4 >= 15) o = put_len(o, len - 4 - 15);
                i += len; anchor = i;
                continue;
            }
            i++;
        }
    }
    size_t lit = n - anchor;
    *o++ = (uint8_t)((lit >= 15 ? 15 : lit) << 4);
    if (lit >= 15) o = put_len(o, lit - 15);
    memcpy(o, in + anchor, lit); o += lit;
    free(tab);
    return (size_t)(o - out);
}

int lz_decompress(const uint8_t *in, size_t n, uint8_t *out, size_t out_n) {
    const uint8_t *ip = in, *ie = in + n;
    uint8_t *op = out, *oe = out + out_n;
    while (ip < ie) {
        unsigned tok = *ip++;
        size_t lit = tok >> 4;
        if (lit == 15) { unsigned b; do { if (ip >= ie) return 0; b = *ip++; lit += b; } while (b == 255); }
        if ((size_t)(ie - ip) < lit || (size_t)(oe - op) < lit) return 0;
        memcpy(op, ip, lit); op += lit; ip += lit;
        if (ip >= ie) break;                       /* last sequence: literals only */
        if (ie - ip < 2) return 0;
        size_t off = ip[0] | (size_t)ip[1] << 8; ip += 2;
        size_t len = (tok & 15) + 4;
        if ((tok & 15) == 15) { unsigned b; do { if (ip >= ie) return 0; b = *ip++; len += b; } while (b == 255); }
        if (!off || off > (size_t)(op - out) || (size_t)(oe - op) < len) return 0;
        const uint8_t *m = op - off;
        if (off >= 8) { while (len >= 8) { memcpy(op, m, 8); op += 8; m += 8; len -= 8; } }
        while (len--) *op++ = *m++;
    }
    return op == oe;
}
