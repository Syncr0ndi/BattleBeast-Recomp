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
#include "../runtime/lz.h"
#include "../runtime/png_write.h"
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
typedef struct Bmp1 { uint32_t lin, fp; int w, h; uint8_t *idx, *op; uint32_t used; } Bmp1;
static int decode1(uint32_t lin, Bmp1 *b);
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
typedef struct { uint32_t lin; int lib, index; uint32_t fp; uint8_t snap[96]; uint8_t *orig; int ow, oh; } BmpId;
#define IDN 8192
static BmpId ids[IDN];

/* a bitmap's pixels: the far pointer at +10h (sprite sets keep them in a block of their own;
 * a loaded resource points right behind its header) */
static uint32_t bmp_data(uint32_t lin) {
    uint32_t d = far_lin(lin + 0x10);
    return d ? d : lin + mrd16(lin);
}
/* header + samples spread over the whole pixel data (two pictures of one size can share their
 * first rows, and the game reuses memory for the next scene's pictures) */
static uint32_t fingerprint(uint32_t lin) {
    const uint8_t *m = W.c->mem;
    uint32_t h = 2166136261u;
#define FP(b) (h = (h ^ (b)) * 16777619u)
    for (int i = 2; i < 10; i++) FP(m[(lin + i) & X86_MEM_MASK]);   /* size and format only: the rest is bookkeeping */
    uint32_t data = bmp_data(lin);
    int stride = mrd16(lin + 4), rows = mrd16(lin + 6);
    if (mrd16(lin + 8) & 0x8000) {               /* run-length rows: the row table and a few rows */
        int n = rows > 1024 ? 1024 : rows;
        for (int i = 0; i < 2 * n; i++) FP(m[(data + i) & X86_MEM_MASK]);
        for (int r = 0; r < 8 && rows; r++) {    /* only bytes inside the picture: up to the next row */
            uint32_t ro = mrd16(data + 2 * (uint32_t)(r * rows / 8)), next = 0xFFFFFFFFu;
            for (int q = 0; q < n; q++) { uint32_t v = mrd16(data + 2 * (uint32_t)q); if (v > ro && v < next) next = v; }
            if (next == 0xFFFFFFFFu) continue;
            uint32_t len = next - ro < 32 ? next - ro : 32;
            for (uint32_t i = 0; i < len; i++) FP(m[(data + ro + i) & X86_MEM_MASK]);
        }
    } else {
        uint32_t n = (uint32_t)stride * rows;
        for (uint32_t k = 0; k < 512 && n; k++) FP(m[(data + (uint32_t)((uint64_t)k * (n - 1) / 511)) & X86_MEM_MASK]);
    }
#undef FP
    return h;
}
/* full pictures as loaded (kept for the session: backgrounds the game paints on, or copies) */
#define MAXORIG 1024
static struct { int lib, index, w, h; uint8_t *idx; } olist[MAXORIG];
static int nol;
/* the same pictures by content (fingerprint), for copies the game makes of loaded bitmaps */
typedef struct { uint32_t fp; int lib, index; } FpId;
#define FPN 32768
static FpId fpids[FPN];
static void fp_put(uint32_t fp, int lib, int index) {
    uint32_t h = (fp * 2654435761u) >> 17;
    for (int i = 0; i < FPN; i++) {
        FpId *e = &fpids[(h + i) & (FPN - 1)];
        if (!e->fp || e->fp == fp) { e->fp = fp; e->lib = lib; e->index = index; return; }
    }
}
static const FpId *fp_get(uint32_t fp) {
    uint32_t h = (fp * 2654435761u) >> 17;
    for (int i = 0; i < FPN; i++) {
        const FpId *e = &fpids[(h + i) & (FPN - 1)];
        if (!e->fp) return NULL;
        if (e->fp == fp) return e;
    }
    return NULL;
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
    uint32_t lin = lin_of(sel, off);
    if (lib < 0) { if (hd_log) fprintf(stderr, "[hd] load %d from unknown handle %04X (%dx%d)\n", index, h, mrd16(lin + 2), mrd16(lin + 6)); return; }
    if (mrd16(lin) != 20) return;                 /* not a bitmap */
    if (hd_log > 1) fprintf(stderr, "[hd] loaded %s %d: %dx%d flags %04X at %06X data %06X\n", lib_name[lib], index,
                            mrd16(lin + 2), mrd16(lin + 6), mrd16(lin + 8), lin, bmp_data(lin));
    BmpId *e = id_slot(lin);
    e->lin = lin; e->lib = lib; e->index = index; e->fp = fingerprint(lin);
    /* full pictures keep their pixels as loaded: the game paints on some of them later (the
     * opening's dripping goo), and those changed pixels must not be covered by the art */
    e->orig = NULL;
    if (!(mrd16(lin + 8) & 0x8000) || (long)mrd16(lin + 2) * mrd16(lin + 6) >= 100000) {   /* plain, or background-sized */
        int k = 0;
        while (k < nol && !(olist[k].lib == lib && olist[k].index == index)) k++;
        if (k == nol && nol < MAXORIG) {
            Bmp1 t; memset(&t, 0, sizeof t);
            if (decode1(lin, &t)) { olist[k].lib = lib; olist[k].index = index; olist[k].w = t.w; olist[k].h = t.h; olist[k].idx = t.idx; free(t.op); nol++; }
        }
        if (k < nol) { e->orig = olist[k].idx; e->ow = olist[k].w; e->oh = olist[k].h; }
    }
    for (int i = 0; i < 96; i++) e->snap[i] = W.c->mem[(lin + i) & X86_MEM_MASK];
    fp_put(e->fp, lib, index);
    hd_request(lib, index);
}

