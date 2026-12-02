/* Events (UpdateEvents.bb): scripted things tied to rooms, plus the facility-wide ones. */
#ifndef EVENTS_H_
#define EVENTS_H_

#include "gfx.h"
#include "save.h"

typedef struct Event Event;
typedef void (*EventFn)(Event *e);
struct Event {
    char name[32];
    int room;
    float state, state2, state3;
    float timer;
    int npc[6];
    int ch[2];
    int active;
    EventFn fn;                      /* its update (by name, set on the first update) */
};

#define MAX_EVENTS 160
extern Event g_events[MAX_EVENTS];
extern int g_nevents;

void events_reset(void);
void events_create(int intro);   /* InitEvents: one per room that has one */
void events_preload(void);       /* the props the events draw, read at the loading screen */
void events_update(void);
void events_draw(void);
void events_draw_bg(void);       /* before the world: things behind everything */          /* things the events draw in the world (sprites, props) */
void events_hud(void);           /* screen effects (blackouts, the ending text) */
void events_save(Buf *b);
void events_load(Buf *b);
int event_find(const char *name);
int player_in_reachable_room(int can_049);
int events_save_monitor_near(vec3 eye, vec3 fwd);
float events_coffin_dist(void);                 /* CoffinDistance */   /* a security monitor to save at (Euclid) */   /* PlayerInReachableRoom */
void events_music_want(const char *name);    /* ShouldPlay: an event's / NPC's music this frame ("": none) */
void events_light_blink(float v);            /* LightBlink */
/* the player started the game in the facility (no intro): where to stand */
int events_start_spot(float *x, float *y, float *z, float *yaw);
void pocket_enter(void);
void pocket_enter_bottle(void);    /* the Strange Bottle: into the pocket dimension, unhurt */
int events_nuke_on(void);         /* room2nuke's remote detonation lever */
/* a camera feed an event wants rendered into a texture this frame (room205's monitor) */
int events_feed(vec3 *eye, float *pitch, float *yaw, float *fov);
void events_touch_1123(void);     /* picking up SCP-1123 */
void events_feed_set(const Tex *t, int drawing);    /* the feed's texture; drawing: it is being rendered now */
void events_music(const char *name);        /* an event's music this frame ("": none) */
void events_debug_warp(const char *what);   /* PC testing: "forest", "forest-mon" or a room name */         /* MoveToPocketDimension */

#endif
