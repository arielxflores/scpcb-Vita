/* Nine-Tailed Fox: UpdateMTFUnit of NPCs.bb. A leader picks rooms far away and two follow him; on hearing or
 * seeing the player they search the spot and shoot on sight (Shoot: a hit kills one time in six, the vest
 * helps); on seeing SCP-173 they watch it and put it in its box, carry it back to its chamber; SCP-106 and
 * SCP-049 they back away from, SCP-096 they avoid looking at, SCP-049-2 and SCP-008-1 they shoot.
 * state: 0 wandering, 1 searching for the player, 2 containing SCP-173, 4 SCP-106/049 (backing off),
 * 8 SCP-096, 9 shooting a zombie; (3, 5, 6, 7 are for events). state2: the give-up timer, state3: 173's box
 * timer / backing off; prev_state: the alert animation; last_seen: how long they keep the player in mind. */
#include "mtf.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "achv.h"
#include "decals.h"
#include "game.h"
#include "items.h"
#include "nav.h"
#include "particles.h"
#include "plat.h"

static Sound *sget(const char *rel) { return snd_get(rel); }

/* PlayMTFSound: the unit says it (8 units) and the radio on the emergency channel repeats it */
static void say_snd(Npc *n, Sound *s)
{
    if (!s) return;
    if (n) n->ch[0] = snd_play3d(s, n->pos, 8.0f, 1.0f, 0);
    items_radio_mtf(s);
}

static void say(Npc *n, const char *fmt, int k)
{
    char rel[64];
    snprintf(rel, sizeof(rel), fmt, k);
    ch_stop(n->ch[0]);
    say_snd(n, sget(rel));
}

static int npc173(void) { return g_n173 >= 0 && g_npcs[g_n173].alive ? g_n173 : -1; }
static int npc106(void) { return g_n106 >= 0 && g_npcs[g_n106].alive ? g_n106 : -1; }

static int npc096(void)
{
    int i;
    for (i = 0; i < g_nnpcs; i++)
        if (g_npcs[i].alive && g_npcs[i].type == NPC_096) return i;
    return -1;
}

static Npc *leader(Npc *n) { return n->leader > 0 && n->leader <= g_nnpcs && g_npcs[n->leader - 1].alive ? &g_npcs[n->leader - 1] : NULL; }
static Npc *target(Npc *n) { return n->tgt > 0 && n->tgt <= g_nnpcs && g_npcs[n->tgt - 1].alive ? &g_npcs[n->tgt - 1] : NULL; }

static float delta_yaw(const Npc *n, vec3 p) { return angle_dist(point_yaw(n->pos, p), n->yaw); }
static int visible(const Npc *n, vec3 p) { return world_visible(G.w, v3add(n->pos, v3(0, 0.4f, 0)), v3add(p, v3(0, 0.3f, 0))); }

/* OtherNPCSeesMeNPC(me, other): other has me in front within 6 units (and is not blinking) */
static int sees_npc(const Npc *other, const Npc *me)
{
    if (other->blink <= 0) return 0;
    return v3dist(other->pos, me->pos) < 6.0f && fabsf(delta_yaw(other, me->pos)) < 60.0f;
}

/* MeNPCSeesPlayer: 1 seen, 2 heard (not seen), 3 (detected over the cameras: out of range / not visible), 0 no */
int mtf_sees_player(Npc *n, int mute_crouch)
{
    Player *p = &G.pl;
    float d = v3dist(G.pl.pos, n->pos), range = 8.0f - p->crouch_state + p->sound_volume;
    if (p->kill_timer < 0) return 0;
    if (!G.player_detected || n->type != NPC_MTF) {
        if (n->blink <= 0) return 0;
        if (d > range) return 0;
        if (p->sound_volume > 1.0f) {
            int vis = visible(n, G.pl.pos);
            if (fabsf(delta_yaw(n, G.pl.pos)) > 60.0f && vis) return 1;
            if (!vis) return (mute_crouch && p->crouch) ? 0 : 2;
        } else if (fabsf(delta_yaw(n, G.pl.pos)) > 60.0f)
            return 0;
        return visible(n, G.pl.pos);
    }
    if (d > range) return 3;
    if (visible(n, G.pl.pos)) return 1;
    return p->sound_volume > 1.0f ? 2 : 3;
}

/* FinishWalking: back to standing from wherever the walk cycle is */
static void finish_walking(Npc *n, float a, float b, float speed)
{
    if (n->frame >= (b - a) / 2.0f) npc_animate(n, a, b, speed, 0);
    else npc_animate(n, b, a, -speed, 0);
}

