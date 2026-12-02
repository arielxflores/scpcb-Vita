# How the port is put together

The PC game is written in Blitz3D. The port is a rewrite of its code in C, system by system (`Main.bb`, `MapSystem.bb`,
`NPCs.bb`, `Items.bb`, `UpdateEvents.bb`...), on a small platform layer: `src/plat_vita.c` for the Vita (vitaGL,
SceCtrl, SceTouch, SceAudio) and `src/plat_pc.c` for a Linux build of the same code (SDL2, OpenGL 2.1) used for
development and automated tests.

## Source layout

| File | What it holds |
|---|---|
| `main.c` | The frame loop, the camera and frame pacing, the dynamic resolution, the benchmark |
| `map.c`, `world.c`, `room.c`, `coll.c`, `nav.c` | Map generation (`CreateMap`), room streaming and drawing, doors, collision, waypoints |
| `player.c`, `items.c`, `hud.c`, `menu.c` | Movement, the inventory and items, the HUD, the menus and options |
| `npcs.c`, `scp049.c`, `scp106.c`, `mtf.c`, `humans.c` | The characters |
| `events.c`, `intro.c`, `endings.c`, `d1499.c`, `scp294.c` | The rooms' events, the intro, the endings, SCP-1499's dimension, SCP-294 |
| `gfx.c`, `model.c`, `particles.c`, `decals.c` | Shaders, textures, models, effects |
| `audio.c` | The mixer, 3D sound, music |
| `save.c`, `game.c`, `achv.c` | Saves, achievements |

## Rendering

- The shaders are GLSL that vitaGL translates for the Vita's GPU. The colour work runs in half precision (fewer
  instructions on the SGX, varyings in half the registers); positions and texture coordinates stay full precision.
  They are compiled ahead of time with the console's compiler into a bank packed with the game (`shaders/`).
- Opaque geometry is drawn first, then the alpha-tested surfaces nearest room first (a discarding shader can still
  test depth early), then the blended ones. The fog vignette and the darkness are folded into the pass that copies
  the 3D view to the screen.
- The 3D view goes into one 960 x 544 target with 4x MSAA. While the GPU cannot keep up it is drawn into a smaller,
  scissored part of it (the GPU skips the tiles outside) and stretched, in steps from 960 to 480 wide, with each step
  down kept only if it actually made the frame faster; while the camera stands still the view goes back up toward
  full size as far as 30 fps allows.
- Frame rate: 60 while frames fit one display refresh; a steady 30 (each frame two refreshes) while 10% of them do
  not, instead of mixing the two; back to 60 once a frame timed alone with the GPU fits again. The game's time step
  is snapped to whole refreshes, so motion stays smooth.

## Loading and streaming

- Rooms are streamed as the player moves: a loader thread reads and decompresses them, and the main thread uploads
  them to the GPU a few milliseconds per frame. Characters' models are read on a thread too.
- The pictures and models the game would otherwise read in the middle of play (decals, particles, the HUD's
  overlays, the events' props, the items in the map) are read at the loading screen.
- The log is written by a thread of its own, so a busy memory card never stalls a frame.

## Threads and cores

The game runs on core 0 alone; the room loader and the log on core 1; vitaGL's garbage collector on core 2; the
sound mixer and decoder on core 3 when the CapUnlocker plugin gives applications the fourth core (on core 2
otherwise). Every thread is created on its core.

## Build

The release build is compiled by clang 21 with a profile of the benchmark tour (profile-guided optimisation) and
link-time optimised together with vitaGL, then linked by VitaSDK's gcc: see [building.md](building.md).

## File formats (the game data)

| Extension | What it is |
|---|---|
| `.scr` | A room: its mesh in batches by texture and lightmap, collision triangles in a grid, lights, waypoints, props |
| `.scm` | A static model |
| `.sca` | An animated model with its bones and frames |
| `.stx` | A texture: DXT1/DXT5 with its mip levels |
| `.ogg` | Sounds and music, as in the PC version |
