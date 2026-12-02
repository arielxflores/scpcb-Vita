/* SCP-1499's dimension: putting the gas mask on takes the player there (Main.bb), UpdateDimension1499 and
 * UpdateLeave1499, the endless ground of 40 x 40 chunks with their buildings (MapSystem.bb's 1499 chunks),
 * SCP-1499-1 (NPCtype1499) and the church with its king. */
#ifndef D1499_H_
#define D1499_H_

#include "events.h"
#include "npcs.h"
#include "save.h"

void d1499_reset(void);
int d1499_active(void);           /* the player is in the dimension */
int d1499_room(void);             /* its room (-1: none) */
void d1499_enter(void);           /* SCP-1499 put on */
void d1499_event(Event *e);       /* the "dimension1499" event, every frame */
void d1499_draw(void);            /* the chunks and the praying 1499-1 instances */
void d1499_npc(Npc *n, int index);   /* NPCtype1499's AI */
void d1499_save(Buf *b);
void d1499_load(Buf *b);

#endif
