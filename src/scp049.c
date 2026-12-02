/* SCP-049 (NPCtype049) and SCP-049-2 (NPCtypeZombie) of UpdateNPCs.
 *
 * SCP-049: state 0 nothing (events), 1 looking around before getting active, 2 active (goes for the player
 * when it sees or hears him, else along a path to him or to a room near him), 3 the player was caught,
 * 4 standing on room4's catwalk, 5 room2sl's walk; state2: attacks while above 0 (2 s after it last saw the
 * player); state3: path attempts (room2sl: its step); prev_state: what it said last (0 nothing yet, 1 searching,
 * 2 spotted, 3 hazmat suit / SCP-714); idle_timer: n\Idle (above 0.1: away, hidden; 0.1: comes back two rooms
 * from the player); path_x/z: room2sl's way back.
 *
 * SCP-049-2: state 0 lying, 1 standing up, 2 following the player (seen every 3 s, else a path), 3 attacking,
 * (4: room049's ending: standing); state2: how long it keeps attacking; state3: the visibility check timer. */
#include "scp049.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "achv.h"
#include "events.h"
#include "game.h"
#include "items.h"
#include "mtf.h"
#include "nav.h"
#include "plat.h"

#define HIDE_DIST 15.0f

static float aggr(void) { return G.set.difficulty >= 2 ? 1.0f : 0.0f; }

/* AnimateNPC exactly: forwards it clamps between start and quit (a loop starts over at start); backwards
 * between the two either way round */
void npc_animate_b(Npc *n, float start, float quit, float speed, int loop)
{
    float t;
    if (speed > 0) {
        t = maxf(minf(n->frame + speed * G.fps_factor, quit), start);
        if (loop && t >= quit) t = start;
    } else {
        if (start < quit) { float k = start; start = quit; quit = k; }
        if (loop) {
            t = n->frame + speed * G.fps_factor;
            if (t < quit) t = start;
            else if (t > start) t = quit;
        } else
            t = maxf(minf(n->frame + speed * G.fps_factor, start), quit);
    }
    n->frame = t;
}

#define anim npc_animate_b

static void voice(Npc *n, const char *rel)
{
    ch_stop(n->ch[1]);
    n->ch[1] = snd_play3d(snd_get(rel), n->pos, 10.0f, 1.0f, 0);
}

static void loop_snd(Npc *n, int k, const char *rel, float range, float vol)
{
    if (!ch_playing(n->ch[k])) n->ch[k] = snd_play3d(snd_get(rel), n->pos, range, vol, 1);
    else ch_set_pos(n->ch[k], n->pos);
}

static void face(Npc *n, vec3 p, float smooth) { n->yaw = curve_angle(point_yaw(n->pos, p), n->yaw, smooth); }

/* FindPath: 1 found, 2 none */
int npc049_find_path(Npc *n, vec3 to)
{
    n->npath = nav_find(n->pos, to, n->path, 20, 1);
    n->path_i = 0;
    n->path_status = n->npath > 0 ? 1 : 2;
    return n->path_status;
}

static vec3 room_at(int ri) { return G.w->rooms[ri].off; }

static int adj(int ri, int k) { return ri >= 0 ? G.w->map->rooms[ri].adj[k] : -1; }

static int door_has_buttons(const WDoor *d) { return d->has_btn[0] || d->has_btn[1]; }

/* the walk cycle and its footsteps */
static void steps(Npc *n, float prev)
{
    if (n->curr_speed <= 0.005f) return;
    if ((prev < 361 && n->frame >= 361) || (prev < 377 && n->frame >= 377) || (prev < 431 && n->frame >= 431) ||
        (prev < 447 && n->frame >= 447)) {
        char rel[32];
        snprintf(rel, sizeof(rel), "SCP/049/Step%d", Rand(1, 3));
        snd_play3d(snd_get(rel), n->pos, 8.0f, Rnd(0.8f, 1.0f), 0);
    }
}

