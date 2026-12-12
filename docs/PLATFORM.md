# Battle Beast: the original program (phase 1)

**Battle Beast** (7th Level, 1995; this disc: "1.0 OEM", volume label `BEASTOEM`) is a 16-bit
Windows 3.1 program built on **7th Level's engine**: the same Runtime Player 1.2 and the same four
engine libraries as Timon & Pumbaa's Hippo Hop, plus a game-specific plug-in DLL holding the
fighting logic. Every game module is **NE** (16-bit protected-mode Windows), so the Win16 approach
of [HippoHop-Recomp](https://github.com/Syncr0ndi/HippoHop-Recomp) applies.

Reproduce the module report (written to `build/ne/report.txt`, git-ignored):

```
python tools/ne/ne_dump.py BEASTOEM/BEAST
```

## Disc layout

| Path | Role |
|---|---|
| `BEAST\` | The game folder that the original setup copied (all game modules and data) |
| `BEAST\BEAST.EXE` + `BEAST*.DLL`, `BATTLE.DLL` | Game program (see below) |
| `BEAST\*.BIN` (27 files) | 7th Level `7LB` resource libraries: `BEAST.BIN` is the main script library named on the command line; others per scene (`BATTLE`, `ORDERFRM`, `SHOP`, `NEWS1`–`NEWS8`, `TOADWRLD`, `VICTORY`, …) |
| `BEAST\BATTBB__.TTF/.FOT`, `BATTBN__.TTF/.FOT` | Game fonts ("Battle Beast Bold", "Battle Beast") |
| `BEAST\BEAST.HLP` (+ `.GID`, `.FTS`), `HLP256.DLL` | WinHelp help file with the fight keys; HLP256 is a third-party 256-colour bitmap add-on for WinHelp |
| `BEAST\DISPDIB.DLL` | Microsoft's full-screen DIB display DLL; not loaded by any game module |
| `BEAST\JOYSTICK\` | Windows 3.1 joystick driver and control-panel applet (`IBMJOY.DRV`, `JOYSTICK.CPL`) |
| `BEAST\BB-LANCH.EXE`, `WIN95\LAUNCH.EXE` (+ VB4 runtime DLLs) | 32-bit (PE) Visual Basic 4 launchers for Windows 95 autorun: not part of the game |
| `SETUP.EXE`, `SETUP.INS/.PKG`, `_SETUP.*`, `_INST32I.EX_`, `UNINST*.EXE` | InstallShield installer and uninstallers: not needed |
| `BEAST.TXT` | Readme (same as `BEAST\BEAST.TXT`): keys, remote play, troubleshooting |

**Command line.** The launchers start the game as `<folder>\Beast.exe <folder>\Beast.bin`, the
same pattern as Hippo Hop (`T&PHIPPC.EXE <folder>\T&PHIPPC.BIN`).

**Settings.** `7THLEVEL.INI` (Windows folder): the player, `BATTLE.DLL`, the launchers and the
installer read it (a `[7thSetup]` section with `BBInstType`; the readme also mentions an
`ANSWER=` modem string). Section names will be confirmed with the API trace in phase 7.

## Program modules

| File | Module | Description string | Code | Loaded by | Role |
|---|---|---|---|---|---|
| `BEAST.EXE` | `BEAST` | Runtime Player 1.2 (1995) | 76.5 KB, 4 segments | — | Script interpreter, window, message loop, input; exports `RT_001`–`RT_040` for plug-ins |
| `BEASTU02.DLL` | `BEASTU02` | Utils Library 1.2 | 21.9 KB, 5 segments | static import | Memory (SmartHeap), maths, paths; the only module with x87 code (205 WIN87EM fix-ups) |
| `BEASTA02.DLL` | `BEASTA02` | Audio Library 2.2 | 16.9 KB | static import | Wave mixing, MIDI out, volume |
| `BEASTS02.DLL` | `BEASTS02` | Sprite Library 1.2 | 28.2 KB | static import | Sprites, palettes, blits |
| `BEASTR02.DLL` | `BEASTR02` | Resource Library 1.2 | 10.7 KB | static import | `7LB` library reader, bitmap decoder |
| `BATTLE.DLL` | `BATTLE` | Runtime support library | 39.9 KB, 1 segment | `LoadLibrary` by the player | **Fight logic** plug-in: `RTLIBINIT`/`RTLIBFREE`, moves, hits, weapons, keyboard set-up, save/restore, network messages; calls back into `BEAST.RT_xxx`. No LibEntry (entry 0:0000) |
| `BEASTN02.DLL` | `NETGAME` | NETGAME.exe | 5.5 KB | `LoadLibrary` by `BATTLE` | Remote-play front end (dialogs); loads one of the transports below (also names `net_sock.dll`/`net_ipx.dll`, not on the disc) |
| `BEASTN12.DLL` | `NET_BIOS` | NET_BIOS.exe | 10.7 KB | `NETGAME` | NetBIOS network transport (`NetBIOSCall`) |
| `BEASTN22.DLL` | `NET_MODM` | NET_MODM.exe | 7.5 KB | `NETGAME` | Serial/modem transport (`OpenComm`, `ReadComm`, `WriteComm`, …) |

Total game code: 218 KB in 9 modules (Hippo Hop: 165 KB in 5).

All modules were built with Microsoft C (large model, `__AHINCR` huge pointers), like Hippo
Hop's. Far-function prologues seen at exported entries:
- player, Utils, network DLLs: `MOV AX,DS; NOP; INC BP; PUSH BP; MOV BP,SP; PUSH DS; MOV DS,AX`
  (the Windows form; none use `PUSH DS; POP AX`);
- Sprite, `BATTLE.DLL`: `MOV AX,<DGROUP>` (relocated) `; PUSH BP; MOV BP,SP`;
- network DLLs also: `PUSH BP; MOV BP,SP; PUSH DS; MOV AX,<DGROUP>` (`_loadds`).

## Comparison with Hippo Hop's engine

| Library | Battle Beast | Hippo Hop | Exports |
|---|---|---|---|
| Runtime Player | `BEAST` 1.2 (1995), 40 exports | `JUNGLE` 1.2 (1996), 40 exports | same `RT_001`–`RT_040` |
| Utils | `BEASTU02` 1.2 | `JUNGU02` 1.2 | 42 vs 44, all 42 at the same ordinals and names |
| Audio | `BEASTA02` 2.2 | `JUNGA02` 2.2 | 41 vs 43, all 41 identical |
| Sprite | `BEASTS02` 1.2 | `JUNGS02` 1.2 | 82 vs 89, all 82 identical |
| Resource | `BEASTR02` 1.2 | `JUNGR02` 1.2 | 58 vs 55, 55 identical + 3 extra |

Battle Beast's libraries are slightly earlier builds of the same versions; segment layouts match
closely (Utils: same five code segments, sizes within 40 bytes).

## Windows functions

The game's own modules (player, four libraries, `BATTLE.DLL`) import **206 distinct Windows
functions**. HippoHop-Recomp's Win16 layer implements all but **7**, all simple:

| Function | Used by | Note |
|---|---|---|
| `GDI.SetViewportOrg` (13) | Sprite | Win 3.0 form of `SetViewportOrgEx` (returns the old origin as a DWORD) |
| `KERNEL.OutputDebugString` (115) | Utils | debug output |
| `KERNEL.GlobalUnlock` (19) | Resource | |
| `KERNEL.hmemcpy` (348) | Resource | huge memory copy |
| `KERNEL.GetModuleHandle` (47) | BATTLE | |
| `USER.CopyRect` (74) | BATTLE, Sprite | |
| `USER.PtInRect` (76) | player, BATTLE | |

MMSYSTEM usage is **identical** to Hippo Hop's (waveOut, midiOut, aux, joystick, mmio,
`timeSetEvent`/`timeGetTime`, `mciSendCommand`). The readme talks about MIDI music and separate
MIDI/WAV volume keys, but the API trace of the opening shows wave audio only (one `waveOut`
device, 22,050 Hz mono 16-bit, 8 buffers streamed); `midiOut` is queried and never opened, as in
Hippo Hop. Later scenes have not been traced for MIDI yet.

## Behaviour seen in the port (phases 7–11)

- **Settings read** (`7THLEVEL.INI`): `[Battle Beast]` `Mode640`, `LoMem`, `Debug`, `AltTab`,
  `MaxJoySticks`, and written back `PatSequence`, `PatTime1/2`, `PatIdle`, `Vignette`,
  `PatWinLose`, `Megan`; `[audio]` and `[utils]` as in Hippo Hop; `[Input]` `Timeout`.
- **First start:** 7th Level logo, animated title, then a long animated story (about 3½ minutes),
  the city newspaper, the Powerizer room, the map and a **computer-vs-computer demo fight**.
  **Esc during the opening quits the program** (the player's normal exit path, not a crash); a
  click or Space does not skip it.
- **`BATTLE.DLL`** is loaded with `LoadLibrary` before the demo fight; its code is recompiled at
  that moment.
- **A freed selector in ES/FS:** the Audio library's mixer (BEASTA02 1:41B9) restores the caller's
  FS and ES, which may still hold a sound buffer the game has just freed; Windows 3.1 tolerated
  it. The port loads the null selector instead (it is never used afterwards).

**Remote play only** (`NETGAME`, `NET_BIOS`, `NET_MODM`) adds 23 more: serial ports (`OpenComm`,
`ReadComm`, `WriteComm`, `SetCommState`, `BuildCommDCB`, `EnableCommNotification`, …),
`NetBIOSCall`, `SetTimer`/`KillTimer`, and dialog boxes (`DialogBox`, `EndDialog`,
`GetDlgItemText`, `CheckRadioButton`, `IsDlgButtonChecked`, …). Proposal: leave remote play out of
the first port (fail `OpenComm`/`NetBIOSCall` cleanly), keep local one- and two-player games.

**Not loaded by the game:** `HLP256.DLL` and `DISPDIB.DLL` (their imports — menus, hooks, file
I/O, clipboard, `Death`/`Resurrection` — are not needed). Opening the help file is a `WinHelp`
call from the player's menus, if any, to be checked in play.

## Input and keys (from the readme)

| Key | Action |
|---|---|
| Alt+F4, Shift+Esc | exit |
| Esc | back one level |
| `+` / `-` | master volume; Shift = wave, Ctrl = MIDI |
| `*` (keypad) | sound on/off |
| Pause | pause |
| Space | stop the current ambient animation |
| Ctrl+W / Ctrl+T / Ctrl+P | show/hide weapons, time, points in fights |
| Ctrl+N, Ctrl+F1, Ctrl+Home | remote play: status box, chat, back to Combat Zone |

Fight moves for two players on one keyboard (redefinable, Defaults button) and joystick are in the
help file. The player reads keys with `WM_KEYDOWN`/`WM_KEYUP` and `GetKeyState`, so the host must
keep accurate state for many simultaneous keys. Hippo Hop's player had F11 as a boss key; check
whether this older build does too before binding host keys (Alt+Enter for fullscreen).
