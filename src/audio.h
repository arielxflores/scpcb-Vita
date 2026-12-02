/* Sound: a software mixer (48 kHz stereo) with decoded effects, streamed music, 3D channels. */
#ifndef AUDIO_H_
#define AUDIO_H_

#include "util.h"

typedef struct Sound Sound;

int audio_init(void);
void audio_shutdown(void);
void audio_set_volumes(float sfx, float music);

/* data/SFX/<rel> (".ogg" appended when missing); decoded once on the decoder thread (a channel on it waits until it
 * is ready), cached until audio_trim or the cache's budget; NULL once known missing. A pointer kept beyond the
 * frame must be pinned (snd_pin), or a trim can free it */
Sound *snd_get(const char *rel);
float snd_length(const Sound *s);          /* seconds (0 until decoded) */
/* frees cached sounds that no channel plays and nobody pinned */
void audio_trim(void);
unsigned audio_cache_kb(void);   /* the decoded sounds kept (the bench's log) */
void snd_pin(Sound *s);                    /* never trimmed */

/* 2D: pan -1 .. 1; returns a channel id (0 when nothing plays) */
int snd_play(Sound *s, float vol, float pan, int loop);
/* 3D: attenuated with distance (Blitz PlaySound2: linear falloff to range) */
int snd_play3d(Sound *s, vec3 pos, float range, float vol, int loop);
void ch_set_pos(int ch, vec3 pos);
void ch_set_vol(int ch, float vol);
void ch_set_pitch(int ch, float pitch);
void ch_set_range(int ch, float range);
void ch_stop(int ch);
int ch_playing(int ch);
void audio_stop_all(void);
void audio_pause(int paused);
void audio_deaf(int on);                   /* DeafPlayer: the sounds started meanwhile are silent */              /* pause menu: effects stop advancing, music keeps going */

void audio_listener(vec3 pos, float yaw);
/* call once per frame: 3D volumes, finished channels */
void audio_update(float dt);

/* music: streamed from data/SFX/Music/<name>.ogg, cross-faded */
void music_play(const char *name, float vol);
void music_stop(void);
void music_volume(float vol);
const char *music_current(void);

/* ambient loop (one at a time), streamed */
void ambient_play(const char *rel, float vol);
void ambient_stop(void);
void ambient_volume(float vol);

#endif
