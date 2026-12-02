/* SCP-294: the drink machine's panel, SCP-294.ini, and the effects of what comes out of it. */
#ifndef SCP294_H_
#define SCP294_H_

#include "items.h"
#include "util.h"

int scp294_find(const char *drink);           /* the SCP-294.ini section that has this name, or -1 */
const char *scp294_name(int sec);
void scp294_reset(void);
void scp294_tick(void);                       /* Update294 + DeathTimer + the explosion */
void scp294_cure(void);
void scp294_explode(void);                    /* ExplosionTimer = 135 (also SCP-914's very fine cups) */                       /* SCP-500: DeathTimer = 0 */
void scp294_drink(int idx);                   /* using a "cup" */
const char *scp294_cup_name(const Item *it);  /* "Cup of ..." (NULL: the template's name) */
void scp294_open(vec3 cup_pos, float *coins); /* the panel; *coins is cleared after dispensing */
int scp294_active(void);
void scp294_update(void);
void scp294_draw(void);

#endif