/* the player within reach: the hazmat suit and SCP-714 hold it off for a while, else he is caught */
static void touch(Npc *n)
{
    Player *p = &G.pl;
    float f = G.fps_factor;
    if (G.wearing_hazmat > 0) {
        p->blur_timer += f * 2.5f;
        if (p->blur_timer > 250.0f && p->blur_timer - f * 2.5f <= 250.0f && n->prev_state != 3) {
            ch_stop(n->ch[1]);
            n->ch[1] = snd_play(snd_get("SCP/049/TakeOffHazmat"), 1.0f, 0, 0);
            n->prev_state = 3;
        } else if (p->blur_timer >= 500.0f) {
            int k;
            for (k = 0; k < 10; k++) {
                Item *it;
                if (g_inv[k] < 0) continue;
                it = &g_items[g_inv[k]];
                if (strncmp(g_itpl[it->tmpl].temp, "hazmatsuit", 10) || G.wearing_hazmat >= 3) continue;
                /* (Inventory\state2 in the original: how much of the suit is left; here state) */
                if (it->state < 3) {
                    it->state += 1;
                    p->blur_timer = 260.0f;
                    p->camera_shake = 2.0f;
                } else {
                    item_remove(g_inv[k]);
                    G.wearing_hazmat = 0;
                }
                break;
            }
        }
    } else if (G.wearing_714) {
        p->blur_timer += f * 2.5f;
        if (p->blur_timer > 250.0f && p->blur_timer - f * 2.5f <= 250.0f && n->prev_state != 3) {
            ch_stop(n->ch[1]);
            n->ch[1] = snd_play(snd_get("SCP/049/714Equipped"), 1.0f, 0, 0);
            n->prev_state = 3;
        } else if (p->blur_timer >= 500.0f) {
            int k;
            G.wearing_714 = 0;
            for (k = 0; k < 10; k++)
                if (g_inv[k] >= 0 && !strcmp(g_itpl[g_items[g_inv[k]].tmpl].temp, "scp714")) g_items[g_inv[k]].state2 = 0;
        }
    } else {
        p->curr_zoom = 20.0f;
        p->blur_timer = 500.0f;
        if (!p->godmode && p->kill_timer >= 0) {
            char rel[32];
            const char *rn = p->room >= 0 ? world_room_name(G.w, p->room) : "";
            if (!strcmp(rn, "room049")) {
                int e = event_find("room049");
                str_copy(p->death_msg, "Three (3) active instances of SCP-049-2 discovered in the tunnel outside SCP-049's containment chamber. Terminated by Nine-Tailed Fox.", sizeof(p->death_msg));
                if (e >= 0) g_events[e].state = -1;
            } else
                player_kill("An active instance of SCP-049-2 was discovered in [REDACTED]. Terminated by Nine-Tailed Fox.");
            snd_play(snd_get("Horror/Horror13"), 1.0f, 0, 0);
            snprintf(rel, sizeof(rel), "SCP/049/Kidnap%d", Rand(1, 2));
            voice(n, rel);
            n->state = 3;
        }
    }
}

/* one step along the path (state 2): doors behind it close, the ones in front open (those it can use) */
static void walk_path(Npc *n)
{
    vec3 w;
    float d2;
    int di, temp = 1;
    if (n->path_i >= n->npath) { n->path_i = 0; n->path_status = 0; return; }
    if (n->path_i > 0) {
        int pd = nav_door(n->path[n->path_i - 1]);
        if (pd >= 0) {
            WDoor *d = &G.w->doors[pd];
            if (!d->is_elevator && v3dist_xz(nav_pos(n->path[n->path_i - 1]), n->pos) > 0.3f && !d->mtf_close_off && d->open &&
                door_has_buttons(d))
                world_door_set(G.w, pd, 0, 1);
        }
    }
    w = nav_pos(n->path[n->path_i]);
    n->curr_speed = curve_value(n->speed, n->curr_speed, 20.0f);
    face(n, w, 10.0f);
    npc_move(n, n->curr_speed);
    d2 = v3dist_xz(n->pos, w);
    if (d2 < 0.6f) {
        di = nav_door(n->path[n->path_i]);
        if (di >= 0) {
            WDoor *d = &G.w->doors[di];
            if (!d->is_elevator) {
                if ((d->locked || d->keycard || d->code[0]) && !d->open) temp = 0;
                else if (!d->open && door_has_buttons(d)) world_door_set(G.w, di, 1, 1);
            }
        }
        if (d2 < 0.2f && temp) n->path_i++;
        else if (d2 < 0.5f && !temp) { n->path_status = 0; n->path_timer = 0; }
    }
    anim(n, maxf(minf(n->frame, 358.0f), 346.0f), 393.0f, n->curr_speed * 38.0f, 1);
}

