#include "room.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "stb_image.h"

DrawStats g_draw_stats;

static uint32_t rd32(const unsigned char *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

int room_read(Room *r, const char *id)
{
    char rel[96], path[600];
    size_t len, need, o;
    unsigned char *file, *u;
    const RoomHeader *h;
    int i, n;
    memset(r, 0, sizeof(*r));
    str_copy(r->id, id, sizeof(r->id));
    snprintf(rel, sizeof(rel), "rooms/%s.scr", id);
    file = (unsigned char *)file_read_all(data_path(path, sizeof(path), rel), &len);
    if (!file) { plat_log("room %s: file missing", id); return -1; }
    if (len < 8 || memcmp(file, "SCRZ", 4)) { free(file); plat_log("room %s: bad file", id); return -1; }
    need = rd32(file + 4);
    u = (unsigned char *)malloc(need + 16);
    if (!u) { free(file); return -1; }
    n = zlib_inflate(file + 8, (int)(len - 8), u, (int)need, 1);
    free(file);
    if (n != (int)need) { free(u); plat_log("room %s: inflate failed (%d of %d)", id, n, (int)need); return -1; }
    h = (const RoomHeader *)u;
    if (memcmp(h->magic, "SCPR", 4) || h->version != ROOM_FORMAT_VERSION) { free(u); plat_log("room %s: version", id); return -1; }
    r->hdr = *h;
    o = sizeof(RoomHeader);
    r->tex_names = (const char (*)[32])(u + o);
    o += 32u * h->num_textures;
    r->lm_names = (const char (*)[32])(u + o);
    o += 32u * h->num_lightmaps;
    r->batches = (const RoomBatch *)(u + o);
    o += sizeof(RoomBatch) * h->num_batches;
    r->verts = (const RoomVertex *)(u + o);
    o += sizeof(RoomVertex) * h->num_vertices;
    r->indices = (const uint16_t *)(u + o);
    o += (2u * h->num_indices + 3u) & ~3u;
    {
        const float *cv = (const float *)(u + o);
        const uint32_t *ct, *cell, *refs;
        o += 12u * h->num_coll_verts;
        ct = (const uint32_t *)(u + o);
        o += 12u * h->num_coll_tris;
        cell = (const uint32_t *)(u + o);
        o += 4u * (h->grid_w * h->grid_h + 1);
        refs = (const uint32_t *)(u + o);
        o += 4u * h->num_grid_refs;
        coll_mesh_init(&r->coll, cv, (int)h->num_coll_verts, ct, (int)h->num_coll_tris, cell, refs, (int)h->grid_w,
                       (int)h->grid_h, h->grid_min_x, h->grid_min_z, h->grid_cell);
    }
    r->lights = (const RoomLight *)(u + o);
    o += sizeof(RoomLight) * h->num_lights;
    r->waypoints = (const float *)(u + o);
    o += 12u * h->num_waypoints;
    if (o > need) { free(u); free(r->coll.stamp); plat_log("room %s: truncated", id); return -1; }
    r->blob = u;
    for (i = 0; i < (int)h->num_batches; i++) {
        if ((r->batches[i].flags & (BATCH_ALPHA | BATCH_CUTOUT)) == BATCH_ALPHA) r->has_alpha = 1;
        if (r->batches[i].flags & BATCH_CUTOUT) r->has_cutout = 1;
        if (r->batches[i].flags & BATCH_PART_MASK) r->has_parts = 1;
    }
    /* lightmaps: decoded here so the main thread only uploads */
    for (i = 0; i < (int)h->num_lightmaps && i < ROOM_MAX_LM; i++) {
        char lrel[96];
        unsigned char *png;
        size_t plen;
        snprintf(lrel, sizeof(lrel), "lm/%.32s.png", r->lm_names[i]);
        png = (unsigned char *)file_read_all(data_path(path, sizeof(path), lrel), &plen);
        if (!png) { plat_log("room %s: lightmap %s missing", id, r->lm_names[i]); continue; }
        r->lm_px[i] = stbi_load_from_memory(png, (int)plen, &r->lm_w[i], &r->lm_h[i], &r->lm_c[i], 0);
        if (r->lm_px[i] && r->lm_c[i] != 3 && r->lm_c[i] != 4) {
            stbi_image_free(r->lm_px[i]);
            r->lm_px[i] = stbi_load_from_memory(png, (int)plen, &r->lm_w[i], &r->lm_h[i], &r->lm_c[i], 3);
            r->lm_c[i] = 3;
        }
        free(png);
    }
    return 0;
}

/* keeps only what the game needs after the upload: names, batches, collision, lights, waypoints */
static void compact(Room *r)
{
    const RoomHeader *h = &r->hdr;
    size_t names = 32u * (h->num_textures + h->num_lightmaps), bat = sizeof(RoomBatch) * h->num_batches;
    size_t cv = 12u * h->num_coll_verts, ct = 12u * h->num_coll_tris, cell = 4u * (h->grid_w * h->grid_h + 1);
    size_t refs = 4u * h->num_grid_refs, lights = sizeof(RoomLight) * h->num_lights, wp = 12u * h->num_waypoints;
    unsigned char *n = (unsigned char *)malloc(names + bat + cv + ct + cell + refs + lights + wp + 16), *p;
    if (!n) return;
    p = n;
    memcpy(p, r->tex_names, names);
    r->tex_names = (const char (*)[32])p;
    r->lm_names = (const char (*)[32])(p + 32u * h->num_textures);
    p += names;
    memcpy(p, r->batches, bat);
    r->batches = (const RoomBatch *)p;
    p += bat;
    memcpy(p, r->coll.verts, cv);
    r->coll.verts = (const float *)p;
    p += cv;
    memcpy(p, r->coll.tris, ct);
    r->coll.tris = (const uint32_t *)p;
    p += ct;
    memcpy(p, r->coll.cell, cell);
    r->coll.cell = (const uint32_t *)p;
    p += cell;
    memcpy(p, r->coll.refs, refs);
    r->coll.refs = (const uint32_t *)p;
    p += refs;
    memcpy(p, r->lights, lights);
    r->lights = (const RoomLight *)p;
    p += lights;
    memcpy(p, r->waypoints, wp);
    r->waypoints = (const float *)p;
    free(r->blob);
    r->blob = n;
    r->verts = NULL;
    r->indices = NULL;
}

int room_upload(Room *r)
{
    const RoomHeader *h = &r->hdr;
    int i;
    if (r->uploaded || !r->blob) return r->uploaded ? 0 : -1;
    glGenBuffers(1, &r->vbo);
    glBindBuffer(GL_ARRAY_BUFFER, r->vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(sizeof(RoomVertex) * h->num_vertices), r->verts, GL_STATIC_DRAW);
    glGenBuffers(1, &r->ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, r->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(2u * h->num_indices), r->indices, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    r->gpu_bytes = sizeof(RoomVertex) * h->num_vertices + 2u * h->num_indices;
    r->tex = (const Tex **)calloc(h->num_textures + 1, sizeof(Tex *));
    for (i = 0; i < (int)h->num_textures; i++) {
        char name[33];
        memcpy(name, r->tex_names[i], 32);
        name[32] = 0;
        r->tex[i] = tex_get(name);
    }
#ifndef __vita__
    if (getenv("SCP_DEBUG_CUT"))
        for (i = 0; i < (int)h->num_batches; i++) {
            const RoomBatch *b = &r->batches[i];
            if ((b->flags & BATCH_CUTOUT) && b->tex < h->num_textures && r->tex[b->tex])
                plat_log("cutout batch %d: %.32s alpha %d, %u tris", i, r->tex_names[b->tex], r->tex[b->tex]->has_alpha, b->index_count / 3);
        }
#endif
    for (i = 0; i < (int)h->num_lightmaps && i < ROOM_MAX_LM; i++) {
        if (!r->lm_px[i]) continue;
        if (r->lm_c[i] == 4) tex_from_rgba(&r->lm[i], r->lm_px[i], r->lm_w[i], r->lm_h[i], TEXF_NOMIP | TEXF_CLAMP);
        else tex_from_rgb(&r->lm[i], r->lm_px[i], r->lm_w[i], r->lm_h[i], TEXF_NOMIP | TEXF_CLAMP);
        r->gpu_bytes += r->lm[i].bytes;
        stbi_image_free(r->lm_px[i]);
        r->lm_px[i] = NULL;
    }
    compact(r);
    r->uploaded = 1;
    return 0;
}

void room_free(Room *r)
{
    int i;
    if (r->uploaded) {
        glDeleteBuffers(1, &r->vbo);
        glDeleteBuffers(1, &r->ibo);
        for (i = 0; i < (int)r->hdr.num_textures; i++) {
            char name[33];
            memcpy(name, r->tex_names[i], 32);
            name[32] = 0;
            tex_release(name);
        }
        for (i = 0; i < ROOM_MAX_LM; i++) tex_free(&r->lm[i]);
    }
    for (i = 0; i < ROOM_MAX_LM; i++)
        if (r->lm_px[i]) stbi_image_free(r->lm_px[i]);
    free(r->tex);
    free(r->coll.stamp);
    free(r->blob);
    memset(r, 0, sizeof(*r));
}

static void box_world(const float *bmin, const float *bmax, vec3 off, float yaw, float *wmin, float *wmax)
{
    int i;
    wmin[0] = wmin[2] = 1e30f;
    wmax[0] = wmax[2] = -1e30f;
    wmin[1] = bmin[1] + off.y;
    wmax[1] = bmax[1] + off.y;
    for (i = 0; i < 4; i++) {
        float x = (i & 1) ? bmax[0] : bmin[0], z = (i & 2) ? bmax[2] : bmin[2], wx, wz;
        rot_xz(yaw, x, z, &wx, &wz);
        wx += off.x;
        wz += off.z;
        if (wx < wmin[0]) wmin[0] = wx;
        if (wx > wmax[0]) wmax[0] = wx;
        if (wz < wmin[2]) wmin[2] = wz;
        if (wz > wmax[2]) wmax[2] = wz;
    }
}

void room_world_box(const Room *r, vec3 off, float yaw, float wmin[3], float wmax[3])
{
    box_world(r->hdr.bbox_min, r->hdr.bbox_max, off, yaw, wmin, wmax);
}

static float box_dist(const float *mn, const float *mx, vec3 p)
{
    float dx = p.x < mn[0] ? mn[0] - p.x : (p.x > mx[0] ? p.x - mx[0] : 0.0f);
    float dy = p.y < mn[1] ? mn[1] - p.y : (p.y > mx[1] ? p.y - mx[1] : 0.0f);
    float dz = p.z < mn[2] ? mn[2] - p.z : (p.z > mx[2] ? p.z - mx[2] : 0.0f);
    return sqrtf(dx * dx + dy * dy + dz * dz);
}

static void set_pointers(const Program *p, uint32_t base)
{
    const char *o = (const char *)((size_t)base * sizeof(RoomVertex));
    glVertexAttribPointer((GLuint)p->a_pos, 3, GL_FLOAT, GL_FALSE, sizeof(RoomVertex), o);
    glVertexAttribPointer((GLuint)p->a_uv0, 2, GL_FLOAT, GL_FALSE, sizeof(RoomVertex), o + 12);
    glVertexAttribPointer((GLuint)p->a_uv1, 2, GL_FLOAT, GL_FALSE, sizeof(RoomVertex), o + 20);
    glVertexAttribPointer((GLuint)p->a_col, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(RoomVertex), o + 28);
}

/* draws the batches whose flags match (mask, want), merging neighbours with the same material */
static void draw_set(const Room *r, int prog, const unsigned char *vis, uint32_t mask, uint32_t want)
{
    const Program *p = &g_prog[prog];
    uint32_t i = 0, n = r->hdr.num_batches, base = 0xffffffffu;
    GLuint b0 = 0, b1 = 0;
    while (i < n) {
        const RoomBatch *b = &r->batches[i];
        uint32_t start, count, j;
        GLuint t0, t1;
        if (!vis[i] || (b->flags & mask) != want) { i++; continue; }
        start = b->first_index;
        count = b->index_count;
        j = i + 1;
        while (j < n) {
            const RoomBatch *q = &r->batches[j];
            if (!vis[j] || q->tex != b->tex || q->lm != b->lm || q->flags != b->flags || q->base_vertex != b->base_vertex ||
                q->first_index != start + count)
                break;
            count += q->index_count;
            j++;
        }
        if (b->base_vertex != base) { set_pointers(p, b->base_vertex); base = b->base_vertex; }
        t0 = (b->tex < r->hdr.num_textures && r->tex[b->tex]) ? r->tex[b->tex]->id : tex_white()->id;
        t1 = (b->lm >= 0 && b->lm < ROOM_MAX_LM && r->lm[b->lm].id && !(b->flags & BATCH_NOLIGHTMAP)) ? r->lm[b->lm].id : tex_white()->id;
        if (t0 != b0) { glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, t0); b0 = t0; }
        if (t1 != b1) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, t1); b1 = t1; }
        glDrawElements(GL_TRIANGLES, (GLsizei)count, GL_UNSIGNED_SHORT, (const GLvoid *)((size_t)start * 2u));
        g_draw_stats.draws++;
        g_draw_stats.tris += (int)(count / 3);
        g_draw_stats.room_draws++;
        g_draw_stats.room_tris += (int)(count / 3);
        if (b->flags & BATCH_CUTOUT) { g_draw_stats.cut_draws++; g_draw_stats.cut_tris += (int)(count / 3); }
        i = j;
    }
    glActiveTexture(GL_TEXTURE0);
}

