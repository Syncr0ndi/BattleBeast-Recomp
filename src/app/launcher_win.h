/* First-run setup window (Win32). `assets` is the folder to fill; `reason` is NULL on the first
 * run, or why the existing files can't be used. Returns 1 when the files are set up and the
 * player pressed Play, 0 if they quit. */
#pragma once
int launcher_window(const char *assets, const char *reason);
/* Every start: Original or Enhanced. Returns 1 Original, 2 Enhanced, 0 quit. When Enhanced can't
 * be picked its button is greyed out and `note` says why. */
int launcher_choose(int enhanced_ok, const char *enhanced_desc, const char *note);
