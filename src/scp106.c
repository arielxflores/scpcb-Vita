/* SCP-106 (UpdateNPCs NPCtypeOldMan). state > 0: away under the map, counting down (twice as fast on Keter);
 * <= 0: it comes up through the floor at the player (a corrosion stain, Decay0) and rises (110..259), then
 * walks at the player through walls (it has no collision), or along a path when it lost him; within reach the
 * grab (the fall into the pocket dimension; in the pocket dimension itself: death). Long out of sight it goes
 * back under; now and then it comes through a wall behind the player (reload). timer2: n\PrevY, last_seen: when
 * it was last seen (the horror sound once a minute), idle: Curr106\Idle. Its eyes glow in the dark beyond the
 * fog (obj2). */
#include "scp106.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "achv.h"
#include "decals.h"
#include "events.h"
#include "game.h"
#include "nav.h"
#include "scp049.h"

#define anim npc_animate_b

static float aggr(void) { return G.set.difficulty >= 2 ? 1.0f : 0.0f; }

static void away(Npc *n)
{
    n->state = (float)Rand(22000, 27000);
    n->hidden = 1;
    n->pos = v3(G.pl.pos.x, G.pl.pos.y - 30.0f, G.pl.pos.z);
}

static void step(Npc *n)
{
    char rel[32];
    snprintf(rel, sizeof(rel), "Step/StepPD%d", Rand(1, 3));
    snd_play3d(snd_get(rel), n->pos, 6.0f, Rnd(0.8f, 1.0f), 0);
}

static int in_view(const Npc *n) { return gfx_sphere_visible(v3add(n->pos, v3(0, 0.5f, 0)), 0.6f); }

