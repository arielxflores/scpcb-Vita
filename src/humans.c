/* Guards (NPCtypeGuard) and Class D / clerks (NPCtypeD, NPCtypeClerk) of UpdateNPCs.
 *
 * Guard states: 0 standing, looking around a little (angle + prev_state); 1 aims at the player and shoots when he
 * is in sight within 11 units (21 and badly at Gate B; state3 1: shoots anyway); 2 shoots ahead; 3 follows its
 * path (then 4); 4 standing, looking around, goes for the player in front of it; 5 keeps 1..2 units from
 * enemy (+ angle); 7 / 9 standing; 8 nothing (dead, events); 10 walks ahead; 11 hunts the player (shoots on
 * sight, else a path to him); 12 aims at the player (state2 1) or along angle; 13 idle; 14 path, then 13.
 * Class D / clerks: 0 idle, 1 walking (state2 1: at 0.7 of its speed), 2 running; always moving along their
 * yaw at curr_speed. Frames 19 / 60 (Class D) and 287 (guards) are lying dead. */
#include "humans.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "game.h"
#include "mtf.h"
#include "nav.h"
#include "particles.h"
#include "scp049.h"

#define anim npc_animate_b

static float aggr(void) { return G.set.difficulty >= 2 ? 1.0f : 0.0f; }

static void face(Npc *n, vec3 p, float smooth) { n->yaw = curve_angle(point_yaw(n->pos, p), n->yaw, smooth); }

static void step(Npc *n, float vol_lo, float vol_hi)
{
    char rel[32];
    snprintf(rel, sizeof(rel), "Character/MTF/Step%d", Rand(1, 3));
    snd_play3d(snd_get(rel), n->pos, 8.0f, Rnd(vol_lo, vol_hi), 0);
}

/* MoveEntity pvt, 0.8, 10.75, 6.9 (x 0.079) from the model (0.2 below the collider), along the yaw */
static vec3 muzzle(const Npc *n)
{
    float y = n->yaw * DEG2RAD, s = 0.079f;
    vec3 o = v3(n->pos.x, n->pos.y - 0.2f, n->pos.z);
    return v3(o.x + cosf(y) * 0.8f * s - sinf(y) * 6.9f * s, o.y + 10.75f * s, o.z + sinf(y) * 0.8f * s + cosf(y) * 6.9f * s);
}

static void flash(const Npc *n, float size)
{
    Particle *q = particle_create(muzzle(n), PT_FLASH, size, 0.0f, 5.0f);
    if (q) { q->roll = Rnd(0, 360); q->a_change = -0.15f; }
}

/* the raised gun (345..357, then holding it at 302) */
static void raise_gun(Npc *n)
{
    float f = n->frame;
    if (f < 39 || (f > 76 && f < 245) || (f > 248 && f < 302) || f > 344) {
        anim(n, 345, 357, 0.2f, 0);
        if (n->frame >= 356) n->frame = 302;
    }
}

/* turns to the player and fires when nothing is in between (or state3 1); returns 1 when it looked */
static void aim_and_shoot(Npc *n, float dist, float accuracy)
{
    vec3 eye = v3add(n->pos, v3(0, 0.8f, 0));
    face(n, G.pl.pos, 10.0f);
    if (n->reload <= 0) {
        if (world_visible(G.w, eye, G.pl.pos) || n->state3 == 1) {
            const char *rn = G.pl.room >= 0 ? world_room_name(G.w, G.pl.room) : "";
            int insta = 0;
            if (!strcmp(rn, "start")) {
                str_copy(G.pl.death_msg, "Subject D-9341. Cause of death: Gunshot wound to the head. The surveillance tapes confirm that the subject was terminated by Agent Ulgrin shortly after the site lockdown was initiated.", sizeof(G.pl.death_msg));
                insta = 1;
            } else if (!strcmp(rn, "exit1"))
                str_copy(G.pl.death_msg, "\"Agent G. to control. Eliminated a Class D escapee in Gate B's courtyard.\"", sizeof(G.pl.death_msg));
            else
                G.pl.death_msg[0] = 0;
            snd_play3d(snd_get("General/Gunshot"), n->pos, 35.0f, 1.0f, 0);
            npc_shoot(muzzle(n), accuracy, insta);
            n->reload = 7;
        } else
            n->curr_speed = n->speed;
    }
    (void)dist;
    if (n->reload > 0 && n->reload <= 7) anim(n, 245, 248, 0.35f, 1);
    else if (n->frame < 302) anim(n, 302, 344, 0.35f, 1);
}

