/* Collision: triangle meshes on a uniform grid (baked with the rooms), ellipsoid sweeps with
 * sliding (Blitz's ellipsoid-to-polygon collisions, response "slide"), and ray picks. */
#ifndef COLL_H_
#define COLL_H_

#include <stdint.h>

#include "util.h"

typedef struct {
    const float *verts;          /* local space, float3 */
    const uint32_t *tris;        /* 3 vertex indices each */
    int nverts, ntris;
    const uint32_t *cell;        /* grid_w * grid_h + 1 offsets into refs */
    const uint32_t *refs;        /* triangle indices */
    int gw, gh;
    float gx, gz, cs;            /* grid origin (local x, z) and cell size */
    uint32_t *stamp;             /* per triangle: last query that took it (dedup) */
    int one_sided;
} CollMesh;

/* a mesh placed in the world: world = R(yaw) * local + offset */
typedef struct {
    const CollMesh *mesh;
    vec3 off;
    float yaw;                   /* degrees, Blitz sense */
    float wmin[3], wmax[3];      /* world bounds */
} CollInst;

/* the scratch triangle soup a query runs on */
#define COLL_MAX_TRIS 4096
typedef struct {
    float v[COLL_MAX_TRIS][9];
    float n[COLL_MAX_TRIS][4];   /* plane: normal, d */
    int tag[COLL_MAX_TRIS];      /* who added it (room instance, -1 doors) */
    int tri[COLL_MAX_TRIS];      /* triangle index in its mesh */
    int ntris;
    int overflow;
} CollSoup;

extern CollSoup g_soup;

void coll_soup_clear(void);
/* adds the triangles of a placed mesh that touch the world box */
void coll_soup_add_inst(const CollInst *ci, const float qmin[3], const float qmax[3], int tag);
/* adds an oriented box (doors): centre, half extents, yaw */
void coll_soup_add_box(vec3 c, vec3 half, float yaw);
/* adds a world-space triangle */
void coll_soup_add_tri(vec3 a, vec3 b, vec3 c);

typedef struct {
    int hit;
    int ground;                  /* touched something walkable below */
    vec3 ground_n;
    vec3 last_n;
    float low_y;                 /* the lowest contact point (world y; valid when hit): CollisionY */
} CollResult;

/* moves an ellipsoid (radii rx, ry) from pos by vel through the soup, sliding along surfaces */
vec3 coll_slide(vec3 pos, float rx, float ry, vec3 vel, CollResult *res);
/* first hit along a -> b; returns 1 and the fraction / normal */
int coll_ray(vec3 a, vec3 b, float *t, vec3 *n);
int coll_ray_any(vec3 a, vec3 b);   /* 1 at the first soup triangle between a and b (no nearest, no hit index) */
extern int g_coll_ray_hit;       /* soup index of the last coll_ray hit */

/* builds a CollMesh view into baked room data */
void coll_mesh_init(CollMesh *m, const float *verts, int nverts, const uint32_t *tris, int ntris,
                    const uint32_t *cell, const uint32_t *refs, int gw, int gh, float gx, float gz, float cs);
void coll_inst_bounds(CollInst *ci, const float lmin[3], const float lmax[3]);

#endif
