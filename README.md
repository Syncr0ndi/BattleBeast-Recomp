# BattleBeast-Recomp

Unofficial, non-commercial native Windows 10/11 port of **Battle Beast** (7th Level, 1995), made
by statically recompiling the original 16-bit Windows 3.1 program. Work in progress (alpha).

The approach and most of the code come from
[HippoHop-Recomp](https://github.com/Syncr0ndi/HippoHop-Recomp): the game's own 16-bit code is
recompiled from the player's disc at run time, and the Windows 3.1 functions it calls are
re-implemented in C. This repository contains no game data; you need your own Battle Beast CD.

## Status

- First-run setup copies the game files from your disc image (`BEASTOEM` CD).
- The game runs in its window: opening, newspaper, map and a demo fight, with sound.
- Recompiled code matches the reference interpreter checkpoint for checkpoint; no instructions
  run in the interpreter in the scenes tested so far, including the fight plug-in `BATTLE.DLL`.
- Not yet play-tested by hand (menus, fights with the keyboard, joystick). Remote play (modem,
  serial, network) is not supported.

## Build

```
cmake -S . -B out -G Ninja && cmake --build out
out/battlebeast.exe                     # setup window on first start
```

More: [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) (build, tests), [docs/PLATFORM.md](docs/PLATFORM.md)
(the original program), [docs/RECOMP.md](docs/RECOMP.md) (the recompiler).

Battle Beast is © 7th Level, Inc. and its successors. This project is not affiliated with or
endorsed by the rights holders; it will be taken down on request.
