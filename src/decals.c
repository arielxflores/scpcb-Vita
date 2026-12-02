#include "decals.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game.h"

#define MAX_DECALS 192

static Decal g_dec[MAX_DECALS];
static int g_next;

void decals_reset(void)
{
    memset(g_dec, 0, sizeof(g_dec));
    g_next = 0;
}

/* DecalTextures(id) */
static const Tex *decal_tex(int id)
{
    static const Tex *t[21];
    static int tried[21];
    char rel[48];
    if (id < 0 || id > 20) return NULL;
    if (!tried[id]) {
        tried[id] = 1;
        if (id <= 6) snprintf(rel, sizeof(rel), "gfx/decal%d.png", id + 1);
        else if (id == 7) snprintf(rel, sizeof(rel), "gfx/INVpaperstrips.jpg");
        else if (id <= 12) snprintf(rel, sizeof(rel), "gfx/decalpd%d.jpg", id - 7);
        else if (id <= 14) snprintf(rel, sizeof(rel), "gfx/bullethole%d.jpg", id - 12);
        else if (id <= 16) snprintf(rel, sizeof(rel), "gfx/blooddrop%d.png", id - 14);
        else if (id == 17) snprintf(rel, sizeof(rel), "gfx/decal8.png");
        else if (id == 18) snprintf(rel, sizeof(rel), "gfx/decalpd6.jpg");
        else if (id == 19) snprintf(rel, sizeof(rel), "gfx/decal19.png");
        else if (id == 20) snprintf(rel, sizeof(rel), "gfx/decal427.png");
        else rel[0] = 0;
        t[id] = rel[0] ? img_get(rel, TEXF_CLAMP) : NULL;
    }
    return t[id];
}

/* every decal's picture now (the loading screen) instead of the frame its first decal appears */
void decals_preload(void)
{
    int i;
    for (i = 0; i <= 20; i++) decal_tex(i);
}

Decal *decal_create(int id, vec3 pos, float pitch, float yaw, float roll, float size, float alpha)
{
    Decal *d = NULL;
    int i;
    for (i = 0; i < MAX_DECALS; i++) {
        int k = (g_next + i) % MAX_DECALS;
        if (!g_dec[k].alive) { d = &g_dec[k]; g_next = (k + 1) % MAX_DECALS; break; }
    }
    if (!d) {                                    /* full: the oldest goes */
        d = &g_dec[g_next];
        g_next = (g_next + 1) % MAX_DECALS;
    }
    memset(d, 0, sizeof(*d));
    d->alive = 1;
    d->id = id;
    d->pos = pos;
    d->pitch = pitch;
    d->yaw = yaw;
    d->roll = roll;
    d->size = size;
    d->max_size = 1.0f;
    d->alpha = alpha;
    d->blend = DECAL_ALPHA;
    return d;
}

Decal *decal_floor(int id, vec3 p, float down, float size)
{
    float t;
    vec3 to = v3sub(p, v3(0, down, 0));
    if (!world_pick(G.w, p, to, &t, NULL)) return NULL;
    return decal_create(id, v3(p.x, p.y + (to.y - p.y) * t + 0.005f, p.z), 90.0f, (float)Rand(0, 360), 0, size, 1.0f);
}

int decals_room_off(const char *n)
{
    static const char *const off[] = { "173", "start", "room1123", "room2storage", "room012", "room2closets", "roompj", "008",
        "room049", "room106", "coffin", "testroom", "room2pipes", "room2pit", "room3pit", "room2shaft", "room2tunnel",
        "room2cpit", "room2pipes2", "room079", "room2cafeteria", "room2offices2", "room3servers", "room3servers2",
        "dimension1499", "gatea", "pocketdimension", NULL };
    int i;
    for (i = 0; off[i]; i++)
        if (!strcmp(off[i], n)) return 1;
    return 0;
}

void decals_room_init(void)
{
    World *w = G.w;
    int ri, i, n = 0;
    for (ri = 0; ri < w->nrooms; ri++) {
        const MapRoom *mr = &w->map->rooms[ri];
        vec3 o = w->rooms[ri].off;
        if (mr->offgrid || decals_room_off(world_room_name(w, ri))) continue;
        if (Rand(1, 4) == 1) {
            Decal *d = decal_create(Rand(2, 3), v3(o.x + Rnd(-2, 2), o.y + 0.003f, o.z + Rnd(-2, 2)), 90, (float)Rand(0, 360), 0, Rnd(0.1f, 0.4f), Rnd(0.85f, 0.95f));
#ifndef __vita__
            if (getenv("SCP_DEBUG_DECALS")) plat_log("decal %d in %s (%d)", d->id, world_room_name(w, ri), ri);
#else
            (void)d;
#endif
            n++;
        }
        if (Rand(1, 4) == 1) {
            /* (an old corrosion stain: id 1 so it does not grow) */
            Decal *d = decal_create(0, v3(o.x + Rnd(-2, 2), o.y + 0.003f, o.z + Rnd(-2, 2)), 90, (float)Rand(0, 360), 0, Rnd(0.5f, 0.7f), Rnd(0.7f, 0.85f));
            d->id = 1;
            n++;
        }
    }
    /* the pocket dimension: markings in five of the tunnels around the first room */
    if (w->map->pd_room >= 0) {
        vec3 o = w->rooms[w->map->pd_room].off;
        for (i = 1; i < 6; i++) {
            float a = (float)(i - 1) * 45.0f;
            Decal *d = decal_create(i + 7, v3(o.x + cosf(a * DEG2RAD) * 512.0f * RS * 3.0f, o.y + 0.02f, o.z + sinf(a * DEG2RAD) * 512.0f * RS * 3.0f), 90, a - 90.0f, 0, 0.5f, 1.0f);
            d->blend = DECAL_MUL;
            d->fullbright = 1;
            n++;
        }
        {
            /* the marking on the throne room's floor (decal 18, multiplied) */
            Decal *d = decal_create(18, world_room_point(w, w->map->pd_room, -1536.0f * RS, 0.02f, 32.0f + 608.0f * RS), 90, 0, 0, 0.8f, 1.0f);
            d->blend = DECAL_MUL;
            d->fullbright = 1;
            n++;
        }
    }
    plat_log("decals: %d", n);
}

