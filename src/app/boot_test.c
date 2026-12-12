/* Headless boot test: loads the game's modules from a folder (or an .iso) and runs them under the
 * interpreter until the program exits or reaches something not implemented yet.
 *
 *   beast_boot_test <game folder | disc.iso>
 *   beast_boot_test --iso-list <disc.iso> [dir]
 *
 * Environment: BEAST_APITRACE=1 (log every Windows call), BEAST_LOADTRACE=1 (module layout).
 */
#include "gdi.h"
#include "iso9660.h"
#include "png_write.h"
#include "png_read.h"
#include "recomp.h"
#include "u8file.h"
#include "win16.h"
#include "x86.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *shots_dir;
static int shot_every = 30;
static unsigned shot_n;
static uint32_t frame_digest;
static unsigned max_frames;
static X86 *cpu;
static int frame_log;
static unsigned input_t0;
extern unsigned host_time_ms(void);

/* headless presentation: digest of every frame, PNG every N frames */
static void present(void) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) h = (h ^ g_screen.px[i]) * 16777619u;
    for (int i = 0; i < 256; i++) h = (h ^ g_syspal[i]) * 16777619u;
    frame_digest = h;
    if (getenv("BEAST_DIGESTS") && g_frames % 25 == 0)
        printf("frame %5u digest %08X insns %llu interp %llu\n", g_frames, h, (unsigned long long)cpu->insns,
               (unsigned long long)cpu->interp_insns);
    if (frame_log) {        /* BEAST_FRAMELOG=1 [BEAST_FRAMELOG_RECT="x0 y0 x1 y1"]: game time of every frame */
        static int rx0 = 0, ry0 = 0, rx1 = SCREEN_W, ry1 = SCREEN_H, rinit;
        if (!rinit) { rinit = 1; const char *r = getenv("BEAST_FRAMELOG_RECT"); if (r) sscanf(r, "%d %d %d %d", &rx0, &ry0, &rx1, &ry1); }
        uint32_t rh = 2166136261u;
        for (int y = ry0; y < ry1; y++) for (int x = rx0; x < rx1; x++) rh = (rh ^ g_screen.px[y * SCREEN_W + x]) * 16777619u;
        printf("F %u %u %08X %08X\n", g_frames, host_time_ms() - input_t0, h, rh);
    }
    if (max_frames && g_frames + 1 >= max_frames) cpu->stop = 1;
    if (hd.enabled) {       /* BEAST_HD=<hd folder> [BEAST_HD_SHOTS=dir]: HD frames, half size */
        const uint32_t *f = hd_frame();
        static unsigned hn;
        const char *hdir = getenv("BEAST_HD_SHOTS");
        if (getenv("BEAST_HD_SURVEY")) printf("S %u %u %d\n", g_frames, host_time_ms() - input_t0, hd_last_fallback());
        if (f && hdir && (hn++ % (unsigned)shot_every) == 0) {
            int fw, fh; hd_frame_size(&fw, &fh);
            static uint32_t half[1280 * 960];
            for (int y = 0; y < fh / 2; y++) for (int x = 0; x < fw / 2; x++) {
                const uint32_t *p = f + (size_t)(2 * y) * fw + 2 * x;
                uint32_t a = p[0], b = p[1], c = p[fw], d = p[fw + 1];
                uint32_t rb = ((a & 0xFF00FF) + (b & 0xFF00FF) + (c & 0xFF00FF) + (d & 0xFF00FF)) >> 2 & 0xFF00FF;
                uint32_t g = ((a & 0xFF00) + (b & 0xFF00) + (c & 0xFF00) + (d & 0xFF00)) >> 2 & 0xFF00;
                half[y * (fw / 2) + x] = 0xFF000000u | rb | g;
            }
            char path[600];
            snprintf(path, sizeof path, "%s/hd_%05u.png", hdir, g_frames);
            png_write_argb(path, half, fw / 2, fh / 2, 1);
        }
    }
    if (shots_dir && (shot_n++ % (unsigned)shot_every) == 0) {
        static uint32_t argb[SCREEN_W * SCREEN_H];
        for (int i = 0; i < SCREEN_W * SCREEN_H; i++) argb[i] = 0xFF000000u | g_syspal[g_screen.px[i]];
        char path[600];
        snprintf(path, sizeof path, "%s/frame_%05u.png", shots_dir, g_frames);
        png_write_argb(path, argb, SCREEN_W, SCREEN_H, 1);
    }
}