/* along the path (states 3, 11, 14): 1 while walking */
static int walk_path(Npc *n, float a0, float a1, float smooth)
{
    vec3 w;
    if (n->path_i >= n->npath) { n->path_i = 0; n->path_status = 0; return 0; }
    w = nav_pos(n->path[n->path_i]);
    face(n, w, smooth);
    anim(n, a0, a1, n->curr_speed * 40.0f, 1);
    n->curr_speed = curve_value(n->speed * 0.7f, n->curr_speed, 20.0f);
    npc_move(n, n->curr_speed);
    if (v3dist_xz(n->pos, w) < 0.2f) n->path_i++;
    return 1;
}

void update_guard(Npc *n)
{
    float prev = n->frame, dist = n->dist, f = G.fps_factor;
    if (n->is_dead && n->state == 8) goto end;
    switch ((int)n->state) {
    case 1: {                                    /* aims and shoots at the player */
        raise_gun(n);
        if (G.pl.kill_timer >= 0) {
            float acc = 0.4f + 0.5f * aggr(), detect = 11.0f;
            if (G.pl.room >= 0 && !strcmp(world_room_name(G.w, G.pl.room), "exit1")) {
                detect = 21.0f;
                acc = 0.0f;
                if (Rand(1, 8 - (int)aggr() * 4) < 2) acc = 0.03f;
                acc += 0.5f - G.pl.curr_speed * 20.0f;      /* (the slower he goes, the better) */
            }
            if (dist < detect) aim_and_shoot(n, dist, acc);
            else anim(n, 302, 344, 0.35f, 1);
        } else
            n->state = 0;
        break;
    }
    case 2:                                      /* shoots */
        anim(n, 245, 248, 0.35f, 1);
        if (n->reload <= 0) {
            snd_play3d(snd_get("General/Gunshot"), n->pos, 20.0f, 1.0f, 0);
            flash(n, 0.2f);
            n->reload = 7;
        }
        break;
    case 3:                                      /* follows a path */
        if (n->path_status == 2) { n->state = 0; n->curr_speed = 0; }
        else if (n->path_status == 1) walk_path(n, 1, 38, 20.0f);
        else { n->curr_speed = 0; n->state = 4; }
        break;
    case 4:
        anim(n, 77, 201, 0.2f, 1);
        if (Rand(1, 400) == 1) n->angle = Rnd(-180, 180);
        n->yaw = curve_angle(n->angle + sinf((float)fmod(G.time * 1000.0 / 50.0, 360.0) * DEG2RAD) * 2.0f, n->yaw, 150.0f);
        if (dist < 15.0f && fabsf(angle_dist(point_yaw(n->pos, G.pl.pos), n->yaw)) < 90.0f &&
            world_visible(G.w, v3add(n->pos, v3(0, 0.8f, 0)), G.pl.pos))
            n->state = 1;
        break;
    case 5: {                                    /* keeps near its target */
        float d = sqrtf((n->pos.x - n->enemy.x) * (n->pos.x - n->enemy.x) + (n->pos.z - n->enemy.z) * (n->pos.z - n->enemy.z));
        n->yaw = curve_angle(point_yaw(n->pos, n->enemy) + n->angle, n->yaw, 20.0f);
        anim(n, 1, 38, n->curr_speed * 40.0f, 1);
        if (d > 2.0f || d < 1.0f) n->curr_speed = curve_value(n->speed * (d > 1.5f ? 1.0f : -1.0f) * 0.75f, n->curr_speed, 10.0f);
        else n->curr_speed = curve_value(0, n->curr_speed, 10.0f);
        npc_move(n, n->curr_speed);
        break;
    }
    case 7: anim(n, 77, 201, 0.2f, 1); break;
    case 8: break;
    case 9:
        anim(n, 77, 201, 0.2f, 1);
        n->angle = n->yaw;
        break;
    case 10:                                     /* walks ahead */
        anim(n, 1, 38, n->curr_speed * 40.0f, 1);
        n->curr_speed = curve_value(n->speed * 0.7f, n->curr_speed, 20.0f);
        npc_move(n, n->curr_speed);
        break;
    case 11:                                     /* hunts the player */
        raise_gun(n);
        if (G.pl.kill_timer >= 0) {
            int sees = dist < 11.0f && world_visible(G.w, v3add(n->pos, v3(0, 0.3f, 0)), G.pl.pos);
            if (sees)
                aim_and_shoot(n, dist, 1.0f);
            else {
                if (n->path_status == 1)
                    walk_path(n, 39, 76, 20.0f);
                else {
                    int i, nn = nav_count(), near = -1;
                    if (n->path_timer == 0 && (G.frame + n->id) % 20 == 0) npc049_find_path(n, v3add(G.pl.pos, v3(0, 0.5f, 0)));
                    /* a waypoint by the player it can see: straight there */
                    for (i = 0; i < nn; i++)
                        if (v3dist(nav_pos(i), G.pl.pos) < 2.0f) { near = i; break; }
                    if (near >= 0) {
                        n->path_timer = 1;
                        if (world_visible(G.w, nav_pos(near), v3add(n->pos, v3(0, 0.3f, 0)))) face(n, nav_pos(near), 20.0f);
                    } else
                        n->path_timer = 0;
                    if (n->path_timer == 1) {
                        anim(n, 39, 76, n->curr_speed * 40.0f, 1);
                        n->curr_speed = curve_value(n->speed * 0.7f, n->curr_speed, 20.0f);
                        npc_move(n, n->curr_speed);
                    }
                }
                if ((prev < 43 && n->frame >= 43) || (prev < 61 && n->frame >= 61)) step(n, 0.5f, 0.7f);
            }
        } else
            n->state = 0;
        break;
    case 12:                                     /* aims, without shooting */
        raise_gun(n);
        if (n->frame < 345) anim(n, 302, 344, 0.35f, 1);
        if (n->state2 == 1.0f) face(n, G.pl.pos, 10.0f);
        else n->yaw = curve_angle(n->angle, n->yaw, 10.0f);
        if (ch_playing(n->ch[0])) ch_set_pos(n->ch[0], n->pos);
        break;
    case 13: anim(n, 202, 244, 0.35f, 1); break;
    case 14:
        if (n->path_status == 2) { n->state = 13; n->curr_speed = 0; }
        else if (n->path_status == 1) walk_path(n, 39, 76, 20.0f);
        else { n->curr_speed = 0; n->state = 13; }
        if ((prev < 43 && n->frame >= 43) || (prev < 61 && n->frame >= 61)) step(n, 0.5f, 0.7f);
        break;
    default:                                     /* 0: standing, looking around a little */
        if (Rand(1, 400) == 1) n->prev_state = (int)Rnd(-30, 30);
        n->path_status = 0;
        anim(n, 77, 201, 0.2f, 1);
        n->yaw = curve_angle(n->angle + (float)n->prev_state + sinf((float)fmod(G.time * 1000.0 / 50.0, 360.0) * DEG2RAD) * 2.0f, n->yaw, 50.0f);
        break;
    }
    if (n->curr_speed > 0.01f && ((prev < 5 && n->frame >= 5) || (prev < 23 && n->frame >= 23))) step(n, 0.5f, 0.7f);
    if (n->frame > 286.5f && n->frame < 288.5f) n->is_dead = 1;
end:
    n->reload = maxf(0.0f, n->reload - f);
}

