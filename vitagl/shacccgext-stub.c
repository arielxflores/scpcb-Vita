/* Stands in for SceShaccCgExt (bythos14's extension library for the system's shader compiler, which needs taiHEN):
 * vitaShaRK links against it. The game's shaders come compiled in its shader bank, and those it compiles itself
 * need none of Sony's Cg extensions, so these do nothing. Build it into $VITASDK/arm-vita-eabi/lib/libSceShaccCgExt.a
 * (see docs/building.md). */
#include <psp2/shacccg.h>

int sceShaccCgExtEnableExtensions(void) { return 0; }
int sceShaccCgExtDisableExtensions(void) { return 0; }
void sceShaccCgExtSetInternalSourceFile(const SceShaccCgSourceFile *f) { (void)f; }
