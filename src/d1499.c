/* SCP-1499's dimension. The room "dimension1499" (the church) stands 800 units up, as in the game, on an endless
 * ground of 40 x 40 chunks that follow the player (CreateChunk / UpdateChunks of MapSystem.bb, the layouts of
 * Data/1499chunks.ini); SCP-1499-1 instances walk around, pair up and talk, and scream and attack when the player
 * comes close; in the church a king watches 45 praying instances until the player has been inside for ten
 * seconds, then the guards attack. Coordinates of the chunk grid are the original's: the game's room stands at
 * x 8, z 0, this one wherever the map put it, so g_ox / g_oz shift between the two. */
#include "d1499.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "coll.h"
#include "endings.h"
#include "game.h"
#include "items.h"
#include "map.h"
#include "model.h"

#define CHUNK_SIZE 40.0f
#define CHUNK_REACH (3.0f * 40.0f)       /* ChunkMaxDistance */
#define MAX_CHUNKS 80
#define MAX_DUMMIES 48
#define MAX_CITIZENS 32                  /* the game allows 64 (16 with the king): fewer here, for the Vita */
#define LOD_DIST 4.0f                    /* the praying ones nearer than this: 700 triangles, else 300 */
#define CHURCH_DONE (70.0f * 30.0f)

/* Data/1499chunks.ini: per chunk type its buildings (object, x, z, yaw; yaw < -999: RANDOM) */
typedef struct { int obj; float x, z, yaw; } PartDef;
static const struct { int n; PartDef p[3]; } k_chunk[5] = {
    { 2, { { 3, -6, 18, 90 }, { 12, 1, -12, -1000 } } },
    { 3, { { 2, 10, -12, 0 }, { 6, -16, 11, -1000 }, { 9, 16, -4, -1000 } } },
    { 1, { { 5, 0, 0, -1000 } } },
    { 3, { { 3, 15, 5, 180 }, { 15, -17, -17, -1000 }, { 14, 7, -3, -1000 } } },
    { 1, { { 4, 1, -2, -1000 } } },
};

typedef struct {
    int alive, spawn, type;      /* type -1: the ground only */
    float x, z;                  /* corner, original coordinates */
    float bmin[3][3], bmax[3][3];   /* the buildings' world boxes */
} Chunk;

/* a building's triangles for collisions (the .scm read once more, positions only) */
typedef struct { float *v; uint32_t *i; int ni, tried; } CollObj;

typedef struct { vec3 pos; float yaw, scale, frame; int anim, vis; } Dummy;

static struct {
    int in;                      /* the player is in the dimension */
    int prev_room;
    vec3 prev;                   /* NTF_1499Prev: where the player put it on */
    vec3 ret;                    /* NTF_1499X/Y/Z: where they took it off in the dimension */
    int have_ret;
} S;

static int g_room = -1;
static float g_ox, g_oz, g_fy;
static unsigned char g_chunkdata[65][65];
static float g_part_yaw[5][3];
static int g_data_ready;
static Chunk g_ch[MAX_CHUNKS];
static CollObj g_cobj[16];
static Dummy g_dum[MAX_DUMMIES];
static int g_ndum, g_dum_next;
static int g_attack, g_attack_next;     /* a citizen attacks (last frame / this frame): the others join */
static int g_danger;                     /* ShouldPlay 19 */
static int g_choir;

static Sound *sget(const char *rel) { return snd_get(rel); }

int d1499_active(void) { return S.in; }
int d1499_room(void) { return g_room; }

static void xgather(const float qmin[3], const float qmax[3]);

void d1499_reset(void)
{
    memset(&S, 0, sizeof(S));
    S.prev_room = -1;
    memset(g_ch, 0, sizeof(g_ch));
    g_ndum = 0;
    g_data_ready = 0;
    g_attack = g_attack_next = g_danger = 0;
    g_choir = 0;
    g_room = G.w && G.w->map ? G.w->map->d1499_room : -1;
    if (G.w) G.w->xgather = NULL;
}

/* SetChunkDataValues and CreateChunkParts: both from the map seed */
static void chunk_data(void)
{
    int saved = RndSeed(), i, j, t;
    if (g_data_ready) return;
    SeedRnd(map_seed_number(G.seed));
    memset(g_chunkdata, 0, sizeof(g_chunkdata));
    for (i = 0; i < 64; i++)
        for (j = 0; j < 64; j++) g_chunkdata[i][j] = (unsigned char)Rand(0, 4);
    SeedRnd(map_seed_number(G.seed));
    for (t = 0; t < 5; t++)
        for (j = 0; j < k_chunk[t].n; j++) g_part_yaw[t][j] = k_chunk[t].p[j].yaw < -999.0f ? Rnd(0.0f, 360.0f) : k_chunk[t].p[j].yaw;
    SeedRnd(saved);
    g_data_ready = 1;
}

static void place_room(void)
{
    g_room = G.w->map->d1499_room;
    if (g_room < 0) return;
    g_ox = G.w->rooms[g_room].off.x - 8.0f;
    g_oz = G.w->rooms[g_room].off.z;
    g_fy = G.w->rooms[g_room].off.y;
}

static CollObj *coll_obj(int k)
{
    CollObj *c = &g_cobj[k];
    if (!c->tried) {
        char rel[32];
        int nv;
        c->tried = 1;
        snprintf(rel, sizeof(rel), "1499object%d", k);
        c->ni = model_read_tris(rel, &c->v, &c->i, &nv);
    }
    return c->v && c->ni >= 3 ? c : NULL;
}

/* the ground plane and the 15 buildings, loaded once and kept */
static Model *g_plane, *g_obj[16];
static int g_models_tried;

