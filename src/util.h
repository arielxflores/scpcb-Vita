/* Small shared helpers: vector math, matrices, files, strings, the Blitz random generator. */
#ifndef UTIL_H_
#define UTIL_H_

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define PI_F 3.14159265358979f
#define DEG2RAD (PI_F / 180.0f)
#define RAD2DEG (180.0f / PI_F)

typedef struct { float x, y, z; } vec3;

static inline vec3 v3(float x, float y, float z) { vec3 r = { x, y, z }; return r; }
static inline vec3 v3add(vec3 a, vec3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline vec3 v3sub(vec3 a, vec3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline vec3 v3scale(vec3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static inline vec3 v3mad(vec3 a, vec3 b, float s) { return v3(a.x + b.x * s, a.y + b.y * s, a.z + b.z * s); }
static inline float v3dot(vec3 a, vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline vec3 v3cross(vec3 a, vec3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static inline float v3len(vec3 a) { return sqrtf(v3dot(a, a)); }
static inline float v3dist(vec3 a, vec3 b) { return v3len(v3sub(a, b)); }
static inline float v3dist_xz(vec3 a, vec3 b) { float dx = a.x - b.x, dz = a.z - b.z; return sqrtf(dx * dx + dz * dz); }
static inline vec3 v3norm(vec3 a) { float l = v3len(a); return l > 1e-8f ? v3scale(a, 1.0f / l) : v3(0, 0, 0); }
static inline vec3 v3lerp(vec3 a, vec3 b, float t) { return v3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t); }
static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float minf(float a, float b) { return a < b ? a : b; }
static inline float maxf(float a, float b) { return a > b ? a : b; }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline float signf(float v) { return v > 0 ? 1.0f : (v < 0 ? -1.0f : 0.0f); }

/* Blitz angles are degrees. Forward of an entity turned by yaw (Blitz convention: +z at 0, yaw turns left). */
static inline vec3 yaw_dir(float yaw_deg) { return v3(-sinf(yaw_deg * DEG2RAD), 0.0f, cosf(yaw_deg * DEG2RAD)); }
/* Blitz's yaw rotation of a local (x, z) offset */
static inline void rot_xz(float yaw_deg, float x, float z, float *ox, float *oz)
{
    float c = cosf(yaw_deg * DEG2RAD), s = sinf(yaw_deg * DEG2RAD);
    *ox = x * c - z * s;
    *oz = x * s + z * c;
}
static inline int maxi(int a, int b) { return a > b ? a : b; }
static inline int mini(int a, int b) { return a < b ? a : b; }
float wrap_angle(float deg);                     /* WrapAngle: 0 .. 360 */
float angle_dist(float a, float b);              /* signed a - b, -180 .. 180 */
float curve_value(float target, float current, float smooth);   /* CurveValue */
float curve_angle(float target, float current, float smooth);   /* CurveAngle */
float point_yaw(vec3 from, vec3 to);             /* yaw that faces from -> to (Blitz convention) */
float point_pitch(vec3 from, vec3 to);

/* 4x4 matrices, column major (GL layout) */
typedef struct { float m[16]; } mat4;
mat4 m4_identity(void);
mat4 m4_mul(mat4 a, mat4 b);
mat4 m4_translate(float x, float y, float z);
mat4 m4_scale(float x, float y, float z);
mat4 m4_yaw(float deg);                          /* rotation about +y, Blitz sense */
mat4 m4_pitch(float deg);                        /* rotation about +x, Blitz sense (positive looks down) */
mat4 m4_roll(float deg);
mat4 m4_entity(vec3 pos, float pitch, float yaw, float roll, float sx, float sy, float sz); /* T * Y * P * R * S */
mat4 m4_perspective(float fovy_deg, float aspect, float znear, float zfar);
mat4 m4_ortho(float l, float r, float b, float t, float n, float f);
mat4 m4_view(vec3 eye, float pitch, float yaw, float roll);  /* camera at eye looking along its forward */
mat4 m4_inverse_rigid(mat4 a);
vec3 m4_point(mat4 a, vec3 p);
vec3 m4_dir(mat4 a, vec3 d);

/* files */
void *file_read_all(const char *path, size_t *size);     /* malloc'd, NUL terminated (size excludes it) */
int file_write_all(const char *path, const void *data, size_t size);
/* data_dir/rel; returns buf */
char *data_path(char *buf, size_t size, const char *rel);
char *user_path(char *buf, size_t size, const char *rel);

/* text tables: finds "name|" at a line start; returns the rest of that line (up to \n) */
const char *table_find(const char *text, const char *name);
/* copies field n (0 based) of a line split on sep into out; returns 1 when it exists */
int field_get(const char *line, char sep, int n, char *out, size_t out_size);
char *str_lower(char *s);
int str_ieq(const char *a, const char *b);
int str_istarts(const char *s, const char *prefix);
void str_copy(char *dst, const char *src, size_t size);

/* Blitz3D's random number generator (bbmath.cpp) */
void SeedRnd(int seed);
int RndSeed(void);
float Rnd(float from, float to);
int Rand(int from, int to);
float rnd01(void);

/* zlib (stb_image's decoder): returns the length written or -1 */
int zlib_inflate(const void *src, int src_len, void *dst, int dst_len, int with_header);

/* (bench) one blocking load's time, logged as "BENCH slow load" past g_slow_ms: what made a hitch */
extern float g_slow_ms;
void slow_op(const char *what, const char *name, double t0);

#endif
