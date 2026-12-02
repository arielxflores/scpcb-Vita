#include "util.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "plat.h"

float wrap_angle(float a)
{
    a = fmodf(a, 360.0f);
    if (a < 0.0f) a += 360.0f;
    return a;
}

float angle_dist(float a, float b)
{
    float d = fmodf(a - b, 360.0f);
    if (d > 180.0f) d -= 360.0f;
    if (d < -180.0f) d += 360.0f;
    return d;
}

float curve_value(float target, float current, float smooth)
{
    if (smooth < 1.0f) smooth = 1.0f;
    return current + (target - current) * (1.0f / smooth);
}

float curve_angle(float target, float current, float smooth)
{
    float d = angle_dist(target, current);
    if (smooth < 1.0f) smooth = 1.0f;
    return wrap_angle(current + d * (1.0f / smooth));
}

float point_yaw(vec3 from, vec3 to)
{
    float dx = to.x - from.x, dz = to.z - from.z;
    return wrap_angle(atan2f(-dx, dz) * RAD2DEG);
}

float point_pitch(vec3 from, vec3 to)
{
    float dx = to.x - from.x, dy = to.y - from.y, dz = to.z - from.z;
    return atan2f(-dy, sqrtf(dx * dx + dz * dz)) * RAD2DEG;
}

mat4 m4_identity(void)
{
    mat4 r;
    memset(&r, 0, sizeof(r));
    r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
    return r;
}

/* (not inlined in the link-time optimised build (Makefile.vita LTO=1): m4_mul inlined into the draw loops left LLVM 21's
 * ARM register allocator with more live NEON register groups than it could place, "ran out of registers") */
#ifdef SCP_LTO
__attribute__((noinline))
#endif
mat4 m4_mul(mat4 a, mat4 b)
{
    mat4 r;
    int i, j;
    for (j = 0; j < 4; j++)
        for (i = 0; i < 4; i++)
            r.m[j * 4 + i] = a.m[i] * b.m[j * 4] + a.m[4 + i] * b.m[j * 4 + 1] + a.m[8 + i] * b.m[j * 4 + 2] +
                             a.m[12 + i] * b.m[j * 4 + 3];
    return r;
}

mat4 m4_translate(float x, float y, float z)
{
    mat4 r = m4_identity();
    r.m[12] = x;
    r.m[13] = y;
    r.m[14] = z;
    return r;
}

mat4 m4_scale(float x, float y, float z)
{
    mat4 r = m4_identity();
    r.m[0] = x;
    r.m[5] = y;
    r.m[10] = z;
    return r;
}

/* Blitz yaw: x' = x cos - z sin, z' = x sin + z cos */
mat4 m4_yaw(float deg)
{
    mat4 r = m4_identity();
    float c = cosf(deg * DEG2RAD), s = sinf(deg * DEG2RAD);
    r.m[0] = c;
    r.m[2] = s;
    r.m[8] = -s;
    r.m[10] = c;
    return r;
}

/* Blitz pitch (positive: nose down): y' = y cos - z sin, z' = y sin + z cos */
mat4 m4_pitch(float deg)
{
    mat4 r = m4_identity();
    float c = cosf(deg * DEG2RAD), s = sinf(deg * DEG2RAD);
    r.m[5] = c;
    r.m[6] = s;
    r.m[9] = -s;
    r.m[10] = c;
    return r;
}

mat4 m4_roll(float deg)
{
    mat4 r = m4_identity();
    float c = cosf(deg * DEG2RAD), s = sinf(deg * DEG2RAD);
    r.m[0] = c;
    r.m[1] = s;
    r.m[4] = -s;
    r.m[5] = c;
    return r;
}

mat4 m4_entity(vec3 pos, float pitch, float yaw, float roll, float sx, float sy, float sz)
{
    mat4 r = m4_translate(pos.x, pos.y, pos.z);
    if (yaw != 0.0f) r = m4_mul(r, m4_yaw(yaw));
    if (pitch != 0.0f) r = m4_mul(r, m4_pitch(pitch));
    if (roll != 0.0f) r = m4_mul(r, m4_roll(roll));
    if (sx != 1.0f || sy != 1.0f || sz != 1.0f) r = m4_mul(r, m4_scale(sx, sy, sz));
    return r;
}

/* left handed: camera space looks along +z */
mat4 m4_perspective(float fovy_deg, float aspect, float n, float f)
{
    mat4 r;
    float t = 1.0f / tanf(fovy_deg * DEG2RAD * 0.5f);
    memset(&r, 0, sizeof(r));
    r.m[0] = t / aspect;
    r.m[5] = t;
    r.m[10] = (f + n) / (f - n);
    r.m[11] = 1.0f;
    r.m[14] = -2.0f * f * n / (f - n);
    return r;
}

mat4 m4_ortho(float l, float rr, float b, float t, float n, float f)
{
    mat4 r = m4_identity();
    r.m[0] = 2.0f / (rr - l);
    r.m[5] = 2.0f / (t - b);
    r.m[10] = -2.0f / (f - n);
    r.m[12] = -(rr + l) / (rr - l);
    r.m[13] = -(t + b) / (t - b);
    r.m[14] = -(f + n) / (f - n);
    return r;
}