static void models_load(void)
{
    int k;
    if (g_models_tried) return;
    g_models_tried = 1;
    g_plane = model_get("1499plane");
    for (k = 1; k < 16; k++) {
        char rel[32];
        snprintf(rel, sizeof(rel), "1499object%d", k);
        g_obj[k] = model_get(rel);
    }
}

static vec3 pivot(const Chunk *c) { return v3(g_ox + c->x + 20.0f, g_fy, g_oz + c->z + 20.0f); }

static void part_place(const Chunk *c, int k, vec3 *pos, float *yaw)
{
    vec3 pv = pivot(c);
    *pos = v3(pv.x + k_chunk[c->type].p[k].x, pv.y, pv.z + k_chunk[c->type].p[k].z);
    *yaw = g_part_yaw[c->type][k];
}

static void chunk_add(int type, float x, float z, int spawn)
{
    int i, k;
    Chunk *c = NULL;
    for (i = 0; i < MAX_CHUNKS; i++)
        if (!g_ch[i].alive) { c = &g_ch[i]; break; }
    if (!c) return;
    memset(c, 0, sizeof(*c));
    c->alive = 1;
    c->spawn = spawn;
    c->type = type >= 0 && type < 5 ? type : -1;
    c->x = x;
    c->z = z;
    if (c->type < 0) return;
    models_load();
    for (k = 0; k < k_chunk[c->type].n; k++) {
        const Model *om = g_obj[k_chunk[c->type].p[k].obj];
        vec3 p;
        float yaw, cx, cz;
        int q;
        part_place(c, k, &p, &yaw);
        c->bmin[k][0] = c->bmin[k][2] = 1e30f;
        c->bmax[k][0] = c->bmax[k][2] = -1e30f;
        if (!om) { c->bmin[k][1] = 1; c->bmax[k][1] = 0; continue; }
        for (q = 0; q < 4; q++) {
            float lx = (q & 1) ? om->bmax[0] : om->bmin[0], lz = (q & 2) ? om->bmax[2] : om->bmin[2];
            rot_xz(yaw, lx, lz, &cx, &cz);
            c->bmin[k][0] = minf(c->bmin[k][0], p.x + cx);
            c->bmax[k][0] = maxf(c->bmax[k][0], p.x + cx);
            c->bmin[k][2] = minf(c->bmin[k][2], p.z + cz);
            c->bmax[k][2] = maxf(c->bmax[k][2], p.z + cz);
        }
        c->bmin[k][1] = p.y + om->bmin[1];
        c->bmax[k][1] = p.y + om->bmax[1];
    }
}

static int chunk_idx(float v)
{
    float f = fabsf(fmodf((v + 32.0f) / 40.0f, 64.0f));
    return clampi((int)lrintf(f), 0, 64);
}

/* UpdateChunks (the chunk part): the 7 x 7 chunks around the player */
static void chunks_update(void)
{
    vec3 p = G.pl.pos;
    float ox = p.x - g_ox, oz = p.z - g_oz, x, z;
    float cx = (float)lrintf(ox / CHUNK_SIZE), cz = (float)lrintf(oz / CHUNK_SIZE);
    int i;
    for (z = -CHUNK_REACH + cz * CHUNK_SIZE; z <= CHUNK_REACH + cz * CHUNK_SIZE; z += CHUNK_SIZE)
        for (x = -CHUNK_REACH + cx * CHUNK_SIZE; x <= CHUNK_REACH + cx * CHUNK_SIZE; x += CHUNK_SIZE) {
            int found = 0;
            float dx = x + 20.0f - ox, dz = z + 20.0f - oz;
            if (sqrtf(dx * dx + dz * dz) > CHUNK_REACH) continue;     /* (the game makes it and frees it again) */
            for (i = 0; i < MAX_CHUNKS; i++)
                if (g_ch[i].alive && g_ch[i].x == x && g_ch[i].z == z) { found = 1; break; }
            if (!found) chunk_add(g_chunkdata[chunk_idx(x)][chunk_idx(z)], x, z, 0);
        }
    for (i = 0; i < MAX_CHUNKS; i++) {
        Chunk *c = &g_ch[i];
        float dx, dz;
        if (!c->alive || c->spawn) continue;
        dx = c->x + 20.0f - ox;
        dz = c->z + 20.0f - oz;
        if (sqrtf(dx * dx + dz * dz) > CHUNK_REACH) c->alive = 0;
    }
}

/* the ground (every chunk has its 40 x 40 plane, all at the room's height) and the buildings */
static void xgather(const float qmin[3], const float qmax[3])
{
    int i, k;
    if (qmin[1] <= g_fy + 0.05f && qmax[1] >= g_fy - 2.0f) {
        float x0 = qmin[0] - 1.0f, x1 = qmax[0] + 1.0f, z0 = qmin[2] - 1.0f, z1 = qmax[2] + 1.0f;
        coll_soup_add_tri(v3(x0, g_fy, z0), v3(x1, g_fy, z1), v3(x0, g_fy, z1));
        coll_soup_add_tri(v3(x0, g_fy, z0), v3(x1, g_fy, z0), v3(x1, g_fy, z1));
    }
    for (i = 0; i < MAX_CHUNKS; i++) {
        Chunk *c = &g_ch[i];
        if (!c->alive || c->type < 0) continue;
        for (k = 0; k < k_chunk[c->type].n; k++) {
            CollObj *co;
            vec3 p;
            float yaw;
            int t;
            if (qmax[0] < c->bmin[k][0] || qmin[0] > c->bmax[k][0] || qmax[2] < c->bmin[k][2] || qmin[2] > c->bmax[k][2] ||
                qmax[1] < c->bmin[k][1] || qmin[1] > c->bmax[k][1])
                continue;
            co = coll_obj(k_chunk[c->type].p[k].obj);
            if (!co) continue;
            part_place(c, k, &p, &yaw);
            for (t = 0; t + 2 < co->ni; t += 3) {
                vec3 w[3];
                int q;
                float mn[3] = { 1e30f, 1e30f, 1e30f }, mx[3] = { -1e30f, -1e30f, -1e30f };
                for (q = 0; q < 3; q++) {
                    const float *v = &co->v[co->i[t + q] * 3];
                    float wx, wz;
                    rot_xz(yaw, v[0], v[2], &wx, &wz);
                    w[q] = v3(p.x + wx, p.y + v[1], p.z + wz);
                    mn[0] = minf(mn[0], w[q].x); mx[0] = maxf(mx[0], w[q].x);
                    mn[1] = minf(mn[1], w[q].y); mx[1] = maxf(mx[1], w[q].y);
                    mn[2] = minf(mn[2], w[q].z); mx[2] = maxf(mx[2], w[q].z);
                }
                if (mx[0] < qmin[0] || mn[0] > qmax[0] || mx[1] < qmin[1] || mn[1] > qmax[1] || mx[2] < qmin[2] || mn[2] > qmax[2]) continue;
                coll_soup_add_tri(w[0], w[1], w[2]);
            }
        }
    }
}