void update_106(Npc *n)
{
    Player *p = &G.pl;
    const char *rn = p->room >= 0 ? world_room_name(G.w, p->room) : "";
    float dist, f = G.fps_factor;
    int spawn = 1, ge;
    if (G.contained_106) { n->idle = 1; n->hidden = 1; return; }
    dist = v3dist(n->pos, p->pos);
    /* where it may come: not SCP-1499's world, the forest, the bottom of SCP-049's chamber; always once Gate A
     * has started */
    if (!strcmp(rn, "dimension1499") || G.forest > 0.0f) spawn = 0;
    if (!strcmp(rn, "room049") && p->pos.y <= G.w->rooms[p->room].off.y - 2848.0f * RS) spawn = 0;
    ge = event_find("gatea");
    if (ge >= 0 && g_events[ge].state != 0) {
        spawn = 1;
        n->idle = !strcmp(rn, "dimension1499");
    }
    if (!spawn && n->state <= 0) away(n);
    if (n->idle || !spawn) return;
    if (n->state <= 0) {
        int pd = !strcmp(rn, "pocketdimension"), ga = !strcmp(rn, "gatea");
        n->hidden = 0;
        if (n->pos.y < p->pos.y - 20.0f - 0.55f) {
            /* up through the floor */
            if (p->room >= 0 && !decals_room_off(rn)) {
                Decal *d = decal_floor(0, v3add(p->pos, v3(0, 0.1f, 0)), 0.7f, 0.05f);
                if (d) { d->size_change = 0.001f; d->alpha = 0.8f; }
            }
            n->timer2 = p->pos.y;
            n->frame = 110;
            if (strcmp(rn, "coffin")) n->pos = v3(p->pos.x, p->pos.y - 15.0f, p->pos.z);
            snd_play(snd_get("SCP/106/Decay0"), 1.0f, 0, 0);
        }
        if (Rand(1, 500) == 1) {
            char rel[32];
            snprintf(rel, sizeof(rel), "SCP/106/Corrosion%d", Rand(1, 3));
            snd_play3d(snd_get(rel), n->pos, 10.0f, 1.0f, 0);
        }
        if (!ch_playing(n->ch[0])) n->ch[0] = snd_play3d(snd_get("SCP/106/Breathing"), n->pos, 8.0f, 0.8f, 1);
        else ch_set_pos(n->ch[0], n->pos);
        if (n->state > -10.0f) {
            /* rising */
            events_music_want("");
            if (n->frame < 259.0f) {
                n->pos.y = n->timer2 - 0.15f;
                n->yaw = curve_angle(point_yaw(n->pos, p->pos), n->yaw, 100.0f);
                anim(n, 110, 259, 0.15f, 0);
            } else
                n->state = -10;
        } else {
            int visible = dist < 8.0f && world_visible(G.w, v3add(n->pos, v3(0, 0.3f, 0)), v3add(p->pos, v3(0, 0.3f, 0)));
            if (!ga) events_music_want("106");
            if (visible) {
                if (!ga) n->path_timer = 0;
                if (in_view(n)) {
                    achv_give(ACHV_106);
                    p->blur_timer = maxf(p->blur_timer, maxf(minf((4.0f - dist) / 6.0f, 0.9f), 0.1f) * 1000.0f);
                    p->curr_zoom = maxf(p->curr_zoom, (sinf((float)fmod(G.time * 1000.0 / 20.0, 360.0) * DEG2RAD) + 1.0f) * 20.0f * maxf((4.0f - dist) / 4.0f, 0.0f));
                    if (G.time - n->last_seen > 60.0f) {
                        p->curr_zoom = 40;
                        snd_play(snd_get("Horror/Horror6"), 1.0f, 0, 0);
                        n->last_seen = (float)G.time;
                    }
                }
            } else
                n->state -= f;
            if (dist > 0.8f) {
                if ((dist > 25.0f || pd || visible || n->path_status != 1) && !ga) {
                    float prev;
                    if (dist > 40.0f || pd) n->pos.y += ((p->pos.y - 0.14f) - n->pos.y) / 50.0f;
                    n->curr_speed = curve_value(n->speed, n->curr_speed, 10.0f);
                    n->yaw = curve_angle(point_yaw(n->pos, p->pos), n->yaw, 10.0f);
                    if (p->kill_timer >= 0) {
                        prev = n->frame;
                        anim(n, 284, 333, n->curr_speed * 43.0f, 1);
                        if ((prev <= 286 && n->frame > 286) || (prev <= 311 && n->frame > 311)) step(n);
                    } else
                        n->curr_speed = 0;
                    n->path_timer = maxf(n->path_timer - f, 0.0f);
                    if (n->path_timer <= 0) {
                        n->npath = nav_find(n->pos, p->pos, n->path, 20, 2);
                        n->path_i = 0;
                        n->path_status = n->npath > 0 ? 1 : 2;
                        n->path_timer = 70.0f * 10.0f;
                    }
                } else if (n->path_timer <= 0) {
                    n->npath = nav_find(n->pos, p->pos, n->path, 20, 2);
                    n->path_i = 0;
                    n->path_status = n->npath > 0 ? 1 : 2;
                    n->path_timer = 70.0f * 10.0f;
                    n->curr_speed = 0;
                } else {
                    n->path_timer = maxf(n->path_timer - f, 0.0f);
                    if (n->path_status == 2)
                        n->curr_speed = 0;
                    else if (n->path_status == 1) {
                        if (n->path_i >= n->npath) {
                            n->path_i = 0;
                            n->path_status = 0;
                        } else {
                            vec3 w = nav_pos(n->path[n->path_i]);
                            float d2 = v3dist(n->pos, w), prev = n->frame;
                            n->pos.y += ((w.y - 0.11f) - n->pos.y) / 50.0f;
                            n->yaw = curve_angle(point_yaw(n->pos, w), n->yaw, minf(20.0f, d2 * 10.0f));
                            n->curr_speed = curve_value(n->speed, n->curr_speed, 10.0f);
                            anim(n, 284, 333, n->curr_speed * 43.0f, 1);
                            if ((prev <= 286 && n->frame > 286) || (prev <= 311 && n->frame > 311)) step(n);
                            if (v3dist_xz(n->pos, w) < 0.2f) n->path_i++;
                        }
                    } else {
                        if (n->state3 == 0) anim(n, 334, 494, 0.3f, 1);
                        n->curr_speed = curve_value(0, n->curr_speed, 10.0f);
                    }
                }
            } else if (!ga) {
                /* within reach: the grab */
                n->curr_speed = dist > 0.5f ? curve_value(n->speed * 2.5f, n->curr_speed, 10.0f) : 0.0f;
                anim(n, 105, 110, 0.15f, 0);
                if (p->kill_timer >= 0 && p->fall_timer >= 0) {
                    n->yaw = curve_angle(point_yaw(n->pos, p->pos), n->yaw, 10.0f);
                    if (ceilf(n->frame) >= 110.0f && !p->godmode) {
                        snd_play(snd_get("Character/D9341/Damage2"), 1.0f, 0, 0);
                        snd_play(snd_get("Horror/Horror5"), 1.0f, 0, 0);
                        if (pd)
                            player_kill("Subject D-9341. Body partially decomposed by what is assumed to be SCP-106's \"corrosion\" effect. Body disposed of via incineration.");
                        else {
                            snd_play(snd_get("SCP/106/Laugh"), 1.0f, 0, 0);
                            p->fall_timer = minf(-1.0f, p->fall_timer);
                        }
                    }
                }
            }
        }
        /* through walls (no collision) */
        {
            vec3 d = yaw_dir(n->yaw);
            n->pos = v3add(n->pos, v3(d.x * n->curr_speed * f, 0, d.z * n->curr_speed * f));
        }
        if (n->state <= (float)Rand(-3500, -3000) && !in_view(n) && dist > 5.0f) away(n);
        if (n->reload <= 0 && dist > 10.0f && !pd && !ga && n->state < -5.0f && !in_view(n)) {
            /* through the wall behind the player */
            vec3 back = v3scale(yaw_dir(p->yaw + 180.0f), 5.0f), eye = v3add(p->pos, v3(0, 0.1f, 0));
            float t = -1;
            if (world_pick(G.w, eye, v3add(eye, back), &t, NULL)) {
                vec3 hit = v3mad(eye, back, t), b;
                char rel[32];
                n->yaw = point_yaw(hit, p->pos);
                b = yaw_dir(n->yaw);
                n->pos = v3(hit.x - b.x * 2.0f, hit.y, hit.z - b.z * 2.0f);
                snd_play3d(snd_get("SCP/106/Laugh"), n->pos, 10.0f, 1.0f, 0);
                snprintf(rel, sizeof(rel), "SCP/106/WallDecay%d", Rand(1, 3));
                n->ch[1] = snd_play3d(snd_get(rel), n->pos, 10.0f, 1.0f, 0);
                n->path_timer = 0;
                n->reload = (70.0f * 10.0f) / (aggr() + 1.0f);
            }
        }
        n->reload = maxf(0.0f, n->reload - f);
        if (ch_playing(n->ch[1])) ch_set_pos(n->ch[1], n->pos);
    } else {
        /* under the map, waiting */
        n->hidden = 1;
        n->curr_speed = 0;
        n->pos.y += ((p->pos.y - 30.0f) - n->pos.y) / 200.0f;
        n->pos.x = p->pos.x;
        n->pos.z = p->pos.z;
        n->frame = 110;
        ch_stop(n->ch[0]);
        if (p->room >= 0 && !decals_room_off(rn) && strcmp(rn, "gatea")) n->state -= f * (1.0f + aggr());
    }
    n->drop_speed = 0;
}

/* obj2: the eyes, past 60 % of the fog (the body is lost in it there) */
void draw_106_eyes(const Npc *n)
{
    static const Tex *t;
    const char *rn = G.pl.room >= 0 ? world_room_name(G.w, G.pl.room) : "";
    float lim = g_cam.fog_far * 0.6f, a;
    vec3 f, e;
    if (n->hidden || n->idle || !strcmp(rn, "pocketdimension") || !strcmp(rn, "gatea") || n->dist < lim) return;
    if (!t) t = img_get("gfx/oldmaneyes.png", TEXF_CLAMP);
    a = minf(n->dist - lim, 1.0f);
    f = yaw_dir(n->yaw);
    e = v3(n->pos.x + f.x * 1.5f * 0.11f, n->pos.y - 0.15f + 8.6f * 0.11f, n->pos.z + f.z * 1.5f * 0.11f);
    spr_begin(1);
    spr_nofog();
    spr_billboard(t, e, 0.03f, 0, col4(255, 255, 255, (int)(a * 255.0f)));
    spr_end();
}
