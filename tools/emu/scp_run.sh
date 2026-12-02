#!/bin/bash
# Runs a Vita build of the game in Vita3K, headless (Xvfb), for tests, the profile and the shader bank.
#   tools/emu/scp_run.sh <vpk> <seconds> <label> [bench [last=N] [auto]] [bake] [nocompiler] [config lines...]
#   bench: the benchmark tour (or its last N points; auto: with the Auto frame rate); bake: compile every shader
#   and write the bank; nocompiler: without libshacccg.suprx; other words: lines for config.txt (aa=0, dynres=0 ...)
# Installs the VPK, lays out ux0:data/scpcb (the game data symlinked from SCP_DATA), runs it for <seconds> with a
# screenshot of the Vita's screen every 10 s, and leaves the game's log, the screenshots and Vita3K's log in
# EMU_RESULTS/<label>-N/. Settings (the environment or tools/local.env): V3K (the Vita3K binary), V3K_PREF (its
# data folder, ~/.local/share/Vita3K/Vita3K), SCP_DATA (the unpacked game data), LIBSHACCCG (libshacccg.suprx from
# your own Vita, for the shader compiler), EMU_RESULTS (./emu-results). Speed in the emulator is not the Vita's.
set -u
here=$(cd "$(dirname "$0")/../.." && pwd)
[ -f "$here/tools/local.env" ] && . "$here/tools/local.env"
VPK=$(readlink -f "$1"); SECS=${2:-120}; LABEL=${3:-run}; shift 3 || true
: "${V3K:?set V3K to the Vita3K binary (tools/local.env)}"
: "${SCP_DATA:?set SCP_DATA to the unpacked game data (tools/local.env)}"
P=${V3K_PREF:-$HOME/.local/share/Vita3K/Vita3K}
RES=${EMU_RESULTS:-$here/emu-results}
n=1; while [ -e "$RES/$LABEL-$n" ]; do n=$((n + 1)); done
OUT=$RES/$LABEL-$n; mkdir -p "$OUT"
[ -d "$P/ux0/data/scpcb_viewer" ] && [ ! -e "$P/ux0/data/scpcb" ] && mv "$P/ux0/data/scpcb_viewer" "$P/ux0/data/scpcb"
D="$P/ux0/data/scpcb"; mkdir -p "$D"
ln -sfn "$SCP_DATA" "$D/data"
rm -f "$D/log.txt" "$D/log_prev.txt" "$D/bench.txt" "$D/config.txt" "$D/bake_shaders"
BENCH=0; LAST=; NOCC=0; AUTO=0
for kv in "$@"; do
  case "$kv" in
    bench) BENCH=1 ;;
    bake) rm -rf "$D/shaders"; touch "$D/bake_shaders" ;;
    nocompiler) NOCC=1 ;;
    last=*) LAST=$kv ;;
    auto) AUTO=1 ;;
    *) echo "$kv" >> "$D/config.txt" ;;
  esac
done
[ $BENCH = 1 ] && { printf 'title=5\ntour=hello\n' > "$D/bench.txt"; [ -n "$LAST" ] && echo "$LAST" >> "$D/bench.txt"; [ $AUTO = 1 ] && echo "auto=1" >> "$D/bench.txt"; }
[ -f "$D/config.txt" ] && cp "$D/config.txt" "$OUT/config.txt"
mkdir -p "$P/ur0/data/external"
if [ $NOCC = 1 ] || [ -z "${LIBSHACCCG:-}" ]; then      # (as on a Vita without the shader compiler installed)
  rm -f "$P/ur0/data/external/libshacccg.suprx" "$P/ur0/data/libshacccg.suprx"
else
  cp -f "$LIBSHACCCG" "$P/ur0/data/external/libshacccg.suprx"
  cp -f "$LIBSHACCCG" "$P/ur0/data/libshacccg.suprx"
fi
export DISPLAY=:99 SDL_AUDIODRIVER=dummy XDG_RUNTIME_DIR=${TMPDIR:-/tmp}/scp-emu-xdg
mkdir -p "$XDG_RUNTIME_DIR"; chmod 700 "$XDG_RUNTIME_DIR"
pgrep -x Xvfb >/dev/null || (Xvfb :99 -screen 0 1280x800x24 >/dev/null 2>&1 &); sleep 1
pkill -x Vita3K 2>/dev/null; sleep 1
rm -rf "$P/ux0/app/SCPV00001"           # (else Vita3K asks whether to reinstall)
# (a relative path: Vita3K takes "/..." arguments for Windows-style options)
cp -f "$VPK" "$OUT/app.vpk"
(cd "$OUT" && "$V3K" app.vpk > "$OUT/v3k.log" 2>&1 &)
t=0
while [ $t -lt "$SECS" ]; do
  sleep 10; t=$((t + 10))
  pgrep -x Vita3K >/dev/null || { echo "emulator exited at $t s"; break; }
  import -window root "$OUT/shot-$(printf %03d $t).png" 2>/dev/null
  grep -q "BENCH done" "$D/log.txt" 2>/dev/null && { echo "bench done at $t s"; break; }
  [ -f "$D/bake_shaders" ] && [ $(ls "$D/shaders" 2>/dev/null | wc -l) -ge ${BAKE_N:-16} ] && { sleep 2; echo "shaders baked at $t s"; break; }
done
pkill -x Vita3K; sleep 2
rm -f "$OUT/app.vpk"
cp "$D/log.txt" "$OUT/log.txt" 2>/dev/null
cp "$D/log_prev.txt" "$OUT/log_prev.txt" 2>/dev/null
[ -f "$D/bake_shaders" ] && { cp -r "$D/shaders" "$OUT/shaders"; rm -f "$D/bake_shaders"; }
echo "results: $OUT"
grep -E "FATAL|shader .* failed|BENCH tour all|BENCH done" "$OUT/log.txt" 2>/dev/null | tail -4