static void face(Npc *n, vec3 p)
{
    n->yaw = point_yaw(n->pos, p);
    n->angle = curve_angle(n->yaw, n->angle, 20.0f);
}

static void walk(Npc *n)
{
    n->curr_speed = curve_value(n->speed, n->curr_speed, 20.0f);
    npc_move(n, n->curr_speed);
    npc_animate(n, 488, 522, n->curr_speed * 26.0f, 1);
}

static void stand_look(Npc *n, int turn)
{
    n->curr_speed = 0;
    if (turn && Rand(1, 35) == 1) n->yaw = Rnd(0, 360);
    finish_walking(n, 488, 522, n->speed * 26.0f);
    n->angle = curve_angle(n->yaw, n->angle, 20.0f);
}

/* FindPath: 1 found, 2 none; the first waypoint is skipped when the second is more ahead */
static void find_path(Npc *n, vec3 to)
{
    n->npath = nav_find(n->pos, to, n->path, 24, 2);      /* (they open any door on their way) */
    n->path_i = 0;
    n->path_status = n->npath > 0 ? 1 : 2;
    if (n->npath > 1 && nav_door(n->path[0]) < 0 && fabsf(delta_yaw(n, nav_pos(n->path[0]))) > fabsf(delta_yaw(n, nav_pos(n->path[1]))))
        n->path_i = 1;
}

/* one step along the path; doors closer than door_d open (and close again after 5 s) */
static void walk_path(Npc *n, float door_d)
{
    vec3 w;
    float prev, now;
    int di;
    if (n->path_i >= n->npath) { n->path_i = 0; n->path_status = 0; return; }
    w = nav_pos(n->path[n->path_i]);
    prev = v3dist_xz(n->pos, w);
    face(n, w);
    walk(n);
    now = v3dist_xz(n->pos, w);
    di = nav_door(n->path[n->path_i]);
    if (di >= 0 && now < door_d) {
        WDoor *d = &G.w->doors[di];
        if (!d->open) {
            world_door_set(G.w, di, 1, 1);
            say_snd(n, sget("Character/MTF/Beep"));
        }
        if (!d->mtf_close_off) d->timerstate = 70.0f * 5.0f;
    }
    if (now < 0.2f || (prev < now && prev < 1.0f)) n->path_i++;
}

/* a room more than 12 units away (the leader's wandering); avoid: not within 6 of this */
static int far_room(Npc *n, vec3 *out, const Npc *avoid)
{
    int i;
    for (i = 0; i < G.w->nrooms; i++) {
        const WRoom *r = &G.w->rooms[i];
        if (G.w->map->rooms[i].offgrid) continue;
        if ((fabsf(r->off.x - n->pos.x) > 12.0f || fabsf(r->off.z - n->pos.z) > 12.0f) &&
            Rand(1, maxi(4 - (int)(fabsf(r->off.z - n->pos.z) / 8.0f), 2)) == 1) {
            if (avoid && v3dist(r->off, avoid->pos) <= 6.0f) continue;
            *out = v3(r->off.x, r->off.y + 0.1f, r->off.z);
            return 1;
        }
    }
    return 0;
}

static void spot(Npc *n, int state, vec3 at, int tgt)
{
    n->state = (float)state;
    n->enemy = at;
    n->state2 = 70.0f * 15.0f;
    n->state3 = 0;
    n->path_timer = 0;
    n->path_status = 0;
    if (tgt >= 0) n->tgt = tgt + 1;
}