/* ---------------------------------------------------------------- 1x bitmaps (decoded) */

#define B1N 512
static Bmp1 b1[B1N];
static uint32_t tick;

static int decode1(uint32_t lin, Bmp1 *b) {
    const uint8_t *m = W.c->mem;
    int w = mrd16(lin + 2), stride = mrd16(lin + 4), h = mrd16(lin + 6), flags = mrd16(lin + 8);
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) return 0;
    uint32_t data = bmp_data(lin);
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
            for (int x = 0; x < w; x++) {        /* colour 0 is see-through here too */
                uint8_t v = m[(data + (uint32_t)y * stride + x) & X86_MEM_MASK];
                b->idx[(h - 1 - y) * w + x] = v; b->op[(h - 1 - y) * w + x] = v != 0;
            }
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

/* ---------------------------------------------------------------- HD art: the pack
 * hd/pack/<LIBRARY>.pack holds every picture of a library, built once from the PNGs in upscaled/:
 *   "BBHD" u32 version u32 count, then count entries { u64 offset; u32 packed; u32 size }, data.
 * A picture's data (LZ-compressed) unpacks to a block that is used as it is:
 *   u32 w, h, nspans, npix; u32 row[h + 1] (first span of each row); Span sp[nspans]; u32 px[npix]
 * Only visible pixels are kept (premultiplied ARGB, runs of alpha > 0 per row). A picture is
 * unpacked when the game loads it (RESLOADRESOURCE), so it's there before it is first drawn;
 * unpacking runs at memory speed. Pictures not drawn for a while are dropped over the budget and
 * unpacked again if needed. */
typedef struct { uint16_t x0, n; uint32_t p; } Span;
typedef struct HdImg {
    int lib, index, state; uint32_t used; size_t bytes;
    uint8_t *blk; int w, h; const uint32_t *row; const Span *sp; const uint32_t *px;
} HdImg;
enum { HD_NONE, HD_READY, HD_MISSING };
#define HIN 16384
static HdImg *himg[HIN];
static int64_t hd_bytes;
static uint64_t st_loads, st_load_us;

