#include "coll.h"

#include <stdlib.h>
#include <string.h>

CollSoup g_soup;
static uint32_t g_query = 1;
int g_coll_ray_hit = -1;
static int g_cur_tag = -1, g_cur_tri = -1;

void coll_soup_clear(void)
{
    g_soup.ntris = 0;
    g_soup.overflow = 0;
    g_query++;
    if (!g_query) g_query = 1;
}

void coll_mesh_init(CollMesh *m, const float *verts, int nverts, const uint32_t *tris, int ntris,
                    const uint32_t *cell, const uint32_t *refs, int gw, int gh, float gx, float gz, float cs)
{
    memset(m, 0, sizeof(*m));
    m->verts = verts;
    m->nverts = nverts;
    m->tris = tris;
    m->ntris = ntris;
    m->cell = cell;
    m->refs = refs;
    m->gw = gw;
    m->gh = gh;
    m->gx = gx;
    m->gz = gz;
    m->cs = cs > 0 ? cs : 1.0f;
    m->stamp = (uint32_t *)calloc((size_t)(ntris > 0 ? ntris : 1), sizeof(uint32_t));
}

void coll_inst_bounds(CollInst *ci, const float lmin[3], const float lmax[3])
{
    int i;
    ci->wmin[0] = ci->wmin[2] = 1e30f;
    ci->wmax[0] = ci->wmax[2] = -1e30f;
    ci->wmin[1] = lmin[1] + ci->off.y;
    ci->wmax[1] = lmax[1] + ci->off.y;
    for (i = 0; i < 4; i++) {
        float x = (i & 1) ? lmax[0] : lmin[0], z = (i & 2) ? lmax[2] : lmin[2], wx, wz;
        rot_xz(ci->yaw, x, z, &wx, &wz);
        wx += ci->off.x;
        wz += ci->off.z;
        if (wx < ci->wmin[0]) ci->wmin[0] = wx;
        if (wx > ci->wmax[0]) ci->wmax[0] = wx;
        if (wz < ci->wmin[2]) ci->wmin[2] = wz;
        if (wz > ci->wmax[2]) ci->wmax[2] = wz;
    }
}

static void push_tri(const float *a, const float *b, const float *c)
{
    float *v, *n, e1[3], e2[3], l;
    if (g_soup.ntris >= COLL_MAX_TRIS) { g_soup.overflow = 1; return; }
    v = g_soup.v[g_soup.ntris];
    n = g_soup.n[g_soup.ntris];
    memcpy(v, a, 12);
    memcpy(v + 3, b, 12);
    memcpy(v + 6, c, 12);
    e1[0] = b[0] - a[0]; e1[1] = b[1] - a[1]; e1[2] = b[2] - a[2];
    e2[0] = c[0] - a[0]; e2[1] = c[1] - a[1]; e2[2] = c[2] - a[2];
    /* clockwise front faces (Direct3D): normal = e2 x e1 */
    n[0] = e2[1] * e1[2] - e2[2] * e1[1];
    n[1] = e2[2] * e1[0] - e2[0] * e1[2];
    n[2] = e2[0] * e1[1] - e2[1] * e1[0];
    l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (l < 1e-12f) return;
    n[0] /= l;
    n[1] /= l;
    n[2] /= l;
    n[3] = -(n[0] * a[0] + n[1] * a[1] + n[2] * a[2]);
    g_soup.tag[g_soup.ntris] = g_cur_tag;
    g_soup.tri[g_soup.ntris] = g_cur_tri;
    g_soup.ntris++;
}

void coll_soup_add_tri(vec3 a, vec3 b, vec3 c)
{
    float fa[3] = { a.x, a.y, a.z }, fb[3] = { b.x, b.y, b.z }, fc[3] = { c.x, c.y, c.z };
    push_tri(fa, fb, fc);
}