/* ---------------------------------------------------------------- SCP-1499-1 */

static int is1499(int i) { return i >= 0 && i < g_nnpcs && g_npcs[i].alive && g_npcs[i].type == NPC_1499; }

static int spawn(vec3 pos)
{
    int i = npc_create(NPC_1499, pos, 0.0f);
    Npc *n;
    if (i < 0) return -1;
    n = &g_npcs[i];
    n->speed = 1.5f / 100.0f * Rnd(0.9f, 1.1f);
    n->scale = Rnd(0.8f, 1.0f);
    n->r = n->h = 0.2f;
    n->frame = 296;
    return i;
}

static float delta_yaw_player(const Npc *n) { return angle_dist(point_yaw(n->pos, G.pl.pos), n->yaw); }

static void slash(Npc *n)
{
    char rel[32];
    if (n->dist > 0.85f || fabsf(delta_yaw_player(n)) > 60.0f || G.pl.kill_timer < 0) return;
    G.pl.injuries += Rnd(0.75f, 1.5f);
    snprintf(rel, sizeof(rel), "General/Slash%d", Rand(1, 2));
    snd_play3d(sget(rel), n->pos, 10.0f, 1.0f, 0);
    if (G.pl.injuries > 10.0f) {
        player_kill(S.in ? "All personnel situated within Evacuation Shelter LC-2 during the breach have been administered Class-B amnestics due to "
                           "Incident 1499-E. The Class D subject involved in the event died shortly after being shot by Agent [REDACTED]."
                         : "An unidentified male and a deceased Class D subject were discovered in [REDACTED] by the Nine-Tailed Fox. The man was "
                           "described as highly agitated and seemed to only speak Russian. He's been taken into a temporary holding area at "
                           "[REDACTED] while waiting for a translator to arrive.");
    }
}

static void talk_frame(Npc *n)
{
    int t = Rand(0, 2);
    n->frame = t == 0 ? 296.0f : (t == 1 ? 856.0f : 905.0f);
}

static void triggered(Npc *n)
{
    ch_stop(n->ch[0]);
    n->ch[0] = snd_play3d(sget("SCP/1499/Triggered"), n->pos, 20.0f, 1.0f, 0);
}