/* BEAST_LZWDUMP=dir: dump inputs and output of the Resource library's image decoder (Hippo Hop's JUNGR02 1:265A .. 1:26D1;
 * the addresses differ in BEASTR02 and must be found again before use)
 * for checking the interpreter against tools/debug/lzw_ref.py */
static const char *lzw_dir;
static int lzw_n;
static uint32_t lzw_dst, lzw_outsize;
static uint16_t lzw_cs;
static void dumpf(const char *name, int n, const void *p, size_t len) {
    char path[600];
    snprintf(path, sizeof path, "%s/%03d_%s.bin", lzw_dir, n, name);
    FILE *f = fopen(path, "wb");
    if (f) { fwrite(p, 1, len, f); fclose(f); }
}
static void on_brk(X86 *c) {
    static int calls;
    if (c->ip == 0x265A) {
        calls++;
        if (getenv("BEAST_LZWLOG"))
            fprintf(stderr, "[lzw] call %d len %u out %u frame %u\n", calls, rd32(c, X86_SS, (uint16_t)(SP_ + 2)),
                    rd32(c, X86_SS, (uint16_t)(SP_ + 6)), g_frames);
    }
    if (lzw_n >= 400 || (getenv("BEAST_LZWSKIP") && calls <= atoi(getenv("BEAST_LZWSKIP")))) return;
    if (c->ip == 0x265A) {
        uint16_t sp = SP_;
        uint32_t len = rd32(c, X86_SS, (uint16_t)(sp + 2)), outsize = rd32(c, X86_SS, (uint16_t)(sp + 6));
        uint32_t src = rd32(c, X86_SS, (uint16_t)(sp + 10)), dst = rd32(c, X86_SS, (uint16_t)(sp + 14));
        uint16_t st = rd16(c, X86_SS, (uint16_t)(sp + 18));
        lzw_dst = dst; lzw_outsize = outsize;
        dumpf("in", lzw_n, x86_farptr(c, src), len);
        dumpf("state", lzw_n, c->mem + x86_lin(c, X86_DS, st), 0x40);
        uint16_t gs = rd16(c, X86_DS, (uint16_t)(st + 2));
        dumpf("gs", lzw_n, c->mem + x86_sel_base(c, gs), 0x10000);
        uint32_t meta[3] = { len, outsize, (uint32_t)(int32_t)(int16_t)0 };
        dumpf("meta", lzw_n, meta, sizeof meta);
    } else if (c->ip == 0x26D1 && lzw_outsize) {
        dumpf("out", lzw_n, x86_farptr(c, lzw_dst), lzw_outsize);
        lzw_n++; lzw_outsize = 0;
    }
}