typedef struct { uint64_t off; uint32_t packed, size; } PackEnt;
static struct { HANDLE f; uint32_t count; PackEnt *ent; int tried; } packs[MAXLIB];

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
static int pack_open(int lib) {
    if (packs[lib].tried) return packs[lib].f != NULL;
    packs[lib].tried = 1;
    char path[800];
    snprintf(path, sizeof path, "%s/pack/%s.pack", hd.dir, lib_name[lib]);
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    uint32_t hdr[3]; DWORD got;
    if (!ReadFile(f, hdr, sizeof hdr, &got, NULL) || got != sizeof hdr || memcmp(hdr, "BBHD", 4) || hdr[1] != 1) { CloseHandle(f); return 0; }
    packs[lib].ent = malloc(sizeof(PackEnt) * hdr[2]);
    if (!ReadFile(f, packs[lib].ent, (DWORD)(sizeof(PackEnt) * hdr[2]), &got, NULL)) { CloseHandle(f); return 0; }
    packs[lib].count = hdr[2]; packs[lib].f = f;
    return 1;
}
static void img_free(HdImg *e) {
    if (e->blk) { free(e->blk); hd_bytes -= (int64_t)e->bytes; }
    e->blk = NULL; e->state = HD_NONE;
}
/* unpack a picture now (the game is loading it, or drawing one that was dropped) */
static HdImg *hd_load(int lib, int index) {
    HdImg *e = himg_get(lib, index, 1);
    if (!e || e->state == HD_READY || e->state == HD_MISSING) return e;
    if (!pack_open(lib) || index < 0 || (uint32_t)index >= packs[lib].count || !packs[lib].ent[index].size) { e->state = HD_MISSING; return e; }
    LARGE_INTEGER t0, t1, fq; QueryPerformanceCounter(&t0);
    PackEnt pe = packs[lib].ent[index];
    uint8_t *z = malloc(pe.packed), *blk = malloc(pe.size);
    OVERLAPPED ov = { 0 }; ov.Offset = (DWORD)pe.off; ov.OffsetHigh = (DWORD)(pe.off >> 32);
    DWORD got = 0;
    int ok = z && blk && ReadFile(packs[lib].f, z, pe.packed, &got, &ov) && got == pe.packed && lz_decompress(z, pe.packed, blk, pe.size);
    free(z);
    if (!ok) { free(blk); e->state = HD_MISSING; return e; }
    const uint32_t *hd4 = (const uint32_t *)blk;
    e->w = (int)hd4[0]; e->h = (int)hd4[1];
    e->row = hd4 + 4;
    e->sp = (const Span *)(e->row + e->h + 1);
    e->px = (const uint32_t *)(e->sp + hd4[2]);
    e->blk = blk; e->bytes = pe.size; hd_bytes += (int64_t)pe.size;
    e->state = HD_READY;
    QueryPerformanceCounter(&t1); QueryPerformanceFrequency(&fq);
    st_loads++; st_load_us += (uint64_t)((t1.QuadPart - t0.QuadPart) * 1000000 / fq.QuadPart);
    return e;
}
static void hd_request(int lib, int index) { if (hd.enabled) hd_load(lib, index); }
/* over the memory budget: drop what hasn't been drawn for longest (it unpacks again when needed) */
static void hd_trim(void) {
    size_t budget = (size_t)hd.cache_mb << 20;
    while ((size_t)hd_bytes > budget) {
        HdImg *old = NULL;
        for (int i = 0; i < HIN; i++) {
            HdImg *e = himg[i];
            if (e && e->state == HD_READY && (!old || e->used < old->used)) old = e;
        }
        if (!old || old->used + 2 > tick) break;
        img_free(old);
    }
}
/* the pixel at (x, y) of a picture, 0 where it is transparent */
static uint32_t img_px(const HdImg *a, int x, int y) {
    for (uint32_t s = a->row[y]; s < a->row[y + 1]; s++)
        if ((unsigned)(x - a->sp[s].x0) < a->sp[s].n) return a->px[a->sp[s].p + (x - a->sp[s].x0)];
    return 0;
}

/* ---- building the pack (once, from upscaled/) */
static volatile LONG pb_next, pb_done;
static int pb_total;
static struct { int lib; int index; } *pb_list;
static char (*pb_libs)[16];
static HANDLE *pb_files;
static PackEnt **pb_tabs;
static int64_t *pb_end;
static CRITICAL_SECTION pb_lock;
static const char *pb_dir;
static uint8_t *span_block(const uint32_t *px, int w, int h, size_t *size) {
    uint32_t nsp = 0, npx = 0;
    for (int y = 0; y < h; y++) {
        const uint32_t *r = px + (size_t)y * w;
        for (int x = 0; x < w;) {
            if (!(r[x] >> 24)) { x++; continue; }
            int x0 = x;
            while (x < w && (r[x] >> 24) && x - x0 < 65535) x++;
            nsp++; npx += (uint32_t)(x - x0);
        }
    }
    *size = 16 + 4 * ((size_t)h + 1) + sizeof(Span) * nsp + 4 * (size_t)npx;
    uint8_t *b = malloc(*size);
    if (!b) return NULL;
    uint32_t *hd4 = (uint32_t *)b, *row = hd4 + 4;
    Span *sp = (Span *)(row + h + 1);
    uint32_t *op = (uint32_t *)(sp + nsp);
    hd4[0] = (uint32_t)w; hd4[1] = (uint32_t)h; hd4[2] = nsp; hd4[3] = npx;
    uint32_t si = 0, pi = 0;
    for (int y = 0; y < h; y++) {
        row[y] = si;
        const uint32_t *r = px + (size_t)y * w;
        for (int x = 0; x < w;) {
            if (!(r[x] >> 24)) { x++; continue; }
            int x0 = x;
            while (x < w && (r[x] >> 24) && x - x0 < 65535) x++;
            sp[si].x0 = (uint16_t)x0; sp[si].n = (uint16_t)(x - x0); sp[si].p = pi;
            for (int k = x0; k < x; k++) {           /* premultiplied */
                uint32_t c = r[k], a = c >> 24;
                if (a != 255) c = a << 24 | (((c >> 16) & 255) * a / 255) << 16 | (((c >> 8) & 255) * a / 255) << 8 | ((c & 255) * a / 255);
                op[pi++] = c;
            }
            si++;
        }
    }
    row[h] = si;
    return b;
}
static DWORD WINAPI pb_worker(LPVOID arg) {
    (void)arg;
    for (;;) {
        LONG k = InterlockedIncrement(&pb_next) - 1;
        if (k >= pb_total) return 0;
        int lib = pb_list[k].lib, index = pb_list[k].index;
        char path[800];
        snprintf(path, sizeof path, "%s/upscaled/%s/%04d.png", pb_dir, pb_libs[lib], index);
        int w, h;
        uint32_t *px = png_read_argb(path, &w, &h);
        if (px) {
            size_t size;
            uint8_t *blk = span_block(px, w, h, &size);
            free(px);
            uint8_t *z = blk ? malloc(lz_bound(size)) : NULL;
            if (z) {
                size_t packed = lz_compress(blk, size, z);
                EnterCriticalSection(&pb_lock);
                LARGE_INTEGER at; at.QuadPart = pb_end[lib];
                SetFilePointerEx(pb_files[lib], at, NULL, FILE_BEGIN);
                DWORD put; WriteFile(pb_files[lib], z, (DWORD)packed, &put, NULL);
                pb_tabs[lib][index].off = (uint64_t)pb_end[lib]; pb_tabs[lib][index].packed = (uint32_t)packed; pb_tabs[lib][index].size = (uint32_t)size;
                pb_end[lib] += (int64_t)packed;
                LeaveCriticalSection(&pb_lock);
            }
            free(z); free(blk);
        }
        InterlockedIncrement(&pb_done);
    }
}
/* Build hd/pack/ from hd/upscaled/ (every library folder). progress(done, total) is called
 * from the calling thread about ten times a second. Returns 1 on success. */
