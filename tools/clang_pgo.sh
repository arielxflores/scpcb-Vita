#!/bin/bash
# Records the profile of the release build (pgo/scp.profdata): the instrumented game and vitaGL (Makefile.vita
# PGO=gen, tools/vglclang.sh gen; LLVM's profile runtime for the Vita, PROFRT in local.mk: compiler-rt 21.1.8's
# profile library with the Vita files of Grarak's psp2-tooling, pgo/) play the whole benchmark tour in Vita3K, the
# game writes ux0:data/scpcb/pgo.profraw at "BENCH done", and llvm-profdata merges it. The counts are what the code
# does, not its speed, so the emulator records what the console would. Then vitaGL is compiled again with it
# (tools/vglclang.sh use and lto). Retrain after larger changes: changed functions lose their profile.
#   tools/clang_pgo.sh [last=N]
set -e
cd "$(dirname "$0")/.."
[ -f tools/local.env ] && . tools/local.env
: "${LLVM:?set LLVM (tools/local.env)}"
export PATH=$VITASDK/bin:$PATH
P=${V3K_PREF:-$HOME/.local/share/Vita3K/Vita3K}
rm -f scp.elf scp.velf eboot.bin
tools/vglclang.sh gen                                # (vitaGL instrumented too: its draw path is CPU time)
make -f Makefile.vita TC=clang VGL=clang PGO=gen -j2 >/dev/null
rm -f scp.elf scp.velf eboot.bin
OUT=$(tools/emu/scp_run.sh scp-vita-pgogen.vpk 3600 cpgo bench "$@" | sed -n 's/^results: //p')
S=$P/ux0/data/scpcb/pgo.profraw
[ -s "$S" ] || { echo "no profile written: see $OUT/log.txt"; exit 1; }
cp "$S" "$OUT/pgo.profraw"; rm -f "$S"
mkdir -p pgo
"$LLVM/bin/llvm-profdata" merge -o pgo/scp.profdata "$OUT/pgo.profraw"
tools/vglclang.sh use
tools/vglclang.sh lto
echo "profile: pgo/scp.profdata from $OUT"
"$LLVM/bin/llvm-profdata" show pgo/scp.profdata | tail -4
grep "BENCH tour all\|pgo:" "$OUT/log.txt"
