/* battlebeast.ini: player settings next to the exe. */
#pragma once

typedef struct {
    int window_scale;      /* 0 = largest that fits the desktop, else 1-6 */
    int fullscreen;        /* 0/1 */
    int smooth;            /* 0 = sharp pixels, 1 = smooth scaling */
    int volume;            /* game sound (wave output), percent 0-200 */
    /* [enhanced] (off by default) */
    int enhanced;          /* 0/1 */
    int fight_speed;       /* percent 100-200 */
    int direction_delay;   /* ms 1-200 (original 200) */
    int modern_keys;       /* 0/1 */
    int gamepad;           /* 0/1 */
    int snap_input;        /* 0/1 */
    /* [hd] (off by default) */
    int hd;                /* 0/1: draw with the upscaled art */
    char hd_folder[512];   /* the hd folder (holds upscaled/ and original/); relative to the exe */
    int hd_window;         /* window height in HD mode (4:3), e.g. 720 = 960x720 */
    int hd_cache_mb;       /* decoded art kept in memory */
} Config;

void config_defaults(Config *c);
int  config_load(Config *c, const char *path);      /* 1 if the file existed */
int  config_save(const Config *c, const char *path);