/* BEAST_WAV=file.wav: record everything the game sends to waveOut (format of the first buffer) */
extern void (*mm_wave_sink)(const uint8_t *data, uint32_t bytes, int rate, int channels, int bits);
static FILE *wav_f;
static uint32_t wav_bytes;
static int wav_rate, wav_ch, wav_bits;
static void wav_header(void) {
    uint8_t h[44];
    uint32_t v;
    memcpy(h, "RIFF", 4); v = 36 + wav_bytes; memcpy(h + 4, &v, 4); memcpy(h + 8, "WAVEfmt ", 8);
    v = 16; memcpy(h + 16, &v, 4);
    uint16_t s = 1; memcpy(h + 20, &s, 2); s = (uint16_t)wav_ch; memcpy(h + 22, &s, 2);
    v = (uint32_t)wav_rate; memcpy(h + 24, &v, 4); v = (uint32_t)(wav_rate * wav_ch * wav_bits / 8); memcpy(h + 28, &v, 4);
    s = (uint16_t)(wav_ch * wav_bits / 8); memcpy(h + 32, &s, 2); s = (uint16_t)wav_bits; memcpy(h + 34, &s, 2);
    memcpy(h + 36, "data", 4); memcpy(h + 40, &wav_bytes, 4);
    fseek(wav_f, 0, SEEK_SET); fwrite(h, 1, 44, wav_f); fseek(wav_f, 0, SEEK_END);
}
static void wav_sink(const uint8_t *d, uint32_t n, int rate, int ch, int bits) {
    if (!wav_rate) { wav_rate = rate; wav_ch = ch; wav_bits = bits; wav_header(); }
    if (rate != wav_rate || ch != wav_ch || bits != wav_bits) return;
    fwrite(d, 1, n, wav_f); wav_bytes += n; wav_header();
}

static void list_cb(void *ctx, const char *name, uint32_t size, int is_dir) {
    (void)ctx;
    printf("%-14s %10u %s\n", name, size, is_dir ? "<DIR>" : "");
}

/* BEAST_DETERMINISTIC=1: every clock the game reads is derived from the instruction count, so
 * runs are repeatable (interpreter vs recompiled code must then match frame for frame) */
extern unsigned (*host_virtual_clock)(void);
static unsigned virtual_clock(void) { return (unsigned)(cpu->insns / 50000); }

/* BEAST_INPUT="ms:click x y; ms:down VK; ms:up VK; ms:key VK; ms:close" scripted input, delivered from
 * PeekMessage (the pump hook) when the game clock (virtual in deterministic mode) passes ms */
extern unsigned host_time_ms(void);
static const char *input_script;
static unsigned input_t0;
static unsigned input_next;      /* time of the next event (parsed once) */
/* BEAST_STOP_MS=n: stop after n ms of game time; BEAST_CHECK_MS=n: print a checkpoint (screen
 * digest, instruction count) every n ms of game time, even when the picture doesn't change */
static unsigned stop_ms, check_ms, next_check;
static void pump(void) {
    unsigned now = host_time_ms() - input_t0;
    if (check_ms && now >= next_check) {
        uint32_t h = 2166136261u;
        for (int i = 0; i < SCREEN_W * SCREEN_H; i++) h = (h ^ g_screen.px[i]) * 16777619u;
        for (int i = 0; i < 256; i++) h = (h ^ g_syspal[i]) * 16777619u;
        printf("t %7u screen %08X frames %u insns %llu interp %llu\n", next_check, h, g_frames,
               (unsigned long long)cpu->insns, (unsigned long long)cpu->interp_insns);
        next_check += check_ms;
    }
    if (stop_ms && now >= stop_ms) cpu->stop = 1;
    if (now < input_next) return;
    while (input_script && *input_script) {
        unsigned ms; int x = 0, y = 0, used = 0, extra = 0; char cmd[16];
        if (sscanf(input_script, " %u:%15s%n", &ms, cmd, &used) < 2) { input_script = NULL; return; }
        if (now < ms) { input_next = ms; return; }
        const char *p = input_script + used;
        if (!strcmp(cmd, "click") || !strcmp(cmd, "move") || !strcmp(cmd, "pad")) sscanf(p, " %d %d%n", &x, &y, &extra);
        else sscanf(p, " %d%n", &x, &extra);
        p += extra;
        if (frame_log) printf("I %u %s %d\n", now, cmd, x);
        if (!strcmp(cmd, "move")) user_input_mouse(x, y, 0, 0);
        else if (!strcmp(cmd, "click")) { user_input_mouse(x, y, 0, 0); user_input_mouse(x, y, 1, 0); user_input_mouse(x, y, 0, 1); }
        else if (!strcmp(cmd, "down")) enh_key(x, 1, 0);
        else if (!strcmp(cmd, "up")) enh_key(x, 0, 0);
        else if (!strcmp(cmd, "key")) { enh_key(x, 1, 0); enh_key(x, 0, 0); }
        else if (!strcmp(cmd, "pad")) enh_pad(x, (unsigned)y);         /* pad <0|1> <action bits, decimal> */
        else if (!strcmp(cmd, "close")) { printf("close requested at %u ms\n", now); user_request_close(); }
        while (*p == ' ' || *p == ';') p++;
        input_script = p;
    }
}

