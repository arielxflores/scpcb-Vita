/* NPC paths over the rooms' waypoints. */
#ifndef NAV_H_
#define NAV_H_
#include "world.h"
int nav_build(World *w);
void nav_free(void);
int nav_nearest(vec3 p, float maxd);
vec3 nav_pos(int node);
int nav_door(int node);
int nav_count(void);
int nav_room(int node);
int nav_links(int node, int *out, int max);   /* the nodes joined to it */
/* node path from -> to (at most max nodes, the first ones); returns the count (0: no path); open_doors: 0 closed
 * doors block, 1 only locked / keycard / code ones, 2 none */
int nav_find(vec3 from, vec3 to, int *out, int max, int open_doors);
#endif
