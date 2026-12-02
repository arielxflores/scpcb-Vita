/* The surface: Gate A (UpdateEndings "gatea") and Gate B (UpdateEndings "exit1"), the helicopters, the
 * alpha warheads, and the ending screen (DrawEnding). */
#ifndef ENDINGS_H_
#define ENDINGS_H_

void endings_reset(void);
void endings_gatea(int room);    /* each frame the player is at Gate A (room gatea) */
void endings_exit1(int room);    /* each frame the player is up at Gate B (room exit1, above 1040 RS) */
void endings_frame(void);        /* start of the events' frame */
void endings_update(void);       /* the ending screen's and the explosion's timers */
void endings_draw(void);         /* helicopters, the turret, Chaos Insurgency, the gate walls */
void endings_draw_bg(void);      /* the sky */
void endings_sky(const char *name);   /* draw gfx/<name>_*.jpg as the sky this frame (SCP-1499's "1499sky") */
void endings_hud(void);          /* the ending screen */
int endings_active(void);
int endings_credits(void);
void endings_debug_credits(float t);       /* the credits are rolling */
extern int endings_menu_breath;  /* back from the credits: the main menu's breath (MenuBreath) once */        /* an ending is showing (the player has no control) */
void ending_start(const char *code);    /* "A1" "A2" "B2" "B3" */

#endif
