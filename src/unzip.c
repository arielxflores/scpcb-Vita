/* Unpacks the game data: the release's scpcb-Vita-data.zip (in the game's folder or the one above it, ux0:data/)
 * and the parts the test script uploads (the game's folder: data.zip, data1.zip ...), oldest first, then deletes
 * them. Stored and deflated entries. The release's zip is laid out from ux0:data/ (scpcb/data/..., as VitaDB's
 * downloader unpacks data there); the test parts from the data folder. */
#include "unzip.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "plat.h"
#include "util.h"

static unsigned rd16(const unsigned char *p) { return (unsigned)p[0] | ((unsigned)p[1] << 8); }
static unsigned rd32(const unsigned char *p) { return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24); }

/* the memory card's file system is slow per call (exFAT on the Vita: a few ms for each create, mkdir or write call,
 * on the CPU), so: folders made once (the zip's entries come folder by folder), each file written with one call,
 * straight to its place (an interrupted unpack keeps the zip, which is unpacked again at the next start) */
static double g_t_inflate, g_t_files, g_t_dirs;
static char g_lastdir[600];

static void make_dirs(const char *path)
{
    char tmp[600], *p;
    double t0 = plat_time();
    str_copy(tmp, path, sizeof(tmp));
    p = strrchr(tmp, '/');
    if (!p) return;
    *p = 0;
    if (!strcmp(tmp, g_lastdir)) return;
    str_copy(g_lastdir, tmp, sizeof(g_lastdir));
    for (p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = 0;
            plat_mkdir(tmp);
            *p = '/';
        }
    }
    plat_mkdir(tmp);
    g_t_dirs += plat_time() - t0;
}

static int write_file(const char *path, const void *data, size_t size)
{
    double t0 = plat_time();
    int bad;
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    setvbuf(f, NULL, _IONBF, 0);         /* (unbuffered: newlib writes it in one call) */
    bad = size && fwrite(data, 1, size, f) != size;
    bad |= fclose(f) != 0;
    g_t_files += plat_time() - t0;
    return bad ? -1 : 0;
}

/* an entry's file: "scpcb/data/X" -> the data folder's X, "scpcb/X" -> the game folder's X, anything else is in the
 * data folder already */
static void entry_path(char *out, size_t size, const char *name)
{
    if (!strncmp(name, "scpcb/data/", 11)) snprintf(out, size, "%s/%s", plat_data_dir(), name + 11);
    else if (!strncmp(name, "scpcb/", 6)) snprintf(out, size, "%s/%s", plat_user_dir(), name + 6);
    else snprintf(out, size, "%s/%s", plat_data_dir(), name);
}

/* returns the number of files written, -1 on a broken archive */
static int unzip_file(const char *zip, void (*progress)(const char *name, int done, int total))
{
    FILE *f = fopen(zip, "rb");
    unsigned char eocd[22], *cd = NULL;
    long size, pos;
    unsigned n, cd_size, cd_off, i, off;
    int written = 0;
    if (!f) return -1;
    setvbuf(f, NULL, _IONBF, 0);         /* (each entry's data read with one call) */
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    /* end of central directory (no comment expected; scan back a little in case) */
    for (pos = size - 22; pos >= 0 && pos >= size - 22 - 65536; pos--) {
        fseek(f, pos, SEEK_SET);
        if (fread(eocd, 1, 22, f) == 22 && rd32(eocd) == 0x06054b50) break;
    }
    if (pos < 0 || rd32(eocd) != 0x06054b50) { fclose(f); return -1; }
    n = rd16(eocd + 10);
    cd_size = rd32(eocd + 12);
    cd_off = rd32(eocd + 16);
    cd = (unsigned char *)malloc(cd_size);
    fseek(f, (long)cd_off, SEEK_SET);
    if (!cd || fread(cd, 1, cd_size, f) != cd_size) { free(cd); fclose(f); return -1; }
    for (i = 0, off = 0; i < n && off + 46 <= cd_size; i++) {
        const unsigned char *h = cd + off;
        unsigned method = rd16(h + 10), csize = rd32(h + 20), usize = rd32(h + 24);
        unsigned nlen = rd16(h + 28), xlen = rd16(h + 30), clen = rd16(h + 32), loff = rd32(h + 42);
        char name[256], out[1024];
        unsigned char lh[30], *src, *dst;
        if (rd32(h) != 0x02014b50) break;
        off += 46 + nlen + xlen + clen;
        if (nlen >= sizeof(name)) continue;
        memcpy(name, h + 46, nlen);
        name[nlen] = 0;
        if (!nlen || name[nlen - 1] == '/' || strstr(name, "..")) continue;
        entry_path(out, sizeof(out), name);
        make_dirs(out);
        fseek(f, (long)loff, SEEK_SET);
        if (fread(lh, 1, 30, f) != 30 || rd32(lh) != 0x04034b50) continue;
        fseek(f, (long)(loff + 30 + rd16(lh + 26) + rd16(lh + 28)), SEEK_SET);
        src = (unsigned char *)malloc(csize ? csize : 1);
        if (!src || fread(src, 1, csize, f) != csize) { free(src); continue; }
        if (method == 0) dst = src;
        else if (method == 8) {
            double t0 = plat_time();
            int ok;
            dst = (unsigned char *)malloc(usize ? usize : 1);
            ok = dst && zlib_inflate(src, (int)csize, dst, (int)usize, 0) == (int)usize;
            g_t_inflate += plat_time() - t0;
            if (!ok) {
                plat_log("unzip: %s: inflate failed", name);
                free(dst);
                free(src);
                continue;
            }
            free(src);
        } else {
            plat_log("unzip: %s: method %u not supported", name, method);
            free(src);
            continue;
        }
        if (write_file(out, dst, usize) == 0) written++;
        else plat_log("unzip: cannot write %s", out);
        free(dst);
        if (progress) progress(name, (int)i + 1, (int)n);
    }
    free(cd);
    fclose(f);
    return written;
}

