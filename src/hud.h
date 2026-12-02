/* In-game overlay: blink and stamina meters, messages, prompts, the dark of closed eyes. */
#ifndef HUD_H_
#define HUD_H_

#include "util.h"

void hud_draw(float fps);
void hud_blink_overlay(void);
void hud_view_dark(void);        /* InfectOverlay + the darkness (drawn before the held items and the HUD) */    /* black screen while blinking, fades for dying */
int hud_dark_alpha(void);        /* the darkness's alpha 0..255 this frame */
int hud_dark_foldable(void);     /* nothing but multiplies between the view and the darkness */
void hud_dark_fold(void);        /* the darkness went into the vignette pass: skip its own this frame */
void hud_prompt(const char *text);  /* one-frame action hint near the centre */
/* DrawGUI's hand toward the closest button (kind 1, HandIcon) or item (kind 2, HandIcon2), or in the middle (kind 3,
 * DrawHandIcon: levers, knobs, things to grab) this frame */
void hud_hand(int kind, vec3 at);

#endif
