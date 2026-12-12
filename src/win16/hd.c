/* HD renderer (optional): draws the game with 4x upscaled art made from the player's own copy
 * (hd/upscaled/<LIBRARY>/<index>.png, see tools/hd/).
 *
 * How the game draws (Sprite Library 1.2, BEASTS02): for every changed screen rectangle,
 * 1:3712 fills a temporary 8-bit buffer from the background bitmap (blit 1:1EF0) or a colour
 * (1:3108), draws each sprite that overlaps it (1:2848, a variant 1:1956; multi-part sprites
 * through 1:0C48), then shows the buffer with SetDIBitsToDevice (1:3894). The blitters share one
 * argument list: (dest buffer far, bitmap far, w, h, dest x, dest y, src x, src y, flags).
 * A buffer: +4 stride, +6 height, +8 top-down flag (0 = bottom-up rows), +10h data far pointer.
 * Bitmaps come from the Resource Library (BEASTR02): RESOPENFILE names a library, RESLOADRESOURCE
 * returns a bitmap's far pointer, so every bitmap the game draws is known by library and index.
 *
 * The HD module repeats every fill and blit of the temporary buffer twice: at 1x, predicting the
 * 8-bit pixels, and at 4x with the upscaled art. When the buffer reaches the screen the 4x
 * pixels are kept together with the prediction. Before a frame is shown, every screen pixel
 * whose real value differs from the prediction (text, effects the module doesn't model, anything
 * unexpected) is drawn from the original pixel instead, so nothing can go missing. */
#include "win16.h"
#include "gdi.h"
#include "../runtime/png_read.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

HdConfig hd = { 0, "", 1, 3072 };
static int hd_log, hd_debug;

#define S4 4
#define HW (SCREEN_W * S4)
#define HH (SCREEN_H * S4)

/* ---------------------------------------------------------------- game memory helpers */
static uint32_t lin_of(uint16_t sel, uint16_t off) { return (x86_sel_base(W.c, sel) + off) & X86_MEM_MASK; }
static uint32_t far_lin(uint32_t lin) {          /* far pointer stored at lin -> linear */
    const uint8_t *m = W.c->mem;
    uint16_t off = (uint16_t)(m[lin] | m[lin + 1] << 8), sel = (uint16_t)(m[lin + 2] | m[lin + 3] << 8);
    return sel ? lin_of(sel, off) : 0;
}
static uint16_t mrd16(uint32_t lin) { const uint8_t *m = W.c->mem; return (uint16_t)(m[lin & X86_MEM_MASK] | m[(lin + 1) & X86_MEM_MASK] << 8); }
static uint16_t arg16(X86 *c, int bp_off) {      /* [BP+n] of a near function, read at its entry */
    return mrd16(x86_sel_base(c, c->sreg[X86_SS]) + c->r[X86_SP].w + bp_off - 2);
}
static uint16_t retf_arg16(X86 *c, int n) {       /* argument word n bytes above a RETF's return address */
    return mrd16(x86_sel_base(c, c->sreg[X86_SS]) + c->r[X86_SP].w + n);
}

/* ---------------------------------------------------------------- libraries and resources */
#define MAXLIB 64
static char lib_name[MAXLIB][16];
static int nlib;
static struct { uint16_t handle; int lib; } open_libs[32];

static int lib_id(const char *dos_path) {
    const char *b = dos_path;
    for (const char *p = dos_path; *p; p++) if (*p == '\\' || *p == '/' || *p == ':') b = p + 1;
    char n[16]; int k = 0;
    for (; b[k] && k < 15; k++) n[k] = (char)((b[k] >= 'a' && b[k] <= 'z') ? b[k] - 32 : b[k]);
    n[k] = 0;
    for (int i = 0; i < nlib; i++) if (!strcmp(lib_name[i], n)) return i;
    if (nlib >= MAXLIB) return -1;
    strcpy(lib_name[nlib], n);
    return nlib++;
}

/* bitmap identity: linear address of a loaded bitmap -> (library, index, fingerprint) */
typedef struct { uint32_t lin; int lib, index; uint32_t fp; } BmpId;
#define IDN 8192
static BmpId ids[IDN];

/* header + samples spread over the whole pixel data (two pictures of one size can share their
 * first rows, and the game reuses memory for the next scene's pictures) */
