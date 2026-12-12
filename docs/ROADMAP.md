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

## Done (0.2.0 beta): Enhanced edition

- Original or Enhanced chosen at every start (`--original` / `--enhanced` skip the question).
- Modern controls in fights and the sewer race (W A S D + G H, arrows + K L, P pauses a fight); the
  help screen relabelled for them.
- Gamepads for both players through SDL.
- Faster fights (`fight_speed`), snappier walking and turning, shorter direction delay.
- HD renderer: the game's art upscaled 4×, from a separately distributed texture pack (span-packed,
  unpacked as the game loads each picture); palette fades applied through colour tables; pictures
  recognised by address and content, including sprite sets and backgrounds the game paints on.
  Over 98% of the screen in HD across the surveyed scenes.
- The HD pack is tied to the 1.0 OEM disc (program files fingerprinted); other releases get the
  Enhanced gameplay with the original art.

## Enhanced edition: ideas for later

1. **Buffered moves** so a press during an animation isn't lost.
2. **Dedicated move keys:** single keys or pad buttons for block, uppercut, special moves.
3. **Smoother motion:** 60 fps presentation with sprites gliding between positions.
4. **Fight logic rework** (largest step): `BATTLE.DLL` translated into maintained C so moves can
   cancel and react sooner.
5. HD art for the lab globe's blended clouds (a blend blit the renderer doesn't model yet).
