/* Nine-Tailed Fox (UpdateMTFUnit). */
#ifndef MTF_H_
#define MTF_H_

#include "npcs.h"

void mtf_update(Npc *n, int idx);
void mtf_spawn(vec3 at);                         /* a leader and two following him */
int mtf_sees_player(Npc *n, int mute_crouch);    /* MeNPCSeesPlayer: 1 seen, 2 heard, 3 known from the cameras */
void npc_shoot(vec3 from, float hit_prob, int instakill);   /* Shoot (at the player) */

#endif
