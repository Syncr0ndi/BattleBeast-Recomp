/* Enhanced mode (optional, off by default): changes to how Battle Beast plays that the original
 * didn't have. The faithful game is the default; battlebeast.ini [enhanced] switches these on.
 *
 * Facts about the game used here (Runtime Player 1.2 BEAST.EXE, fight plug-in BATTLE.DLL):
 * - A fight is running while the player's fight message filter pointer, stored by the player's
 *   export RT_039 at [0E3Ch] of its data segment, points into BATTLE.DLL's code (the plug-in
 *   installs it at fight start and clears it at the end).
 * - The plug-in's key table (written by KBD_SETKEY) is at BATTLE:[2FA2h]: per player 6 pairs of
 *   (virtual key, action bits); bits 10h up, 20h down, 40h right, 80h left, 01h button 1,
 *   02h button 2. Defaults: player 1 F V B C 1 2, player 2 arrows 9 0.
 * - Outside fights (the sewer race, the order form) the player's own key-to-joystick mode reads
 *   the keys: on while byte [5A56h] of its data segment is set, with a table at [40BCh] of 4
 *   bytes per virtual key (player 0/1, ready flag, action bits as above), handled at
 *   BEAST 2:4E8A (key down) and 2:4F18 (key up).
 * - On releasing one of two held direction keys the plug-in waits 200 ms (BATTLE 1:310C
 *   PUSH 00C8h, the timer that later calls KBD_TIMEOUT) before acting on the remaining one.
 *
 * What enhanced mode does, all at the Windows layer:
 * - fight_speed: the clock the game reads runs faster during fights only (animation and moves
 *   play faster; cutscenes keep their lip sync; sound output is never sped up).
 * - direction_delay: shortens that 200 ms wait (patched in the loaded plug-in before it is
 *   recompiled, after checking the original bytes).
 * - modern_keys: whenever the game reads keys as fight controls (fights, the sewer race),
 *   WASD+G/H (player 1) and arrows+K/L (player 2) press the keys the game has assigned to those
 *   actions, the game's own keys are unused, and in fights P pauses.
 * - gamepads: pad 1 plays player 1, pad 2 player 2, through the same assigned keys. */
#include "win16.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

unsigned host_time_ms(void);

EnhancedConfig enh = { 0, 1.3, 60, 1, 1, 1 };
static int hook_log;

#define PLAYER_FILTER_PTR 0x0E3C      /* BEAST.EXE: RT_039's far pointer to the fight filter */
#define BATTLE_KEYS       0x2FA2      /* BATTLE.DLL: KBD_SETKEY table */
enum { A_UP = 0x10, A_DOWN = 0x20, A_RIGHT = 0x40, A_LEFT = 0x80, A_B1 = 0x01, A_B2 = 0x02 };
static const uint8_t default_keys[2][6][2] = {
    { { 'F', A_UP }, { 'V', A_DOWN }, { 'C', A_LEFT }, { 'B', A_RIGHT }, { '1', A_B1 }, { '2', A_B2 } },
    { { 0x26, A_UP }, { 0x28, A_DOWN }, { 0x25, A_LEFT }, { 0x27, A_RIGHT }, { '9', A_B1 }, { '0', A_B2 } } };

static NEMod *mod(NEMod **cache, const char *name) {
    if (!*cache) *cache = win16_find_module(name);
    return *cache;
}
static NEMod *player_mod(void) { static NEMod *m; return mod(&m, W16_GAME_MODULE); }
static NEMod *battle_mod(void) { static NEMod *m; return mod(&m, "BATTLE"); }

int enh_fight_active(void) {
    NEMod *player = player_mod(), *battle = battle_mod();
    if (!player || !battle || battle->nseg < 1) return 0;
    uint32_t lin = (x86_sel_base(W.c, player->hinst) + PLAYER_FILTER_PTR) & X86_MEM_MASK;
    uint16_t fsel = (uint16_t)(W.c->mem[lin + 2] | W.c->mem[lin + 3] << 8);
    return fsel && (fsel | 7) == (battle->seg[1].sel | 7);
}