void coll_soup_add_inst(const CollInst *ci, const float qmin[3], const float qmax[3], int tag)
{
    const CollMesh *m = ci->mesh;
    float lmin[2] = { 1e30f, 1e30f }, lmax[2] = { -1e30f, -1e30f };
    float c = cosf(ci->yaw * DEG2RAD), s = sinf(ci->yaw * DEG2RAD);
    int i, x0, x1, z0, z1, x, z;
    if (!m || !m->ntris) return;
    if (qmax[0] < ci->wmin[0] || qmin[0] > ci->wmax[0] || qmax[2] < ci->wmin[2] || qmin[2] > ci->wmax[2] ||
        qmax[1] < ci->wmin[1] - 0.5f || qmin[1] > ci->wmax[1] + 0.5f)
        return;
    /* the query box in local space (inverse yaw: x = wx c + wz s, z = -wx s + wz c) */
    for (i = 0; i < 4; i++) {
        float wx = ((i & 1) ? qmax[0] : qmin[0]) - ci->off.x, wz = ((i & 2) ? qmax[2] : qmin[2]) - ci->off.z;
        float lx = wx * c + wz * s, lz = -wx * s + wz * c;
        if (lx < lmin[0]) lmin[0] = lx;
        if (lx > lmax[0]) lmax[0] = lx;
        if (lz < lmin[1]) lmin[1] = lz;
        if (lz > lmax[1]) lmax[1] = lz;
    }
    x0 = (int)floorf((lmin[0] - m->gx) / m->cs);
    x1 = (int)floorf((lmax[0] - m->gx) / m->cs);
    z0 = (int)floorf((lmin[1] - m->gz) / m->cs);
    z1 = (int)floorf((lmax[1] - m->gz) / m->cs);
    if (x0 < 0) x0 = 0;
    if (z0 < 0) z0 = 0;
    if (x1 >= m->gw) x1 = m->gw - 1;
    if (z1 >= m->gh) z1 = m->gh - 1;
    for (z = z0; z <= z1; z++)
        for (x = x0; x <= x1; x++) {
            int cell = z * m->gw + x;
            uint32_t k, e = m->cell[cell + 1];
            for (k = m->cell[cell]; k < e; k++) {
                uint32_t t = m->refs[k];
                const uint32_t *ti;
                float w[3][3];
                int j;
                if (t >= (uint32_t)m->ntris || m->stamp[t] == g_query) continue;
                m->stamp[t] = g_query;
                ti = &m->tris[t * 3];
                for (j = 0; j < 3; j++) {
                    const float *lv = &m->verts[ti[j] * 3];
                    w[j][0] = lv[0] * c - lv[2] * s + ci->off.x;
                    w[j][1] = lv[1] + ci->off.y;
                    w[j][2] = lv[0] * s + lv[2] * c + ci->off.z;
                }
                if (fminf(w[0][1], fminf(w[1][1], w[2][1])) > qmax[1] || fmaxf(w[0][1], fmaxf(w[1][1], w[2][1])) < qmin[1])
                    continue;
                g_cur_tag = tag;
                g_cur_tri = (int)t;
                push_tri(w[0], w[1], w[2]);
                g_cur_tag = g_cur_tri = -1;
            }
        }
}

void coll_soup_add_box(vec3 c, vec3 h, float yaw)
{
    static const int f[6][4] = { { 0, 1, 3, 2 }, { 4, 6, 7, 5 }, { 0, 4, 5, 1 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 5, 7, 3 } };
    vec3 p[8];
    int i;
    for (i = 0; i < 8; i++) {
        float x = (i & 1) ? h.x : -h.x, y = (i & 2) ? h.y : -h.y, z = (i & 4) ? h.z : -h.z, wx, wz;
        rot_xz(yaw, x, z, &wx, &wz);
        p[i] = v3(c.x + wx, c.y + y, c.z + wz);
    }
    /* both windings: boxes are solid from either side */
    for (i = 0; i < 6; i++) {
        coll_soup_add_tri(p[f[i][0]], p[f[i][1]], p[f[i][2]]);
        coll_soup_add_tri(p[f[i][0]], p[f[i][2]], p[f[i][3]]);
        coll_soup_add_tri(p[f[i][0]], p[f[i][2]], p[f[i][1]]);
        coll_soup_add_tri(p[f[i][0]], p[f[i][3]], p[f[i][2]]);
    }
}

/* ---- swept sphere (ellipsoid space) vs triangles: Fauerby, "Improved Collision detection and Response" ---- */

typedef struct {
    vec3 vel, nvel, base;
    float vlen;
    int found;
    float t;
    vec3 point;
} Sweep;

static int lowest_root(float a, float b, float c, float maxr, float *root)
{
    float det = b * b - 4.0f * a * c, sq, r1, r2;
    if (det < 0.0f) return 0;
    sq = sqrtf(det);
    r1 = (-b - sq) / (2 * a);
    r2 = (-b + sq) / (2 * a);
    if (r1 > r2) { float t = r1; r1 = r2; r2 = t; }
    if (r1 > 0 && r1 < maxr) { *root = r1; return 1; }
    if (r2 > 0 && r2 < maxr) { *root = r2; return 1; }
    return 0;
}

