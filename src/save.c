#include "save.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game.h"

#define SAVE_MAGIC "SCPVSAV2"

void buf_put(Buf *b, const void *p, size_t n)
{
    if (b->n + n > b->cap) {
        size_t c = b->cap ? b->cap * 2 : 4096;
        while (c < b->n + n) c *= 2;
        b->d = (unsigned char *)realloc(b->d, c);
        b->cap = c;
    }
    memcpy(b->d + b->n, p, n);
    b->n += n;
}

void buf_i32(Buf *b, int v) { buf_put(b, &v, 4); }
void buf_f32(Buf *b, float v) { buf_put(b, &v, 4); }
void buf_v3(Buf *b, vec3 v) { buf_put(b, &v, 12); }

void buf_str(Buf *b, const char *s)
{
    int n = (int)strlen(s);
    buf_i32(b, n);
    buf_put(b, s, (size_t)n);
}

int buf_get(Buf *b, void *p, size_t n)
{
    if (b->pos + n > b->n) { b->bad = 1; memset(p, 0, n); return -1; }
    memcpy(p, b->d + b->pos, n);
    b->pos += n;
    return 0;
}

int rd_i32(Buf *b) { int v; buf_get(b, &v, 4); return v; }
float rd_f32(Buf *b) { float v; buf_get(b, &v, 4); return v; }
vec3 rd_v3(Buf *b) { vec3 v; buf_get(b, &v, 12); return v; }

void rd_str(Buf *b, char *s, size_t size)
{
    int n = rd_i32(b);
    if (n < 0 || (size_t)n > b->n - b->pos) { b->bad = 1; s[0] = 0; return; }
    if ((size_t)n < size) { memcpy(s, b->d + b->pos, (size_t)n); s[n] = 0; }
    else { memcpy(s, b->d + b->pos, size - 1); s[size - 1] = 0; }
    b->pos += (size_t)n;
}

void buf_free(Buf *b)
{
    free(b->d);
    memset(b, 0, sizeof(*b));
}

static void save_path(char *out, size_t size, const char *name)
{
    char rel[128];
    snprintf(rel, sizeof(rel), "saves/%s.sav", name);
    user_path(out, size, rel);
}

static void write_header(Buf *b, const char *name)
{
    char date[32];
    int y, mo, d, h, mi;
    plat_local_time(&y, &mo, &d, &h, &mi);
    snprintf(date, sizeof(date), "%04d-%02d-%02d %02d:%02d", y, mo, d, h, mi);
    buf_put(b, SAVE_MAGIC, 8);
    buf_i32(b, SCP_BUILD);
    buf_str(b, name);
    buf_str(b, G.seed);
    buf_str(b, date);
    buf_f32(b, (float)G.time);
    buf_i32(b, G.set.difficulty);
    buf_i32(b, G.intro);
}

static int read_header(Buf *b, SaveInfo *info)
{
    char magic[8];
    memset(info, 0, sizeof(*info));
    buf_get(b, magic, 8);
    if (memcmp(magic, SAVE_MAGIC, 8)) return -1;
    rd_i32(b);
    rd_str(b, info->name, sizeof(info->name));
    rd_str(b, info->seed, sizeof(info->seed));
    rd_str(b, info->date, sizeof(info->date));
    info->playtime = rd_f32(b);
    info->difficulty = rd_i32(b);
    info->intro = rd_i32(b);
    return b->bad ? -1 : 0;
}

int save_game(const char *name)
{
    char path[600], dir[600];
    Buf b;
    double t0 = plat_time();
    int r;
    memset(&b, 0, sizeof(b));
    write_header(&b, name);
    game_save_state(&b);
    plat_mkdir(user_path(dir, sizeof(dir), "saves"));
    save_path(path, sizeof(path), name);
    r = file_write_all(path, b.d, b.n);
    plat_log("saved \"%s\": %u bytes, %s (%.0f ms)", name, (unsigned)b.n, r ? "FAILED" : "ok", (plat_time() - t0) * 1000.0);
    buf_free(&b);
    return r;
}

static int load_file(const char *name, Buf *b)
{
    char path[600];
    size_t n;
    memset(b, 0, sizeof(*b));
    save_path(path, sizeof(path), name);
    b->d = (unsigned char *)file_read_all(path, &n);
    if (!b->d) return -1;
    b->n = b->cap = n;
    return 0;
}

int save_peek(const char *name, SaveInfo *info)
{
    Buf b;
    int r;
    if (load_file(name, &b)) return -1;
    r = read_header(&b, info);
    buf_free(&b);
    return r;
}

int save_apply(const char *name)
{
    Buf b;
    SaveInfo info;
    int r;
    if (load_file(name, &b)) return -1;
    if (read_header(&b, &info)) { buf_free(&b); return -1; }
    G.time = info.playtime;
    G.set.difficulty = info.difficulty;
    r = game_load_state(&b);
    if (b.bad) r = -1;
    buf_free(&b);
    plat_log("loaded \"%s\": %s", name, r ? "with errors" : "ok");
    return r;
}

typedef struct {
    SaveInfo *out;
    int max, n;
} ListCtx;

static void list_cb(const char *name, int is_dir, void *user)
{
    ListCtx *c = (ListCtx *)user;
    size_t l = strlen(name);
    char base[64];
    if (is_dir || l < 5 || strcmp(name + l - 4, ".sav") || c->n >= c->max) return;
    if (l - 4 >= sizeof(base)) return;
    memcpy(base, name, l - 4);
    base[l - 4] = 0;
    if (save_peek(base, &c->out[c->n]) == 0) {
        str_copy(c->out[c->n].name, base, sizeof(c->out[c->n].name));
        c->n++;
    }
}

int save_list(SaveInfo *out, int max)
{
    char dir[600];
    ListCtx c;
    c.out = out;
    c.max = max;
    c.n = 0;
    plat_list_dir(user_path(dir, sizeof(dir), "saves"), list_cb, &c);
    /* newest first */
    {
        int i, j;
        for (i = 0; i < c.n; i++)
            for (j = i + 1; j < c.n; j++)
                if (strcmp(out[j].date, out[i].date) > 0) { SaveInfo t = out[i]; out[i] = out[j]; out[j] = t; }
    }
    return c.n;
}

int save_delete(const char *name)
{
    char path[600];
    save_path(path, sizeof(path), name);
    return plat_remove(path);
}

int save_exists(const char *name)
{
    char path[600];
    save_path(path, sizeof(path), name);
    return plat_file_exists(path);
}