/* the checks at the end of wandering and searching: 173, 106, 096, 049, 049-2 / 008-1 */
static void spotted(Npc *n, int searching)
{
    int k = npc173(), i;
    if (k >= 0 && g_npcs[k].idle < 2) {
        Npc *c = &g_npcs[k];
        float vol = clampf(sqrtf((c->pos.x - c->prev_x) * (c->pos.x - c->prev_x) + (c->pos.z - c->prev_z) * (c->pos.z - c->prev_z)) * 2.5f, 0, 1);
        if ((sees_npc(n, c) || (vol > 0 && v3dist(n->pos, c->pos) < 6.0f)) && (visible(n, c->pos) || vol > 0)) {
            spot(n, 2, c->pos, -1);
            if (searching) say(n, "Character/MTF/173/Spotted%d", 3);
            else say(n, "Character/MTF/173/Spotted%d", Rand(1, 2));
        }
    }
    k = npc106();
    if (k >= 0 && g_npcs[k].state <= 0 && !g_npcs[k].hidden) {
        Npc *c = &g_npcs[k];
        if ((sees_npc(n, c) || v3dist(n->pos, c->pos) < 3.0f) && visible(n, c->pos)) {
            spot(n, 4, c->pos, k);
            if (!searching) say(n, "Character/MTF/106/Spotted%d", Rand(1, 3));
            else if (!leader(n)) say(n, "Character/MTF/106/Spotted%d", 4);
        }
    }
    k = npc096();
    if (k >= 0 && sees_npc(&g_npcs[k], n) && visible(n, g_npcs[k].pos)) {
        spot(n, 8, g_npcs[k].pos, -1);
        if (!searching || !leader(n)) say(n, "Character/MTF/096/Spotted%d", Rand(1, 2));
    }
    for (i = 0; i < g_nnpcs; i++) {
        Npc *c = &g_npcs[i];
        if (!c->alive || c == n) continue;
        if (c->type == NPC_049) {
            if (!c->hidden && sees_npc(c, n) && visible(n, c->pos)) {
                spot(n, 4, c->pos, i);
                say(n, "Character/MTF/049/Spotted%d", Rand(1, 5));
                break;
            }
        } else if ((c->type == NPC_0492 || c->type == NPC_008) && !c->is_dead && !c->hidden) {
            if (sees_npc(c, n) && visible(n, c->pos)) {
                spot(n, 9, c->pos, i);
                n->reload = 70.0f * 5.0f;
                if (c->type == NPC_0492) say(n, "Character/MTF/049/Player0492_%d", 1);
                break;
            }
        }
    }
}

/* the muzzle (MoveEntity pvt, 0.8, 10.75, 6.9 model units) */
static vec3 muzzle(const Npc *n)
{
    float y = n->yaw * DEG2RAD, s = 0.079f;
    vec3 o = v3(n->pos.x, n->pos.y - 0.15f, n->pos.z);
    return v3(o.x + cosf(y) * 0.8f * s - sinf(y) * 6.9f * s, o.y + 10.75f * s, o.z + sinf(y) * 0.8f * s + cosf(y) * 6.9f * s);
}

static void gunshot(Npc *n, float range)
{
    Particle *q;
    snd_play3d(sget("General/Gunshot"), n->pos, range, 1.0f, 0);
    q = particle_create(muzzle(n), PT_FLASH, Rnd(0.08f, 0.1f), 0.0f, 5.0f);
    if (q) { q->roll = Rnd(0, 360); q->a_change = -0.15f; }
    n->reload = 7;
}

/* Shoot: from p at the player; hit_prob (>= 1: always) */
void npc_shoot(vec3 p, float hit_prob, int instakill)
{
    Player *pl = &G.pl;
    const char *msg = NULL;
    Particle *q = particle_create(p, PT_FLASH, Rnd(0.08f, 0.1f), 0.0f, 5.0f);
    if (q) { q->roll = Rnd(0, 360); q->a_change = -0.15f; }
    if (pl->godmode || pl->kill_timer < 0) return;
    if (instakill) { player_kill(NULL); snd_play(sget("General/BulletHit"), 1.0f, 0, 0); return; }
    if (Rnd(0, 1) > hit_prob) {
        snd_play3d(sget("General/BulletMiss"), pl->pos, 5.0f, Rnd(0.5f, 0.8f), 0);
        return;
    }
    pl->yaw += Rnd(-3, 3);
    pl->pitch += Rnd(-3, 3);
    if (G.wearing_vest) {
        if (G.wearing_vest == 1) {
            switch (Rand(1, 8)) {
            case 6: pl->blur_timer = 500; msg = "A bullet hit your left leg."; pl->injuries += Rnd(0.8f, 1.2f); break;
            case 7: pl->blur_timer = 500; msg = "A bullet hit your right leg."; pl->injuries += Rnd(0.8f, 1.2f); break;
            case 8: pl->blur_timer = 500; pl->stamina = 0; msg = "A bullet struck your neck, making you gasp."; pl->injuries += Rnd(1.2f, 1.6f); break;
            default: pl->blur_timer = 500; pl->stamina = 0; msg = "A bullet penetrated your vest, making you gasp."; pl->injuries += Rnd(0.1f, 0.5f); break;
            }
        } else if (Rand(1, 10) == 1) {
            pl->blur_timer = 500;
            pl->stamina -= 1;
            msg = "A bullet hit your chest. The vest absorbed some of the damage.";
            pl->injuries += Rnd(0.8f, 1.1f);
        } else {
            msg = "A bullet hit your chest. The vest absorbed most of the damage.";
            pl->injuries += Rnd(0.1f, 0.5f);
        }
        if (pl->injuries >= 5.0f && Rand(1, 3) == 1) player_kill(NULL);
    } else {
        switch (Rand(1, 6)) {
        case 1: player_kill(NULL); break;
        case 2: pl->blur_timer = 500; msg = "A bullet hit your left leg."; pl->injuries += Rnd(0.8f, 1.2f); break;
        case 3: pl->blur_timer = 500; msg = "A bullet hit your right leg."; pl->injuries += Rnd(0.8f, 1.2f); break;
        case 4: pl->blur_timer = 500; msg = "A bullet hit your right shoulder."; pl->injuries += Rnd(0.8f, 1.2f); break;
        case 5: pl->blur_timer = 500; msg = "A bullet hit your left shoulder."; pl->injuries += Rnd(0.8f, 1.2f); break;
        default: pl->blur_timer = 500; msg = "A bullet hit your right shoulder."; pl->injuries += Rnd(2.5f, 4.0f); break;
        }
    }
    if (msg && pl->msg_timer < 64.0f * 4.0f) player_msg(msg, 6);
    pl->injuries = minf(pl->injuries, 4.0f);
    snd_play(sget("General/BulletHit"), 1.0f, 0, 0);
}