/* no path: every 5 s (3 on Keter) one to the player, else to the room next to him nearest to it, else two
 * rooms away; three tries */
static void find_way(Npc *n)
{
    int pr = G.pl.room, i, j;
    n->path_timer += G.fps_factor;
    if (n->path_timer <= 70.0f * (5.0f - 2.0f * aggr())) return;
    npc049_find_path(n, G.pl.pos);
    n->path_timer = 0;
    n->state3 = 0;
    if (n->path_status != 1 && pr >= 0) {
        float cd = v3dist(room_at(pr), n->pos);
        int cr = pr;
        for (i = 0; i < 4; i++) {
            int a = adj(pr, i);
            if (a >= 0 && v3dist(room_at(a), n->pos) < cd) { cd = v3dist(room_at(a), n->pos); cr = a; }
        }
        npc049_find_path(n, v3add(room_at(cr), v3(0, 0.5f, 0)));
    }
    while ((int)n->state3 < 3) {
        if (n->path_status == 1) {
            /* (no real path: only one or two waypoints, the second right here) */
            if (n->npath == 2 && v3dist_xz(nav_pos(n->path[1]), n->pos) < 0.4f) { n->path_i = 0; n->path_status = 0; }
            if (n->npath == 1) { n->path_i = 0; n->path_status = 0; }
        }
        if (n->path_status != 1 && pr >= 0) {
            float cd = 100.0f;
            int cr = pr;
            for (i = 0; i < 4; i++) {
                int a = adj(pr, i);
                if (a < 0 || v3dist(room_at(a), n->pos) >= cd) continue;
                cd = v3dist(room_at(a), n->pos);
                for (j = 0; j < 4; j++) {
                    int b = adj(a, j);
                    if (b >= 0 && b != pr) { cr = b; break; }
                }
            }
            npc049_find_path(n, v3add(room_at(cr), v3(0, 0.5f, 0)));
        }
        /* (the waypoints of doors it cannot open are never on its paths) */
        if (n->path_status == 1) n->state3 = 3;
        n->state3 += 1;
    }
}

static void state_active(Npc *n, float dist, float prev)
{
    if (dist < HIDE_DIST * 2.0f && !n->idle && player_in_reachable_room(1)) {
        int sees;
        loop_snd(n, 0, "Horror/Horror12", 10.0f, 1.0f);
        sees = mtf_sees_player(n, 0);
        if (sees == 1 || n->state2 > 0) {
            achv_give(ACHV_049);
            if (n->prev_state <= 1 && !ch_playing(n->ch[1])) {
                char rel[32];
                snprintf(rel, sizeof(rel), "SCP/049/Spotted%d", Rand(1, 7));
                voice(n, rel);
                n->prev_state = 2;
            }
            n->path_status = 0;
            n->path_timer = 0;
            n->path_i = 0;
            if (sees == 1) n->state2 = 70.0f * 2.0f;
            face(n, G.pl.pos, 10.0f);
            if (dist < 0.5f)
                touch(n);
            else {
                n->curr_speed = curve_value(n->speed, n->curr_speed, 20.0f);
                npc_move(n, n->curr_speed);
                if (n->prev_state == 3) n->prev_state = 2;
                if (dist < 3.0f)
                    anim(n, maxf(minf(n->frame, 428.0f), 387.0f), 463.0f, n->curr_speed * 38.0f, 1);
                else if (n->frame > 428.0f) {
                    anim(n, minf(n->frame, 463.0f), 498.0f, n->curr_speed * 38.0f, 0);
                    if (n->frame > 497.9f) n->frame = 358;
                } else
                    anim(n, maxf(minf(n->frame, 358.0f), 346.0f), 393.0f, n->curr_speed * 38.0f, 1);
            }
        } else if (n->path_status == 1) {
            walk_path(n);
            if (n->path_status == 1) {
                /* talks while it searches (now and then again) */
                if (n->prev_state == 0 && !ch_playing(n->ch[1])) {
                    char rel[32];
                    if (Rand(1, 30) == 1) str_copy(rel, "SCP/049/Searching7", sizeof(rel));
                    else snprintf(rel, sizeof(rel), "SCP/049/Searching%d", Rand(1, 6));
                    voice(n, rel);
                    n->prev_state = 1;
                }
                if (Rand(1, 600) == 1 && !ch_playing(n->ch[1])) n->prev_state = 0;
                if (n->prev_state > 1) n->prev_state = 1;
            }
        } else {
            find_way(n);
            anim(n, 269, 345, 0.2f, 1);
        }
        steps(n, prev);
        if (ch_playing(n->ch[1])) ch_set_pos(n->ch[1], n->pos);
    } else if (!n->idle) {
        ch_stop(n->ch[0]);
        if (player_in_reachable_room(1) && G.pl.pos.y >= -10.0f && G.pl.pos.y <= 7.0f) {
            if (Rand(1, 3 - (int)aggr()) == 1)
                npc_teleport_closer(n);
            else
                n->idle_timer = 60.0f * 70.0f;
        }
    }
}