/* BEAST_EXTRACT=<out dir> BEAST_EXTRACT_FILES="A.BIN B.BIN": dump every resource of the game's
 * resource libraries, loaded through the game's own Resource library (RESOPENFILE,
 * RESLOADRESOURCE, which also expands bitmaps), as <out>/<FILE>/<index>_t<type>.bin, plus the
 * library palette (RESLOADPALETTE) as <out>/<FILE>/palette.bin. The output is game data: it stays
 * on the player's machine. */
static uint16_t ex_stack;
static uint32_t ex_call(NEMod *m, const char *name, const uint16_t *args, int n) {
    uint32_t fp = ne_proc_by_name(m, name);
    if (!fp) { fprintf(stderr, "extract: %s.%s not found\n", m->name, name); exit(1); }
    x86_load_seg(cpu, X86_SS, ex_stack);
    cpu->r[X86_SP].w = 0x7FF0;
    return win16_callback(fp, args, n);
}
static void ex_write(const char *path, uint32_t lin, uint32_t n) {
    FILE *f = u8fopen(path, "wb");
    if (!f) { fprintf(stderr, "extract: can't write %s\n", path); return; }
    fwrite(cpu->mem + (lin & X86_MEM_MASK), 1, n, f);
    fclose(f);
}
static int extract_resources(const char *out, const char *files) {
    NEMod *r = win16_find_module("BEASTR02"), *u = win16_find_module("BEASTU02");
    if (!r || !u || !files) { fprintf(stderr, "extract: need BEASTR02/BEASTU02 and BEAST_EXTRACT_FILES\n"); return 1; }
    ex_stack = global_alloc(0, 0x8000);
    uint16_t scratch = global_alloc(0, 0x1000);          /* name string, size out, palette */
    uint32_t sb = global_base(scratch);
    u8mkdir(out);
    char name[64];
    for (const char *p = files; sscanf(p, " %63s", name) == 1; ) {
        p = strstr(p, name) + strlen(name);
        char dos[100]; snprintf(dos, sizeof dos, "C:\\BEAST\\%s", name);
        memcpy(cpu->mem + sb, dos, strlen(dos) + 1);
        uint16_t a_open[] = { scratch, 0, 0 };                     /* name far ptr, mmio flags (read) */
        uint16_t h = (uint16_t)ex_call(r, "RESOPENFILE", a_open, 3);
        if (!h) { fprintf(stderr, "extract: can't open %s\n", name); continue; }
        uint16_t a_cnt[] = { h, 0, 0 };
        unsigned count = ex_call(r, "RESCOUNTRESOURCES", a_cnt, 3) & 0xFFFF;
        char dir[400]; snprintf(dir, sizeof dir, "%s/%s", out, name); u8mkdir(dir);
        char path[500];
        uint16_t a_pal[] = { h, scratch, 0x100 };
        memset(cpu->mem + sb + 0x100, 0, 0x800);
        uint32_t pr = ex_call(r, "RESLOADPALETTE", a_pal, 3);
        snprintf(path, sizeof path, "%s/palette.bin", dir); ex_write(path, sb + 0x100, 0x800);
        printf("%s: %u resources, palette call %08X\n", name, count, pr);
        unsigned saved = 0;
        for (unsigned i = 0; i < count; i++) {
            uint16_t a_t[] = { h, (uint16_t)i };
            unsigned type = ex_call(r, "RESGETTYPE", a_t, 2) & 0xFFFF;
            uint32_t size = ex_call(r, "RESGETSIZE", a_t, 2);
            if (type >= 8 && type <= 16) {                 /* left in the file: RESLOADRESOURCE gives its offset */
                uint16_t a_off[] = { h, (uint16_t)i, 0, 0 };
                uint32_t at = ex_call(r, "RESLOADRESOURCE", a_off, 4);
                printf("  %4u type %2u size %8u (in the file at %u)\n", i, type, size, at);
                if (type == 12 && size <= 0x800) {         /* a scene palette: RESREADDATA it */
                    uint16_t a_rd[] = { h, (uint16_t)(size >> 16), (uint16_t)size, scratch, 0x800, (uint16_t)(at >> 16), (uint16_t)at };
                    memset(cpu->mem + sb + 0x800, 0, 0x800);
                    uint32_t rr = ex_call(r, "RESREADDATA", a_rd, 7);
                    if (rr) { snprintf(path, sizeof path, "%s/%04u_t12.bin", dir, i); ex_write(path, sb + 0x800, size); }
                    else printf("  (RESREADDATA failed)\n");
                }
                continue;
            }
            uint16_t a_ld[] = { h, (uint16_t)i, scratch, 0x10 };
            uint32_t fp = ex_call(r, "RESLOADRESOURCE", a_ld, 4);
            if (!fp) { printf("  %4u type %2u size %8u: load failed\n", i, type, size); continue; }
            uint16_t sel = (uint16_t)(fp >> 16), off = (uint16_t)fp;
            uint16_t hb = global_handle(sel);
            uint32_t base = x86_sel_base(cpu, sel) + off;
            uint32_t n = hb ? global_size(hb) - (base - global_base(hb)) : size;
            snprintf(path, sizeof path, "%s/%04u_t%02u.bin", dir, i, type);
            ex_write(path, base, n);
            printf("  %4u type %2u size %8u -> %u bytes\n", i, type, size, n);
            uint16_t a_free[] = { sel, off };
            ex_call(u, "WINFREE", a_free, 2);
            saved++;
        }
        uint16_t a_close[] = { h };
        ex_call(r, "RESCLOSEFILE", a_close, 1);
        printf("%s: %u saved\n", name, saved);
    }
    return 0;
}