/* the player's key-to-joystick mode (the sewer race, the order form) */
#define PLAYER_JOY_ON  0x5A56
#define PLAYER_JOY_TAB 0x40BC
static int player_joy_ok(void) {           /* the key-down handler of this BEAST.EXE, as expected */
    static int ok = -1;
    NEMod *m = player_mod();
    if (ok < 0 && m && m->nseg >= 2) {
        static const uint8_t sig[] = { 0x81, 0xC6, 0xBC, 0x40 };   /* 2:4EAC ADD SI,40BCh */
        const uint8_t *c = W.c->mem + ((x86_sel_base(W.c, m->seg[2].sel) + 0x4EAC) & X86_MEM_MASK);
        ok = !memcmp(c, sig, sizeof sig);
        if (!ok) fprintf(stderr, "[enh] BEAST.EXE is not the expected version: modern keys in fights only\n");
    }
    return ok > 0;
}
static const uint8_t *player_joy_entry(int vk) {
    return W.c->mem + ((x86_sel_base(W.c, player_mod()->hinst) + PLAYER_JOY_TAB + vk * 4) & X86_MEM_MASK);
}
static int player_joy_active(void) {
    NEMod *m = player_mod();
    if (!m || !m->hinst || !player_joy_ok()) return 0;
    return W.c->mem[(x86_sel_base(W.c, m->hinst) + PLAYER_JOY_ON) & X86_MEM_MASK] != 0;
}
/* how the game reads fight controls right now: 2 fight, 1 key-to-joystick mode, 0 not at all */
static int input_mode(void) { return enh_fight_active() ? 2 : player_joy_active() ? 1 : 0; }

/* the plug-in's per-fighter state: ctx = BATTLE:[6038h], fighter p at ctx + 14h + p * 569h */
#define BATTLE_CTX 0x6038
static const uint8_t *fighter(int p) {
    NEMod *b = battle_mod();
    if (!b || !b->hinst) return NULL;
    uint32_t base = x86_sel_base(W.c, b->hinst);
    const uint8_t *m = W.c->mem;
    uint16_t ctx = (uint16_t)(m[(base + BATTLE_CTX) & X86_MEM_MASK] | m[(base + BATTLE_CTX + 1) & X86_MEM_MASK] << 8);
    if (!ctx) return NULL;
    return m + ((base + ctx + 0x14 + p * 0x569) & X86_MEM_MASK);
}

/* the virtual key the game has assigned to `action` for player p (0/1) */
static int game_key(int p, int action) {
    if (!enh_fight_active() && player_joy_active()) {
        for (int vk = 1; vk < 256; vk++) { const uint8_t *e = player_joy_entry(vk); if (e[0] == p && e[2] == action) return vk; }
        return 0;
    }
    NEMod *b = battle_mod();
    if (b && b->hinst) {
        const uint8_t *t = W.c->mem + ((x86_sel_base(W.c, b->hinst) + BATTLE_KEYS + p * 12) & X86_MEM_MASK);
        for (int k = 0; k < 6; k++) if (t[k * 2 + 1] == action && t[k * 2]) return t[k * 2];
    }
    for (int k = 0; k < 6; k++) if (default_keys[p][k][1] == action) return default_keys[p][k][0];
    return 0;
}

/* ---------------------------------------------------------------- input snapping
 * Attacks start a new sprite script, which the Sprite library runs at once: they already react
 * within a frame. Walking and turning keep the beast's current animation and wait for its next
 * frame time, up to one animation step (~125 ms). With snap_input a fresh direction press makes
 * the waiting sprites' next frame due now.
 * Sprite library (BEASTS02) facts: the sprite manager (1:0024) keeps its context pointer at
 * [0044h]; the context lists sprite object pointers from [ctx+4] to [ctx+2]; a sprite's next
 * frame time is the dword at +18h (timeGetTime), its script pointer at +34h, active at +5Bh,
 * paused at +5Ch (1:35CC compares the time; 1:0024 runs active, unpaused sprites). */