mat4 m4_inverse_rigid(mat4 a)
{
    mat4 r = m4_identity();
    int i, j;
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++) r.m[j * 4 + i] = a.m[i * 4 + j];
    for (i = 0; i < 3; i++) r.m[12 + i] = -(r.m[i] * a.m[12] + r.m[4 + i] * a.m[13] + r.m[8 + i] * a.m[14]);
    return r;
}

/* the camera's world matrix is T * Y * P * R; the view matrix is its inverse */
mat4 m4_view(vec3 eye, float pitch, float yaw, float roll)
{
    return m4_inverse_rigid(m4_entity(eye, pitch, yaw, roll, 1, 1, 1));
}

vec3 m4_point(mat4 a, vec3 p)
{
    return v3(a.m[0] * p.x + a.m[4] * p.y + a.m[8] * p.z + a.m[12], a.m[1] * p.x + a.m[5] * p.y + a.m[9] * p.z + a.m[13],
              a.m[2] * p.x + a.m[6] * p.y + a.m[10] * p.z + a.m[14]);
}

vec3 m4_dir(mat4 a, vec3 d)
{
    return v3(a.m[0] * d.x + a.m[4] * d.y + a.m[8] * d.z, a.m[1] * d.x + a.m[5] * d.y + a.m[9] * d.z,
              a.m[2] * d.x + a.m[6] * d.y + a.m[10] * d.z);
}

void *file_read_all(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    long n;
    char *buf;
    if (size) *size = 0;
    if (!f) return NULL;
    setvbuf(f, NULL, _IONBF, 0);         /* (unbuffered: read with one call, not in 64 KB pieces through a buffer) */
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0) { fclose(f); return NULL; }
    buf = (char *)malloc((size_t)n + 1);
    if (!buf) { fclose(f); return NULL; }
    if (n && fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
    buf[n] = 0;
    fclose(f);
    if (size) *size = (size_t)n;
    return buf;
}

int file_write_all(const char *path, const void *data, size_t size)
{
    char tmp[600];
    FILE *f;
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    f = fopen(tmp, "wb");
    if (!f) return -1;
    if (size && fwrite(data, 1, size, f) != size) { fclose(f); plat_remove(tmp); return -1; }
    fclose(f);
    return plat_rename(tmp, path);
}

char *data_path(char *buf, size_t size, const char *rel)
{
    snprintf(buf, size, "%s/%s", plat_data_dir(), rel);
    return buf;
}

char *user_path(char *buf, size_t size, const char *rel)
{
    snprintf(buf, size, "%s/%s", plat_user_dir(), rel);
    return buf;
}

const char *table_find(const char *text, const char *name)
{
    size_t n = strlen(name);
    const char *p = text;
    while (p && *p) {
        if (!strncmp(p, name, n) && p[n] == '|') return p + n + 1;
        p = strchr(p, '\n');
        if (p) p++;
    }
    return NULL;
}

int field_get(const char *line, char sep, int n, char *out, size_t out_size)
{
    const char *p = line, *e;
    size_t len;
    while (n > 0) {
        while (*p && *p != sep && *p != '\n' && *p != '\r') p++;
        if (*p != sep) { if (out_size) out[0] = 0; return 0; }
        p++;
        n--;
    }
    e = p;
    while (*e && *e != sep && *e != '\n' && *e != '\r') e++;
    len = (size_t)(e - p);
    if (len >= out_size) len = out_size - 1;
    memcpy(out, p, len);
    out[len] = 0;
    return 1;
}

char *str_lower(char *s)
{
    char *p;
    for (p = s; *p; p++) *p = (char)tolower((unsigned char)*p);
    return s;
}

int str_ieq(const char *a, const char *b)
{
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        a++;
        b++;
    }
    return *a == *b;
}

int str_istarts(const char *s, const char *prefix)
{
    while (*prefix) {
        if (tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) return 0;
        s++;
        prefix++;
    }
    return 1;
}

void str_copy(char *dst, const char *src, size_t size)
{
    size_t n = strlen(src);
    if (!size) return;
    if (n >= size) n = size - 1;
    memcpy(dst, src, n);
    dst[n] = 0;
}

/* ---- Blitz3D RNG (bbmath.cpp: rnd_state = 48271 * (state % 44488) - 3399 * (state / 44488)) ---- */
static int rnd_state = 0x1234;

float rnd01(void)
{
    rnd_state = 48271 * (rnd_state % 44488) - 3399 * (rnd_state / 44488);
    if (rnd_state < 0) rnd_state += 2147483647;
    return (float)(rnd_state & 65535) / 65536.0f + (0.5f / 65536.0f);
}

float Rnd(float from, float to) { return rnd01() * (to - from) + from; }

int Rand(int from, int to)
{
    if (to < from) { int t = from; from = to; to = t; }
    return (int)(rnd01() * (float)(to - from + 1)) + from;
}

void SeedRnd(int seed)
{
    seed &= 0x7fffffff;
    rnd_state = seed ? seed : 1;
}

int RndSeed(void) { return rnd_state; }

extern int stbi_zlib_decode_buffer(char *obuffer, int olen, const char *ibuffer, int ilen);
extern int stbi_zlib_decode_noheader_buffer(char *obuffer, int olen, const char *ibuffer, int ilen);

int zlib_inflate(const void *src, int src_len, void *dst, int dst_len, int with_header)
{
    return with_header ? stbi_zlib_decode_buffer((char *)dst, dst_len, (const char *)src, src_len)
                       : stbi_zlib_decode_noheader_buffer((char *)dst, dst_len, (const char *)src, src_len);
}