static void attribs(const Program *p, int on)
{
    if (on) {
        glEnableVertexAttribArray((GLuint)p->a_pos);
        glEnableVertexAttribArray((GLuint)p->a_uv0);
        glEnableVertexAttribArray((GLuint)p->a_uv1);
        glEnableVertexAttribArray((GLuint)p->a_col);
    } else {
        glDisableVertexAttribArray((GLuint)p->a_pos);
        glDisableVertexAttribArray((GLuint)p->a_uv0);
        glDisableVertexAttribArray((GLuint)p->a_uv1);
        glDisableVertexAttribArray((GLuint)p->a_col);
    }
}

int g_room_overdraw;
RoomParts g_room_parts;

#ifndef __vita__
/* (PC: how many fragments a pass rasterizes, depth test and colour writes off) */
static void measure(const Room *r, int prog, const unsigned char *vis, uint32_t mask, uint32_t want, const mat4 *m, double *acc)
{
    static GLuint q;
    GLuint n = 0;
    if (!q) glGenQueries(1, &q);
    glDisable(GL_DEPTH_TEST);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    gfx_use(prog, m);
    attribs(&g_prog[prog], 1);
    glBeginQuery(GL_SAMPLES_PASSED, q);
    draw_set(r, prog, vis, mask, want);
    glEndQuery(GL_SAMPLES_PASSED);
    attribs(&g_prog[prog], 0);
    glGetQueryObjectuiv(q, GL_QUERY_RESULT, &n);
    *acc += (double)n;
    glEnable(GL_DEPTH_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
}
#endif

void room_draw(const Room *r, vec3 off, float yaw, int pass, float cull_dist)
{
    static unsigned char vis[4096];
    mat4 m;
    uint32_t i, n = r->hdr.num_batches;
    int any = 0, any_cut = 0, parts = r->has_parts && g_room_parts.on;
    unsigned part_bits = 0;
    if (!r->uploaded || !n) return;
    if (pass == 1 && !r->has_alpha) return;
    if (pass == 2 && !r->has_cutout) return;
    if (n > sizeof(vis)) n = sizeof(vis);
    for (i = 0; i < n; i++) {
        const RoomBatch *b = &r->batches[i];
        float wmin[3], wmax[3];
        int is_alpha = (b->flags & (BATCH_ALPHA | BATCH_CUTOUT)) == BATCH_ALPHA, is_cut = (b->flags & BATCH_CUTOUT) != 0;
        vis[i] = 0;
        if (pass == 1 ? !is_alpha : (pass == 2 ? !is_cut : (is_alpha || is_cut))) continue;
        box_world(b->bmin, b->bmax, off, yaw, wmin, wmax);
        if (cull_dist > 0 && box_dist(wmin, wmax, g_cam.eye) > cull_dist) continue;
        if (!gfx_box_visible(wmin, wmax)) continue;
        vis[i] = 1;
        any = 1;
        if (b->flags & BATCH_CUTOUT) any_cut = 1;
        part_bits |= 1u << ((b->flags & BATCH_PART_MASK) >> BATCH_PART_SHIFT);
    }
    if (!any) return;
    m = m4_mul(m4_translate(off.x, off.y, off.z), m4_yaw(yaw));
    glBindBuffer(GL_ARRAY_BUFFER, r->vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, r->ibo);
#ifndef __vita__
    if (g_room_overdraw) {
        if (pass == 0) measure(r, PROG_ROOM, vis, BATCH_ALPHA | BATCH_CUTOUT, 0, &m, &g_draw_stats.opq_frags);
        else if (pass == 2 && any_cut) measure(r, g_room_overdraw == 2 ? PROG_ROOM_CUT : PROG_ROOM, vis, BATCH_CUTOUT, BATCH_CUTOUT, &m, &g_draw_stats.cut_frags);
    }
#endif
    if (pass == 0 && parts) {
        unsigned k;
        gfx_use(PROG_ROOM, &m);
        attribs(&g_prog[PROG_ROOM], 1);
        draw_set(r, PROG_ROOM, vis, BATCH_ALPHA | BATCH_CUTOUT | BATCH_PART_MASK, 0);
        for (k = 1; k < 16; k++) {
            mat4 mk;
            if (!(part_bits & (1u << k))) continue;
            mk = m4_mul(m, g_room_parts.xf[k]);
            gfx_use(PROG_ROOM, &mk);
            draw_set(r, PROG_ROOM, vis, BATCH_ALPHA | BATCH_CUTOUT | BATCH_PART_MASK, k << BATCH_PART_SHIFT);
        }
        attribs(&g_prog[PROG_ROOM], 0);
    } else if (pass == 0) {
        gfx_use(PROG_ROOM, &m);
        attribs(&g_prog[PROG_ROOM], 1);
        draw_set(r, PROG_ROOM, vis, BATCH_ALPHA | BATCH_CUTOUT, 0);
        attribs(&g_prog[PROG_ROOM], 0);
    } else if (pass == 2) {
        if (any_cut) {
            glDisable(GL_CULL_FACE);
            gfx_use(PROG_ROOM_CUT, &m);
            attribs(&g_prog[PROG_ROOM_CUT], 1);
            draw_set(r, PROG_ROOM_CUT, vis, BATCH_CUTOUT, BATCH_CUTOUT);
            attribs(&g_prog[PROG_ROOM_CUT], 0);
            glEnable(GL_CULL_FACE);
        }
    } else {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        gfx_use(PROG_ROOM, &m);
        attribs(&g_prog[PROG_ROOM], 1);
        draw_set(r, PROG_ROOM, vis, BATCH_ALPHA | BATCH_CUTOUT, BATCH_ALPHA);
        attribs(&g_prog[PROG_ROOM], 0);
        glEnable(GL_CULL_FACE);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}