static int point_in_tri(vec3 p, vec3 a, vec3 b, vec3 c)
{
    vec3 v0 = v3sub(c, a), v1 = v3sub(b, a), v2 = v3sub(p, a);
    float d00 = v3dot(v0, v0), d01 = v3dot(v0, v1), d02 = v3dot(v0, v2), d11 = v3dot(v1, v1), d12 = v3dot(v1, v2);
    float inv = d00 * d11 - d01 * d01, u, v;
    if (fabsf(inv) < 1e-20f) return 0;
    inv = 1.0f / inv;
    u = (d11 * d02 - d01 * d12) * inv;
    v = (d00 * d12 - d01 * d02) * inv;
    return u >= -1e-5f && v >= -1e-5f && u + v <= 1.0f + 1e-5f;
}

static void sweep_tri(Sweep *s, vec3 p1, vec3 p2, vec3 p3, vec3 n)
{
    float pd = -v3dot(n, p1), sdist = v3dot(n, s->base) + pd, ndv = v3dot(n, s->vel), t0, t1, t = 1.0f;
    int embedded = 0, found = 0;
    vec3 cp = v3(0, 0, 0);
    if (ndv > 0.0f) return;                      /* moving away (back faces are ignored) */
    if (fabsf(ndv) < 1e-7f) {
        if (fabsf(sdist) >= 1.0f) return;
        embedded = 1;
        t0 = 0.0f;
        t1 = 1.0f;
    } else {
        t0 = (-1.0f - sdist) / ndv;
        t1 = (1.0f - sdist) / ndv;
        if (t0 > t1) { float x = t0; t0 = t1; t1 = x; }
        if (t0 > 1.0f || t1 < 0.0f) return;
        t0 = clampf(t0, 0.0f, 1.0f);
        t1 = clampf(t1, 0.0f, 1.0f);
    }
    if (!embedded) {
        vec3 ip = v3add(v3sub(s->base, n), v3scale(s->vel, t0));
        if (point_in_tri(ip, p1, p2, p3)) { found = 1; t = t0; cp = ip; }
    }
    if (!found) {
        float vsq = v3dot(s->vel, s->vel), a, b, c, nt;
        const vec3 *pts[3] = { &p1, &p2, &p3 };
        int i;
        a = vsq;
        for (i = 0; i < 3; i++) {
            vec3 p = *pts[i];
            b = 2.0f * v3dot(s->vel, v3sub(s->base, p));
            c = v3dot(v3sub(p, s->base), v3sub(p, s->base)) - 1.0f;
            if (lowest_root(a, b, c, t, &nt)) { t = nt; found = 1; cp = p; }
        }
        for (i = 0; i < 3; i++) {
            vec3 e0 = *pts[i], e1 = *pts[(i + 1) % 3];
            vec3 edge = v3sub(e1, e0), btv = v3sub(e0, s->base);
            float esq = v3dot(edge, edge), edv = v3dot(edge, s->vel), edb = v3dot(edge, btv);
            a = esq * -vsq + edv * edv;
            b = esq * (2.0f * v3dot(s->vel, btv)) - 2.0f * edv * edb;
            c = esq * (1.0f - v3dot(btv, btv)) + edb * edb;
            if (lowest_root(a, b, c, t, &nt)) {
                float f = (edv * nt - edb) / esq;
                if (f >= 0.0f && f <= 1.0f) { t = nt; found = 1; cp = v3add(e0, v3scale(edge, f)); }
            }
        }
    }
    if (found) {
        float dist = t * s->vlen;
        if (!s->found || dist < s->t) {
            s->t = dist;
            s->point = cp;
            s->found = 1;
        }
    }
}

static vec3 g_er;                /* ellipsoid radii of the current query */

static void sweep_all(Sweep *s)
{
    int i, j;
    for (i = 0; i < g_soup.ntris; i++) {
        const float *v = g_soup.v[i], *n = g_soup.n[i];
        vec3 p[3], nn, e1, e2;
        for (j = 0; j < 3; j++) p[j] = v3(v[j * 3] / g_er.x, v[j * 3 + 1] / g_er.y, v[j * 3 + 2] / g_er.z);
        e1 = v3sub(p[1], p[0]);
        e2 = v3sub(p[2], p[0]);
        nn = v3norm(v3cross(e2, e1));
        (void)n;
        /* two sided: face the sphere (thin walls and floors are solid from both sides) */
        if (v3dot(nn, v3sub(s->base, p[0])) < 0) nn = v3scale(nn, -1.0f);
        sweep_tri(s, p[0], p[1], p[2], nn);
    }
}