static uint32_t fingerprint(uint32_t lin) {
    const uint8_t *m = W.c->mem;
    uint32_t h = 2166136261u;
#define FP(b) (h = (h ^ (b)) * 16777619u)
    for (int i = 0; i < 16; i++) FP(m[(lin + i) & X86_MEM_MASK]);
    uint32_t data = lin + mrd16(lin);
    int stride = mrd16(lin + 4), rows = mrd16(lin + 6);
    if (mrd16(lin + 8) & 0x8000) {               /* run-length rows: the row table and a few rows */
        int n = rows > 1024 ? 1024 : rows;
        for (int i = 0; i < 2 * n; i++) FP(m[(data + i) & X86_MEM_MASK]);
        for (int r = 0; r < 8 && rows; r++) {
            uint32_t o = data + mrd16(data + 2 * (uint32_t)(r * rows / 8));
            for (int i = 0; i < 32; i++) FP(m[(o + i) & X86_MEM_MASK]);
        }
    } else {
        uint32_t n = (uint32_t)stride * rows;
        for (uint32_t k = 0; k < 512 && n; k++) FP(m[(data + (uint32_t)((uint64_t)k * (n - 1) / 511)) & X86_MEM_MASK]);
    }
#undef FP
    return h;
}
static BmpId *id_slot(uint32_t lin) {
    uint32_t h = (lin * 2654435761u) >> 19;
    for (int i = 0; i < IDN; i++) {
        BmpId *e = &ids[(h + i) & (IDN - 1)];
        if (!e->lin || e->lin == lin) return e;
    }
    return &ids[h & (IDN - 1)];
}

static void hook_res_open(X86 *c) {              /* BEASTR02 RESOPENFILE, at its RETF 6 */
    uint16_t h = c->r[X86_AX].w;
    if (!h) return;
    uint32_t name = lin_of(retf_arg16(c, 8), retf_arg16(c, 6));
    char path[128]; int k = 0;
    while (k < 127 && W.c->mem[(name + k) & X86_MEM_MASK]) { path[k] = (char)W.c->mem[(name + k) & X86_MEM_MASK]; k++; }
    path[k] = 0;
    int id = lib_id(path), slot = 0;
    for (int i = 0; i < 32; i++) if (open_libs[i].handle == h || !open_libs[i].handle) { slot = i; break; }
    open_libs[slot].handle = h; open_libs[slot].lib = id;
    if (hd_log) fprintf(stderr, "[hd] open %s = %04X (lib %d)\n", path, h, id);
}

static void hd_request(int lib, int index);
static void hook_res_load(X86 *c) {              /* BEASTR02 RESLOADRESOURCE, at its RETF 8 */
    uint16_t off = c->r[X86_AX].w, sel = c->r[X86_DX].w;
    if (!sel) return;
    uint16_t h = retf_arg16(c, 10), index = retf_arg16(c, 8);
    int lib = -1;
    for (int i = 0; i < 32; i++) if (open_libs[i].handle == h) lib = open_libs[i].lib;
    if (lib < 0) return;
    uint32_t lin = lin_of(sel, off);
    if (mrd16(lin) != 20) return;                 /* not a bitmap */
    BmpId *e = id_slot(lin);
    e->lin = lin; e->lib = lib; e->index = index; e->fp = fingerprint(lin);
    hd_request(lib, index);
}

/* ---------------------------------------------------------------- 1x bitmaps (decoded) */
typedef struct { uint32_t lin, fp; int w, h; uint8_t *idx, *op; uint32_t used; } Bmp1;
#define B1N 512
static Bmp1 b1[B1N];
static uint32_t tick;

static int decode1(uint32_t lin, Bmp1 *b) {
    const uint8_t *m = W.c->mem;
    int w = mrd16(lin + 2), stride = mrd16(lin + 4), h = mrd16(lin + 6), flags = mrd16(lin + 8);
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) return 0;
    uint32_t data = lin + 20;
    b->w = w; b->h = h;
    b->idx = calloc((size_t)w * h, 1); b->op = calloc((size_t)w * h, 1);
    if (flags & 0x8000) {
        for (int y = 0; y < h; y++) {
            uint32_t o = data + mrd16(data + 2 * y);
            int x = 0;
            for (int guard = 0; guard < 4 * w + 64; guard++) {
                int c = m[o++ & X86_MEM_MASK];
                if (!c) break;
                if (c < 0x80) {                   /* run: colour 0 is a gap */
                    int v = m[o++ & X86_MEM_MASK];
                    for (int i = 0; i < c && x < w; i++, x++) if (v) { b->idx[y * w + x] = (uint8_t)v; b->op[y * w + x] = 1; }
                } else if (c == 0xFF) {           /* long literal: zeros are gaps */
                    int n = m[o++ & X86_MEM_MASK];
                    for (int i = 0; i < n; i++, x++) { int v = m[o++ & X86_MEM_MASK]; if (v && x < w) { b->idx[y * w + x] = (uint8_t)v; b->op[y * w + x] = 1; } }
                } else {                          /* short literal: every byte is drawn */
                    int n = (~c) & 0xFF;
                    for (int i = 0; i < n; i++, x++) { int v = m[o++ & X86_MEM_MASK]; if (x < w) { b->idx[y * w + x] = (uint8_t)v; b->op[y * w + x] = 1; } }
                }
            }
        }
    } else {                                      /* raw, bottom row first */
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) { b->idx[(h - 1 - y) * w + x] = m[(data + (uint32_t)y * stride + x) & X86_MEM_MASK]; b->op[(h - 1 - y) * w + x] = 1; }
    }
    return 1;
}
static Bmp1 *bmp1(uint32_t lin) {
    uint32_t fp = fingerprint(lin);
    int victim = 0;
    for (int i = 0; i < B1N; i++) {
        if (b1[i].lin == lin && b1[i].fp == fp) { b1[i].used = ++tick; return &b1[i]; }
        if (b1[i].used < b1[victim].used) victim = i;
    }
    Bmp1 *b = &b1[victim];
    free(b->idx); free(b->op); memset(b, 0, sizeof *b);
    if (!decode1(lin, b)) return NULL;
    b->lin = lin; b->fp = fp; b->used = ++tick;
    return b;
}