void d1499_npc(Npc *n, int index)
{
    float prev = n->frame, f = G.fps_factor;
    Npc *t = n->tgt > 0 && is1499(n->tgt - 1) ? &g_npcs[n->tgt - 1] : NULL;
    int i;
    if (!t) n->tgt = 0;
    if (n->dist >= 15.0f * 3.0f) { n->hidden = 1; return; }      /* HideDistance * 3 */
    n->hidden = 0;
    if (n->prev_state == 0 && (n->state == 0 || n->state == 2) && g_attack) { n->state = 1; n->state2 = 0; }

    switch ((int)n->state) {
    case 0:
        if (n->prev_state == 0) {
            if (n->curr_speed == 0.0f) {
                if (n->reload == 0) {
                    if (n->state2 < 500.0f * Rnd(1, 3)) n->state2 += f;
                    else n->curr_speed += 0.0001f;
                } else if (n->state2 < 1500.0f) n->state2 += f;
                else {
                    if (t) {
                        t->tgt = 0;
                        t->reload = 0;
                        t->angle += Rnd(-45, 45);
                        n->tgt = 0;
                        t = NULL;
                        n->reload = 0;
                        n->angle += Rnd(-45, 45);
                    }
                    n->curr_speed += 0.0001f;
                }
            } else {
                if (t) n->state2 = 0;
                if (n->state2 < 10000.0f * Rnd(1, 3)) {
                    n->curr_speed = curve_value(n->speed, n->curr_speed, 10.0f);
                    n->state2 += f;
                } else
                    n->curr_speed = curve_value(0.0f, n->curr_speed, 50.0f);
                n->yaw = curve_angle(n->angle, n->yaw, 10.0f);
                if (!t) {
                    if (Rand(1, 200) == 1) n->angle += Rnd(-45, 45);
                    if ((G.frame + n->id) % 3 == 0) {
                        /* EntityPick(collider, 1.5): turn away from what is ahead (every third frame here) */
                        vec3 a = v3add(n->pos, v3(0, 0.1f, 0)), b = v3mad(a, yaw_dir(n->yaw), 1.5f);
                        if (world_pick(G.w, a, b, NULL, NULL)) n->angle = n->yaw + Rnd(80, 110);
                    }
                } else {
                    n->angle = point_yaw(n->pos, t->pos);
                    if (v3dist(n->pos, t->pos) < 1.5f) {
                        n->curr_speed = t->curr_speed = 0;
                        n->reload = t->reload = 1;
                        talk_frame(n);
                        talk_frame(t);
                    }
                }
            }
        } else
            n->yaw = curve_angle(n->angle, n->yaw, 10.0f);

        if (n->curr_speed == 0.0f) {
            if (n->reload == 0 && n->prev_state != 2)
                npc_animate(n, 296, 320, 0.2f, 1);
            else if (n->reload == 0) {
                /* the king on his throne */
                if (n->frame <= 532.5f && n->frame >= 508.5f) npc_animate(n, 509, 533, 0.2f, 0);
                else if (n->frame > 533.5f && n->frame <= 600.5f) npc_animate(n, 534, 601, 0.2f, 0);
                else n->frame = Rand(0, 1) ? 534.0f : 509.0f;
            } else if (n->prev_state == 2) {
                npc_animate(n, 713, 855, 0.2f, 0);
                if (n->frame > 833.5f) n->yaw = curve_angle(n->angle, n->yaw, 10.0f);
            } else if (n->prev_state == 1) {
                npc_animate(n, 602, 712, 0.2f, 0);
                if (n->frame > 711.5f) n->reload = 0;
            } else {
                if (n->frame <= 319.5f && n->frame >= 295.5f) npc_animate(n, 296, 320, 0.2f, 0);
                else if (n->frame > 855.5f && n->frame < 903.5f) npc_animate(n, 856, 904, 0.2f, 0);
                else if (n->frame > 904.5f && n->frame < 952.5f) npc_animate(n, 905, 953, 0.2f, 0);
                else talk_frame(n);
            }
        } else {
            if (n->id % 2 == 0) npc_animate(n, 1, 62, n->curr_speed * 28.0f, 1);
            else npc_animate(n, 100, 167, n->curr_speed * 28.0f, 1);
            if (n->prev_state == 0 && !t && Rand(1, 1200) == 1) {
                for (i = 0; i < g_nnpcs; i++) {
                    Npc *o = &g_npcs[i];
                    if (i == index || !is1499(i) || o->tgt || o->prev_state != 0 || v3dist(n->pos, o->pos) >= 20.0f) continue;
                    n->tgt = i + 1;
                    o->tgt = index + 1;
                    o->curr_speed += 0.0001f;
                    break;
                }
            }
        }

        /* the "screaming animation" now and then, and at the player */
        if (!n->tgt && n->prev_state == 0) {
            if (Rand(1, 5000) == 1) {
                n->state = 2;
                n->state2 = 0;
                if (!ch_playing(n->ch[0]) && n->dist < 20.0f) {
                    char rel[32];
                    snprintf(rel, sizeof(rel), "SCP/1499/Idle%d", Rand(1, 4));
                    n->ch[0] = snd_play3d(sget(rel), n->pos, 20.0f, 1.0f, 0);
                }
            }
            if (n->id % 2 == 0 && n->dist < 10.0f && world_visible(G.w, v3add(n->pos, v3(0, 0.4f, 0)), v3add(G.pl.pos, v3(0, 0.3f, 0)))) {
                n->state = 2;
                if (n->dist < 5.0f) {
                    triggered(n);
                    n->state2 = 1;       /* too close: attack after the scream */
                    for (i = 0; i < g_nnpcs; i++)
                        if (i != index && is1499(i) && g_npcs[i].prev_state == 0) { g_npcs[i].state = 1; g_npcs[i].state2 = 0; }
                } else
                    n->state2 = 0;
                n->frame = 203;
            }
        } else if (n->prev_state == 1 && n->dist < 4.0f && world_visible(G.w, v3add(n->pos, v3(0, 0.4f, 0)), v3add(G.pl.pos, v3(0, 0.3f, 0)))) {
            triggered(n);
            n->state = 1;
            n->frame = 203;
        }
        break;
    case 1:                                      /* attacking the player */
        if (n->prev_state == 0) g_danger = 1;
        npc_point_at(n, G.pl.pos, 20.0f);
        if (n->state2 == 0) {
            if (n->prev_state == 1) {
                n->curr_speed = curve_value(n->speed * 2.0f, n->curr_speed, 10.0f);
                if (t) t->state = 1;
            } else
                n->curr_speed = curve_value(n->speed * 1.75f, n->curr_speed, 10.0f);
            if (n->id % 2 == 0) npc_animate(n, 1, 62, n->curr_speed * 28.0f, 1);
            else npc_animate(n, 100, 167, n->curr_speed * 28.0f, 1);
        }
        if (n->dist < 0.75f) {
            if (n->id % 2 == 0 || n->state3 == 1 || n->prev_state == 1 || n->prev_state == 3 || n->prev_state == 4) {
                n->state2 = (float)Rand(1, 2);
                n->state = 3;
                n->frame = n->state2 == 1 ? 63.0f : 168.0f;
            } else
                n->state = 4;
        }
        break;
    case 2:                                      /* screaming, then n->state2 */
        n->curr_speed = 0;
        npc_animate(n, 203, 295, 0.1f, 0);
        if (n->frame > 294.0f) n->state = n->state2;
        break;
    case 3:                                      /* slashing */
        n->curr_speed = curve_value(0.0f, n->curr_speed, 5.0f);
        if (n->state2 == 1) {
            npc_animate(n, 63, 100, 0.6f, 0);
            if (prev < 89.0f && n->frame >= 89.0f) slash(n);
            else if (n->frame >= 99.0f) { n->state2 = 0; n->state = 1; }
        } else {
            npc_animate(n, 168, 202, 0.6f, 0);
            if (prev < 189.0f && n->frame >= 189.0f) slash(n);
            else if (n->frame >= 201.0f) { n->state2 = 0; n->state = 1; }
        }
        break;
    case 4:                                      /* standing in front of the player */
        n->curr_speed = curve_value(0.0f, n->curr_speed, 5.0f);
        npc_animate(n, 296, 320, 0.2f, 1);
        npc_point_at(n, G.pl.pos, 20.0f);
        if (n->dist > 0.85f) n->state = 1;
        break;
    default: break;
    }
    if (n->prev_state == 0 && n->state != 0 && n->state != 2) g_attack_next = 1;
    if (ch_playing(n->ch[0])) ch_set_pos(n->ch[0], n->pos);
    npc_move(n, n->curr_speed);
    if (n->room < 0) { n->pos.y = g_fy + n->h; n->drop_speed = 0; }      /* the flat ground */
}