/* room2sl: it walks its route (the event sets the paths), seen: it goes for the player */
static void state_room2sl(Npc *n, float dist, float prev)
{
    int sees;
    loop_snd(n, 0, "Horror/Horror12", 10.0f, 1.0f);
    sees = mtf_sees_player(n, 1);
    if (sees == 1) {
        n->state = 2;
        n->path_status = 0;
        n->path_i = 0;
        n->path_timer = 0;
        n->state3 = 0;
        n->state2 = 70.0f * 2.0f;
        n->prev_state = 0;
        snd_play(snd_get("Room/Room2SL049Spawn"), 1.0f, 0, 0);
    } else if (sees == 2 && n->state3 > 0) {
        /* (the original every frame: here twice a second, paths cost on the Vita) */
        if (n->path_status != 1 || (G.frame + n->id) % 35 == 0) npc049_find_path(n, G.pl.pos);
    }
    else {
        if (n->state3 == 6.0f) {
            if (dist > HIDE_DIST) {
                n->state = 2;
                n->path_status = 0;
                n->path_i = 0;
                n->path_timer = 0;
                n->state3 = 0;
                n->prev_state = 0;
            } else if (n->path_status != 1)
                npc049_find_path(n, G.pl.pos);
        }
        if (n->path_status == 1) {
            if (n->path_i >= n->npath) {
                n->path_i = 0;
                n->path_status = 0;
            } else {
                vec3 w = nav_pos(n->path[n->path_i]);
                float d2;
                int di;
                n->curr_speed = curve_value(n->speed, n->curr_speed, 20.0f);
                face(n, w, 10.0f);
                npc_move(n, n->curr_speed);
                if (n->path_i > 0) {
                    int pd = nav_door(n->path[n->path_i - 1]);
                    if (pd >= 0 && !G.w->doors[pd].keycard && v3dist_xz(nav_pos(n->path[n->path_i - 1]), n->pos) > 0.3f && G.w->doors[pd].open)
                        world_door_set(G.w, pd, 0, 1);
                }
                d2 = v3dist_xz(n->pos, w);
                di = nav_door(n->path[n->path_i]);
                if (d2 < 0.6f && di >= 0 && !G.w->doors[di].open) world_door_set(G.w, di, 1, 1);
                if (d2 < 0.2f) n->path_i++;
                anim(n, maxf(minf(n->frame, 358.0f), 346.0f), 393.0f, n->curr_speed * 38.0f, 1);
            }
        } else {
            n->curr_speed = 0;
            if (n->prev_state == 0) anim(n, 269, 345, 0.2f, 1);
            else if (n->prev_state == 1) anim(n, 661, 891, 0.4f, 0);
            else anim(n, 892, 1119, 0.4f, 0);
        }
    }
    steps(n, prev);
    if (ch_playing(n->ch[1])) ch_set_pos(n->ch[1], n->pos);
}