/* ---------------------------------------------------------------- HD images (4x art) */
typedef struct HdImg { int lib, index; volatile int state; int w, h; uint32_t *px; uint32_t used; size_t bytes; } HdImg;
enum { HD_NONE, HD_QUEUED, HD_READY, HD_MISSING };
#define HIN 16384
static HdImg *himg[HIN];
static CRITICAL_SECTION hlock;
static HANDLE hsem;
static int hq[4096], hq_head, hq_tail;
static volatile LONG64 hd_bytes;

static HdImg *himg_get(int lib, int index, int create) {
    uint32_t h = (uint32_t)(lib * 40503 + index) * 2654435761u >> 18;
    for (int i = 0; i < HIN; i++) {
        HdImg **e = &himg[(h + i) & (HIN - 1)];
        if (!*e) {
            if (!create) return NULL;
            *e = calloc(1, sizeof **e); (*e)->lib = lib; (*e)->index = index;
            return *e;
        }
        if ((*e)->lib == lib && (*e)->index == index) return *e;
    }
    return NULL;
}
static void hd_path(char *out, size_t n, int lib, int index) {
    snprintf(out, n, "%s/upscaled/%s/%04d.png", hd.dir, lib_name[lib], index);
    if (hd.modern_help && !strcmp(lib_name[lib], "HELP.BIN") && index == 56 && enh.enabled && enh.modern_keys) {
        char t[800]; snprintf(t, sizeof t, "%s/modern_keys/upscaled/%s/%04d.png", hd.dir, lib_name[lib], index);
        FILE *f = fopen(t, "rb");             /* the relabelled help screen, if kept apart */
        if (f) { fclose(f); snprintf(out, n, "%s", t); }
    }
    const char *ov = getenv("BEAST_HD_OVERLAY");     /* testing: pictures here are used first */
    if (ov) {
        char t[800]; snprintf(t, sizeof t, "%s/%s/%04d.png", ov, lib_name[lib], index);
        FILE *f = fopen(t, "rb");
        if (f) { fclose(f); snprintf(out, n, "%s", t); }
    }
}
static DWORD WINAPI hd_worker(LPVOID p) {
    (void)p;
    for (;;) {
        WaitForSingleObject(hsem, INFINITE);
        EnterCriticalSection(&hlock);
        HdImg *img = NULL;
        if (hq_head != hq_tail) { int k = hq[hq_head]; hq_head = (hq_head + 1) & 4095; img = himg[k]; }
        LeaveCriticalSection(&hlock);
        if (!img) continue;
        char path[800];
        hd_path(path, sizeof path, img->lib, img->index);
        int w, h;
        uint32_t *px = png_read_argb(path, &w, &h);
        if (!px) { img->state = HD_MISSING; continue; }
        for (int i = 0; i < w * h; i++) {          /* premultiply alpha */
            uint32_t c = px[i], a = c >> 24;
            if (a == 255) continue;
            uint32_t r = ((c >> 16) & 255) * a / 255, g = ((c >> 8) & 255) * a / 255, b = (c & 255) * a / 255;
            px[i] = a << 24 | r << 16 | g << 8 | b;
        }
        img->w = w; img->h = h; img->bytes = (size_t)w * h * 4;
        img->px = px;
        InterlockedAdd64(&hd_bytes, (LONG64)img->bytes);
        MemoryBarrier();
        img->state = HD_READY;
    }
    return 0;
}
static void hd_request(int lib, int index) {
    if (!hd.enabled) return;
    EnterCriticalSection(&hlock);
    HdImg *img = himg_get(lib, index, 1);
    if (img && img->state == HD_NONE) {
        uint32_t h = (uint32_t)(lib * 40503 + index) * 2654435761u >> 18;
        int k = -1;
        for (int i = 0; i < HIN; i++) if (himg[(h + i) & (HIN - 1)] == img) { k = (int)((h + i) & (HIN - 1)); break; }
        if (k >= 0 && ((hq_tail + 1) & 4095) != hq_head) {
            img->state = HD_QUEUED;
            hq[hq_tail] = k; hq_tail = (hq_tail + 1) & 4095;
            ReleaseSemaphore(hsem, 1, NULL);
        }
    }
    LeaveCriticalSection(&hlock);
}
/* keep the decoded art under the memory budget: drop what hasn't been drawn for longest */
static void hd_trim(void) {
    size_t budget = (size_t)hd.cache_mb << 20;
    while ((size_t)hd_bytes > budget) {
        HdImg *old = NULL;
        for (int i = 0; i < HIN; i++) {
            HdImg *e = himg[i];
            if (e && e->state == HD_READY && (!old || e->used < old->used)) old = e;
        }
        if (!old || old->used + 2 > tick) break;
        EnterCriticalSection(&hlock);
        free(old->px); old->px = NULL;
        InterlockedAdd64(&hd_bytes, -(LONG64)old->bytes);
        old->state = HD_NONE;
        LeaveCriticalSection(&hlock);
    }
}