static vec3 collide_rec(vec3 pos, vec3 vel, int depth, CollResult *res)
{
    const float very_close = 0.0005f;
    Sweep s;
    vec3 dest, newbase, slide_origin, slide_n, newdest, newvel;
    float vlen = v3len(vel);
    if (depth > 4 || vlen < 1e-6f) return pos;
    memset(&s, 0, sizeof(s));
    s.vel = vel;
    s.vlen = vlen;
    s.nvel = v3scale(vel, 1.0f / vlen);
    s.base = pos;
    sweep_all(&s);
    if (!s.found) return v3add(pos, vel);
    dest = v3add(pos, vel);
    newbase = pos;
    if (s.t >= very_close) {
        vec3 v = v3scale(s.nvel, s.t - very_close);
        newbase = v3add(pos, v);
        s.point = v3sub(s.point, v3scale(s.nvel, very_close));
    }
    slide_origin = s.point;
    slide_n = v3norm(v3sub(newbase, s.point));
    {
        float cy = s.point.y * g_er.y;           /* (the contact in world space: CollisionY) */
        if (!res->hit || cy < res->low_y) res->low_y = cy;
    }
    res->hit = 1;
    {
        /* back in world space for the ground test */
        vec3 wn = v3norm(v3(slide_n.x / g_er.x, slide_n.y / g_er.y, slide_n.z / g_er.z));
        res->last_n = wn;
        if (wn.y > 0.6f) { res->ground = 1; res->ground_n = wn; }
    }
    newdest = v3sub(dest, v3scale(slide_n, v3dot(v3sub(dest, slide_origin), slide_n)));
    newvel = v3sub(newdest, s.point);
    if (v3len(newvel) < very_close) return newbase;
    return collide_rec(newbase, newvel, depth + 1, res);
}

vec3 coll_slide(vec3 pos, float rx, float ry, vec3 vel, CollResult *res)
{
    CollResult dummy;
    vec3 ep, ev, out;
    if (!res) res = &dummy;
    memset(res, 0, sizeof(*res));
    g_er = v3(rx, ry, rx);
    ep = v3(pos.x / rx, pos.y / ry, pos.z / rx);
    ev = v3(vel.x / rx, vel.y / ry, vel.z / rx);
    out = collide_rec(ep, ev, 0, res);
    return v3(out.x * rx, out.y * ry, out.z * rx);
}

int coll_ray_any(vec3 a, vec3 b)
{
    vec3 d = v3sub(b, a);
    int i;
    for (i = 0; i < g_soup.ntris; i++) {
        const float *v = g_soup.v[i];
        vec3 p0 = v3(v[0], v[1], v[2]), e1 = v3(v[3] - v[0], v[4] - v[1], v[5] - v[2]), e2 = v3(v[6] - v[0], v[7] - v[1], v[8] - v[2]);
        vec3 pv = v3cross(d, e2), tv, qv;
        float det = v3dot(e1, pv), inv, u, w, t;
        if (fabsf(det) < 1e-9f) continue;
        inv = 1.0f / det;
        tv = v3sub(a, p0);
        u = v3dot(tv, pv) * inv;
        if (u < 0.0f || u > 1.0f) continue;
        qv = v3cross(tv, e1);
        w = v3dot(d, qv) * inv;
        if (w < 0.0f || u + w > 1.0f) continue;
        t = v3dot(e2, qv) * inv;
        if (t >= 0.0f && t < 1.0f) return 1;
    }
    return 0;
}

int coll_ray(vec3 a, vec3 b, float *tout, vec3 *nout)
{
    vec3 d = v3sub(b, a);
    float best = 1.0f;
    int i, hit = -1;
    for (i = 0; i < g_soup.ntris; i++) {
        const float *v = g_soup.v[i];
        vec3 p0 = v3(v[0], v[1], v[2]), e1 = v3(v[3] - v[0], v[4] - v[1], v[5] - v[2]), e2 = v3(v[6] - v[0], v[7] - v[1], v[8] - v[2]);
        vec3 pv = v3cross(d, e2), tv, qv;
        float det = v3dot(e1, pv), inv, u, w, t;
        if (fabsf(det) < 1e-9f) continue;
        inv = 1.0f / det;
        tv = v3sub(a, p0);
        u = v3dot(tv, pv) * inv;
        if (u < 0.0f || u > 1.0f) continue;
        qv = v3cross(tv, e1);
        w = v3dot(d, qv) * inv;
        if (w < 0.0f || u + w > 1.0f) continue;
        t = v3dot(e2, qv) * inv;
        if (t >= 0.0f && t < best) { best = t; hit = i; }
    }
    g_coll_ray_hit = hit;
    if (hit < 0) return 0;
    if (tout) *tout = best;
    if (nout) *nout = v3(g_soup.n[hit][0], g_soup.n[hit][1], g_soup.n[hit][2]);
    return 1;
}
