/* Decals (CreateDecal / UpdateDecals): flat sprites on floors and walls - blood, SCP-106's corrosion,
 * the pocket dimension's markings, bullet holes. */
#ifndef DECALS_H_
#define DECALS_H_

#include "util.h"

enum { DECAL_ALPHA = 0, DECAL_ADD = 1, DECAL_MUL = 2 };

typedef struct {
    int alive, id;
    vec3 pos;
    float pitch, yaw, roll;
    float size, size_change, max_size;
    float alpha, alpha_change;
    float lifetime, timer;
    int blend, fullbright;
    int lit;                     /* colour worked out (from the room lights) */
    unsigned char col[3];
} Decal;

void decals_reset(void);
Decal *decal_create(int id, vec3 pos, float pitch, float yaw, float roll, float size, float alpha);
void decals_room_init(void);
int decals_room_off(const char *room);   /* the room's DisableDecals */     /* the random stains of InitNewGame and the rooms' fixed ones */
void decals_update(void);
void decals_draw(void);
/* a blood drop (or another floor decal) under p: picks the floor up to 'down' units below */
Decal *decal_floor(int id, vec3 p, float down, float size);

void decals_preload(void);   /* (the pictures, at the loading screen) */

#endif
