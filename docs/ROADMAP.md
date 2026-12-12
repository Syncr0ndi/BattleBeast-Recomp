# Roadmap

## Done (0.1.0 beta)

- Program analysed: 9 NE modules, same 7th Level engine as Hippo Hop ([PLATFORM.md](PLATFORM.md)).
- HippoHop-Recomp's Win16 layer, recompiler, app and setup reused; 7 Windows functions added.
- Code map: 96.3% decoded, 0 conflicts, 6 run-time seeds; 0 interpreted instructions in testing.
- `BATTLE.DLL` (fight plug-in, loaded at run time) recompiled when the game loads it.
- Deterministic interpreter vs recompiled comparison: identical checkpoints.
- Setup window, icon and logo: the project's own art.
- Closing the window on a screen where the game doesn't react to it in time no longer reports a crash.

## Next

- Play-throughs to the end of the game; joystick test; check music in later scenes (wave or MIDI).
- Find which screens ignore the window's close box for a few seconds and make closing immediate.

## Enhanced edition (planned, optional)

The faithful port stays the default; an `enhanced` section in `battlebeast.ini` would switch on:

1. **Responsive input:** a shorter combination window (the game waits up to 200 ms after each key
   to see whether a second one follows), and buffered moves so a press during an animation isn't
   lost.
2. **Modern controls** (done): in fights and the sewer race W A S D + G H for player 1, the arrows
   + K L for player 2, P to pause a fight; the original control keys are unused while this is on.
3. **Gamepads** through SDL (XInput/PlayStation/generic) for both players.
4. **Dedicated move keys:** single keys or pad buttons for block, uppercut, special moves.
5. **Smoother motion:** 60 fps presentation with sprites gliding between positions (the
   hand-drawn animation frames stay as they are).
6. **Fight logic rework** (largest step): `BATTLE.DLL` translated into maintained C so moves can
   cancel and react sooner.