/* the start room's 173 chamber */
static int chamber(vec3 *c)
{
    int r = world_find_room(G.w, "start");
    if (r < 0) return -1;
    *c = world_room_point_rs(G.w, r, 4736.0f, 0, 1692.0f);
    return r;
}

static void state_wander(Npc *n, int idx)
{
    Npc *ld = leader(n);
    int c173 = npc173(), temp;
    n->speed = 0.015f;
    if (n->path_timer <= 0) {
        vec3 to = n->pos;
        int have = 0;
        if (ld) {
            to = v3add(ld->pos, v3(0, 0.1f, 0));
            have = 1;
        } else if (c173 < 0 || g_npcs[c173].idle != 2) {
            have = far_room(n, &to, NULL);
        } else {
            /* carrying SCP-173 in its box back to its chamber */
            Npc *s = &g_npcs[c173];
            vec3 ch;
            int r = chamber(&ch);
            int far = v3dist(n->pos, s->pos) > 4.0f && !visible(n, s->pos);
            if (!far && r >= 0) {
                float dd = v3dist_xz(ch, n->pos);
                int found = dd < 3.5f;
                if (s->idle == 3 && dd > 4.0f) {
                    int d1 = world_door_near(G.w, world_room_point_rs(G.w, r, 4736.0f, 0, 1692.0f), 4.0f);
                    if (d1 >= 0 && G.w->doors[d1].open) world_door_set(G.w, d1, 0, 1);
                }
                if (dd > 1.6f && !found) { to = v3(ch.x, ch.y + 0.1f, ch.z); have = 1; }
                else if (dd > 1.6f && found) { n->path_x = ch.x; n->path_z = ch.z; }
                else {
                    s->idle = 3;
                    s->tgt = 0;
                    s->is_dead = 1;
                    say(n, "Character/MTF/173/Cont%d", Rand(1, 4));
                    snd_play(sget("Character/MTF/Announc173Contain"), 1.0f, 0, 0);
                    G.contained_173_box = 1;
                }
            } else if (far) {
                to = s->pos;
                have = 1;
            }
        }
        if (n->path_x == 0) {
            if (have) find_path(n, to);
            else n->path_status = 2;
        }
        n->path_timer = 70.0f * Rnd(6.0f, 10.0f);
    } else if (n->path_timer <= 70.0f * 2.5f && !ld) {
        n->path_timer -= G.fps_factor;
        stand_look(n, 1);
    } else if (n->path_status == 2) {
        n->path_timer -= G.fps_factor * 2.0f;
        stand_look(n, 1);
    } else if (n->path_status == 1) {
        walk_path(n, 1.0f);
        n->path_timer -= G.fps_factor;
    } else if (n->path_x != 0) {
        vec3 p = v3(n->path_x, n->pos.y, n->path_z);
        face(n, p);
        walk(n);
        if (v3dist_xz(n->pos, p) < 0.2f) { n->path_x = n->path_z = 0; n->path_timer = 70.0f * Rnd(6.0f, 10.0f); }
    } else {
        n->path_timer -= G.fps_factor * 2.0f;
        if (!ld) stand_look(n, 1);
        else if (v3dist(n->pos, ld->pos) > 1.0f) { face(n, ld->pos); walk(n); }
        else stand_look(n, 1);
        n->angle = curve_angle(n->yaw, n->angle, 20.0f);
    }

    temp = mtf_sees_player(n, 0);
    if (temp > 0) {
        if (n->last_seen > 0 && n->last_seen < 70.0f * 15.0f) {
            if (temp < 2) say(n, "Character/MTF/ThereHeIs%d", Rand(1, 6));
        } else if (temp == 1)
            say(n, "Character/MTF/Stop%d", Rand(1, 6));
        else if (temp == 2)
            say(n, "Character/MTF/ClassD%d", Rand(1, 4));
        n->last_seen = 70.0f * Rnd(30, 40);
        n->state = 1;
        n->enemy = G.pl.pos;
        n->state2 = 70.0f * 15.0f * (float)temp;
        n->path_timer = 0;
        n->path_status = 0;
        n->reload = 200.0f - 100.0f * (G.set.difficulty >= 2 ? 1.0f : 0.0f);
    }
    spotted(n, 0);
    (void)idx;
}