#define SPRITE_CTX 0x0044
static NEMod *sprite_mod(void) { static NEMod *m; return mod(&m, "BEASTS02"); }
static int sprite_ok(void) {               /* the frame-time check of this BEASTS02, as expected */
    static int ok = -1;
    NEMod *s = sprite_mod();
    if (ok < 0 && s && s->nseg >= 1) {
        static const uint8_t sig[] = { 0x8B, 0x44, 0x18, 0x8B, 0x54, 0x1A };   /* 1:35E2 MOV AX,[SI+18]; MOV DX,[SI+1A] */
        const uint8_t *c = W.c->mem + ((x86_sel_base(W.c, s->seg[1].sel) + 0x35E2) & X86_MEM_MASK);
        ok = !memcmp(c, sig, sizeof sig);
        if (!ok) fprintf(stderr, "[enh] BEASTS02.DLL is not the expected version: input snapping off\n");
    }
    return ok > 0;
}
static uint16_t rdw(uint32_t lin) { const uint8_t *m = W.c->mem; return (uint16_t)(m[lin & X86_MEM_MASK] | m[(lin + 1) & X86_MEM_MASK] << 8); }
static void snap_sprites(void) {
    if (!enh.enabled || !enh.snap_input || !sprite_ok()) return;
    NEMod *s = sprite_mod();
    uint32_t base = x86_sel_base(W.c, s->hinst);
    uint16_t ctx = rdw(base + SPRITE_CTX);
    if (!ctx) return;
    uint16_t first = rdw(base + ctx + 4), end = rdw(base + ctx + 2);
    if (end < first || end - first > 2 * 256) return;
    uint32_t now = host_game_time_ms();
    int pulled = 0;
    for (uint16_t p = first; p < end; p += 2) {
        uint16_t sp = rdw(base + p);
        if (!sp) continue;
        uint8_t *o = W.c->mem + ((base + sp) & X86_MEM_MASK);
        if (!rdw(base + sp + 0x34) || !o[0x5B] || o[0x5C]) continue;
        uint32_t due;
        memcpy(&due, o + 0x18, 4);
        int32_t left = (int32_t)(due - now);
        if (left > 8 && left <= 200) { memcpy(o + 0x18, &now, 4); pulled++; }
    }
    if (hook_log && pulled) fprintf(stderr, "[enh] %u snap: %d sprites\n", host_time_ms(), pulled);
}
/* the fight action (bits) the game has assigned to a key, for either player; 0 if none */
static int key_action(int vk) {
    for (int p = 0; p < 2; p++)
        for (int a = 0x01; a <= 0x80; a <<= 1)
            if (game_key(p, a) == vk) return a;
    return 0;
}

/* ---------------------------------------------------------------- loaded-code adjustments */
void enh_module_loaded(NEMod *m) {
    if (!enh.enabled || strcmp(m->name, "BATTLE") || m->nseg < 1) return;
    if (enh.direction_delay_ms != 200) {
        uint8_t *p = W.c->mem + ((x86_sel_base(W.c, m->seg[1].sel) + 0x310C) & X86_MEM_MASK);
        if (p[0] == 0x68 && p[1] == 0xC8 && p[2] == 0x00) {
            int ms = enh.direction_delay_ms < 1 ? 1 : enh.direction_delay_ms > 200 ? 200 : enh.direction_delay_ms;
            p[1] = (uint8_t)ms; p[2] = 0;
        } else fprintf(stderr, "[enh] BATTLE.DLL is not the expected version: direction delay unchanged\n");
    }
}

/* ---------------------------------------------------------------- modern keys
 * During fights the keyboard has one fixed layout: player 1 W A S D + G H, player 2 the arrows +
 * K L, and P pauses (many keyboards have no Pause key). Each press is sent as the key the game has
 * assigned to that action, so the game's key setup still decides what it means, while the keys
 * it had assigned themselves (F V C B 1 2 9 0 by default) do nothing in a fight. Outside fights
 * every key is passed on unchanged (names, menus, Esc, volume keys). */