/* ---------------------------------------------------------------- library palettes
 * The art was exported with its library's own palette (hd/palettes/<LIB>/palette.bin: 236 RGBX
 * entries for indices 10..245). When the screen's palette differs (fades, flashes, a picture shown
 * with another scene's palette), each 4x4 block is shifted by how its 1x colour differs. */
/* A palette key names the palette a picture's art was exported with: its library's palette.bin, or
 * a scene palette (palette_<n>.bin) listed for it in the library's scene_palettes.txt. */
#define MAXPAL 120
static struct { int lib, pidx; } pkeys[MAXPAL];
static int npkeys;
static uint8_t lib_pal[MAXPAL][256][3];
static int lib_pal_ok[MAXPAL];
static int16_t *scene_pal[MAXLIB];          /* per library: image index -> scene palette (-1 none) */
static int pal_key(int lib, int index) {
    if (!scene_pal[lib]) {
        scene_pal[lib] = malloc(sizeof(int16_t) * 16384);
        for (int i = 0; i < 16384; i++) scene_pal[lib][i] = -1;
        char path[800];
        snprintf(path, sizeof path, "%s/palettes/%s/scene_palettes.txt", hd.dir, lib_name[lib]);
        FILE *f = fopen(path, "r");
        char line[64];
        while (f && fgets(line, sizeof line, f)) {
            int i, q;
            if (line[0] != '#' && sscanf(line, "%d %d", &i, &q) == 2 && i >= 0 && i < 16384) scene_pal[lib][i] = (int16_t)q;
        }
        if (f) fclose(f);
    }
    int pidx = index >= 0 && index < 16384 ? scene_pal[lib][index] : -1;
    for (int k = 0; k < npkeys; k++) if (pkeys[k].lib == lib && pkeys[k].pidx == pidx) return k;
    if (npkeys >= MAXPAL) return -1;
    pkeys[npkeys].lib = lib; pkeys[npkeys].pidx = pidx;
    return npkeys++;
}
static void load_lib_pal(int key) {
    char path[800];
    if (pkeys[key].pidx < 0) snprintf(path, sizeof path, "%s/palettes/%s/palette.bin", hd.dir, lib_name[pkeys[key].lib]);
    else snprintf(path, sizeof path, "%s/palettes/%s/palette_%04d.bin", hd.dir, lib_name[pkeys[key].lib], pkeys[key].pidx);
    FILE *f = fopen(path, "rb");
    if (!f) return;
    uint8_t d[236 * 4];
    if (fread(d, 1, sizeof d, f) == sizeof d) {
        for (int i = 0; i < 236; i++) { lib_pal[key][10 + i][0] = d[4 * i]; lib_pal[key][10 + i][1] = d[4 * i + 1]; lib_pal[key][10 + i][2] = d[4 * i + 2]; }
        lib_pal_ok[key] = 1;
    }
    fclose(f);
}

/* ---------------------------------------------------------------- the temporary buffer, mirrored */
static struct {
    uint32_t data;              /* linear address of the game's buffer pixels */
    int stride, h;              /* in 1x pixels */
    int16_t *m1;                /* predicted 1x pixels (-1 = unknown) */
    int8_t *lib;                /* library of the art in each 4x4 block (-1: colour from the palette) */
    uint32_t *px;               /* 4x pixels, ARGB */
    int cap;
} cb;
static uint64_t st_blits, st_art, st_noart, st_fills, st_frames, st_hdpx, st_fbpx;

