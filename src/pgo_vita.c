/* Profile-guided optimisation (Vita): a training build (make -f Makefile.vita PGO=gen) counts how often every branch
 * of the game's code goes which way; at the end of the bench tour scp_pgo_dump writes all the counters into one file,
 * ux0:data/scpcb/pgo.stream. tools/pgo.sh runs that tour in Vita3K (the counts depend only on what the code
 * does, not on its speed, so the emulator trains as well as the console), recreates the .gcda files from the stream
 * (arm-vita-eabi-gcov-tool merge-stream) and puts them next to build_vita's objects, from which the normal build
 * (PGO=use) lays out and optimises the hot code. Code the tour never ran is optimised as without a profile
 * (-fprofile-partial-training). (Grarak's Monster Hunter Tri port reports +13% from its profile.) */
#include "plat.h"

#if defined(SCP_PGO_GEN) && defined(SCP_PGO_CLANG)
/* clang's instrumented build (-fprofile-instr-generate, LLVM's profile runtime built for the Vita by psp2-tooling's
 * pgo/build-profile-rt.sh): the system ends an app without an exit hook, so the counters are written here, into a
 * memory block and then the card, as Grarak's README says. On the PC: llvm-profdata merge -> pgo/scp.profdata. */
#include <psp2/io/fcntl.h>
#include <psp2/kernel/sysmem.h>
#include <stdint.h>

uint64_t __llvm_profile_get_size_for_buffer(void);
int __llvm_profile_write_buffer(char *buffer);

void scp_pgo_dump(void)
{
    uint64_t size = __llvm_profile_get_size_for_buffer();
    unsigned blk = ((unsigned)size + 0xFFFFu) & ~0xFFFFu;
    SceUID mb = sceKernelAllocMemBlock("pgo-profile", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, blk, NULL);
    void *base = NULL;
    SceUID fd;
    if (mb < 0 || sceKernelGetMemBlockBase(mb, &base) < 0) { plat_log("pgo: no memory for the profile (%u bytes)", (unsigned)size); return; }
    if (__llvm_profile_write_buffer((char *)base) != 0) { plat_log("pgo: the runtime could not write the profile"); sceKernelFreeMemBlock(mb); return; }
    fd = sceIoOpen("ux0:data/scpcb/pgo.profraw.tmp", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd >= 0) {
        sceIoWrite(fd, base, (SceSize)size);
        sceIoClose(fd);
        plat_rename("ux0:data/scpcb/pgo.profraw.tmp", "ux0:data/scpcb/pgo.profraw");
        plat_log("pgo: clang profile (%u bytes) written to ux0:data/scpcb/pgo.profraw", (unsigned)size);
    }
    sceKernelFreeMemBlock(mb);
}
#elif defined(SCP_PGO_GEN)
#include <gcov.h>
#include <stdio.h>
#include <stdlib.h>

extern const struct gcov_info *const __start_gcov_info[];
extern const struct gcov_info *const __stop_gcov_info[];

static void write_chunk(const void *data, unsigned size, void *file) { fwrite(data, 1, size, (FILE *)file); }
static void write_filename(const char *name, void *file) { __gcov_filename_to_gcfn(name, write_chunk, file); }
static void *allocate(unsigned size, void *arg) { (void)arg; return malloc(size); }

void scp_pgo_dump(void)
{
    const struct gcov_info *const *info;
    unsigned n = 0;
    FILE *f = fopen("ux0:data/scpcb/pgo.stream.tmp", "wb");
    if (!f) { plat_log("pgo: cannot write the profile"); return; }
    for (info = __start_gcov_info; info != __stop_gcov_info; info++, n++)
        __gcov_info_to_gcda(*info, write_filename, write_chunk, allocate, f);
    fclose(f);
    plat_rename("ux0:data/scpcb/pgo.stream.tmp", "ux0:data/scpcb/pgo.stream");
    plat_log("pgo: profile of %u objects written to ux0:data/scpcb/pgo.stream", n);
}
#else
void scp_pgo_dump(void) {}
#endif