typedef struct {
    int nums[256];
    int n;
} ZipList;

static void list_cb(const char *name, int is_dir, void *user)
{
    ZipList *l = (ZipList *)user;
    size_t len = strlen(name);
    if (is_dir || l->n >= 256) return;
    if (!strcmp(name, "scpcb-Vita-data.zip")) { l->nums[l->n++] = -1; return; }   /* (the release's, as downloaded) */
    if (len < 8 || strncmp(name, "data", 4) || strcmp(name + len - 4, ".zip")) return;
    if (len == 8) l->nums[l->n++] = 0;                          /* data.zip: the base */
    else {
        int k = atoi(name + 4);
        if (k > 0) l->nums[l->n++] = k;
    }
}

static int cmpi(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

int unzip_pending(void (*progress)(const char *name, int done, int total))
{
    ZipList l;
    char above[600], *slash;
    int i, total = 0;
    memset(&l, 0, sizeof(l));
    plat_list_dir(plat_user_dir(), list_cb, &l);
    /* the release's zip copied to the folder above the game's (ux0:data/) */
    snprintf(above, sizeof(above), "%s", plat_user_dir());
    slash = strrchr(above, '/');
    if (slash && slash > above) {
        int here = 0;
        for (i = 0; i < l.n; i++) here |= l.nums[i] < 0;
        snprintf(slash, sizeof(above) - (size_t)(slash - above), "/scpcb-Vita-data.zip");
        if (!here && plat_file_exists(above) && l.n < 256) l.nums[l.n++] = -2;
    }
    if (!l.n) return 0;
    qsort(l.nums, (size_t)l.n, sizeof(int), cmpi);
    plat_mkdir(plat_user_dir());
    plat_mkdir(plat_data_dir());
    plat_log("unpacking game data: %d part(s), %.0f MB free on the memory card", l.n, (double)plat_disk_free() / 1048576.0);
    for (i = 0; i < l.n; i++) {
        char zip[600];
        int r;
        if (l.nums[i] == -2) snprintf(zip, sizeof(zip), "%s", above);
        else if (l.nums[i] < 0) snprintf(zip, sizeof(zip), "%s/scpcb-Vita-data.zip", plat_user_dir());
        else if (l.nums[i] == 0) snprintf(zip, sizeof(zip), "%s/data.zip", plat_user_dir());
        else snprintf(zip, sizeof(zip), "%s/data%d.zip", plat_user_dir(), l.nums[i]);
        double t0 = plat_time();
        g_t_inflate = g_t_files = g_t_dirs = 0;
        g_lastdir[0] = 0;
        r = unzip_file(zip, progress);
        plat_log("unzip %s: %d files in %.1f s (inflating %.1f s, writing files %.1f s, folders %.1f s)", zip, r,
                 plat_time() - t0, g_t_inflate, g_t_files, g_t_dirs);
        if (r >= 0) { plat_remove(zip); total += r; }
    }
    return total;
}
