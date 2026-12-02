# Third-party code and data

## In the Vita program (linked into `eboot.bin`)

| Component | Use | License |
|---|---|---|
| [vitaGL](https://github.com/Rinnegatamante/vitaGL) by Rinnegatamante, with this port's changes (`vitagl/vitagl-scpvita.patch`) | OpenGL-style rendering on the Vita's GPU | LGPL-3.0 |
| [vitaShaRK](https://github.com/Rinnegatamante/vitaShaRK) by Rinnegatamante | Shader compilation at run time (for vitaGL; used only for a shader missing from the package's shader bank) | LGPL-3.0 |
| [math-neon](https://github.com/vitasdk/packages/tree/master/math-neon) by Lachlan Tychsen-Smith | NEON maths routines (for vitaGL) | MIT |
| [stb_image, stb_image_write, stb_truetype, stb_vorbis](https://github.com/nothings/stb) by Sean Barrett (`src/third_party/`) | PNG and JPEG pictures, zlib, fonts, OGG Vorbis sounds | public domain (Unlicense) or MIT |
| newlib, libstdc++ and the [VitaSDK](https://vitasdk.org/) system stubs | C and C++ libraries, system calls | BSD-style / GCC Runtime Library Exception / MIT |

`libshacccg.suprx`, the system's shader compiler, is not included; the game does not need it (its shaders come
compiled in the package). `vitagl/shacccgext-stub.c` stands in for SceShaccCgExt, which vitaShaRK links against: it
is this port's own code (three empty functions), under this repository's license.

## In the game data (`scpcb-Vita-data.zip`)

The content of [SCP - Containment Breach](https://github.com/Regalis11/scpcb) v1.3.11, converted for the Vita:
CC BY-SA 3.0, credits in `Credits.txt` in the data. The fonts in it are the game's own.

## Used at build time only

| Component | Use | License |
|---|---|---|
| [LLVM](https://llvm.org/) 21 (clang, the LTO tools, llvm-profdata) | Compiling the release build | Apache-2.0 with LLVM exception |
| LLVM's compiler-rt profile runtime with the Vita support of [psp2-tooling](https://github.com/Grarak/psp2-tooling) by Grarak | Only in the instrumented build that records the profile (`tools/clang_pgo.sh`); not in the released program | Apache-2.0 with LLVM exception / GPL-3.0 |
| [Vita3K](https://github.com/Vita3K/Vita3K) | Running the instrumented build to record the profile, and compiling the shader bank with the console's own compiler | GPL-2.0 |

## Not included, used when present on the Vita

| Component | Use | License |
|---|---|---|
| [CapUnlocker](https://github.com/GrapheneCt/CapUnlocker) by GrapheneCt | Lets the game run its sound on the fourth CPU core | MIT |