int hd_build_pack(const char *dir, void (*progress)(int done, int total)) {
    char path[900];
    snprintf(path, sizeof path, "%s/pack", dir);
    CreateDirectoryA(path, NULL);
    int nl = 0, cap = 1 << 14;
    pb_libs = calloc(MAXLIB, sizeof *pb_libs);
    pb_list = malloc(sizeof *pb_list * cap);
    pb_total = 0;
    int maxidx[MAXLIB] = { 0 };
    WIN32_FIND_DATAA fd;
    snprintf(path, sizeof path, "%s/upscaled/*", dir);
    HANDLE fh = FindFirstFileA(path, &fd);
    if (fh == INVALID_HANDLE_VALUE) return 0;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.' || nl >= MAXLIB) continue;
        snprintf(pb_libs[nl], 16, "%s", fd.cFileName);
        char q[900]; snprintf(q, sizeof q, "%s/upscaled/%s/*.png", dir, fd.cFileName);
        WIN32_FIND_DATAA f2; HANDLE h2 = FindFirstFileA(q, &f2);
        if (h2 != INVALID_HANDLE_VALUE) {
            do {
                int idx = atoi(f2.cFileName);
                if (idx < 0 || idx >= 16384) continue;
                if (pb_total == cap) { cap *= 2; pb_list = realloc(pb_list, sizeof *pb_list * cap); }
                pb_list[pb_total].lib = nl; pb_list[pb_total].index = idx; pb_total++;
                if (idx + 1 > maxidx[nl]) maxidx[nl] = idx + 1;
            } while (FindNextFileA(h2, &f2));
            FindClose(h2);
        }
        nl++;
    } while (FindNextFileA(fh, &fd));
    FindClose(fh);
    pb_files = calloc(nl, sizeof *pb_files); pb_tabs = calloc(nl, sizeof *pb_tabs); pb_end = calloc(nl, sizeof *pb_end);
    for (int l = 0; l < nl; l++) {
        snprintf(path, sizeof path, "%s/pack/%s.tmp", dir, pb_libs[l]);
        pb_files[l] = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (pb_files[l] == INVALID_HANDLE_VALUE) return 0;
        pb_tabs[l] = calloc(maxidx[l] ? maxidx[l] : 1, sizeof(PackEnt));
        pb_end[l] = 12 + (int64_t)sizeof(PackEnt) * maxidx[l];
    }
    InitializeCriticalSection(&pb_lock);
    pb_dir = dir; pb_next = 0; pb_done = 0;
    SYSTEM_INFO si; GetSystemInfo(&si);
    int nt = (int)si.dwNumberOfProcessors;
    if (nt < 1) nt = 1;
    if (nt > 16) nt = 16;
    HANDLE th[16];
    for (int i = 0; i < nt; i++) th[i] = CreateThread(NULL, 0, pb_worker, NULL, 0, NULL);
    while (WaitForMultipleObjects((DWORD)nt, th, TRUE, 100) == WAIT_TIMEOUT) if (progress) progress((int)pb_done, pb_total);
    for (int i = 0; i < nt; i++) CloseHandle(th[i]);
    if (progress) progress(pb_total, pb_total);
    int ok = 1;
    for (int l = 0; l < nl; l++) {
        uint32_t hdr[3]; memcpy(hdr, "BBHD", 4); hdr[1] = 1; hdr[2] = (uint32_t)maxidx[l];
        SetFilePointer(pb_files[l], 0, NULL, FILE_BEGIN);
        DWORD put;
        ok &= WriteFile(pb_files[l], hdr, sizeof hdr, &put, NULL) && WriteFile(pb_files[l], pb_tabs[l], (DWORD)(sizeof(PackEnt) * maxidx[l]), &put, NULL);
        CloseHandle(pb_files[l]);
        char from[900], to[900];
        snprintf(from, sizeof from, "%s/pack/%s.tmp", dir, pb_libs[l]);
        snprintf(to, sizeof to, "%s/pack/%s.pack", dir, pb_libs[l]);
        ok &= MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING) != 0;
        free(pb_tabs[l]);
    }
    DeleteCriticalSection(&pb_lock);
    free(pb_files); free(pb_tabs); free(pb_end); free(pb_list); free(pb_libs);
    return ok;
}
/* 1 if <dir> holds a complete HD texture pack: for every library in palettes/, its palette and a
 * pack file whose header is valid and whose data is all there. Otherwise 0 and why. */
