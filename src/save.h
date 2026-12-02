/* Saved games: user/saves/NAME.sav, a small header and the state of every gameplay module. */
#ifndef SAVE_H_
#define SAVE_H_

#include <stddef.h>
#include <stdint.h>

#include "util.h"

typedef struct {
    char name[64];
    char seed[32];
    char date[32];
    float playtime;
    int difficulty;
    int intro;
} SaveInfo;

/* growable byte buffer the modules write into / read from */
typedef struct {
    unsigned char *d;
    size_t n, cap, pos;
    int bad;                     /* read past the end */
} Buf;

void buf_put(Buf *b, const void *p, size_t n);
void buf_i32(Buf *b, int v);
void buf_f32(Buf *b, float v);
void buf_v3(Buf *b, vec3 v);
void buf_str(Buf *b, const char *s);
int buf_get(Buf *b, void *p, size_t n);
int rd_i32(Buf *b);
float rd_f32(Buf *b);
vec3 rd_v3(Buf *b);
void rd_str(Buf *b, char *s, size_t size);
void buf_free(Buf *b);

int save_game(const char *name);
/* reads the header (seed, intro, difficulty) so the world can be rebuilt first */
int save_peek(const char *name, SaveInfo *info);
/* applies the saved state to the freshly generated world */
int save_apply(const char *name);
int save_list(SaveInfo *out, int max);
int save_delete(const char *name);
int save_exists(const char *name);

/* the modules' parts (game.c) */
void game_save_state(Buf *b);
int game_load_state(Buf *b);

#endif