static void state_search(Npc *n, int idx)
{
    int i;
    n->speed = 0.015f;
    n->state2 -= G.fps_factor;
    if (mtf_sees_player(n, 0) == 1) {
        /* (playerDist is never set in the game: always in range, every hit lands) */
        float ang = point_yaw(n->pos, G.pl.pos);
        n->yaw = curve_angle(ang, n->yaw, 10.0f);
        n->angle = n->yaw;
        if (n->reload <= 0 && G.pl.kill_timer >= 0 && visible(n, G.pl.pos)) {
            float a = wrap_angle(ang - n->yaw);
            if (a < 5.0f || a > 355.0f) {
                int alive = G.pl.kill_timer >= 0;
                snd_play3d(sget("General/Gunshot"), n->pos, 15.0f, 1.0f, 0);
                str_copy(G.pl.death_msg, "Subject D-9341. Died of blood loss after being shot by Nine-Tailed Fox.", sizeof(G.pl.death_msg));
                npc_shoot(muzzle(n), 2.0f, 0);
                n->reload = 7;
                if (alive && G.pl.kill_timer < 0) {
                    str_copy(G.pl.death_msg, "Subject D-9341. Terminated by Nine-Tailed Fox.", sizeof(G.pl.death_msg));
                    say(n, "Character/MTF/Targetterminated%d", Rand(1, 4));
                }
            }
        }
        /* the others close by join in */
        for (i = 0; i < g_nnpcs; i++) {
            Npc *o = &g_npcs[i];
            if (!o->alive || o->type != NPC_MTF || o == n || o->state != 0 || v3dist(n->pos, o->pos) >= 6.0f) continue;
            n->prev_state = 1;
            o->last_seen = 70.0f * Rnd(30, 40);
            o->state = 1;
            o->enemy = G.pl.pos;
            o->state2 = n->state2;
            o->path_timer = 0;
            o->path_status = 0;
            o->reload = 200.0f - 100.0f * (G.set.difficulty >= 2 ? 1.0f : 0.0f);
            o->prev_state = 0;
        }
        if (n->prev_state == 1) { n->frame = 423; n->prev_state = 2; }
        else if (n->prev_state == 2) {
            n->curr_speed = curve_value(0, n->curr_speed, 20.0f);
            if (n->frame > 200.0f) { npc_animate(n, 423, 463, 0.4f, 0); if (n->frame > 462.9f) n->frame = 78; }
            else npc_animate(n, 78, 193, 0.2f, 0);
        } else {
            n->curr_speed = curve_value(0, n->curr_speed, 20.0f);
            if (n->frame > 958.0f) { npc_animate(n, 1374, 1383, 0.3f, 0); if (n->frame > 1382.9f) n->frame = 78; }
            else npc_animate(n, 78, 193, 0.2f, 0);
        }
    } else {
        n->last_seen -= G.fps_factor;
        if (n->reload <= 7) n->reload = 7;
        if (n->path_timer <= 0) {
            find_path(n, v3add(n->enemy, v3(0, 0.1f, 0)));
            n->path_timer = 70.0f * Rnd(6.0f, 10.0f);
        } else if (n->path_timer <= 70.0f * 2.5f) {
            n->path_timer -= G.fps_factor;
            stand_look(n, 1);
        } else if (n->path_status == 2) {
            n->path_timer -= G.fps_factor * 2.0f;
            stand_look(n, 1);
        } else if (n->path_status == 1) {
            walk_path(n, 1.0f);
            n->path_timer -= G.fps_factor;
        } else {
            if (v3dist_xz(n->pos, n->enemy) < 0.2f || !visible(n, n->enemy)) {
                if (Rand(1, 35) == 1) n->yaw = Rnd(0, 360);
                finish_walking(n, 488, 522, n->speed * 26.0f);
                if (Rand(1, 35) == 1) {
                    /* look somewhere near */
                    int k, nn = nav_count();
                    for (k = 0; k < nn; k++)
                        if (Rand(1, 3) == 1 && v3dist(nav_pos(k), n->pos) < 6.0f) { n->enemy = nav_pos(k); n->path_timer = 0; break; }
                }
                n->path_timer -= G.fps_factor;
            } else {
                face(n, n->enemy);
                walk(n);
            }
        }
        if (!leader(n) && n->last_seen < 70.0f * 30.0f && n->last_seen + G.fps_factor >= 70.0f * 30.0f && Rand(1, 2) == 1)
            say(n, "Character/MTF/Searching%d", Rand(1, 6));
    }
    if (n->state2 <= 0 && n->state2 + G.fps_factor > 0) {
        if (!leader(n)) {
            say(n, "Character/MTF/Targetlost%d", Rand(1, 3));
            if (G.mtf_cam_timer == 0 && Rand(1, 15 - 7 * (G.set.difficulty >= 2 ? 1 : 0)) == 1) {
                snd_play(sget("Character/MTF/AnnouncCameraCheck"), 1.0f, 0, 0);
                G.mtf_cam_timer = G.fps_factor;
            }
        }
        n->state = 0;
    }
    spotted(n, 1);
    (void)idx;
}

