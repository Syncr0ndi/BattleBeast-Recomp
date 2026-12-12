<p align="center">
  <img src="docs/images/logo.svg" alt="Battle Beast Recomp" width="620">
</p>

<p align="center">
  <b>7th Level's 1995 Windows fighting game <i>Battle Beast</i>, recompiled to run natively on Windows 10 and 11.</b><br>
  No emulator, no game files included &mdash; bring your own CD image, and the game builds itself on your PC.
</p>

<p align="center">
  <img src="https://img.shields.io/badge/platform-Windows%2010%20%7C%2011-0078D6?style=for-the-badge" alt="Platform: Windows 10 | 11">
  <img src="https://img.shields.io/badge/status-beta-orange?style=for-the-badge" alt="Status: beta">
  <img src="https://img.shields.io/badge/license-MIT-2ea44f?style=for-the-badge" alt="License: MIT">
  <img src="https://img.shields.io/badge/written%20in-C-555555?style=for-the-badge" alt="Written in C">
</p>

<!-- Game screenshots are not included on purpose: they would be the rights holders' artwork. The setup window is this project's own. -->

> [!IMPORTANT]
> **This project contains no game data.** You need your own copy of the original Windows CD of
> *Battle Beast* (7th Level, 1995) as a disc image (**`.iso`**). Please only use a copy you are
> legally entitled to use. Don't ask for the game files here.

> [!NOTE]
> **Beta:** the game plays, looks and sounds right in testing so far, but it hasn't been played
> through to the end yet, in either mode. **Remote play** (modem, serial cable, network) is not supported. If the
> game ever closes with an error, it writes `battlebeast_crash.log` next to the game &mdash; please
> open an issue and attach it.

---

## ✨ Highlights

