/* SCP-049 and SCP-049-2 (UpdateNPCs NPCtype049 / NPCtypeZombie). */
#ifndef SCP049_H_
#define SCP049_H_

#include "npcs.h"

void update_049(Npc *n);
void update_zombie(Npc *n);
int npc049_find_path(Npc *n, vec3 to);           /* FindPath for it (room2sl's route): 1 found, 2 none */
void npc_animate_b(Npc *n, float start, float quit, float speed, int loop);   /* AnimateNPC, exactly */

#endif