static void state_173(Npc *n, int idx)
{
    int k = npc173(), i;
    Npc *s;
    float d;
    if (k < 0 || g_npcs[k].idle >= 2) { n->state = 0; return; }
    s = &g_npcs[k];
    for (i = 0; i < g_nnpcs; i++)
        if (g_npcs[i].alive && g_npcs[i].type == NPC_MTF && &g_npcs[i] != n) g_npcs[i].state = 2;
    d = v3dist_xz(n->pos, s->pos);
    if (d < 5.0f) {
        if (s->idle != 2) s->idle = 1;
        n->state2 = 70.0f * 15.0f;
        n->path_timer = 0;
        if (d < (leader(n) ? 2.0f : 1.0f)) {
            if (!leader(n)) {
                n->state3 += G.fps_factor;
                if (n->state3 >= 70.0f * 15.0f) {
                    /* in the box */
                    s->idle = 2;
                    s->tgt = idx + 1;
                    say(n, "Character/MTF/173/Box%d", Rand(1, 3));
                }
            }
            face(n, s->pos);
            finish_walking(n, 488, 522, n->speed * 26.0f);
        } else {
            face(n, s->pos);
            walk(n);
        }
    } else {
        if (s->idle != 2) s->idle = 0;
        if (n->path_timer <= 0) {
            find_path(n, v3add(s->pos, v3(0, 0.1f, 0)));
            n->path_timer = 70.0f * Rnd(6.0f, 10.0f);
        } else if (n->path_timer <= 70.0f * 2.5f) {
            n->path_timer -= G.fps_factor;
            stand_look(n, 1);
        } else if (n->path_status == 1) {
            walk_path(n, 1.0f);
            n->path_timer -= G.fps_factor;
        } else {
            n->path_timer -= G.fps_factor * 2.0f;
            stand_look(n, 1);
        }
    }
}

static void state_back_off(Npc *n)
{
    Npc *t = target(n);
    n->speed = 0.03f;
    n->state2 -= G.fps_factor;
    if (!t || n->state2 <= 0) { n->state = 0; return; }
    if (sees_npc(t, n)) n->state2 = 70.0f * 15.0f;
    if (v3dist(t->pos, n->pos) > 15.0f && n->state2 > 70.0f) n->state2 = 70.0f;
    if (v3dist(t->pos, n->pos) < 3.0f && n->state3 >= 0) n->state3 = 70.0f * 5.0f;
    if (n->state3 > 0) {
        /* backing away from it */
        vec3 a, b;
        n->path_status = 0;
        n->path_i = 0;
        n->speed = 0.02f;
        face(n, t->pos);
        n->curr_speed = curve_value(-n->speed, n->curr_speed, 20.0f);
        npc_move(n, n->curr_speed);
        npc_animate(n, 522, 488, n->curr_speed * 26.0f, 1);
        n->path_timer = 1.0f;
        n->state3 = maxf(n->state3 - G.fps_factor, 0.0f);
        a = v3add(n->pos, v3(0, 0.1f, 0));
        b = v3mad(a, yaw_dir(n->yaw + 180.0f), 1.0f);
        if (world_pick(G.w, a, b, NULL, NULL)) n->state3 = -70.0f * 2.0f;      /* a wall behind */
    } else if (n->state3 < 0)
        n->state3 = minf(n->state3 + G.fps_factor, 0.0f);
    if (n->path_timer <= 0) {
        Npc *ld = leader(n);
        vec3 to = n->pos;
        if (ld) find_path(n, v3add(ld->pos, v3(0, 0.1f, 0)));
        else if (far_room(n, &to, t)) find_path(n, to);
        n->path_timer = 70.0f * 10.0f;
    } else if (n->path_status == 1) {
        walk_path(n, 2.0f);
        n->path_timer -= G.fps_factor;
    } else
        n->path_timer = 0;
}

