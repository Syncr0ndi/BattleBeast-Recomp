Battle Beast (BattleBeast-Recomp) 0.0.1 alpha
=============================================

A native Windows port of Battle Beast (7th Level, 1995). No game files are included:
you need your own copy of the original CD as a disc image (.iso).

How it works: at every start the game's original 16-bit code, read from your own copy, is
translated to C and compiled into native code in memory (about a third of a second). No
emulator is used. Keep libtcc.dll next to battlebeast.exe: it is the C compiler that does this.

First start
  Run battlebeast.exe, click "Choose disc image..." and pick your disc image.
  The game copies the files it needs to the "assets" folder next to the exe.
  Your image is only read, never changed.

Controls (from the original game's readme; the fight keys for both players are in the game's
own key set-up screen and help file)
  Esc                   back one level (during the opening it quits, as in the original)
  Shift+Esc, Alt+F4     exit
  + / -                 master volume (Shift: speech and effects, Ctrl: music)
  * (keypad)            sound on/off
  Pause                 pause
  Space                 stop the current ambient animation
  Ctrl+W / T / P        show or hide weapons, time, points during fights

  Alt+Enter             fullscreen on/off (added by the port)

Not supported: remote play (modem, serial cable, network).

Settings: battlebeast.ini next to the exe (window size, fullscreen, smooth scaling, volume).
If the game crashes it writes battlebeast_crash.log next to the exe - please send that file.

TinyCC (libtcc.dll) is licensed under the LGPL 2.1: see TinyCC-NOTICE.txt.
