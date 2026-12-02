#!/bin/bash
# vitaGL's C files compiled by clang 21 for the release build (docs/building.md):
#   tools/vglclang.sh lto    LLVM bitcode in $VGL_LTO (build/vitagl-lto), optimised with the game (Makefile.vita LTO=1)
#   tools/vglclang.sh use    a libvitaGL.a in $VGL_CLANG (build/vitagl-clang), compiled with the profile
#   tools/vglclang.sh gen    the same, instrumented to record the profile (tools/clang_pgo.sh)
#   tools/vglclang.sh off    the same without the profile
# Needs LLVM (an LLVM 21 install), VITASDK and VITAGL_SRC (vitaGL's source with vitagl/vitagl-scpvita.patch applied
# and built once with make, for its C++ files' objects), from the environment or tools/local.env. The same defines
# as the gcc build (-DSKIP_ERROR_HANDLING, no splash screen), -O3.
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
[ -f "$here/tools/local.env" ] && . "$here/tools/local.env"
M=${1:-off}
: "${LLVM:?set LLVM to an LLVM 21 install (tools/local.env)}"
: "${VITASDK:?set VITASDK}"
: "${VITAGL_SRC:?set VITAGL_SRC to the patched vitaGL source (tools/local.env)}"
L=$LLVM/bin
D=${VGL_CLANG:-$here/build/vitagl-clang}
[ "$M" = lto ] && D=${VGL_LTO:-$here/build/vitagl-lto}
[ -d "$D/source" ] || { mkdir -p "$(dirname "$D")"; cp -r "$VITAGL_SRC" "$D"; }
cd "$D"
F="--target=armv7a-none-eabihf -mcpu=cortex-a9 -mfpu=neon -mthumb -mfloat-abi=hard -fno-pic -fshort-enums \
   --sysroot=$VITASDK/arm-vita-eabi -D__vita__=1 -g -O3 -ffast-math -Wno-incompatible-pointer-types \
   -Wno-unknown-warning-option -Isource -DSKIP_ERROR_HANDLING -DSKIP_SPLASHSCREEN"
case $M in
  gen) F="$F -fprofile-instr-generate" ;;
  use) F="$F -fprofile-instr-use=$here/pgo/scp.profdata -Wno-profile-instr-out-of-date -Wno-profile-instr-unprofiled" ;;
  lto) F="$F -flto -fprofile-instr-use=$here/pgo/scp.profdata -Wno-profile-instr-out-of-date -Wno-profile-instr-unprofiled" ;;
esac
# (the AEABI half-float names clang calls; VitaSDK's libgcc has them only as __gnu_f2h_ieee / __gnu_h2f_ieee)
cat > source/utils/aeabi_half.c <<'EOC'
extern unsigned short __gnu_f2h_ieee(float);
extern float __gnu_h2f_ieee(unsigned short);
unsigned short __aeabi_f2h(float f) { return __gnu_f2h_ieee(f); }
float __aeabi_h2f(unsigned short h) { return __gnu_h2f_ieee(h); }
EOC
n=0
for c in source/*.c source/utils/*.c source/utils/preprocessor/*.c; do
  [ -f "$c" ] || continue
  "$L/clang" $F -DVGL_GIT_HASH='"clang"' -c "$c" -o "${c%.c}.o" &
  n=$((n + 1)); [ $((n % 2)) = 0 ] && wait
done
wait
rm -f libvitaGL.a
"$L/llvm-ar" rcs libvitaGL.a $(find source -name "*.o")
echo "vitaGL (clang, $M): $n files -> $D"