static int cb_bind(X86 *c, uint16_t dseg, uint16_t doff) {
    (void)c;
    uint32_t d = lin_of(dseg, doff);
    int stride = mrd16(d + 4), h = mrd16(d + 6);
    uint32_t data = far_lin(d + 0x10);
    if (stride <= 0 || h <= 0 || stride > 2048 || h > 2048 || !data) return 0;
    if (data != cb.data || stride != cb.stride || h != cb.h) {
        int need = stride * h;
        if (need > cb.cap) {
            free(cb.m1); free(cb.px); free(cb.lib);
            cb.m1 = malloc(sizeof(int16_t) * need);
            cb.lib = malloc((size_t)need);
            cb.px = malloc(sizeof(uint32_t) * (size_t)need * S4 * S4);
            cb.cap = need;
        }
        cb.data = data; cb.stride = stride; cb.h = h;
        for (int i = 0; i < need; i++) { cb.m1[i] = -1; cb.lib[i] = -1; }
    }
    return 1;
}
static uint32_t pal_rgb(int v) { return 0xFF000000u | g_syspal[v & 255]; }
static void cb_block(int x, int y, uint32_t argb) {
    uint32_t *p = cb.px + (size_t)y * S4 * cb.stride * S4 + (size_t)x * S4;
    for (int j = 0; j < S4; j++, p += cb.stride * S4) for (int i = 0; i < S4; i++) p[i] = argb;
}

static void hook_compose_begin(X86 *c) {        /* 1:3712: a new rectangle; buffer contents unknown */
    (void)c;
    if (cb.m1) for (int i = 0; i < cb.stride * cb.h; i++) { cb.m1[i] = -1; cb.lib[i] = -1; }
}
static void hook_fill(X86 *c) {                  /* 1:3108 (colour, h, w, y, x, dest far) */
    int colour = arg16(c, 4), h = arg16(c, 6), w = arg16(c, 8), y = arg16(c, 10), x = arg16(c, 12);
    if (!cb_bind(c, arg16(c, 16), arg16(c, 14))) return;
    st_fills++;
    for (int j = y; j < y + h && j < cb.h; j++)
        for (int i = x; i < x + w && i < cb.stride; i++) {
            cb.m1[j * cb.stride + i] = (int16_t)(colour & 255); cb.lib[j * cb.stride + i] = -1;
            cb_block(i, j, pal_rgb(colour));
        }
}
/* the HD art for a bitmap at linear address bl, if known and loaded (wait: block up to ms) */
static HdImg *art_for(uint32_t bl, const Bmp1 *b, int *lib, int wait_ms) {
    BmpId *id = id_slot(bl);
    if (id->lin != bl || id->fp != b->fp) return NULL;
    *lib = pal_key(id->lib, id->index);
    HdImg *e = himg_get(id->lib, id->index, 0);
    if (!e || e->state == HD_NONE) { hd_request(id->lib, id->index); e = himg_get(id->lib, id->index, 0); }
    for (int t = 0; e && e->state == HD_QUEUED && t < wait_ms; t++) Sleep(1);
    if (e && e->state == HD_READY && e->w == b->w * S4 && e->h == b->h * S4) { e->used = tick; return e; }
    return NULL;
}
static void hook_blit(X86 *c) {                  /* 1:1EF0 / 1:2848 / 1:1956 */
    int flags = arg16(c, 4), sy = arg16(c, 6), sx = arg16(c, 8), dy = arg16(c, 10), dx = arg16(c, 12);
    int h = arg16(c, 14), w = arg16(c, 16);
    uint32_t bl = lin_of(arg16(c, 20), arg16(c, 18));
    if (!w || !h || !cb_bind(c, arg16(c, 24), arg16(c, 22))) return;
    Bmp1 *b = bmp1(bl);
    if (!b) return;
    st_blits++;
    int mirror = (flags & 0xFF) != 0;
    if (hd_log > 1) fprintf(stderr, "[hd] blit %dx%d dst %d,%d src %d,%d flags %04X bmp %dx%d\n", w, h, dx, dy, sx, sy, flags, b->w, b->h);
    int lib = -1;
    HdImg *art = art_for(bl, b, &lib, 0);
    if (art) st_art++; else st_noart++;
    for (int j = 0; j < h; j++) {
        int ty = dy + j, by = sy + j;
        if (ty < 0 || ty >= cb.h || by < 0 || by >= b->h) continue;
        for (int i = 0; i < w; i++) {
            int tx = dx + i, bx = mirror ? b->w - 1 - (sx + i) : sx + i;
            if (tx < 0 || tx >= cb.stride || bx < 0 || bx >= b->w) continue;
            int k = ty * cb.stride + tx, op = b->op[by * b->w + bx];
            if (op) cb.m1[k] = b->idx[by * b->w + bx];
            if (art) {
                if (op) cb.lib[k] = (int8_t)lib;
                /* 4x4 block of the art over the buffer (premultiplied "over") */
                uint32_t *d = cb.px + (size_t)ty * S4 * cb.stride * S4 + (size_t)tx * S4;
                for (int v = 0; v < S4; v++, d += cb.stride * S4) {
                    const uint32_t *s = art->px + (size_t)(by * S4 + v) * art->w;
                    for (int u = 0; u < S4; u++) {
                        int ax = mirror ? (bx * S4 + (S4 - 1 - u)) : bx * S4 + u;
                        uint32_t sp = s[ax], a = sp >> 24;
                        if (a == 255) d[u] = sp;
                        else if (a) {
                            uint32_t dp = d[u], ia = 255 - a;
                            uint32_t rb = ((dp & 0xFF00FF) * ia >> 8) & 0xFF00FF, g = ((dp & 0xFF00) * ia >> 8) & 0xFF00;
                            d[u] = 0xFF000000u | ((sp & 0xFFFFFF) + rb + g);
                        }
                    }
                }
            } else if (op) { cb.lib[k] = -1; cb_block(tx, ty, pal_rgb(b->idx[by * b->w + bx])); }
        }
    }
}