/* ---------------------------------------------------------------- the dimension */

static void remove_all(void)
{
    int i;
    for (i = 0; i < g_nnpcs; i++)
        if (is1499(i)) npc_remove(i);
}

static int king(const Event *e) { return is1499(e->npc[0]) ? e->npc[0] : -1; }

static int guard(vec3 p, int prev_state, float angle)
{
    int i = spawn(p);
    if (i < 0) return -1;
    g_npcs[i].prev_state = prev_state;
    g_npcs[i].angle = angle;
    g_npcs[i].yaw = angle;
    return i;
}

static vec3 rpt(const Event *e, float x, float y, float z) { return world_room_point_rs(G.w, e->room, x, y, z); }

/* the first frame in the dimension (EventState < 2) */
static void arrive(Event *e)
{
    int i, j, x, y;
    float k;
    for (i = 0; i < MAX_CHUNKS; i++)
        if (g_ch[i].alive && g_ch[i].spawn) break;
    if (i == MAX_CHUNKS) {
        /* the spawn chunks: the ground under the church (kept between visits) */
        for (i = -2; i <= 0; i += 2) chunk_add(-1, 8.0f * ((float)i * 2.5f), 0.0f, 1);
        for (i = -2; i <= 0; i += 2) chunk_add(-1, 8.0f * ((float)i * 2.5f), -40.0f, 1);
    }
    e->state = 2.0f;
    {
        int value = Rand(2, 3);
        if (e->state2 == (float)value || e->state2 == 4.0f) {
            /* a ring of them around the player */
            for (i = -1; i <= 1; i++)
                for (j = -1; j <= 1; j++) {
                    int n;
                    if (i == 0 && j == 0) continue;
                    k = (i != 0 && j != 0) ? 0.75f : 1.0f;
                    n = spawn(v3(G.pl.pos.x + k * (float)i, G.pl.pos.y + 0.05f, G.pl.pos.z + k * (float)j));
                    if (n < 0) continue;
                    npc_point_at(&g_npcs[n], G.pl.pos, 0);
                    g_npcs[n].angle = g_npcs[n].yaw;
                    g_npcs[n].state = 2;
                }
            e->state2 = 5.0f;
        }
    }
    for (i = 0; i < 6; i++) e->npc[i] = -1;
    g_ndum = 0;
    if (e->state3 < CHURCH_DONE) {
        /* the guards at the church's doors and inside, the king and the one next to him */
        e->npc[2] = guard(rpt(e, 4055, 240, 1884), 3, 270);
        e->npc[3] = guard(rpt(e, 4055, 240, 2876), 3, 270);
        if (e->npc[2] >= 0 && e->npc[3] >= 0) { g_npcs[e->npc[2]].tgt = e->npc[3] + 1; g_npcs[e->npc[3]].tgt = e->npc[2] + 1; }
        e->npc[4] = guard(rpt(e, -1877, 192, 1071), 3, 270);
        e->npc[5] = guard(rpt(e, -1877, 192, 3503), 3, 270);
        if (e->npc[4] >= 0 && e->npc[5] >= 0) { g_npcs[e->npc[4]].tgt = e->npc[5] + 1; g_npcs[e->npc[5]].tgt = e->npc[4] + 1; }
        i = guard(rpt(e, -2761, 240, 3204), 1, 180);
        if (i >= 0) g_npcs[i].speed = 0;
        e->npc[0] = guard(rpt(e, -1917, 1904, 2308), 2, 270);
        if (e->npc[0] >= 0) npc_set_texture(&g_npcs[e->npc[0]], "1499_king");
        e->npc[1] = guard(rpt(e, -1917, 1904, 2052), 1, 270);
        /* the praying ones (Dummy1499): 8 x 3 and 7 x 3 rows */
        for (x = 0; x <= 7; x++)
            for (y = 0; y <= 2 && g_ndum < MAX_DUMMIES; y++) {
                Dummy *d = &g_dum[g_ndum++];
                float lx = maxf(minf((1887.0f - (2560.0f / 7.0f) * (float)x) * RS + Rnd(-0.5f, 0.5f), 1887.0f * RS), -873.0f * RS);
                float lz = maxf(minf((1796.0f - 384.0f * (float)y) * RS + Rnd(-0.5f, 0.5f), 1796.0f * RS), 1028.0f * RS);
                d->pos = world_room_point(G.w, e->room, lx, 0, lz);
                d->scale = Rnd(0.8f, 1.0f);
                d->anim = Rand(0, 1);
                d->yaw = 270.0f;
                d->frame = d->anim ? 413.0f : 321.0f;
            }
        for (x = 0; x <= 6; x++)
            for (y = 0; y <= 2 && g_ndum < MAX_DUMMIES; y++) {
                Dummy *d = &g_dum[g_ndum++];
                float lx = maxf(minf((1375.0f - (2048.0f / 6.0f) * (float)x) * RS + Rnd(-0.5f, 0.5f), 1375.0f * RS), -873.0f * RS);
                float lz = maxf(minf((3588.0f - 384.0f * (float)y) * RS + Rnd(-0.5f, 0.5f), 3588.0f * RS), 2820.0f * RS);
                d->pos = world_room_point(G.w, e->room, lx, 0, lz);
                d->scale = Rnd(0.8f, 1.0f);
                d->anim = Rand(0, 1);
                d->yaw = 270.0f;
                d->frame = d->anim ? 413.0f : 321.0f;
            }
    }
    /* fifteen around the player */
    for (i = 0; i < 15; i++) {
        int n = spawn(v3(G.pl.pos.x + Rnd(-20, 20), G.pl.pos.y + 0.1f, G.pl.pos.z + Rnd(-20, 20)));
        if (n < 0) continue;
        g_npcs[n].angle = g_npcs[n].yaw = Rnd(0, 360);
        g_npcs[n].state2 = 0;
        if (v3dist(g_npcs[n].pos, G.pl.pos) < 10.0f) g_npcs[n].state = 2;
    }
}