#define VK_PAUSE_KEY 0x13
static const struct { int vk, player, action; } modern[] = {
    { 'W', 0, A_UP }, { 'S', 0, A_DOWN }, { 'A', 0, A_LEFT }, { 'D', 0, A_RIGHT }, { 'G', 0, A_B1 }, { 'H', 0, A_B2 },
    { 0x26, 1, A_UP }, { 0x28, 1, A_DOWN }, { 0x25, 1, A_LEFT }, { 0x27, 1, A_RIGHT }, { 'K', 1, A_B1 }, { 'L', 1, A_B2 },
    { 'P', -1, VK_PAUSE_KEY },
};
static int modern_down[256];                     /* host key -> game key it pressed (for the release) */
static uint8_t swallowed[256];                   /* host keys held down that were not passed on */

static uint8_t key_held[256];
static int enh_key_route(int vk, int down, int scancode);
void enh_key(int vk, int down, int scancode) {
    vk &= 255;
    int fresh = down && !key_held[vk];
    key_held[vk] = (uint8_t)(down != 0);
    int gvk = enh_key_route(vk, down, scancode);    /* the game key this press became, 0 if none */
    if (fresh && gvk && enh_fight_active() && (key_action(gvk) & 0xF0)) snap_sprites();   /* after the key is queued */
}
static int enh_key_route(int vk, int down, int scancode) {
    if (!down && modern_down[vk]) {              /* release what the press sent, fight or not */
        int gvk = modern_down[vk]; modern_down[vk] = 0;
        user_input_key(gvk, 0, 0);
        return gvk;
    }
    if (!down && swallowed[vk]) { swallowed[vk] = 0; return 0; }
    int mode;
    if (down && enh.enabled && enh.modern_keys && (mode = input_mode())) {
        for (size_t i = 0; i < sizeof modern / sizeof *modern; i++)
            if (modern[i].vk == vk && (modern[i].player >= 0 || mode == 2)) {
                int gvk = modern[i].player < 0 ? modern[i].action : game_key(modern[i].player, modern[i].action);
                if (!gvk) break;
                if (!modern_down[vk]) modern_down[vk] = gvk;
                user_input_key(gvk, 1, 0);        /* repeats pass on like held keys do */
                return gvk;
            }
        if (key_action(vk)) { swallowed[vk] = 1; return 0; }   /* an original control key: unused now */
    }
    user_input_key(vk, down, scancode);
    return vk;
}

/* ---------------------------------------------------------------- gamepads */
static int pad_vk[2][8];                          /* game key each pad action is holding down */
static unsigned pad_last[2];
static int bit_index(int action) { int i = 0; while (action > 1) { action >>= 1; i++; } return i; }
static void pad_set(int p, int action, int on) {
    int *held = &pad_vk[p][bit_index(action)];
    if (on && !*held) {
        int gvk = game_key(p, action);
        if (!gvk) return;
        *held = gvk; user_input_key(gvk, 1, 0);
        if ((action & 0xF0) && enh_fight_active()) snap_sprites();
    } else if (!on && *held) { user_input_key(*held, 0, 0); *held = 0; }
}
static void pad_release_all(void) {
    for (int p = 0; p < 2; p++) {
        for (int i = 0; i < 8; i++) if (pad_vk[p][i]) { user_input_key(pad_vk[p][i], 0, 0); pad_vk[p][i] = 0; }
        pad_last[p] = 0;
    }
}
/* pad p (0/1): directions and buttons as a bit set of actions; called on every pad change */
void enh_pad(int p, unsigned actions) {
    if (p < 0 || p > 1 || !enh.gamepad) return;
    if (!input_mode()) actions = 0;               /* pads play fights and the race; menus use the mouse */
    unsigned ch = actions ^ pad_last[p];
    pad_last[p] = actions;
    static const int order[] = { A_UP, A_DOWN, A_LEFT, A_RIGHT, A_B1, A_B2 };
    for (int i = 0; i < 6; i++) if (ch & order[i]) pad_set(p, order[i], (actions & order[i]) != 0);
}