void update_classd(Npc *n)
{
    float prev = n->frame;
    if (n->is_dead) return;
    switch ((int)n->state) {
    case 0:                                      /* idle */
        n->curr_speed = curve_value(0.0f, n->curr_speed, 5.0f);
        anim(n, 210, 235, 0.1f, 1);
        break;
    case 1:                                      /* walking */
        if (n->state2 == 1.0f) n->curr_speed = curve_value(n->speed * 0.7f, n->curr_speed, 20.0f);
        else n->curr_speed = curve_value(0.015f, n->curr_speed, 5.0f);
        anim(n, 236, 260, n->curr_speed * 18.0f, 1);
        break;
    case 2:                                      /* running */
        n->curr_speed = curve_value(0.03f, n->curr_speed, 5.0f);
        anim(n, 301, 319, n->curr_speed * 18.0f, 1);
        break;
    default: break;
    }
    if (n->state2 != 2 && n->curr_speed > 0.01f) {
        char rel[32];
        int metal = world_floor_metal(G.w, n->pos);
        if (n->state == 1 && ((prev < 244 && n->frame >= 244) || (prev < 256 && n->frame >= 256))) {
            snprintf(rel, sizeof(rel), metal ? "Step/StepMetal%d" : "Step/Step%d", Rand(1, 3));
            snd_play3d(snd_get(rel), n->pos, 8.0f, Rnd(0.3f, 0.5f), 0);
        } else if (n->state == 2 && ((prev < 309 && n->frame >= 309) || (prev <= 319 && n->frame <= 301 && prev > n->frame))) {
            snprintf(rel, sizeof(rel), metal ? "Step/RunMetal%d" : "Step/Run%d", Rand(1, 3));
            snd_play3d(snd_get(rel), n->pos, 8.0f, Rnd(0.3f, 0.5f), 0);
        }
    }
    if (n->frame == 19.0f || n->frame == 60.0f) n->is_dead = 1;
    npc_move(n, n->curr_speed);
}