/* the citizens wandering in from the fog (UpdateChunks, the NPC part) */
static void citizens(const Event *e)
{
    int i, count = 0, max = king(e) >= 0 ? 16 : MAX_CITIZENS;
    vec3 p = G.pl.pos;
    for (i = 0; i < g_nnpcs; i++)
        if (is1499(i)) count++;
    if (count < max) {
        float y = g_fy + 0.5f, dx = 0, dz = 0;
        int n;
        switch (Rand(1, 8)) {
        case 1: dx = Rnd(40, 80); dz = Rnd(40, 80); break;
        case 2: dx = Rnd(40, 80); dz = Rnd(-40, 40); break;
        case 3: dx = Rnd(40, 80); dz = Rnd(-40, -80); break;
        case 4: dx = Rnd(-40, 40); dz = Rnd(-40, -80); break;
        case 5: dx = Rnd(-40, -80); dz = Rnd(-40, -80); break;
        case 6: dx = Rnd(-40, -80); dz = Rnd(-40, 40); break;
        case 7: dx = Rnd(-40, -80); dz = Rnd(40, 80); break;
        default: dx = Rnd(-40, 40); dz = Rnd(40, 80); break;
        }
        n = spawn(v3(p.x + dx, y - 0.3f, p.z + dz));
        if (n >= 0) {
            if (Rand(1, 2) == 1) g_npcs[n].state2 = 500.0f * 3.0f;
            g_npcs[n].angle = g_npcs[n].yaw = Rnd(0, 360);
        }
    } else {
        for (i = 0; i < g_nnpcs; i++)
            if (is1499(i) && g_npcs[i].prev_state == 0 && (v3dist(g_npcs[i].pos, p) > CHUNK_REACH || g_npcs[i].pos.y < g_fy - 5.0f)) npc_remove(i);
    }
}

static void dummies_update(const Event *e)
{
    int i;
    float f = G.fps_factor;
    for (i = 0; i < g_ndum; i++) {
        Dummy *d = &g_dum[i];
        if (e->state3 < CHURCH_DONE) {
            if (d->anim == 0) {
                if (d->frame <= 360.5f) d->frame = minf(d->frame + 0.2f * f, 361.0f);
                else if (d->frame > 361.5f && d->frame <= 401.5f) d->frame = minf(d->frame + 0.2f * f, 402.0f);
                else d->frame = Rand(0, 1) ? 362.0f : 321.0f;
                if (d->frame < 321.0f) d->frame = 321.0f;
            } else {
                if (d->frame <= 452.5f) d->frame = minf(d->frame + 0.2f * f, 453.0f);
                else if (d->frame > 453.5f && d->frame <= 497.5f) d->frame = minf(d->frame + 0.2f * f, 498.0f);
                else d->frame = Rand(0, 1) ? 454.0f : 413.0f;
                if (d->frame < 413.0f) d->frame = 413.0f;
            }
        } else {
            /* they get up and look at the player */
            float lo = d->anim ? 499.0f : 403.0f, hi = d->anim ? 508.0f : 412.0f;
            if (d->frame > 320.5f && d->frame <= hi - 0.5f) d->frame = maxf(minf(d->frame + 0.2f * f, hi), lo);
            else if (d->frame >= hi - 0.5f && d->frame > 320.5f) d->frame = 296.0f;
            else {
                d->frame += 0.2f * f;
                if (d->frame >= 320.0f || d->frame < 296.0f) d->frame = 296.0f;
            }
            d->yaw = curve_angle(point_yaw(d->pos, G.pl.pos), d->yaw - 180.0f, 10.0f) + 180.0f;
        }
    }
}

static void leave(Event *e)
{
    int i;
    G.pl.blink_timer = -1.0f;
    S.ret = G.pl.pos;
    S.have_ret = 1;
    S.in = 0;
    G.w->xgather = NULL;
    world_pin_room(G.w, g_room, 0);
    player_teleport(v3add(S.prev, v3(0, 0.05f, 0)));
    world_stream(G.w, G.pl.pos, 1, NULL);
    G.pl.room = world_room_at(G.w, G.pl.pos);
    /* SCP-1499 dropped in the dimension comes back with the player */
    for (i = 0; i < g_nitems; i++) {
        Item *it = &g_items[i];
        const char *t = g_itpl[it->tmpl].temp;
        if (!it->alive || it->picked || (strcmp(t, "scp1499") && strcmp(t, "super1499"))) continue;
        if (it->pos.y >= g_fy - 5.0f) {
            it->pos = v3(S.prev.x, S.prev.y + (it->pos.y - g_fy), S.prev.z);
            it->drop_speed = -0.001f;
            break;
        }
    }
    snd_play(sget("SCP/1499/Exit"), 1.0f, 0, 0);
    (void)e;
}

