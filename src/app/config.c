#include "config.h"
#include "u8file.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void config_defaults(Config *c) {
    c->window_scale = 0;
    c->fullscreen = 0;
    c->smooth = 0;
    c->volume = 100;
    c->enhanced = 0;
    c->fight_speed = 130;
    c->direction_delay = 60;
    c->modern_keys = 1;
    c->gamepad = 1;
    c->snap_input = 1;
    c->hd = 0;
    strcpy(c->hd_folder, "hd");
    c->hd_window = 720;
    c->hd_cache_mb = 3072;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

int config_load(Config *c, const char *path) {
    FILE *f = u8fopen(path, "r");
    if (!f) return 0;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        char *s = line;
        while (*s == ' ' || *s == '\t') s++;
        if (*s == ';' || *s == '#' || *s == '[') continue;
        char *eq = strchr(s, '=');
        if (!eq) continue;
        *eq = 0;
        char *k = s, *v = eq + 1, *e = eq;
        while (e > k && (e[-1] == ' ' || e[-1] == '\t')) *--e = 0;
        while (*v == ' ' || *v == '\t') v++;
        int n = atoi(v);
        if (!strcmp(k, "window_scale")) c->window_scale = clampi(n, 0, 6);
        else if (!strcmp(k, "fullscreen")) c->fullscreen = n != 0;
        else if (!strcmp(k, "smooth")) c->smooth = n != 0;
        else if (!strcmp(k, "volume")) c->volume = clampi(n, 0, 200);
        else if (!strcmp(k, "enhanced")) c->enhanced = n != 0;
        else if (!strcmp(k, "fight_speed")) c->fight_speed = clampi(n, 100, 200);
        else if (!strcmp(k, "direction_delay")) c->direction_delay = clampi(n, 1, 200);
        else if (!strcmp(k, "modern_keys")) c->modern_keys = n != 0;
        else if (!strcmp(k, "gamepad")) c->gamepad = n != 0;
        else if (!strcmp(k, "snap_input")) c->snap_input = n != 0;
        else if (!strcmp(k, "hd")) c->hd = n != 0;
        else if (!strcmp(k, "hd_folder")) {
            char *e2 = v + strlen(v);
            while (e2 > v && (e2[-1] == '\n' || e2[-1] == '\r' || e2[-1] == ' ' || e2[-1] == '\t')) *--e2 = 0;
            snprintf(c->hd_folder, sizeof c->hd_folder, "%s", v);
        }
        else if (!strcmp(k, "hd_window")) c->hd_window = clampi(n, 480, 4320);
        else if (!strcmp(k, "hd_cache_mb")) c->hd_cache_mb = clampi(n, 512, 65536);
    }
    fclose(f);
    return 1;
}

int config_save(const Config *c, const char *path) {
    FILE *f = u8fopen(path, "w");
    if (!f) return 0;
    fprintf(f,
            "; Battle Beast (BattleBeast-Recomp) settings\n"
            "[video]\n"
            "; 0 = largest size that fits your screen, or 1-6 times 640x480\n"
            "window_scale = %d\n"
            "; 1 = start in fullscreen (Alt+Enter toggles)\n"
            "fullscreen = %d\n"
            "; 0 = sharp pixels, 1 = smooth scaling\n"
            "smooth = %d\n"
            "[sound]\n"
            "; game sound volume in percent (0-200): music, voices and effects\n"
            "volume = %d\n"
            "[enhanced]\n"
            "; 1 = switch on the changes below (0 = the original game, unchanged)\n"
            "enhanced = %d\n"
            "; speed of fights in percent (100-200); menus and cartoons keep their speed\n"
            "fight_speed = %d\n"
            "; ms the game waits after you let go of one of two direction keys (original 200)\n"
            "direction_delay = %d\n"
            "; 1 = in fights and the sewer race WASD + G/H for player 1, arrows + K/L for\n"
            ";     player 2, and P pauses a fight\n"
            ";     (the original control keys are unused then)\n"
            "modern_keys = %d\n"
            "; 1 = gamepad 1 plays player 1, gamepad 2 player 2 (in fights and the sewer race)\n"
            "gamepad = %d\n"
            "; 1 = in fights the game reacts to a key at once instead of on its next animation step\n"
            "snap_input = %d\n"
            "[hd]\n"
            "; 1 = draw the game with 4x upscaled art (made from your own copy; see the README)\n"
            "hd = %d\n"
            "; the folder holding upscaled\\ and original\\ (relative to this file, or a full path)\n"
            "hd_folder = %s\n"
            "; window height in HD mode (4:3): 720 = 960x720; fullscreen always fills the screen\n"
            "hd_window = %d\n"
            "; memory for decoded art, in MB\n"
            "hd_cache_mb = %d\n",
            c->window_scale, c->fullscreen, c->smooth, c->volume,
            c->enhanced, c->fight_speed, c->direction_delay, c->modern_keys, c->gamepad, c->snap_input,
            c->hd, c->hd_folder, c->hd_window, c->hd_cache_mb);
    fclose(f);
    return 1;
}