void update_049(Npc *n)
{
    float dist = n->dist, prev = n->frame, f = G.fps_factor;
    n->blink = 1.0f;
    if (n->idle && n->idle_timer <= 0) n->idle_timer = 1.0f;          /* (an event set it away) */
    if (n->idle_timer > 0.1f) {
        const char *rn = G.pl.room >= 0 ? world_room_name(G.w, G.pl.room) : "";
        if (strcmp(rn, "room049")) n->idle_timer = maxf(n->idle_timer - (1.0f + aggr()) * f, 0.1f);
        n->drop_speed = 0;
        ch_stop(n->ch[0]);
        ch_stop(n->ch[1]);
        n->hidden = 1;
        n->gravity = 0;
        n->idle = 1;
        goto done;
    }
    if (n->idle_timer > 0.05f && G.pl.room >= 0 && player_in_reachable_room(0)) {
        /* back two rooms away from the player */
        int i, j, pr = G.pl.room;
        for (i = 0; i < 4; i++) {
            int a = adj(pr, i);
            if (a < 0) continue;
            for (j = 0; j < 4; j++) {
                int b = adj(a, j);
                if (b >= 0) {
                    vec3 o = room_at(b);
                    npc_teleport(n, v3(o.x, o.y + 0.5f, o.z));
                    break;
                }
            }
            break;
        }
        n->idle_timer = 0;
    }
    n->idle = n->idle_timer > 0;
    if (n->state != 0) {                         /* (state 0: the events place it) */
        n->hidden = n->idle;
        n->gravity = !n->idle;
    }
    switch ((int)n->state) {
    case 1:                                      /* looking around before getting active */
        if (n->frame >= 538.0f) {
            anim(n, 659, 538, -0.45f, 0);
            if (n->frame > 537.9f) n->frame = 37;          /* (as the original: straight on to 37) */
        } else {
            anim(n, 37, 269, 0.7f, 0);
            if (n->frame > 268.9f) n->state = 2;
        }
        break;
    case 2: state_active(n, dist, prev); break;
    case 3:                                      /* the player was caught */
        anim(n, 537, 660, 0.7f, 0);
        n->pos.x = curve_value(G.pl.pos.x, n->pos.x, 20.0f);
        n->pos.z = curve_value(G.pl.pos.z, n->pos.z, 20.0f);
        n->yaw = curve_angle(G.pl.yaw - 180.0f, n->yaw, 40.0f);
        break;
    case 4:                                      /* on room4's catwalk */
        if (dist < 8.0f) {
            anim(n, 18, 19, 0.05f, 1);
            face(n, G.pl.pos, 45.0f);
            n->state3 = 1;
        } else if (dist > HIDE_DIST * 0.8f && n->state3 > 0) {
            int ri;
            n->state = 2;
            n->state3 = 0;
            for (ri = 0; ri < G.w->nrooms; ri++)
                if (v3dist(G.w->rooms[ri].off, n->pos) < 4.0f) {
                    npc_teleport(n, v3add(G.w->rooms[ri].off, v3(0, 0.1f + 0.3f, 0)));
                    break;
                }
        }
        break;
    case 5: state_room2sl(n, dist, prev); break;
    default: break;                              /* 0: events */
    }
done:
#ifndef __vita__
    if (getenv("SCP_DEBUG_049") && G.frame % 35 == 0)
        plat_log("049: state %d st2 %.0f st3 %.1f prev %d path %d/%d status %d ptimer %.0f idle %.1f hidden %d pos %.2f %.2f %.2f room %s dist %.1f frame %.0f",
                 (int)n->state, n->state2, n->state3, n->prev_state, n->path_i, n->npath, n->path_status, n->path_timer, n->idle_timer,
                 n->hidden, n->pos.x, n->pos.y, n->pos.z, n->room >= 0 ? world_room_name(G.w, n->room) : "-", dist, n->frame);
    if (getenv("SCP_DEBUG_049") && G.frame % 35 == 0 && n->path_i < n->npath) {
        vec3 w = nav_pos(n->path[n->path_i]);
        int di = nav_door(n->path[n->path_i]);
        plat_log("   wp %.2f %.2f %.2f door %d open %d locked %d key %d btn %d %d speed %.4f", w.x, w.y, w.z, di, di >= 0 ? G.w->doors[di].open : -1,
                 di >= 0 ? G.w->doors[di].locked : -1, di >= 0 ? G.w->doors[di].keycard : -1, di >= 0 ? G.w->doors[di].has_btn[0] : -1,
                 di >= 0 ? G.w->doors[di].has_btn[1] : -1, n->curr_speed);
    }
#endif
    n->last_seen = maxf(n->last_seen - f, 0.0f);
    n->state2 = maxf(n->state2 - f, 0.0f);
}

/* ---------------------------------------------------------------- SCP-049-2 */