static void pack_progress(int done, int total) { printf("\r%d / %d", done, total); fflush(stdout); }

int main(int argc, char **argv) {
    if (argc >= 3 && !strcmp(argv[1], "--iso-list")) {
        Iso iso;
        if (iso_open(&iso, argv[2])) { fprintf(stderr, "can't open ISO %s\n", argv[2]); return 1; }
        printf("volume: %s\n", iso.volume);
        int rc = iso_list(&iso, argc > 3 ? argv[3] : "", list_cb, NULL);
        iso_close(&iso);
        return rc ? 1 : 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "--hd-pack")) {        /* build <hd>/pack from <hd>/upscaled */
        clock_t t = clock();
        int ok = hd_build_pack(argv[2], pack_progress);
        printf("\npack %s in %.1f s\n", ok ? "built" : "FAILED", (double)(clock() - t) / CLOCKS_PER_SEC);
        return ok ? 0 : 1;
    }
    if (argc >= 4 && !strcmp(argv[1], "--png-roundtrip")) {   /* decoder check: read a PNG, write it back */
        int w, h;
        uint32_t *px = png_read_argb(argv[2], &w, &h);
        if (!px) { fprintf(stderr, "can't read %s\n", argv[2]); return 1; }
        return png_write_argb(argv[3], px, w, h, 1) ? 0 : 1;
    }
    if (argc < 2) { fprintf(stderr, "usage: %s <game folder>\n", argv[0]); return 2; }

    X86 *c = calloc(1, sizeof *c);
    c->mem = calloc(1, X86_MEM_SIZE);
    c->ldt = calloc(X86_LDT_SIZE, sizeof(X86Desc));
    if (!c->mem || !c->ldt) { fprintf(stderr, "out of memory\n"); return 1; }
    x87_init(c);
    x86_watch_setup();
    cpu = c;
    if (getenv("BEAST_DETERMINISTIC")) host_virtual_clock = virtual_clock;
    if (getenv("BEAST_FRAMES")) max_frames = (unsigned)atoi(getenv("BEAST_FRAMES"));
    frame_log = getenv("BEAST_FRAMELOG") != NULL;
    if (getenv("BEAST_GAMESPEED")) host_game_speed = atof(getenv("BEAST_GAMESPEED"));
    c->cycles = 20000;

    win16_init(c, argv[1]);
    shots_dir = getenv("BEAST_SHOTS");
    if (getenv("BEAST_SHOT_EVERY")) shot_every = atoi(getenv("BEAST_SHOT_EVERY"));
    if (shots_dir) u8mkdir(shots_dir);
    user_host.present = present;
    input_script = getenv("BEAST_INPUT");
    if (getenv("BEAST_STOP_MS")) stop_ms = (unsigned)atoi(getenv("BEAST_STOP_MS"));
    if (getenv("BEAST_CHECK_MS")) check_ms = next_check = (unsigned)atoi(getenv("BEAST_CHECK_MS"));
    setvbuf(stdout, NULL, _IONBF, 0);      /* checkpoints survive a killed run */
    user_host.pump = pump; input_t0 = host_time_ms();
    char wdir[600];
    snprintf(wdir, sizeof wdir, "%s/windows", argv[1]);
    u8mkdir(wdir);

    NEMod *exe = ne_load(W16_GAME_EXE);
    if (!exe) { fprintf(stderr, "can't load " W16_GAME_EXE " from %s\n", argv[1]); return 1; }
    printf("modules loaded: %d\n", W.nmods);
    for (int i = 0; i < W.nmods; i++)
        printf("  %-9s %s hinst %04X%s\n", W.mods[i]->name, W.mods[i]->is_system ? "system" : W.mods[i]->file,
               W.mods[i]->hinst, W.mods[i]->is_dll ? "" : " (exe)");
    if (getenv("BEAST_WAV") && (wav_f = fopen(getenv("BEAST_WAV"), "wb"))) mm_wave_sink = wav_sink;
    clock_t t0 = clock();
    lzw_dir = getenv("BEAST_LZWDUMP");
    if (lzw_dir) {
        NEMod *r = win16_find_module("BEASTR02");
        u8mkdir(lzw_dir);
        lzw_cs = r->seg[1].sel;
        c->brk[0] = ((uint32_t)lzw_cs << 16) | 0x265A;
        c->brk[1] = ((uint32_t)lzw_cs << 16) | 0x26D1;
        c->nbrk = 2; c->on_brk = on_brk;
    }
    {
        char err[4096];
        if (!recomp_prepare(c, err, sizeof err)) { fprintf(stderr, "recompiler: %s\n", err); return 1; }
    }
    if (ne_init_dlls()) return 1;
    printf("DLLs initialised\n");
    if (getenv("BEAST_EXTRACT")) return extract_resources(getenv("BEAST_EXTRACT"), getenv("BEAST_EXTRACT_FILES"));
    /* same command line as the original installer's program icon */
    ne_start_exe(exe, W16_GAME_CMDLINE);
    x86_run(c);
    recomp_report(c);
    hd_stats();
    if (getenv("BEAST_PALDUMP")) {           /* the screen palette at the end, 256 x 00RRGGBB */
        FILE *pf = u8fopen(getenv("BEAST_PALDUMP"), "wb");
        if (pf) { fwrite(g_syspal, 4, 256, pf); fclose(pf); }
    }
    printf("program ended: exit code %d, %llu instructions (%llu interpreted), %.2f s, %u frames, last frame digest %08X\n",
           W.exit_code, (unsigned long long)c->insns, (unsigned long long)c->interp_insns,
           (double)(clock() - t0) / CLOCKS_PER_SEC, g_frames, frame_digest);
    return 0;
}