/* the event once the player has left (UpdateEvents' dimension1499 case) */
static void cleanup(Event *e)
{
    int i;
    ambient_stop();
    g_choir = 0;
    remove_all();
    for (i = 0; i < MAX_CHUNKS; i++)
        if (!g_ch[i].spawn) g_ch[i].alive = 0;       /* HideChunks */
    g_ndum = 0;
    for (i = 0; i < 6; i++) e->npc[i] = -1;
    if (e->state3 < CHURCH_DONE) e->state3 = 0;
    e->state = 1.0f;
    world_set_box(G.w, 6, 0, v3(0, 0, 0), v3(0, 0, 0), 0);
    world_set_box(G.w, 7, 0, v3(0, 0, 0), v3(0, 0, 0), 0);
}

void d1499_enter(void)
{
    vec3 pos;
    if (!G.w || S.in) return;
    place_room();
    if (g_room < 0) return;
    chunk_data();
    G.pl.blink_timer = -1.0f;
    S.prev_room = G.pl.room;
    S.prev = G.pl.pos;
    if (!S.have_ret) {
        pos = world_room_point_rs(G.w, g_room, 6086.0f, 304.0f, 2292.5f);
        G.pl.yaw = 90.0f + world_room_yaw(G.w, g_room);
    } else
        pos = v3add(S.ret, v3(0, 0.05f, 0));
    S.have_ret = 0;
    S.in = 1;
    G.w->xgather = xgather;
    player_teleport(pos);
    world_stream(G.w, pos, 1, NULL);
    G.pl.room = g_room;
    snd_play(sget("SCP/1499/Enter"), 1.0f, 0, 0);
    {
        int ei = event_find("dimension1499");
        if (ei >= 0) {
            Event *e = &g_events[ei];
            if (v3dist(G.w->rooms[g_room].off, G.pl.pos) > 8300.0f * RS && e->state2 < 5.0f) e->state2 += 1.0f;
        }
    }
}

void d1499_event(Event *e)
{
    int k;
    float f = G.fps_factor;
    if (g_room != e->room) place_room();
    g_attack = g_attack_next;
    g_attack_next = 0;
    if (!S.in) {
        if (e->state == 2.0f) cleanup(e);
        g_danger = 0;
        return;
    }
    G.pl.room = e->room;
    G.w->xgather = xgather;
    world_pin_room(G.w, e->room, 1);      /* (the church stays in sight across the plain) */
    chunk_data();
    if (e->state < 2.0f) arrive(e);

    /* the look: fog 40 .. 80 in grey, its sky */
    G.fog_override = 2;
    G.fog_rgb[0] = 96.0f / 255.0f;
    G.fog_rgb[1] = 97.0f / 255.0f;
    G.fog_rgb[2] = 104.0f / 255.0f;
    G.fog_dist[0] = 40.0f;
    G.fog_dist[1] = 80.0f;
    endings_sky("1499sky");

    chunks_update();
    citizens(e);
    G.fall_pick_off = 1;                  /* (PlayerFallingPickDistance 0 on the plain) */
    if (G.pl.pos.y < g_fy) { G.pl.pos.y = g_fy + 0.5f; G.pl.drop_speed = 0; }
    for (k = 0; k < g_nitems; k++) {
        Item *it = &g_items[k];
        if (it->alive && !it->picked && it->pos.y > g_fy - 50.0f && it->pos.y < g_fy) { it->pos.y = g_fy + 0.5f; it->drop_speed = -0.001f; }
    }
    dummies_update(e);

    /* the church: ten seconds inside and the king rises, then the guards come */
    {
        vec3 c = world_room_point_rs(G.w, e->room, -56.0f, 0, 2287.0f);
        int kg = king(e);
        if (e->state3 < 70.0f * 10.0f) {
            if (fabsf(G.pl.pos.x - c.x) < 2160.0f * RS && fabsf(G.pl.pos.z - c.z) < 1408.0f * RS) e->state3 += f;
        } else if (e->state3 < 70.0f * 20.0f) {
            for (k = 0; k < 2; k++)
                if (is1499(e->npc[k])) g_npcs[e->npc[k]].reload = 1;
            e->state3 = 70.0f * 20.0f;
        } else if (e->state3 == 70.0f * 20.0f) {
            if (kg < 0 || g_npcs[kg].frame > 854.5f) {
                for (k = 2; k < 6; k++) {
                    Npc *n;
                    if (!is1499(e->npc[k])) continue;
                    n = &g_npcs[e->npc[k]];
                    if (k == 2) triggered(n);
                    n->state = 1;
                    n->frame = 203;
                }
                e->state3 = CHURCH_DONE;
            }
        }
        /* the music: 1499, HaveMercyOnMe in the church while the king is there, 1499Danger once they attack */
        if (kg >= 0) {
            /* (the cull mesh: two boxes around the praying rows) */
            world_set_box(G.w, 6, 1, world_room_point(G.w, e->room, 2.375f, 1.5625f, 5.375f), v3(5.375f, 1.5625f, 2.0f), world_room_yaw(G.w, e->room));
            world_set_box(G.w, 7, 1, world_room_point(G.w, e->room, 2.375f, 1.5625f, 12.375f), v3(5.375f, 1.5625f, 2.0f), world_room_yaw(G.w, e->room));
        } else {
            world_set_box(G.w, 6, 0, v3(0, 0, 0), v3(0, 0, 0), 0);
            world_set_box(G.w, 7, 0, v3(0, 0, 0), v3(0, 0, 0), 0);
        }
        if (g_danger || (kg >= 0 && e->state3 >= CHURCH_DONE)) {
            events_music("1499Danger");
            if (g_choir) { ambient_stop(); g_choir = 0; }
        } else if (kg >= 0) {
            vec3 altar = world_room_point_rs(G.w, e->room, 205.0f, 200.0f, 2287.0f);
            float d = v3dist(altar, G.pl.pos);
            events_music("HaveMercyOnMe(NoChoir)");
            if (!g_choir && !strcmp(music_current(), "SFX/Music/HaveMercyOnMe(NoChoir).ogg")) {
                ambient_play("Music/HaveMercyOnMe(Choir)", 0.0f);
                g_choir = 1;
            }
            if (g_choir) ambient_volume(maxf(0.0f, 1.0f - d / 10.0f) * G.set.music_vol / maxf(G.set.sfx_vol, 0.01f));
        } else {
            events_music("1499");
            if (g_choir) { ambient_stop(); g_choir = 0; }
        }
    }
    g_danger = 0;
#ifndef __vita__
    if (getenv("SCP_1499_LEAVE") && G.frame >= atoi(getenv("SCP_1499_LEAVE"))) G.wearing_1499 = 0;      /* (PC tests) */
#endif
    if (!G.wearing_1499) leave(e);
}

