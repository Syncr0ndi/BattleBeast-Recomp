Battle Beast (BattleBeast-Recomp) 0.2.0 beta
============================================

A native Windows port of Battle Beast (7th Level, 1995). No game files are included:
you need your own copy of the original CD as a disc image (.iso).

How it works: at every start the game's original 16-bit code, read from your own copy, is
translated to C and compiled into native code in memory (about a third of a second). No
emulator is used. Keep libtcc.dll next to battlebeast.exe: it is the C compiler that does this.

First start
  Run battlebeast.exe, click "Choose disc image..." and pick your disc image.
  The game copies the files it needs to the "assets" folder next to the exe.
  Your image is only read, never changed.

Every start: Original or Enhanced
  Original  the 1995 game, untouched.
  Enhanced  modern controls (P1 W A S D + G H, P2 arrows + K L, P pauses a fight), gamepads,
            faster fights, snappier input and HD art.
  The HD art needs the HD texture pack (a separate download, not included): unzip it so that
  its "hd" folder sits next to battlebeast.exe. It is made for the 1.0 OEM disc; with that disc
  Enhanced is greyed out until the pack is there. Other releases play Enhanced with the
  original art.
  Download the HD texture pack: https://archive.org/details/bbhd-textures-pack
  The HD texture pack (BBHD-TexturesPack.zip) unzipped next to the exe looks like this:
      BattleBeast\battlebeast.exe
      BattleBeast\hd\pack\...
      BattleBeast\hd\palettes\...
  To skip the question: battlebeast.exe --original  or  battlebeast.exe --enhanced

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

Settings: battlebeast.ini next to the exe (window size, fullscreen, smooth scaling, volume, and
the Enhanced options: fight speed, direction delay, modern keys, gamepad, HD folder and window).
If the game crashes it writes battlebeast_crash.log next to the exe - please send that file.

TinyCC (libtcc.dll) is licensed under the LGPL 2.1: see TinyCC-NOTICE.txt.