- 🦖 **The real game, natively** &mdash; the original 16-bit program (7th Level's Runtime Player, its
  four engine libraries and the game's fight plug-in) is translated into C and compiled to native
  x86-64 code. No DOSBox, no Windows 3.1 emulator, nothing to install.
- 🔒 **Ships nothing copyrighted** &mdash; the download contains only this project's own code. On the
  first start you pick your disc image; the game checks it and copies the files it needs.
- ⚡ **Builds itself in a third of a second** &mdash; every start, the game code is regenerated from your
  own files and compiled in memory by an embedded compiler (TinyCC). The fight code is compiled
  the moment the game loads it.
- 🎯 **Exact** &mdash; the recompiled code is checked against a reference interpreter: identical screens,
  frames and instruction counts, second by second.
- 🪟 **The Windows 3.1 it expects** &mdash; window, 256-colour palette tricks, DIB graphics, TrueType
  text, timers, sound output and files are re-implemented in C on top of SDL2.
- 🚀 **Enhanced edition** &mdash; pick *Original* or *Enhanced* at every start. Enhanced brings modern
  controls (WASD / arrows), gamepads, faster fights, snappier input and, with the HD texture pack,
  4× upscaled art at up to 1440 × 1080.
- 🖥️ **Comfortable on a modern PC** &mdash; the 640 × 480 game scales to fit your screen with sharp
  pixels, Alt+Enter for fullscreen, the game's own cursors, and two players on one keyboard as in
  the original.

## 🚀 Getting started

1. Download the latest release from the [**Releases**](../../releases) page and unzip it anywhere.
2. Start **`battlebeast.exe`** (keep `libtcc.dll` next to it).
3. Click **Choose disc image…** and select your disc image.
4. The game checks the image, copies its files to an `assets` folder next to `battlebeast.exe`,
   and you're ready to play. Your image is only read &mdash; never changed, moved or deleted.

5. Every start asks **how you want to play**: *Original* (the 1995 game, untouched) or
   *Enhanced* (see [Enhanced edition](#-enhanced-edition)).

The first start plays the full opening story (about 3½ minutes); **Esc during the opening quits**,
as in the original &mdash; let it run.

<p align="center">
  <img src="docs/images/setup-window.png" alt="The first-start setup window" width="480"><br>
  <sub>The setup window you see on the first start.</sub>
</p>

> [!TIP]
> Windows may show *"Windows protected your PC"* for a newly downloaded program. Click
> **More info → Run anyway**. The game isn't code-signed, which is normal for free hobby projects.

## 🎮 Controls

Fight keys in **Original** mode (the 1995 defaults as the game's help file lists them; check or
change them in the game under **Options → Customize Keyboard**). **Enhanced** mode has its own
modern layout: see [Enhanced edition](#-enhanced-edition).

| | Player 1 | Player 2 |
|---|---|---|
| Up / Down | `F` / `V` | `↑` / `↓` |
| Left / Right | `C` / `B` | `←` / `→` |
| Button 1 / Button 2 | `1` / `2` | `9` / `0` |

Moves are a button plus a direction, for example (Player 1, morphed): high punch `1` + `C`/`B`,
low kick `2` + `C`/`B`, uppercut `1` + `F`, roundhouse `2` + `F`, leg sweep `2` + `V`, block
`1` + `V`, morph `2` + `1`, special move `1` + `2` + `C`/`B`. The game's help file has the full list.

| Other keys | |
|---|---|
| Back one level (save/exit dialog during a war) | `Esc` |
| Exit | `Shift` + `Esc`, `Alt` + `F4` |
| Volume: master / speech and effects / music | `+` `-` / `Shift` + `+` `-` / `Ctrl` + `+` `-` |
| Pause | `Pause` |
| Show or hide weapons, time, points in fights | `Ctrl` + `W` / `T` / `P` |
| Fullscreen *(added by this port)* | `Alt` + `Enter` |

The mouse works in the menus, as in the original.

## 🚀 Enhanced edition

Choose **Enhanced** when the game starts:

- **Modern controls** in fights and in the sewer race (the original keys are unused then):

  | | Player 1 | Player 2 |
  |---|---|---|
  | Move | `W` `A` `S` `D` | `↑` `←` `↓` `→` |
  | Button 1 / Button 2 | `G` / `H` | `K` / `L` |
  | Pause (fights) | `P` | `P` |

  Moves are still a button plus a direction, as in the original.
- **Gamepads**: pad 1 plays player 1, pad 2 player 2 (D-pad or left stick; A, B = buttons,
  X = both, Y = block).
- **Faster fights and snappier input**: fights run 30 % faster, walking and turning react within a
  frame, and the game no longer waits 200 ms after you let go of a direction.
- **HD art**: every picture of the game (backgrounds, fighters, animations, menus, text boxes)
  upscaled 4× with ESRGAN and drawn at up to 1440 × 1080: window 960 × 720, `Alt` + `Enter` for
  fullscreen. The game's palette fades and flashes are applied to the HD art too, and the in-game
  help screen shows the new keys.

Which mode you get depends on your copy of the game:

| Your copy | Original | Enhanced |
|---|---|---|
| **1.0 OEM** disc (volume label `BEASTOEM`) **with** the HD texture pack | ✅ | ✅ new controls, faster fights **and HD art** |
| **1.0 OEM** disc **without** the pack (or with an incomplete one) | ✅ | 🔒 greyed out, with a note saying what's missing |
| Any other release of the game | ✅ | ✅ new controls and faster fights, original art |

To skip the question, start the game with `battlebeast.exe --original` or
`battlebeast.exe --enhanced` (for example in a desktop shortcut).

### 🖼️ The HD texture pack

> [!IMPORTANT]
> The HD art is **not** part of this repository or its releases: it is the game's own artwork,
> upscaled, so it is distributed separately as **`BBHD-TexturesPack.zip`** (about 4 GB).
>
> **[⬇️ Download the HD texture pack from the Internet Archive](https://archive.org/details/bbhd-textures-pack)**

Unzip it so that its `hd` folder sits next to `battlebeast.exe`:

```
BattleBeast\
├── battlebeast.exe
├── libtcc.dll
├── assets\            (copied from your disc on the first start)
└── hd\
    ├── pack\          (one .pack file per resource library of the game)
    └── palettes\      (the game's palettes, for fades and flashes)
```

The game checks the pack at every start: every library needs its palette and a complete pack file.
The pictures are unpacked as the game loads them, using under 1 GB of memory in normal play
(`hd_cache_mb` sets the ceiling). If you keep the pack somewhere else, point `hd_folder` in
`battlebeast.ini` at it.

## ⚙️ Settings

`battlebeast.ini` is created next to `battlebeast.exe` on the first start. Edit it with Notepad while the game is closed:

| Setting | Values |
|---|---|
| `window_scale` | `0` = largest size that fits your screen, or `1` – `6` (`2` = 1280 × 960) |
| `fullscreen` | `0` / `1` |
| `smooth` | `0` = sharp pixels, `1` = smooth scaling |
| `volume` | `0` – `200` (percent) |
| `fight_speed` | Enhanced: fight speed in percent, `100` – `200` (default `130`) |
| `direction_delay` | Enhanced: ms the game waits after you release one of two directions (original `200`, default `60`) |
| `modern_keys`, `gamepad`, `snap_input` | Enhanced: `1` = on, `0` = off |
| `hd_folder` | where the HD texture pack is (default `hd`, next to the exe) |
| `hd_window` | window height with HD art (4:3; `720` = 960 × 720) |
| `hd_cache_mb` | most memory the unpacked HD art may use, in MB (default `3072`) |

Whether you play *Original* or *Enhanced* isn't a setting: the game asks at every start.

## 🛠️ How it works

```mermaid
flowchart LR
    A["Your disc image<br>(.iso)"] -->|"first start: check<br>and copy the game files"| B["assets\battlebeast\<br>(on your PC)"]
    B --> C["Code generator<br>(built into battlebeast.exe)"]
    C -->|"~8 MB of C"| D["TinyCC<br>(libtcc.dll)"]
    D -->|"native x86-64,<br>in memory"| E["🦖 Game"]
    F["Windows 3.1 functions<br>re-implemented on SDL2"] --> E
```

The game is a 16-bit Windows 3.1 program, which 64-bit Windows can't start at all. This project
mapped its 9 modules &mdash; 1,469 functions, 84,311 instructions &mdash; and turns each instruction
into equivalent C. The download contains only the *map* (instruction addresses and structure, no
game bytes) plus the generator; your own copy supplies the actual instructions, so the finished
game code only ever exists on your PC. The ~200 Windows functions the game calls are this
project's own C code, shared with [HippoHop-Recomp](https://github.com/Syncr0ndi/HippoHop-Recomp),
another 7th Level game on the same engine.

More detail: [program and port notes](docs/PLATFORM.md) · [recompiler design](docs/RECOMP.md) ·
[roadmap](docs/ROADMAP.md)

## 🧱 Building from source

You need Windows, Python 3, CMake, Ninja and LLVM-MinGW (clang). CMake downloads SDL2 and TinyCC
itself. See the [**development guide**](docs/DEVELOPMENT.md) for the full steps, tools and tests.

## ❓ FAQ

**Where do I get the `.iso`?**
This project can't help with that. Make an image of a CD you own (for example with ImgBurn) and
pick that.

**It says "That file can't be used".**
The image isn't the Windows Battle Beast disc &mdash; the message says what's missing (the game
lives in the disc's `BEAST` folder).

**Is this an emulator?**
No. The game's own program is recompiled to native code and the Windows functions it uses are
re-implemented. A reference interpreter is kept only as a safety net for code the map might have
missed, and for testing; in normal play it runs nothing.

**The controls feel stiff.**
That's the 1995 original. Choose **Enhanced** at the start for modern controls, gamepads, faster
fights and snappier input.

**Why is Enhanced greyed out?**
Your disc is the 1.0 OEM release and the HD texture pack isn't next to the game (or is incomplete):
the note under the buttons says which. Put the pack's `hd` folder next to `battlebeast.exe`.

**Where do I get the HD texture pack?**
From the [Internet Archive](https://archive.org/details/bbhd-textures-pack) (`BBHD-TexturesPack.zip`). It isn't on GitHub because it
contains the game's own artwork (upscaled), which this repository never includes.

**I have a different version of the game. Can I get HD art?**
Not yet: the pack is made for the 1.0 OEM disc and only used with it. *Enhanced* still gives you
the modern controls, gamepads, faster fights and snappier input.

**Can I share my `assets` folder?**
No &mdash; it contains the game's files. Share only the release zip.

## 🙏 Credits & licence

- *Battle Beast* &copy; 1995 7th Level, Inc. This is an unofficial, non-commercial fan project, not
  affiliated with or endorsed by the rights holders. If a rights holder asks for it to be taken down, it will be.
- Win16 function ordinals and argument sizes come from the [Wine](https://www.winehq.org/) project's `.spec` files.
- [SDL2](https://www.libsdl.org/) (zlib) · [TinyCC](https://github.com/TinyCC/tinycc) (LGPL-2.1, shipped as a replaceable `libtcc.dll`)
- Developed with assistance from [Claude](https://claude.com/claude-code) by Anthropic.

This project's own code is released under the [MIT licence](LICENSE) &copy; 2026 Syncr0ndi.
The licence covers only this project's code &mdash; not the game itself.
