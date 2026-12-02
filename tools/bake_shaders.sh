#!/bin/bash
# The shader bank: runs a Vita build in Vita3K with ux0:data/scpcb/bake_shaders present, so the console's own
# compiler (LIBSHACCCG, from your Vita) compiles every program, then copies them into shaders/ (packed into the VPK
# as app0:shaders/). Run it after any change to the GLSL in src/gfx.c, then build again; the game logs "(compiled)"
# instead of "(prebuilt)" for a program whose bank file is stale.
#   tools/bake_shaders.sh <vpk>
set -e
cd "$(dirname "$0")/.."
OUT=$(tools/emu/scp_run.sh "$1" 120 bake bake | sed -n 's/^results: //p')
n=$(ls "$OUT/shaders"/*.bin 2>/dev/null | wc -l)
[ "$n" -ge 16 ] || { echo "bake failed ($n programs): see $OUT/log.txt"; exit 1; }
mkdir -p shaders && cp "$OUT/shaders"/*.bin shaders/
grep "shader bank\|program" "$OUT/log.txt"
ls -la shaders