/* ---------------------------------------------------------------- the HD screen */
static uint32_t *hs;            /* HW x HH: the art as drawn (uncorrected) */
static uint32_t *out;           /* HW x HH: what is shown */
static int16_t ref[SCREEN_W * SCREEN_H];   /* predicted 1x pixel behind each 4x4 block (-1/-2 none) */
static int8_t slib[SCREEN_W * SCREEN_H];   /* library of the block's art, -1 = from the palette */
static uint8_t dirty[SCREEN_W * SCREEN_H]; /* block must be recomputed for out */
static int16_t shown[SCREEN_W * SCREEN_H]; /* palette-drawn blocks: the index last drawn */

static void put_block(int x, int y, const uint32_t *s, int sstride, int r, int lib) {
    uint32_t *d = hs + (size_t)y * S4 * HW + (size_t)x * S4;
    for (int v = 0; v < S4; v++, s += sstride, d += HW) memcpy(d, s, S4 * 4);
    int i = y * SCREEN_W + x;
    ref[i] = (int16_t)r; slib[i] = (int8_t)lib; dirty[i] = 1;
}

/* called by SetDIBitsToDevice for the screen: screen pixel (dx+i, dy+j) shows DIB pixel
 * (xs+i, top0+j), rows counted from the top of the DIB */
void hd_dib_to_screen(const uint8_t *bits, int dx, int dy, int w, int h, int xs, int top0, Rect16 b) {
    if (!hd.enabled || !hs) return;
    uint32_t lin = (uint32_t)(bits - W.c->mem);
    int ours = lin == cb.data && cb.m1;
    /* a whole bitmap straight to the screen (scene backgrounds at scene start) */
    Bmp1 *bm = NULL; HdImg *art = NULL; int alib = -1;
    if (!ours) {
        BmpId *e = id_slot(lin - 20);
        if (e->lin == lin - 20 && (bm = bmp1(lin - 20)) != NULL && bm->fp == e->fp) art = art_for(lin - 20, bm, &alib, 3000);
        else bm = NULL;
        if (hd_log) fprintf(stderr, "[hd] other DIB at %d,%d %dx%d src %d,%d%s%s\n", dx, dy, w, h, xs, top0,
                            bm ? " (a known bitmap)" : "", art ? " with art" : "");
    }
    for (int j = 0; j < h; j++) {
        int y = dy + j, sy = top0 + j;
        if (y < b.top || y >= b.bottom || y < 0 || y >= SCREEN_H) continue;
        for (int i = 0; i < w; i++) {
            int x = dx + i, sx = xs + i, k = y * SCREEN_W + x;
            if (x < b.left || x >= b.right || x < 0 || x >= SCREEN_W) continue;
            if (ours && sx >= 0 && sx < cb.stride && sy >= 0 && sy < cb.h && cb.m1[sy * cb.stride + sx] >= 0) {
                int c1 = sy * cb.stride + sx;
                put_block(x, y, cb.px + (size_t)sy * S4 * cb.stride * S4 + (size_t)sx * S4, cb.stride * S4, cb.m1[c1], cb.lib[c1]);
            } else if (bm && sx >= 0 && sx < bm->w && sy >= 0 && sy < bm->h) {
                int r = bm->idx[sy * bm->w + sx];
                if (art) put_block(x, y, art->px + (size_t)sy * S4 * art->w + (size_t)sx * S4, art->w, r, alib);
                else { ref[k] = (int16_t)r; slib[k] = -1; dirty[k] = 1; }
            } else { ref[k] = -1; slib[k] = -1; dirty[k] = 1; }
        }
    }
}

/* colour correction per library: a 32x32x32 table of RGB offsets. Each cell's colour is matched
 * to its 4 nearest colours of the art's palette (fixed, computed once); the offset is the weighted
 * mean of how far those palette entries are from the screen's current colours. Smooth in colour,
 * so dithered art stays clean; covers fades, flashes and pictures shown with another palette. */
