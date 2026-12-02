/* NPCs (NPCs.bb): SCP-173, SCP-106, SCP-096, SCP-049 and its zombies, SCP-939, guards, MTF, Class Ds... */
#ifndef NPCS_H_
#define NPCS_H_

#include "model.h"
#include "save.h"
#include "util.h"

enum {
    NPC_173, NPC_106, NPC_096, NPC_049, NPC_0492, NPC_939, NPC_966, NPC_860, NPC_5131, NPC_372, NPC_TENTACLE,
    NPC_008, NPC_GUARD, NPC_MTF, NPC_CLASSD, NPC_CLERK, NPC_066, NPC_1048A, NPC_1499, NPC_OFFICER, NPC_035,
    NPC_TYPES
};

typedef struct {
    int type;
    int alive;
    int id;
    vec3 pos;                    /* collider centre */
    float yaw;                   /* EntityYaw(n\Collider) */
    float obj_yaw_off;           /* the model faces this much off the collider */
    float speed, curr_speed;
    float drop_speed;
    int gravity;
    float r, h;                  /* collider radii (EntityRadius) */
    float frame;
    float state, state2, state3;
    float timer, timer2;
    int idle;
    float idle_timer;
    float dist;
    int room;
    int in_view, visible;        /* this frame */
    float last_seen;
    float last_dist;
    float prev_x, prev_z;
    vec3 enemy;                  /* last known player position (0: none) */
    int ch[3];
    float sound_timer;
    int texture;                 /* alternate texture (Class D variants) */
    char tex_name[32];
    int hidden;
    int hp;
    int event;                   /* the event that owns it, or -1 */
    vec3 target;
    int path[24], npath, path_i;
    float path_timer;
    float path_retry;            /* (follow_path: after a search that found no way, the wait before the next) */
    int target_door;
    int is_dead;                 /* a corpse (kept for drawing) */
    float anim_speed;
    char name[32];
    /* SCP-1499-1 */
    int prev_state;              /* n\PrevState: 0 citizen, 1 guard (stairs, next to the king), 2 king, 3 front guard */
    float angle;                 /* n\Angle: where it wants to face */
    float reload;                /* n\Reload: talking / the king's speech */
    int tgt;                     /* n\Target: index + 1 of the one it walks to (0: none) */
    float scale;                 /* model scale factor (0: 1) */
    /* Nine-Tailed Fox */
    int leader;                  /* n\MTFLeader: index + 1 */
    int path_status;             /* FindPath: 1 found, 2 none */
    float path_x, path_z;        /* n\PathX/Z: walk straight there */
    float blink;                 /* n\BlinkTimer (<= 0: not looking) */
} Npc;

#define MAX_NPCS 96
extern Npc g_npcs[MAX_NPCS];
extern int g_nnpcs;
extern int g_n173, g_n106;       /* Curr173 / Curr106 */

void npcs_reset(void);
int npc_create(int type, vec3 pos, float yaw);
void npc_remove(int i);
void npcs_update(void);
void npcs_draw(void);
void npcs_save(Buf *b);
void npcs_load(Buf *b);

/* helpers the events use */
void npc_animate(Npc *n, float start, float end, float speed, int loop);   /* AnimateNPC */
int npc_anim_done(const Npc *n, float end);
void npc_point_at(Npc *n, vec3 p, float smooth);
void npc_move(Npc *n, float speed);                    /* along its yaw, with collisions */
int npc_sees_player(Npc *n);
int npc_player_sees(Npc *n);                           /* in view, visible, eyes open */
void npc_teleport(Npc *n, vec3 pos);
void npc_teleport_closer(Npc *n);                      /* TeleportCloser */
void npc_muzzle_flash(const Npc *n);
int npc_follow(Npc *n, vec3 target, float speed);     /* along the waypoints (opens doors); 0: no path */
void npc_set_texture(Npc *n, const char *tex);
float npc_frame_of(int type, int anim);
vec3 npc939_point(int room, int idx);   /* room3storage's patrol points */

#endif