static void state_096(Npc *n)
{
    int k = npc096();
    Npc *ld = leader(n);
    n->speed = 0.015f;
    if (n->path_timer <= 0) {
        vec3 to = n->pos;
        if (ld) find_path(n, v3add(ld->pos, v3(0, 0.1f, 0)));
        else if (far_room(n, &to, NULL)) find_path(n, to);
        n->path_timer = 70.0f * Rnd(6.0f, 10.0f);
    } else if (n->path_timer <= 70.0f * 2.5f && !ld) {
        n->path_timer -= G.fps_factor;
        stand_look(n, 0);
    } else if (n->path_status == 2) {
        n->path_timer -= G.fps_factor * 2.0f;
        stand_look(n, 0);
    } else if (n->path_status == 1) {
        walk_path(n, 1.0f);
        n->path_timer -= G.fps_factor;
    } else {
        n->path_timer -= G.fps_factor * 2.0f;
        if (ld && v3dist(n->pos, ld->pos) > 1.0f) { face(n, ld->pos); walk(n); }
        else stand_look(n, 0);
    }
    if (k < 0 || !visible(n, g_npcs[k].pos) || v3dist(n->pos, g_npcs[k].pos) > 6.0f) n->state = 0;
}

static void state_zombie(Npc *n)
{
    Npc *t = target(n);
    if (!t || t->is_dead) { n->tgt = 0; n->state = 0; return; }
    if (visible(n, t->pos)) {
        face(n, t->pos);
        n->angle = n->yaw;
        if (v3dist(t->pos, n->pos) < 1.3f) n->state3 = 70.0f * 2.0f;
        if (n->state3 > 0) {
            n->path_status = 0;
            n->path_i = 0;
            n->speed = 0.02f;
            n->curr_speed = curve_value(-n->speed, n->curr_speed, 20.0f);
            npc_move(n, n->curr_speed);
            npc_animate(n, 522, 488, n->curr_speed * 26.0f, 1);
            n->path_timer = 1.0f;
            n->state3 = maxf(n->state3 - G.fps_factor, 0.0f);
        } else {
            n->state3 = 0;
            npc_animate(n, 346, 351, 0.2f, 0);
        }
        if (n->reload <= 0 && fabsf(delta_yaw(n, t->pos)) < 50.0f) {
            gunshot(n, 15.0f);
            if (t->hp > 0)
                t->hp = maxi(t->hp - Rand(5, 10), 0);
            else {
                if (t->type == NPC_0492) say(n, "Character/MTF/049/Player0492_%d", 2);
                t->frame = 133;
                t->is_dead = 1;
                n->tgt = 0;
                n->state = 0;
                return;
            }
        }
        n->path_status = 0;
    } else if (n->path_timer <= 0) {
        find_path(n, t->pos);
        n->path_timer = 70.0f * 10.0f;
    } else if (n->path_status == 1) {
        walk_path(n, 1.0f);
        n->path_timer -= G.fps_factor;
    } else
        n->path_timer = 0;
}