typedef struct { uint8_t k[4]; uint16_t w[4]; } Near;
static Near *lut_near[MAXPAL];
static int16_t *lut_tab[MAXPAL];
static int lut_valid[MAXPAL], lut_zero[MAXPAL];
static const int16_t *lut(int lib) {
    if (lib < 0 || lib >= npkeys) return NULL;
    if (!lib_pal_ok[lib]) { load_lib_pal(lib); if (!lib_pal_ok[lib]) return NULL; }
    if (!lut_near[lib]) {
        Near *n = lut_near[lib] = malloc(sizeof(Near) * 32768);
        for (int cell = 0; cell < 32768; cell++) {
            int r = ((cell >> 10) & 31) * 8 + 4, g = ((cell >> 5) & 31) * 8 + 4, b = (cell & 31) * 8 + 4;
            int bk[4] = { 0 }; long long bd[4] = { 1LL << 40, 1LL << 40, 1LL << 40, 1LL << 40 };
            for (int c = 10; c <= 245; c++) {
                long dr = r - lib_pal[lib][c][0], dg = g - lib_pal[lib][c][1], db = b - lib_pal[lib][c][2];
                long dd = dr * dr * 3 + dg * dg * 4 + db * db * 2;
                for (int q = 0; q < 4; q++) if (dd < bd[q]) {
                    for (int z = 3; z > q; z--) { bd[z] = bd[z - 1]; bk[z] = bk[z - 1]; }
                    bd[q] = dd; bk[q] = c; break;
                }
            }
            double ws = 0, wv[4];
            for (int q = 0; q < 4; q++) { wv[q] = 1.0 / (1.0 + (double)bd[q]); ws += wv[q]; }
            for (int q = 0; q < 4; q++) { n[cell].k[q] = (uint8_t)bk[q]; n[cell].w[q] = (uint16_t)(65535.0 * wv[q] / ws); }
        }
    }
    if (!lut_valid[lib]) {
        if (!lut_tab[lib]) lut_tab[lib] = malloc(sizeof(int16_t) * 3 * 32768);
        int16_t dl[256][3]; int any = 0;
        for (int c = 0; c < 256; c++) {
            uint32_t p = g_syspal[c];
            dl[c][0] = (int16_t)((int)((p >> 16) & 255) - lib_pal[lib][c][0]);
            dl[c][1] = (int16_t)((int)((p >> 8) & 255) - lib_pal[lib][c][1]);
            dl[c][2] = (int16_t)((int)(p & 255) - lib_pal[lib][c][2]);
            if (c >= 10 && c <= 245 && (dl[c][0] || dl[c][1] || dl[c][2])) any = 1;
        }
        lut_zero[lib] = !any;
        if (any) {
            const Near *n = lut_near[lib];
            int16_t *t = lut_tab[lib];
            for (int cell = 0; cell < 32768; cell++)
                for (int ch = 0; ch < 3; ch++) {
                    long acc = 0;
                    for (int q = 0; q < 4; q++) acc += (long)n[cell].w[q] * dl[n[cell].k[q]][ch];
                    t[3 * cell + ch] = (int16_t)(acc / 65535);
                }
        }
        lut_valid[lib] = 1;
        if (hd_log) {
            int nd = 0, first = -1;
            for (int c = 10; c <= 245; c++) if (dl[c][0] || dl[c][1] || dl[c][2]) { nd++; if (first < 0) first = c; }
            fprintf(stderr, "[hd] frame %llu colour table for %s/%d: %d entries differ", (unsigned long long)st_frames, lib_name[pkeys[lib].lib], pkeys[lib].pidx, nd);
            if (first >= 0) fprintf(stderr, " (first %d: screen %06X art %02X%02X%02X)", first, g_syspal[first], lib_pal[lib][first][0], lib_pal[lib][first][1], lib_pal[lib][first][2]);
            fprintf(stderr, "\n");
        }
    }
    return lut_zero[lib] ? NULL : lut_tab[lib];
}