int hd_pack_check(const char *dir, char *why, size_t len) {
    char path[900];
    snprintf(path, sizeof path, "%s/palettes/*", dir);
    WIN32_FIND_DATAA fd; HANDLE fh = FindFirstFileA(path, &fd);
    if (fh == INVALID_HANDLE_VALUE) { snprintf(why, len, "the HD texture pack isn't installed"); return 0; }
    int libs = 0, ok = 1;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.') continue;
        libs++;
        snprintf(path, sizeof path, "%s/palettes/%s/palette.bin", dir, fd.cFileName);
        if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) { snprintf(why, len, "the HD texture pack is incomplete (%s palette)", fd.cFileName); ok = 0; break; }
        snprintf(path, sizeof path, "%s/pack/%s.pack", dir, fd.cFileName);
        HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (f == INVALID_HANDLE_VALUE) { snprintf(why, len, "the HD texture pack is incomplete (%s)", fd.cFileName); ok = 0; break; }
        uint32_t hdr[3]; DWORD got; LARGE_INTEGER size; uint64_t end = 0;
        int good = ReadFile(f, hdr, sizeof hdr, &got, NULL) && got == sizeof hdr && !memcmp(hdr, "BBHD", 4) && hdr[1] == 1 && GetFileSizeEx(f, &size);
        if (good) {
            PackEnt *t = malloc(sizeof(PackEnt) * (hdr[2] ? hdr[2] : 1));
            good = t && ReadFile(f, t, (DWORD)(sizeof(PackEnt) * hdr[2]), &got, NULL) && got == sizeof(PackEnt) * hdr[2];
            for (uint32_t i = 0; good && i < hdr[2]; i++) if (t[i].size && t[i].off + t[i].packed > end) end = t[i].off + t[i].packed;
            good = good && end <= (uint64_t)size.QuadPart;
            free(t);
        }
        CloseHandle(f);
        if (!good) { snprintf(why, len, "the HD texture pack is damaged (%s)", fd.cFileName); ok = 0; break; }
    } while (FindNextFileA(fh, &fd));
    FindClose(fh);
    if (ok && !libs) { snprintf(why, len, "the HD texture pack isn't installed"); ok = 0; }
    return ok;
}
/* 1 if hd/pack/ is missing or older than the newest picture in hd/upscaled/ */
int hd_pack_needed(const char *dir) {
    char path[900];
    snprintf(path, sizeof path, "%s/pack/BATTLE.BIN.pack", dir);
    WIN32_FILE_ATTRIBUTE_DATA pa;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &pa)) return 1;
    snprintf(path, sizeof path, "%s/upscaled/*", dir);
    WIN32_FIND_DATAA fd; HANDLE fh = FindFirstFileA(path, &fd);
    if (fh == INVALID_HANDLE_VALUE) return 0;
    int newer = 0;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.') continue;
        char q[900]; snprintf(q, sizeof q, "%s/upscaled/%s/*.png", dir, fd.cFileName);
        WIN32_FIND_DATAA f2; HANDLE h2 = FindFirstFileA(q, &f2);
        if (h2 == INVALID_HANDLE_VALUE) continue;
        do if (CompareFileTime(&f2.ftLastWriteTime, &pa.ftLastWriteTime) > 0) newer = 1; while (!newer && FindNextFileA(h2, &f2));
        FindClose(h2);
    } while (!newer && FindNextFileA(fh, &fd));
    FindClose(fh);
    return newer;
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
/* the HD art for a bitmap at linear address bl (unpacked now if it isn't in memory) */
static HdImg *art_for(uint32_t bl, const Bmp1 *b, int *lib, const uint8_t **orig) {
    BmpId *id = id_slot(bl);
    int L, I;
    *orig = NULL;
    if (id->lin == bl && id->fp == b->fp) { L = id->lib; I = id->index; }
    else if (id->lin == bl && id->orig && id->ow == b->w && id->oh == b->h) {   /* painted on since */
        L = id->lib; I = id->index; *orig = id->orig;
    }
    else {
        const FpId *f = fp_get(b->fp);          /* a copy of a loaded picture */
        int best = -1, bestn = 0;
        if (!f && b->w * b->h >= 4096) {
            /* a copy with things painted on (the soap opera's TV room): the loaded full picture
             * of the same size that most of its pixels still match */
            for (int k = 0; k < nol; k++) {
                if (olist[k].w != b->w || olist[k].h != b->h) continue;
                int n = 0, total = b->w * b->h;
                for (int q = 0; q < 2048; q++) { int i = (int)((long long)q * (total - 1) / 2047); n += olist[k].idx[i] == b->idx[i]; }
                if (n > bestn) { bestn = n; best = k; }
            }
            if (bestn < 2048 / 2) best = -1;
        }
        if (best >= 0) { L = olist[best].lib; I = olist[best].index; *orig = olist[best].idx; f = NULL; }
        else if (!f) {
            if (hd_log) fprintf(stderr, "[hd] no art: %dx%d bitmap at %06X (data %06X, flags %04X) is unknown; best match %d/2048\n",
                                b->w, b->h, bl, bmp_data(bl), mrd16(bl + 8), bestn);
            static char seen[64][16]; static int nseen;
            char key[16]; snprintf(key, sizeof key, "%dx%d", b->w, b->h);
            int dup = 0; for (int q = 0; q < nseen; q++) dup |= !strcmp(seen[q], key);
            if (getenv("BEAST_HD_DUMPUNKNOWN") && !dup && nseen < 64) {
                fprintf(stderr, "[hd] unknown %s header:", key);
                for (int q = 0; q < 24; q++) fprintf(stderr, " %02X", W.c->mem[(bl + q) & X86_MEM_MASK]);
                fprintf(stderr, "\n");
                strcpy(seen[nseen++], key);
                uint32_t *im = malloc(sizeof(uint32_t) * b->w * b->h);
                for (int q = 0; q < b->w * b->h; q++) im[q] = b->op[q] ? 0xFF000000u | g_syspal[b->idx[q]] : 0xFFFF00FFu;
                char path[300]; snprintf(path, sizeof path, "%s/unknown_%s.png", getenv("BEAST_HD_DUMPUNKNOWN"), key);
                png_write_argb(path, im, b->w, b->h, 1);
                free(im);
            }
            return NULL;
        }
        else { L = f->lib; I = f->index; }
    }
    *lib = pal_key(L, I);
    HdImg *e = hd_load(L, I);
    if (e && e->state == HD_READY && e->w == b->w * S4 && e->h == b->h * S4) { e->used = tick; return e; }
    return NULL;
}
static inline void over(uint32_t *d, uint32_t sp) {      /* premultiplied "over" */
    uint32_t a = sp >> 24;
    if (a == 255) { *d = sp; return; }
    uint32_t dp = *d, ia = 255 - a;
    uint32_t rb = ((dp & 0xFF00FF) * ia >> 8) & 0xFF00FF, g = ((dp & 0xFF00) * ia >> 8) & 0xFF00;
    *d = 0xFF000000u | ((sp & 0xFFFFFF) + rb + g);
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
    const uint8_t *orig;
    HdImg *art = art_for(bl, b, &lib, &orig);
    if (art) st_art++; else st_noart++;
    /* 1x: the predicted pixels */
    for (int j = 0; j < h; j++) {
        int ty = dy + j, by = sy + j;
        if (ty < 0 || ty >= cb.h || by < 0 || by >= b->h) continue;
        for (int i = 0; i < w; i++) {
            int tx = dx + i, bx = mirror ? b->w - 1 - (sx + i) : sx + i;
            if (tx < 0 || tx >= cb.stride || bx < 0 || bx >= b->w) continue;
            int k = ty * cb.stride + tx;
            if (!b->op[by * b->w + bx]) continue;
            int v1 = b->idx[by * b->w + bx];
            /* a picture without art (text the game renders over a copy of the background): where
             * it repeats the pixel already there, the art underneath stays */
            if (!art && cb.m1[k] == v1) continue;
            cb.m1[k] = (int16_t)v1;
            int painted = orig && orig[by * b->w + bx] != b->idx[by * b->w + bx];
            cb.lib[k] = art && !painted ? (int8_t)lib : -1;
            if (!art || painted) cb_block(tx, ty, pal_rgb(b->idx[by * b->w + bx]));
        }
    }
    if (!art) return;
    /* 4x: the visible spans of the art rows, clipped to the rectangle being drawn */
    int W4 = cb.stride * S4;
    int ax0 = mirror ? (b->w - sx - w) * S4 : sx * S4, ax1 = ax0 + w * S4;   /* source columns */
    if (ax0 < 0) ax0 = 0;
    if (ax1 > art->w) ax1 = art->w;
    for (int j = 0; j < h; j++) {
        int ty = dy + j, by = sy + j;
        if (ty < 0 || ty >= cb.h || by < 0 || by >= b->h) continue;
        for (int v = 0; v < S4; v++) {
            int ay = by * S4 + v;
            uint32_t *drow = cb.px + (size_t)(ty * S4 + v) * W4;
            for (uint32_t s = art->row[ay]; s < art->row[ay + 1]; s++) {
                int x0 = art->sp[s].x0, x1 = x0 + art->sp[s].n;
                if (x0 < ax0) x0 = ax0;
                if (x1 > ax1) x1 = ax1;
                const uint32_t *src = art->px + art->sp[s].p - art->sp[s].x0;
                for (int ax = x0; ax < x1; ax++) {
                    /* destination column: dx*4 + offset of ax within the source columns */
                    int tx4 = mirror ? dx * S4 + ((b->w - sx) * S4 - 1 - ax) : dx * S4 + (ax - sx * S4);
                    if (tx4 < 0 || tx4 >= W4) continue;
                    if (orig && orig[by * b->w + (ax >> 2)] != b->idx[by * b->w + (ax >> 2)]) continue;
                    over(drow + tx4, src[ax]);
                }
            }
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
    Bmp1 *bm = NULL; HdImg *art = NULL; int alib = -1; const uint8_t *borig = NULL;
    if (!ours) {
        /* a bitmap header right in front of the pixels: one of the game's pictures */
        if (mrd16(lin - 20) == 20 && far_lin(lin - 20 + 0x10) == lin && (bm = bmp1(lin - 20)) != NULL) {
            art = art_for(lin - 20, bm, &alib, &borig);
            if (!art) bm = NULL;
        }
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
                if (art && !(borig && borig[sy * bm->w + sx] != r)) {
                    uint32_t blk4[S4 * S4];
                    for (int v = 0; v < S4; v++) for (int u = 0; u < S4; u++) {
                        uint32_t q = img_px(art, sx * S4 + u, sy * S4 + v);
                        blk4[v * S4 + u] = (q >> 24) == 255 ? q : 0xFF000000u | q;
                    }
                    put_block(x, y, blk4, S4, r, alib);
                }
                else { ref[k] = (int16_t)r; slib[k] = -1; dirty[k] = 1; }
            }
            /* any other DIB (a saved copy of the screen put back, say): leave the block as it is;
             * before the frame is shown, pixels it really changed fall back to the original */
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
static int same_colour(uint32_t a, uint32_t b) {     /* equal, or a near-duplicate palette entry */
    int dr = (int)((a >> 16) & 255) - (int)((b >> 16) & 255), dg = (int)((a >> 8) & 255) - (int)((b >> 8) & 255), db = (int)(a & 255) - (int)(b & 255);
    return dr * dr + dg * dg + db * db <= 3 * 10 * 10;
}
static uint32_t last_pal[256];
static int dx0, dy0, dx1, dy1;                 /* blocks recomputed in the last frame (1x, exclusive) */
#define TOUCH(x, y) do { if ((x) < dx0) dx0 = (x); if ((y) < dy0) dy0 = (y); if ((x) >= dx1) dx1 = (x) + 1; if ((y) >= dy1) dy1 = (y) + 1; } while (0)
int hd_frame_dirty(int *x0, int *y0, int *x1, int *y1) {
    if (dx1 <= dx0) return 0;
    *x0 = dx0; *y0 = dy0; *x1 = dx1; *y1 = dy1;
    return 1;
}
static int frame_fb;
int hd_last_fallback(void) { return frame_fb; }      /* screen pixels drawn from the original */
const uint32_t *hd_frame(void) {
    if (!hs) return NULL;
    frame_fb = 0;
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
            /* the same colour under another palette index counts as unchanged (the game copies
             * screen areas through memory bitmaps, e.g. to draw text, and the indices can move) */
            if (ref[i] >= 0 && ref[i] != v && same_colour(g_syspal[ref[i]], g_syspal[v])) ref[i] = (int16_t)v;
            /* the screen differs from what the block shows: the original pixel, for as long as it
             * differs (the block keeps its art: when the screen matches it again, it shows again) */
            int fb = ref[i] != v;
            if (fb || slib[i] < 0) {                    /* from the palette */
                if (fb) { st_fbpx++; frame_fb++; } else st_hdpx++;
                if (!pal_changed && !dirty[i] && shown[i] == v) continue;
                uint32_t col = (hd_debug && fb) ? 0xFFFF00FFu : pal_rgb(v);
                TOUCH(x, y);
                for (int q = 0; q < S4; q++, d += HW) for (int u = 0; u < S4; u++) d[u] = col;
                shown[i] = (int16_t)v; dirty[i] = 0;
                continue;
            }
            st_hdpx++;
            if (!pal_changed && !dirty[i] && shown[i] < 0) continue;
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
    if (getenv("BEAST_HD_PEEK")) {               /* x0 y0 x1 y1: why pixels there fall back */
        int x0, y0, x1, y1;
        if (sscanf(getenv("BEAST_HD_PEEK"), "%d %d %d %d", &x0, &y0, &x1, &y1) == 4)
            for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
                int i = y * SCREEN_W + x, v = g_screen.px[y * g_screen.pitch + x];
                fprintf(stderr, "[hd] peek %d,%d screen %d (%06X) ref %d (%06X) slib %d\n", x, y, v, g_syspal[v], ref[i], ref[i] >= 0 ? g_syspal[ref[i]] : 0, slib[i]);
            }
    }
    fprintf(stderr, "[hd] frames %llu, blits %llu (%llu with art, %llu without), fills %llu; screen pixels HD %.1f%%, "
                    "fallback %.1f%%; art in memory %lld MB; %llu pictures unpacked in %.0f ms\n",
            (unsigned long long)st_frames, (unsigned long long)st_blits, (unsigned long long)st_art,
            (unsigned long long)st_noart, (unsigned long long)st_fills,
            100.0 * st_hdpx / (double)(st_hdpx + st_fbpx + 1), 100.0 * st_fbpx / (double)(st_hdpx + st_fbpx + 1),
            (long long)(hd_bytes >> 20), (unsigned long long)st_loads, st_load_us / 1000.0);
}

static void probe_key(X86 *c) { (void)c; fprintf(stderr, "[hd] probe RESLOADKEYRESOURCE\n"); }
static void probe_expand(X86 *c) { (void)c; fprintf(stderr, "[hd] probe RESEXPANDBITMAP\n"); }
static void probe_copy(X86 *c) { (void)c; fprintf(stderr, "[hd] probe RESCOPYRESOURCE\n"); }
static void probe_load(X86 *c) { (void)c; fprintf(stderr, "[hd] probe RESLOADRESOURCE\n"); }
void hd_init(void) {
    hd_log = getenv("BEAST_HDLOG") ? atoi(getenv("BEAST_HDLOG")) : 0;
    hd_debug = getenv("BEAST_HD_DEBUG") != NULL;
    if (getenv("BEAST_HD")) { hd.enabled = 1; snprintf(hd.dir, sizeof hd.dir, "%s", getenv("BEAST_HD")); }
    if (!hd.enabled) return;
    hs = calloc((size_t)HW * HH, 4);
    out = calloc((size_t)HW * HH, 4);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) { ref[i] = -2; slib[i] = -1; dirty[i] = 1; shown[i] = -1; }
    if (getenv("BEAST_HD_PROBE")) {
        win16_add_hook("BEASTR02", 1, 0x0F52, probe_key);
        win16_add_hook("BEASTR02", 1, 0x0D82, probe_expand);
        win16_add_hook("BEASTR02", 1, 0x0BB8, probe_copy);
        win16_add_hook("BEASTR02", 1, 0x10E6, probe_load);
    }
    win16_add_hook("BEASTR02", 1, 0x13A1, hook_res_open);
    win16_add_hook("BEASTR02", 1, 0x12C5, hook_res_load);
    win16_add_hook("BEASTS02", 1, 0x3712, hook_compose_begin);
    win16_add_hook("BEASTS02", 1, 0x3108, hook_fill);
    win16_add_hook("BEASTS02", 1, 0x1EF0, hook_blit);
    win16_add_hook("BEASTS02", 1, 0x2848, hook_blit);
    win16_add_hook("BEASTS02", 1, 0x1956, hook_blit);
}