/* ---------------------------------------------------------------- every sync point */
void enh_tick(void) {
    static int was;
    {   /* BEAST_APITRACE_FROM=ms [BEAST_APITRACE_TO=ms]: API trace for a window of host time */
        static long from = -2, to;
        if (from == -2) { const char *s = getenv("BEAST_APITRACE_FROM"), *e = getenv("BEAST_APITRACE_TO");
                          from = s ? atol(s) : -1; to = e ? atol(e) : 0x7FFFFFFF; }
        if (from >= 0) { long now = (long)host_time_ms(); W.trace_api = now >= from && now < to; }
    }
    int f = enh_fight_active();
    if (hook_log && player_mod()) {        /* the player's filter pointer (research aid) */
        static uint32_t lastp = 1;
        uint32_t lin = (x86_sel_base(W.c, player_mod()->hinst) + PLAYER_FILTER_PTR) & X86_MEM_MASK, v;
        memcpy(&v, W.c->mem + lin, 4);
        if (v != lastp) { fprintf(stderr, "[enh] %u filter %04X:%04X\n", host_time_ms(), v >> 16, v & 0xFFFF); lastp = v; }
        static char lastk[1200];
        char now[1200]; int n = 0;
        uint32_t pb = x86_sel_base(W.c, player_mod()->hinst);
        n += snprintf(now, sizeof now, " mode %d:", W.c->mem[(pb + 0x5A56) & X86_MEM_MASK]);
        for (int vk = 0; vk < 256 && n < 1150; vk++) {
            const uint8_t *e = W.c->mem + ((pb + 0x40BC + vk * 4) & X86_MEM_MASK);
            if (e[2]) n += snprintf(now + n, sizeof now - n, " %02X=p%d/%02X", vk, e[0], e[2]);
        }
        if (strcmp(now, lastk)) { fprintf(stderr, "[enh] %u joy:%s\n", host_time_ms(), now); strcpy(lastk, now); }
    }
    if (f != was) {
        if (hook_log) fprintf(stderr, "[enh] %u fight %s\n", host_time_ms(), f ? "starts" : "ends");
        was = f;
    }
    {   static int was_mode;                 /* pads let go when the game stops reading controls */
        int m = input_mode();
        if (m != was_mode) { pad_release_all(); was_mode = m; }
    }
    host_game_speed = enh.enabled && f ? enh.fight_speed : 1.0;
    if (hook_log && f) {                  /* player state changes (research aid) */
        static uint8_t last[2][4];
        for (int p = 0; p < 2; p++) {
            const uint8_t *ps = fighter(p);
            if (!ps) break;
            uint8_t now4[4] = { ps[0x4f], ps[0x50], ps[0x68], (uint8_t)(ps[0x52] | ps[0x53]) };
            if (memcmp(now4, last[p], 4)) {
                fprintf(stderr, "[enh] %u P%d mode %d accept %d queued %d seq %d\n", host_time_ms(), p + 1,
                        now4[0], now4[1], now4[2], now4[3]);
                memcpy(last[p], now4, 4);
            }
        }
    }
}

uint32_t enh_proc_address(NEMod *m, const char *name, uint32_t addr) {
    if (hook_log) fprintf(stderr, "[enh] %u GetProcAddress %s.%s = %04X:%04X\n", host_time_ms(), m->name,
                          name ? name : "#", addr >> 16, addr & 0xFFFF);
    return addr;
}

void enh_init(void) {
    hook_log = getenv("BEAST_HOOKLOG") != NULL;
    if (getenv("BEAST_ENHANCED")) enh.enabled = atoi(getenv("BEAST_ENHANCED")) != 0;
    if (getenv("BEAST_FIGHT_SPEED")) enh.fight_speed = atof(getenv("BEAST_FIGHT_SPEED"));
    if (getenv("BEAST_DIRECTION_DELAY")) enh.direction_delay_ms = atoi(getenv("BEAST_DIRECTION_DELAY"));
    if (getenv("BEAST_SNAP_INPUT")) enh.snap_input = atoi(getenv("BEAST_SNAP_INPUT")) != 0;
}