/* the frame to show: HD pixels where the prediction holds, the original pixel elsewhere */
static uint32_t last_pal[256];
static int dx0, dy0, dx1, dy1;                 /* blocks recomputed in the last frame (1x, exclusive) */
#define TOUCH(x, y) do { if ((x) < dx0) dx0 = (x); if ((y) < dy0) dy0 = (y); if ((x) >= dx1) dx1 = (x) + 1; if ((y) >= dy1) dy1 = (y) + 1; } while (0)
int hd_frame_dirty(int *x0, int *y0, int *x1, int *y1) {
    if (dx1 <= dx0) return 0;
    *x0 = dx0; *y0 = dy0; *x1 = dx1; *y1 = dy1;
    return 1;
}
const uint32_t *hd_frame(void) {
    if (!hs) return NULL;
    dx0 = SCREEN_W; dy0 = SCREEN_H; dx1 = dy1 = 0;
    tick++;
    st_frames++;
    int pal_changed = memcmp(last_pal, g_syspal, sizeof last_pal) != 0;
    if (pal_changed) memcpy(last_pal, g_syspal, sizeof last_pal);
    if (pal_changed) memset(lut_valid, 0, sizeof lut_valid);
    const uint8_t *g = g_screen.px;
    for (int y = 0; y < SCREEN_H; y++)
        for (int x = 0; x < SCREEN_W; x++) {
            int i = y * SCREEN_W + x, v = g[y * g_screen.pitch + x];
            uint32_t *d = out + (size_t)y * S4 * HW + (size_t)x * S4;
            if (ref[i] != v || slib[i] < 0) {           /* from the palette */
                if (ref[i] != v) { st_fbpx++; ref[i] = -2; slib[i] = -1; } else st_hdpx++;
                if (!pal_changed && !dirty[i] && shown[i] == v) continue;
                uint32_t col = (hd_debug && ref[i] == -2) ? 0xFFFF00FFu : pal_rgb(v);
                TOUCH(x, y);
                for (int q = 0; q < S4; q++, d += HW) for (int u = 0; u < S4; u++) d[u] = col;
                shown[i] = (int16_t)v; dirty[i] = 0;
                continue;
            }
            st_hdpx++;
            if (!pal_changed && !dirty[i]) continue;
            dirty[i] = 0; shown[i] = -1;
            TOUCH(x, y);
            int lib = slib[i];
            const int16_t *L = lut(lib);
            const uint32_t *s = hs + (size_t)y * S4 * HW + (size_t)x * S4;
            if (!L) { for (int q = 0; q < S4; q++, s += HW, d += HW) memcpy(d, s, S4 * 4); continue; }
            for (int q = 0; q < S4; q++, s += HW, d += HW)
                for (int u = 0; u < S4; u++) {
                    uint32_t p = s[u];
                    const int16_t *e = L + 3 * (((p >> 19) & 31) << 10 | ((p >> 11) & 31) << 5 | ((p >> 3) & 31));
                    int r = (int)((p >> 16) & 255) + e[0], gg = (int)((p >> 8) & 255) + e[1], bb = (int)(p & 255) + e[2];
                    r = r < 0 ? 0 : r > 255 ? 255 : r; gg = gg < 0 ? 0 : gg > 255 ? 255 : gg; bb = bb < 0 ? 0 : bb > 255 ? 255 : bb;
                    d[u] = 0xFF000000u | (uint32_t)r << 16 | (uint32_t)gg << 8 | (uint32_t)bb;
                }
        }
    hd_trim();
    return out;
}
void hd_frame_size(int *w, int *h) { *w = HW; *h = HH; }

void hd_stats(void) {
    if (!hd.enabled) return;
    fprintf(stderr, "[hd] frames %llu, blits %llu (%llu with art, %llu without), fills %llu; screen pixels HD %.1f%%, "
                    "fallback %.1f%%; art in memory %lld MB\n",
            (unsigned long long)st_frames, (unsigned long long)st_blits, (unsigned long long)st_art,
            (unsigned long long)st_noart, (unsigned long long)st_fills,
            100.0 * st_hdpx / (double)(st_hdpx + st_fbpx + 1), 100.0 * st_fbpx / (double)(st_hdpx + st_fbpx + 1),
            (long long)(hd_bytes >> 20));
}

void hd_init(void) {
    hd_log = getenv("BEAST_HDLOG") ? atoi(getenv("BEAST_HDLOG")) : 0;
    hd_debug = getenv("BEAST_HD_DEBUG") != NULL;
    if (getenv("BEAST_HD")) { hd.enabled = 1; snprintf(hd.dir, sizeof hd.dir, "%s", getenv("BEAST_HD")); }
    if (!hd.enabled) return;
    hs = calloc((size_t)HW * HH, 4);
    out = calloc((size_t)HW * HH, 4);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) { ref[i] = -2; slib[i] = -1; dirty[i] = 1; shown[i] = -1; }
    InitializeCriticalSection(&hlock);
    hsem = CreateSemaphore(NULL, 0, 1 << 20, NULL);
    SYSTEM_INFO si; GetSystemInfo(&si);
    int nt = (int)si.dwNumberOfProcessors - 1;
    if (nt < 1) nt = 1;
    if (nt > 6) nt = 6;
    for (int i = 0; i < nt; i++) CloseHandle(CreateThread(NULL, 0, hd_worker, NULL, 0, NULL));
    win16_add_hook("BEASTR02", 1, 0x13A1, hook_res_open);
    win16_add_hook("BEASTR02", 1, 0x12C5, hook_res_load);
    win16_add_hook("BEASTS02", 1, 0x3712, hook_compose_begin);
    win16_add_hook("BEASTS02", 1, 0x3108, hook_fill);
    win16_add_hook("BEASTS02", 1, 0x1EF0, hook_blit);
    win16_add_hook("BEASTS02", 1, 0x2848, hook_blit);
    win16_add_hook("BEASTS02", 1, 0x1956, hook_blit);
}