void decals_update(void)
{
    int i;
    for (i = 0; i < MAX_DECALS; i++) {
        Decal *d = &g_dec[i];
        if (!d->alive) continue;
        if (d->size_change != 0) {
            d->size += d->size_change * G.fps_factor;
            if (d->id == 0) {
                /* SCP-106's corrosion spreads, with smaller stains around it */
                if (d->timer <= 0) {
                    float a = (float)Rand(0, 360), r = Rnd(0, d->size);
                    char rel[24];
                    Decal *d2 = decal_create(1, v3(d->pos.x + cosf(a * DEG2RAD) * r, d->pos.y - 0.0005f, d->pos.z + sinf(a * DEG2RAD) * r),
                                             d->pitch, Rnd(0, 360), d->roll, Rnd(0.1f, 0.5f), 1.0f);
                    snprintf(rel, sizeof(rel), "SCP/106/Decay%d", Rand(1, 3));
                    snd_play3d(snd_get(rel), d2->pos, 10.0f, Rnd(0.1f, 0.5f), 0);
                    d->timer = (float)Rand(50, 100);
                } else
                    d->timer -= G.fps_factor;
            }
            if (d->size >= d->max_size) { d->size_change = 0; d->size = d->max_size; }
        }
        if (d->alpha_change != 0) d->alpha = minf(d->alpha + G.fps_factor * d->alpha_change, 1.0f);
        if (d->lifetime > 0) d->lifetime = maxf(d->lifetime - G.fps_factor, 5.0f);
        if (d->size <= 0 || d->alpha <= 0 || d->lifetime == 5.0f) d->alive = 0;
    }
}

static void decal_light(Decal *d)
{
    ModelLight l;
    float b;
    int k;
    if (d->fullbright) { d->col[0] = d->col[1] = d->col[2] = 255; d->lit = 1; return; }
    if (G.pl.room < 0 || !world_room_ready(G.w, G.pl.room)) return;
    world_model_light(G.w, v3add(d->pos, v3(0, 0.3f, 0)), &l);
    for (k = 0; k < 3; k++) {
        int j;
        b = l.amb[k];
        for (j = 0; j < l.n; j++) b += maxf(l.dir[j][1], 0.2f) * l.col[j][k];
        d->col[k] = (unsigned char)(clampf(b, 0.15f, 1.0f) * 255.0f);
    }
    d->lit = 1;
}

void decals_draw(void)
{
    int pass, i, any = 0;
    const float lim = g_cam.fog_far + 1.0f;
    for (i = 0; i < MAX_DECALS && !any; i++) any = g_dec[i].alive;
    if (!any) return;
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-1.0f, -2.0f);
    for (pass = 0; pass < 3; pass++) {
        int begun = 0;
        for (i = 0; i < MAX_DECALS; i++) {
            Decal *d = &g_dec[i];
            const Tex *t;
            mat4 m;
            vec3 k[4];
            float s;
            if (!d->alive || d->blend != pass) continue;
            if (pass != DECAL_MUL && d->alpha * 255.0f < 1.0f) continue;      /* (faded out: no effect, no fill) */
            if (v3dist(d->pos, g_cam.eye) > lim + d->size || !gfx_sphere_visible(d->pos, d->size * 1.5f)) continue;
            t = decal_tex(d->id);
            if (!t) continue;
            if (!d->lit) decal_light(d);
            if (!begun) { spr_begin(pass); begun = 1; }
            s = d->size;
            m = m4_entity(d->pos, d->pitch, d->yaw, d->roll, 1, 1, 1);
            k[0] = m4_point(m, v3(-s, s, 0));
            k[1] = m4_point(m, v3(s, s, 0));
            k[2] = m4_point(m, v3(s, -s, 0));
            k[3] = m4_point(m, v3(-s, -s, 0));
            if (pass == DECAL_MUL)
                spr_quad(t, k, COL_WHITE);
            else
                spr_quad(t, k, col4(d->lit ? d->col[0] : 128, d->lit ? d->col[1] : 128, d->lit ? d->col[2] : 128, (int)(clampf(d->alpha, 0, 1) * 255.0f)));
        }
        if (begun) spr_end();
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
}
