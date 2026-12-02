/* Particles.bb: particles (camera-facing sprites that drift, grow and fade: steam, gas, muzzle flashes, dust)
 * and emitters (the vents that keep making them while the player is near; standing in one without a gas mask
 * irritates the eyes and finally kills). */
#ifndef PARTICLES_H_
#define PARTICLES_H_

#include "util.h"

/* ParticleTextures: 0 smoke, 1 flash, 2 dust, 3 (hg), 4 sun, 5 blood, 6 smoke2, 7 spark, 8 particle */
enum { PT_SMOKE, PT_FLASH, PT_DUST, PT_HG, PT_SUN, PT_BLOOD, PT_SMOKE2, PT_SPARK, PT_PARTICLE };

typedef struct {
    int alive, image;
    vec3 pos, dir;               /* dir: the pivot's facing (MoveEntity 0,0,speed) */
    float speed, yspeed, gravity;
    float size, size_change;     /* Blitz ScaleSprite size (the sprite is 2*size wide) */
    float a, a_change;
    float life, roll;
    /* the light sparks (Devil particles, ParticleEffect[0]): their own velocity, gravity a tick, colour from blue to
     * pale blue as they age, turned along their fall */
    int spark;
    vec3 vel;
    float age, max_age, floor_y;
    unsigned char shade;         /* lit by the room (Devil smoke: EntityFX 34, not full bright); 0: full white */
} Particle;

typedef struct {
    int alive, room;
    vec3 lpos, ldir;             /* room-local (world units), turned with the room */
    float size, gravity, life, speed, rand_angle, size_change, a_change;
    int min_img, max_img;
    int disabled;
    int quiet;                   /* a Devil emitter's smoke: no hiss, no eye irritation, lit by the room */
    unsigned char shade;
    int ch;
    float acc;
} Emitter;

void particles_reset(void);
/* CreateParticle(x, y, z, image, size, gravity, lifetime): pitch/yaw give the direction it moves in */
Particle *particle_create(vec3 pos, int image, float size, float gravity, float lifetime);
void particle_turn(Particle *p, float pitch, float yaw);      /* RotateEntity p\pvt, pitch, yaw, 0 */
/* CreateEmitter: at room-local x, y, z (room units); type 0 smoke, 1 smoke2 */
Emitter *emitter_create(int room, float x, float y, float z, int type);
/* the emitter's facing as Blitz angles in the room's frame (TurnEntity(em, pitch, yaw, 0, True) from zero) */
void emitter_angles(Emitter *e, float pitch, float yaw);
void particles_room_init(void);  /* the emitters FillRoom makes (lockroom, room2pit, room3pit, ...) */
void particles_room_enable(int room, int on);   /* switches a room's emitters (room035's gas) */
void particles_sparks(vec3 p, float floor_y);   /* a burst of electric sparks from a lamp (UpdateRoomLights, light cones) */
void particles_update(void);
void particles_draw(void);
int particles_in_smoke(void);
int particles_count(void);

void particles_preload(void);   /* (the pictures, at the loading screen) */

#endif