void update_zombie(Npc *n)
{
    float prev = n->frame, f = G.fps_factor;
    if (fabsf(G.pl.pos.y - n->pos.y) >= 4.0f) return;
    if (n->is_dead) { anim(n, 133, 157, 0.5f, 0); return; }
    if (n->idle) { anim(n, 719, 777, 0.2f, 0); return; }          /* (room049: asleep until the power comes back) */
    switch ((int)n->state) {
    case 0:
        anim(n, 719, 777, 0.2f, 0);
        if (n->frame >= 777.0f && Rand(1, 700) == 1 && v3dist(G.pl.pos, n->pos) < 5.0f) n->frame = 719;
        break;
    case 1:                                      /* stands up */
        if (n->frame >= 682.0f) {
            anim(n, 926, 935, 0.3f, 0);
            if (n->frame >= 935.0f) n->state = 2;
        } else
            anim(n, 155, 682, 1.5f, 0);
        break;
    case 2: {                                    /* following the player */
        if (n->state3 < 0) {
            if (v3dist(G.pl.pos, n->pos) < 5.0f && world_visible(G.w, v3add(G.pl.pos, v3(0, 0.3f, 0)), v3add(n->pos, v3(0, 0.3f, 0))))
                n->state2 = 70.0f * 5.0f;
            n->state3 = 70.0f * 3.0f;
        } else
            n->state3 -= f;
        if (n->state2 > 0) {
            float dist = v3dist(G.pl.pos, n->pos);
            loop_snd(n, 0, "SCP/049/0492Breath", 6.0f, 0.6f);
            n->path_status = 0;
            face(n, G.pl.pos, 30.0f);
            if (dist < 0.7f) {
                n->state = 3;
                n->frame = Rand(1, 2) == 1 ? 2.0f : 66.0f;
            } else {
                n->curr_speed = curve_value(n->speed, n->curr_speed, 20.0f);
                npc_move(n, n->curr_speed);
                anim(n, 936, 1017, n->curr_speed * 60.0f, 1);
            }
            n->state2 -= f;
        } else if (n->path_status == 1) {
            if (n->path_i >= n->npath) {
                n->path_i = 0;
                n->path_status = 0;
            } else {
                vec3 w = nav_pos(n->path[n->path_i]);
                face(n, w, 30.0f);
                n->curr_speed = curve_value(n->speed, n->curr_speed, 20.0f);
                npc_move(n, n->curr_speed);
                anim(n, 936, 1017, n->curr_speed * 60.0f, 1);
                if (v3dist_xz(n->pos, w) < 0.2f) n->path_i++;
            }
        } else {
            n->curr_speed = 0;
            anim(n, 778, 926, 0.1f, 1);
            n->path_timer -= f;
            if (n->path_timer <= 0) {
                npc049_find_path(n, v3add(G.pl.pos, v3(0, 0.1f, 0)));
                n->path_timer += 70.0f * 5.0f;
            }
        }
        if (n->curr_speed > 0.005f && ((prev < 977 && n->frame >= 977) || (prev > 1010 && n->frame < 940))) {
            char rel[32];
            snprintf(rel, sizeof(rel), "Character/MTF/Step%d", Rand(1, 3));
            snd_play3d(snd_get(rel), n->pos, 8.0f, Rnd(0.3f, 0.5f), 0);
        }
        break;
    }
    case 3: {                                    /* attacking: two swings */
        int lo = n->frame < 66.0f;
        float hit = lo ? 23.0f : 90.0f;
        if (lo) anim(n, 2, 65, 0.7f, 0);
        else anim(n, 66, 132, 0.7f, 0);
        if (prev < hit && n->frame >= hit) {
            if (v3dist(n->pos, G.pl.pos) < 1.1f && fabsf(angle_dist(point_yaw(n->pos, G.pl.pos), n->yaw)) <= 60.0f) {
                char rel[40];
                snprintf(rel, sizeof(rel), "Character/D9341/Damage%d", Rand(6, 9));
                snd_play(snd_get(rel), 1.0f, 0, 0);
                G.pl.injuries += Rnd(0.4f, 1.0f);
                str_copy(G.pl.death_msg, "Subject D-9341. Cause of death: multiple lacerations and severe blunt force trauma caused by an instance of SCP-049-2.", sizeof(G.pl.death_msg));
            }
        } else if (n->frame >= (lo ? 65.0f : 132.0f))
            n->state = 2;
        break;
    }
    default: break;                              /* 4: room049's ending */
    }
}
