# SCP - Containment Breach for the PS Vita

A native PS Vita port of **SCP - Containment Breach** (v1.3.11, by Joonas "Regalis" Rikkonen and contributors). The
game is rewritten in C from its [Blitz3D source](https://github.com/Regalis11/scpcb), system by system, with a
renderer for the Vita's GPU (vitaGL), sound, controls and menus made for the handheld. It is not an emulator or a
wrapper around the PC game.

The game's files (rooms, models, textures, sounds) are converted for the Vita and released alongside the program,
under the same Creative Commons license as the original game: see [Game data](#game-data).

This is an unofficial port. It is not affiliated with or endorsed by the game's authors or the SCP Foundation wiki.

<p align="center">
  <img src="docs/screenshots/1.jpg" width="49%">
  <img src="docs/screenshots/2.jpg" width="49%">
  <img src="docs/screenshots/3.jpg" width="49%">
  <img src="docs/screenshots/4.jpg" width="49%">
</p>

## What works

- The whole game: the intro, Light and Heavy Containment, the Entrance Zone, the maintenance tunnels, the pocket
  dimension, SCP-860-1's forest, SCP-1499's dimension and the endings at Gate A and Gate B, from a random or typed
  map seed, on Safe, Euclid and Keter.
- The SCPs and the other characters with their behaviour from the PC version (SCP-173, 106, 096, 049 and its
  zombies, 939, 966, 860-2, 513-1, 372, 1048, the guards, MTF units and more), the items and documents, SCP-914 with
  every recipe, SCP-294's drinks, SCP-012, 079, 1123, 1162 and the rest of the events.
- Saving and loading as in the PC version (any time on Safe, at the lit computer screens on Euclid, and on Keter a
  save that is deleted when you die), achievements, and the PC version's random map generation.
- The picture of the PC version: lightmapped rooms, fog, light glows, decals, particles, the blur and the screen
  effects (the gas mask, night vision, the blinking), drawn at the Vita's 960 x 544 with 4x anti-aliasing.

The 3D view is drawn at full resolution while the GPU keeps up and narrower while it does not (a dynamic
resolution, as Killzone: Mercenary does), and the frame rate is 60 fps, or a steady 30 fps where 60 does not hold
(Options > Frame rate limit).

## Installation

Requirements:

- A PS Vita (or PS TV) running HENkaku / Ensō
- About 450 MB free on `ux0:` (the game data: 190 MB to copy, 220 MB unpacked)
- Recommended: the [CapUnlocker](https://github.com/GrapheneCt/CapUnlocker) kernel plugin, which lets the game run
  its sound on the Vita's fourth CPU core. The game runs without it.

The game's shaders come already compiled in the package, so `libshacccg.suprx` is not needed.

Steps:

1. Download `scpcb-Vita.vpk` and `scpcb-Vita-data.zip` from the
   [releases page](https://github.com/arielxflores/scpcb-Vita/releases).
2. Install `scpcb-Vita.vpk` with VitaShell.
3. Copy `scpcb-Vita-data.zip` as it is to `ux0:data/` with VitaShell (USB or FTP).
4. Start **SCP: CB** from the LiveArea. The first start unpacks the game data (about two minutes; the screen shows the
   progress) and then deletes the zip.

Instead of step 3, the zip can be unpacked on a computer into `ux0:data/` (it makes `ux0:data/scpcb/data/`).

## Game data

`scpcb-Vita-data.zip` holds the game's files converted for the Vita: the rooms as single meshes with their
lightmaps, the models, the textures recompressed for the Vita's GPU, the sounds and the text files. It unpacks into
`ux0:data/` as `ux0:data/scpcb/data/`.

The data is converted from SCP - Containment Breach v1.3.11 and is distributed under the game's license,
[CC BY-SA 3.0](https://creativecommons.org/licenses/by-sa/3.0/). Its credits are in `Credits.txt` inside the zip.

## Controls

| Button | In the game |
|---|---|
| Left stick | Move |
| Right stick | Look |
| R | Sprint |
| L | Blink (hold to keep the eyes shut) |
| Cross | Use: doors, buttons, items, documents |
| Square or Down | Crouch |
| Triangle | Inventory |
| Circle | Put the held item away / close |
| START | Pause menu (save, load, options) |

In the inventory: Cross uses or reads, Triangle moves an item (onto another item to combine them), Square drops it,
Circle closes. The menus and the inventory also take the touch screen: tap a button, a save or an item, and the
< and > of an option.

## Options

Options in the pause menu and on the title screen:

- **Resolution**: Adaptive (the 3D view narrows while the GPU cannot keep up) or Full.
- **Anti-aliasing**: 4x MSAA, 2x or off (on the next start).
- **Frame rate limit**: Auto (60, or a steady 30 where 60 does not hold), 30 FPS or 60 FPS.
- **View distance**: Short (the fog at 6 metres everywhere) or As on PC (lit places are seen farther, as in the PC
  version; heavier for the GPU).
- **Blur effect**, **FPS counter**, **Show HUD**, look sensitivity, inverted look, volumes.

## Troubleshooting

- **"The game's data was not found"**: `scpcb-Vita-data.zip` must be in `ux0:data/` (or `ux0:data/scpcb/`) as it
  was downloaded, or unpacked into `ux0:data/` so that `ux0:data/scpcb/data/rooms.txt` exists. A zip that was
  renamed is not found.
- **The game closes by itself**: it crashed. Attach `ux0:data/scpcb/log.txt` and the console's crash dump (the
  newest `ux0:data/psp2core-*.psp2dmp`) to a bug report.
- **The picture breaks up or freezes with plugins installed** (plugins that hook the display or the game): start
  the game once with them turned off, then turn them back on one at a time to find the one at fault.

## Notes

- Saves, settings (`config.txt`) and the log (`log.txt`, `log_prev.txt`) are kept in `ux0:data/scpcb/`.
- The port runs the Vita at its standard maximum clocks (CPU 444 MHz, GPU 222 MHz); no overclocking plugin is used
  or needed.

## Building

See [docs/building.md](docs/building.md). The release build needs VitaSDK, vitaGL with this port's changes
(`vitagl/vitagl-scpvita.patch`) and LLVM 21; a simpler build with VitaSDK's own compiler works too. No game files
are needed to build. How the port is put together is described in [docs/technical.md](docs/technical.md).

## Credits

- Joonas "Regalis" Rikkonen and the contributors of
  [SCP - Containment Breach](https://github.com/Regalis11/scpcb) (programming, models, sounds, music, voices: see
  `Credits.txt` in the game data), and the authors of the [SCP Foundation](https://scp-wiki.wikidot.com/) works the
  game is based on
- [Rinnegatamante](https://github.com/Rinnegatamante) for vitaGL and vitaShaRK
- [Grarak](https://github.com/Grarak) for the core layout and profile-guided build of his Monster Hunter Tri port
  and for [psp2-tooling](https://github.com/Grarak/psp2-tooling), used to profile and train the build
- [GrapheneCt](https://github.com/GrapheneCt) for CapUnlocker
- The [VitaSDK](https://vitasdk.org/) team and the [Vita3K](https://vita3k.org/) project
- The third-party code used by the port is listed in [THIRD_PARTY.md](THIRD_PARTY.md).

## License

SCP - Containment Breach and its source code are licensed under the
[Creative Commons Attribution-ShareAlike 3.0](https://creativecommons.org/licenses/by-sa/3.0/) license. This port
is an adaptation of it (its code follows the original's, converted to C) and is under the same license, as is the
converted game data: see [LICENSE](LICENSE). `vitagl/vitagl-scpvita.patch` modifies vitaGL and is under vitaGL's
license (LGPL-3.0).