/* ---------------------------------------------------------------- drawing */

void d1499_draw(void)
{
    static AnimModel *lod, *lod2;
    ModelLight l;
    vec3 eye = g_cam.eye;
    const float lim = g_cam.fog_far + 28.0f;
    int i, k;
    if (!S.in) return;
    models_load();
    model_light_flat(&l, 0.5f);
    for (i = 0; i < MAX_CHUNKS; i++) {
        const Chunk *c = &g_ch[i];
        vec3 pv;
        float bmin[3], bmax[3];
        mat4 xf;
        if (!c->alive) continue;
        pv = pivot(c);
        if (v3dist_xz(pv, eye) > lim) continue;
        bmin[0] = pv.x - 20.0f; bmin[1] = g_fy; bmin[2] = pv.z - 20.0f;
        bmax[0] = pv.x + 20.0f; bmax[1] = g_fy + 20.0f; bmax[2] = pv.z + 20.0f;
        if (!gfx_box_visible(bmin, bmax)) continue;
        if (g_plane) {
            xf = m4_translate(pv.x, pv.y, pv.z);
            model_draw(g_plane, &xf, &l);
        }
        if (c->type < 0) continue;
        for (k = 0; k < k_chunk[c->type].n; k++) {
            Model *m = g_obj[k_chunk[c->type].p[k].obj];
            vec3 p;
            float yaw;
            if (!m || !gfx_box_visible(c->bmin[k], c->bmax[k])) continue;
            part_place(c, k, &p, &yaw);
            xf = m4_entity(p, 0, yaw, 0, 1, 1, 1);
            model_draw(m, &xf, &l);
        }
    }
    /* the praying ones: fullbright, faded out between 25 and 39 (EntityAutoFade), hidden 40 from the church */
    if (g_ndum && v3dist(G.pl.pos, G.w->rooms[g_room].off) <= 40.0f) {
        vec3 c = world_room_point_rs(G.w, g_room, -56.0f, 0, 2287.0f);
        int inside = fabsf(eye.x - c.x) < 2160.0f * RS && fabsf(eye.z - c.z) < 1408.0f * RS;
        if (!lod) { lod = anim_get("1499-1_lod"); lod2 = anim_get("1499-1_lod2"); }
        /* outside the church only those seen through its doors: a few rays a frame, round robin */
        if (!inside)
            for (k = 0; k < 6; k++, g_dum_next++) {
                Dummy *d = &g_dum[g_dum_next % g_ndum];
                d->vis = world_visible(G.w, eye, v3add(d->pos, v3(0, 1.0f, 0)));
            }
        for (i = 0; i < g_ndum; i++) {
            const Dummy *d = &g_dum[i];
            float dist = v3dist(d->pos, eye), s = 0.08f / 4.0f * d->scale;
            mat4 xf;
            ModelLight dl;
            if (dist > 39.0f || (!inside && !d->vis) || !gfx_sphere_visible(v3add(d->pos, v3(0, 0.7f, 0)), 1.0f)) continue;
            model_light_flat(&dl, 1.0f);
            if (dist > 25.0f) dl.tint[3] = 1.0f - (dist - 25.0f) / 14.0f;
            xf = m4_entity(d->pos, 0, d->yaw, 0, s, s, s);
            anim_draw(dist > LOD_DIST && lod2 ? lod2 : lod, d->frame, &xf, &dl);
        }
    }
}

/* ---------------------------------------------------------------- save */

void d1499_save(Buf *b)
{
    buf_put(b, "D149", 4);
    buf_i32(b, S.in);
    buf_i32(b, S.prev_room);
    buf_v3(b, S.prev);
    buf_v3(b, S.ret);
    buf_i32(b, S.have_ret);
}

void d1499_load(Buf *b)
{
    char tag[4];
    d1499_reset();
    if (b->pos + 4 > b->n) return;
    buf_get(b, tag, 4);
    if (memcmp(tag, "D149", 4)) { b->pos -= 4; return; }
    S.in = rd_i32(b);
    S.prev_room = rd_i32(b);
    S.prev = rd_v3(b);
    S.ret = rd_v3(b);
    S.have_ret = rd_i32(b);
    if (S.in) {
        /* the church and the crowd come back as on arriving */
        int ei = event_find("dimension1499");
        remove_all();
        if (ei >= 0) {
            g_events[ei].state = 0.0f;
            if (g_events[ei].state3 < CHURCH_DONE) g_events[ei].state3 = 0;
        }
        place_room();
        if (G.w) G.w->xgather = xgather;
    }
}