void mtf_update(Npc *n, int idx)
{
    float prev = n->frame, f = G.fps_factor;
    int s;
    if (n->is_dead) { n->frame = 532; ch_stop(n->ch[1]); return; }
    n->blink -= f;
    if (n->blink <= -5.0f) {
        int k = npc173();
        if (n->state == 2 && k >= 0 && sees_npc(n, &g_npcs[k])) say_snd(n, sget("Character/MTF/173/BLINKING"));
        n->blink = 70.0f * Rnd(10.0f, 15.0f);
    }
    n->reload -= f;
    if ((int)n->state != 1) n->prev_state = 0;
    if (n->dist < 8.0f) {
        if (!ch_playing(n->ch[1])) n->ch[1] = snd_play3d(sget("Character/MTF/Breath"), n->pos, 8.0f, 1.0f, 0);
        else ch_set_pos(n->ch[1], n->pos);
    }
    if (n->idle_timer > 0) {
        finish_walking(n, 488, 522, 0.015f * 26.0f);
        n->idle_timer = maxf(n->idle_timer - f, 0.0f);
        return;
    }
    s = (int)n->state;
#ifndef __vita__
    if (getenv("SCP_DEBUG_MTF") && G.frame % 30 == 0)
        plat_log("mtf %d: state %d path %d/%d status %d timer %.0f sees %d blink %.0f room %d y %.2f leader %d", idx, s, n->path_i, n->npath,
                 n->path_status, n->path_timer, mtf_sees_player(n, 0), n->blink, n->room, n->pos.y, n->leader);
#endif
    switch (s) {
    case 0: state_wander(n, idx); break;
    case 1: state_search(n, idx); break;
    case 2: state_173(n, idx); break;
    case 4: state_back_off(n); break;
    case 7:                                      /* just shooting (events) */
        npc_animate(n, 346, 351, 0.2f, 0);
        n->yaw = curve_angle(n->state2, n->yaw, 20.0f);
        n->angle = n->yaw;
        if (n->reload <= 0) gunshot(n, 20.0f);
        break;
    case 6:                                      /* room049's ending: the player is SCP-049-2 */
        n->yaw = curve_angle(point_yaw(n->pos, G.pl.pos), n->yaw, 20.0f);
        n->angle = n->yaw;
        npc_animate(n, 346, 351, 0.2f, 0);
        if (n->reload <= 0 && G.pl.kill_timer >= 0 && visible(n, G.pl.pos) && fabsf(delta_yaw(n, G.pl.pos)) < 50.0f) {
            snd_play3d(sget("General/Gunshot"), n->pos, 15.0f, 1.0f, 0);
            npc_shoot(muzzle(n), 0.9f, 0);
            n->reload = 7;
        }
        break;
    case 8: state_096(n); break;
    case 9: state_zombie(n); break;
    default:                                     /* 3, 5: events move them */
        n->angle = n->yaw;
        break;
    }
    if (n->curr_speed > 0.01f && ((prev > 500.0f && n->frame < 495.0f) || (prev < 505.0f && n->frame >= 505.0f))) {
        char rel[32];
        snprintf(rel, sizeof(rel), "Character/MTF/Step%d", Rand(1, 3));
        snd_play3d(sget(rel), n->pos, 8.0f, Rnd(0.5f, 0.7f), 0);
    }
    if (s != 3 && s != 5 && s != 6 && s != 7) {
        Npc *ld = leader(n);
        if (ld) {
            if (v3dist(n->pos, ld->pos) < 0.7f) {
                vec3 d;
                face(n, ld->pos);
                d = yaw_dir(n->yaw - 45.0f - 90.0f);
                n->pos = world_move(G.w, n->pos, n->r, n->h, v3(d.x * 0.01f * f, 0, d.z * 0.01f * f), NULL);
            }
        } else {
            int i;
            for (i = 0; i < g_nnpcs; i++) {
                Npc *o = &g_npcs[i];
                if (!o->alive || o == n || o->is_dead || o->event >= 0) continue;
                if (fabsf(delta_yaw(n, o->pos)) < 80.0f && v3dist(n->pos, o->pos) < 0.7f) {
                    vec3 d = yaw_dir(n->yaw);
                    o->pos = world_move(G.w, o->pos, o->r, o->h, v3(d.x * 0.01f * f, 0, d.z * 0.01f * f), NULL);
                }
            }
        }
        if (n->pos.y < -10.0f) npc_teleport_closer(n);
    }
}

/* the squad: a leader, two following him (UpdateMTF) */
void mtf_spawn(vec3 at)
{
    int i, lead = -1;
    for (i = 0; i < 3; i++) {
        int k = npc_create(NPC_MTF, v3(at.x + 0.3f * (float)(i - 1), at.y, at.z), 180.0f);
        if (k < 0) continue;
        g_npcs[k].angle = g_npcs[k].yaw;
        g_npcs[k].blink = 70.0f * Rnd(10.0f, 15.0f);
        if (i == 0) lead = k;
        else if (lead >= 0) g_npcs[k].leader = lead + 1;
        g_npcs[k].prev_x = (float)i;
    }
}
