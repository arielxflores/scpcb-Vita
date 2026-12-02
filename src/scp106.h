/* SCP-106 (UpdateNPCs NPCtypeOldMan). */
#ifndef SCP106_H_
#define SCP106_H_

#include "npcs.h"

void update_106(Npc *n);
void draw_106_eyes(const Npc *n);    /* (inside the NPC pass, after the models) */

#endif
