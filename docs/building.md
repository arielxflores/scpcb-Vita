# Building

The build runs on Linux (or WSL). No game files are needed to build; the game data is built separately (see the
end of this page) and released as `scpcb-Vita-data.zip`.

## What it needs

- [VitaSDK](https://vitasdk.org/) with its standard packages, and `VITASDK` set (the build uses
  `$VITASDK/bin/arm-vita-eabi-*`)
- The libraries the game links, built and installed into VitaSDK:
  - [vitaGL](https://github.com/Rinnegatamante/vitaGL) at commit `e1473ff` with this port's changes,
    `vitagl/vitagl-scpvita.patch`
  - [vitaShaRK](https://github.com/Rinnegatamante/vitaShaRK) and
    [math-neon](https://github.com/Rinnegatamante/math-neon)
  - `libSceShaccCgExt.a` from `vitagl/shacccgext-stub.c` (vitaShaRK links against SceShaccCgExt; the stub's
    functions do nothing, which is all the game needs)
- For the release build: [LLVM 21](https://github.com/llvm/llvm-project/releases/tag/llvmorg-21.1.8)
  (the `LLVM-21.1.8-Linux-X64.tar.xz` release: `clang`, `llvm-ar`, `llvm-link`, `opt`, `llc`, `llvm-profdata`)

```
# the libraries (from a folder outside this repository)
git clone https://github.com/Rinnegatamante/math-neon && make -C math-neon && make -C math-neon install
git clone https://github.com/Rinnegatamante/vitaShaRK && make -C vitaShaRK && make -C vitaShaRK install
git clone https://github.com/Rinnegatamante/vitaGL && cd vitaGL && git checkout e1473ff
git apply /path/to/scpcb-Vita/vitagl/vitagl-scpvita.patch
make NO_DEBUG=1 HAVE_GLSL_SUPPORT=1 NO_SPLASHSCREEN=1 && make install && cd ..
$VITASDK/bin/arm-vita-eabi-gcc -O2 -c /path/to/scpcb-Vita/vitagl/shacccgext-stub.c -o shacccgext-stub.o
$VITASDK/bin/arm-vita-eabi-ar rcs $VITASDK/arm-vita-eabi/lib/libSceShaccCgExt.a shacccgext-stub.o
```

## The simple build (VitaSDK's gcc)

```
make -f Makefile.vita TC=gcc BUILD=1
```

Result: `scp-vita-1.vpk`. `BUILD` is the number the log and the title screen show. This build is compiled with
VitaSDK's gcc at `-O2` against the installed vitaGL.

## The release build (clang 21, profile-guided, link-time optimised)

The released VPK is compiled by clang 21 with the profile in `pgo/scp.profdata` (recorded by playing the
benchmark tour, see below), and optimised as one program together with vitaGL (link-time optimisation: the game's
calls into vitaGL can be inlined, unused vitaGL code is left out). It is linked by VitaSDK's gcc as usual.

Paths go in `local.mk` (for make) and `tools/local.env` (for the scripts), both left out of the repository:

```
# local.mk
LLVM = /opt/LLVM-21.1.8-Linux-X64
# tools/local.env
LLVM=/opt/LLVM-21.1.8-Linux-X64
VITAGL_SRC=/path/to/vitaGL            # the patched source tree from above
```

```
tools/vglclang.sh lto          # vitaGL's C files compiled by clang (as LLVM bitcode) into build/vitagl-lto
make -f Makefile.vita BUILD=1
```

`tools/vglclang.sh use` makes a clang-compiled `libvitaGL.a` instead (`build/vitagl-clang`), linked without
link-time optimisation with `LTO=0`. `TC=gcc` (above) uses neither.

## The shader bank

The game's GLSL shaders (in `src/gfx.c`) are compiled ahead of time by the console's own shader compiler, and the
results (`shaders/*.bin`) are packed into the VPK, so players do not need `libshacccg.suprx`. After changing a
shader, rebuild the bank with `tools/bake_shaders.sh <vpk>`: it runs the build in [Vita3K](https://vita3k.org/),
which compiles the shaders with the `libshacccg.suprx` from your own Vita (see `tools/emu/`), then build again.
A shader missing from the bank is compiled on the Vita when `libshacccg.suprx` is installed there.

## The profile

`tools/clang_pgo.sh` records `pgo/scp.profdata`: it builds an instrumented version of the game and of vitaGL
(`PGO=gen`), runs the benchmark tour in Vita3K (the counts of which code runs how often are the same as on the
console), and merges the result. It needs LLVM's profile runtime built for the Vita (`PROFRT` in `local.mk`:
compiler-rt 21.1.8's profile library with the Vita support files of Grarak's
[psp2-tooling](https://github.com/Grarak/psp2-tooling), `pgo/`). Retrain after larger code changes: changed
functions lose their profile.

## The benchmark and the test tools

With `ux0:data/scpcb/bench.txt` present the game runs a benchmark instead of starting normally:

```
title=5          (seconds on the title screen)
tour=hello       (a new game with this seed, then a walk through every room of the map)
last=200         (only the tour's last 200 points)
auto=1           (vsync on and the Auto frame rate at work, instead of free-running)
```

It logs `BENCH` lines to `log.txt` (frame times by zone, the GPU's share, slow frames, hitches with the phase of
the frame they came from, slow loads) and quits after `BENCH done`. `tools/profreport.py` reads a CPU profile taken
on the Vita with psp2prof against the build's ELF.

## The PC build

`make -f Makefile.pc scp` builds the game for Linux (SDL2, OpenGL 2.1) from the same code, for development: it runs
the same benchmark (`SCP_BENCH=bench.txt`) and has test switches (`SCP_SEED`, `SCP_WARP=room`, `SCP_SHOT_AT=frame`
with `SCP_SHOT=file.png`, `SCP_GOD`, `SCP_SPAWN`, ...: see `getenv` in `src/main.c`). Run it with `SCP_DATA`
pointing at the unpacked game data (the zip's `scpcb/data` folder).

## The game data

The data in `scpcb-Vita-data.zip` was converted from SCP - Containment Breach v1.3.11's files: the rooms (RMesh)
merged with their props and doors into `.scr` files, the models (B3D, `tools/b3d2scm.py`, `tools/b3d2sca.py`) into
`.scm` / `.sca`, the textures into DXT-compressed `.stx`, the lightmaps re-saved as PNG, the sounds kept as OGG.
`tools/scr.py` reads and writes the room files.
