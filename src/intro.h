/* The intro sequence (UpdateEvents "173"): the Class D cells, the escort, SCP-173's chamber. */
#ifndef INTRO_H_
#define INTRO_H_

#include "events.h"

void intro_create(int room);         /* FillRoom "173" (the event's own state is reset) */
void intro_update(Event *e);
void intro_draw(void);               /* 173_2 and the labels until the chamber */
int intro_active(void);
/* in events.c: */
void intro_after(int guard, int scientist);   /* the start room's scene takes them over */

#endif
