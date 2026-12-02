#include "audio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "plat.h"

#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"

struct Sound {
    char name[96];
    int16_t *pcm;
    int frames, channels, rate;
    int pinned;
    double last_use;
    int state;                   /* SND_QUEUED (the decoder has it), SND_READY, SND_FAILED; set under g_mx */
    size_t bytes;                /* the decoded samples' size (a streamed one: its file's) */
    /* a long one (over 1.5 MB decoded, ~9 s of stereo: the long alarms, voices, radio stations, the endings, up to
     * 13 MB) is kept as its OGG file and decoded as it plays, by each channel playing it (on the mixer's thread,
     * under its lock: so not the short ones heard all the time, like the doors) */
    unsigned char *ogg;
    int ogg_len;
};

enum { SND_QUEUED = 0, SND_READY = 1, SND_FAILED = 2 };

#define MAX_SOUNDS 512
#define MAX_CH 48

typedef struct {
    int id;
    Sound *snd;
    double pos;                  /* frame position in the source */
    float step;                  /* source frames per output frame */
    float pitch;
    float vol, gain_l, gain_r;   /* gains applied by the mixer */
    int loop;
    int is3d;
    vec3 p;
    float range;
    int active;
    int paused;
    /* a streamed sound's decoder (opened by the mixer, closed by it or when the slot is reused) */
    stb_vorbis *v;
    int16_t *sbuf;
    int sbuf_n, sbuf_pos, vch;
    double frac;
} Channel;

#define STREAM_MIN_BYTES (1536u * 1024u)        /* decoded bigger than this: streamed (long alarms, voices, radio) */
#define SBUF_FRAMES 1024

typedef struct {
    stb_vorbis *v;
    unsigned char *file;
    int channels, rate;
    float vol, target, fade;     /* fade: change per second */
    int16_t buf[4096];
    int buf_n, buf_pos;
    double frac;
    int loop;
    char name[64];
    int dying;
} Stream;

static Sound *g_snd[MAX_SOUNDS];
/* the decoded sounds' bytes (under g_mx): past the budget the least recently used ones that are not playing go (the
 * Vita's heap had 25..55 MB free in the old engine's runs; nothing trimmed the cache before it held 512 sounds) */
static size_t g_snd_bytes;
#define SND_BUDGET (24u * 1024u * 1024u)
#define SND_HASH 1024
static short g_hslot[SND_HASH];        /* the cache's index (see snd_get) */
static Channel g_ch[MAX_CH];
static int g_next_id = 1;
static PlatMutex *g_mx;
static float g_sfx_vol = 1.0f, g_mus_vol = 0.5f;
static int g_deaf;

void audio_deaf(int on) { g_deaf = on; }
static vec3 g_lpos;
static float g_lyaw;
static Stream g_mus[2];           /* current + fading out */
static Stream g_amb;
static int g_ok;
static int g_paused;

/* the sound decoder: a sound asked for the first time is decoded on a worker thread (on the Vita the mixer's
 * core, where it has spare time), not in the frame that asks for it: a whole OGG took ~7 ms here on the PC, so
 * ~70 ms on the Vita, a hitch each time something new was heard. A channel on a sound still being decoded waits
 * and starts when it is ready (a few frames late). */
static PlatThread *g_dec;
static PlatMutex *g_qmx;
static PlatMutex *g_vmx;          /* around stb_vorbis's opening: it rewrites a shared CRC table each time */
static PlatSem *g_qsem;
/* the jobs: a sound to decode, or (s NULL) a music / ambience stream to open: reading a whole OGG off the memory
 * card (0.2 to 2.6 MB) stalled the frame at every change of music */
typedef struct { Sound *s; int amb; char rel[64]; float vol; } DecJob;
#define DEC_Q (MAX_SOUNDS + 16)
static DecJob g_q[DEC_Q];
static int g_qhead, g_qtail;
static volatile int g_dec_quit;
static char g_mus_pending[64], g_amb_pending[64];   /* (under g_mx) a stream asked for, being opened */
static char g_mus_failed[64];                        /* the last music that would not open */
static char g_mus_asked[64];                         /* (main thread) see music_current */
static float g_amb_pending_vol;
static int stream_open(Stream *s, const char *rel, float vol, int loop);
static void stream_close(Stream *s);

static stb_vorbis *vorbis_open(const unsigned char *d, int len)
{
    int err = 0;
    stb_vorbis *v;
    if (g_vmx) plat_mutex_lock(g_vmx);
    v = stb_vorbis_open_memory(d, len, &err, NULL);
    if (g_vmx) plat_mutex_unlock(g_vmx);
    return v;
}

static void decode_sound(Sound *s)
{
    char path[600];
    short *pcm = NULL;
    int ch = 0, rate = 0, n = 0;
    size_t len = 0;
    unsigned char *file = (unsigned char *)file_read_all(data_path(path, sizeof(path), s->name), &len);
    stb_vorbis *v = file ? vorbis_open(file, (int)len) : NULL;
    if (v) {
        stb_vorbis_info info = stb_vorbis_get_info(v);
        unsigned total = stb_vorbis_stream_length_in_samples(v);
        ch = info.channels;
        rate = (int)info.sample_rate;
        if ((size_t)total * (size_t)ch * 2u > STREAM_MIN_BYTES) {
            stb_vorbis_close(v);
            plat_mutex_lock(g_mx);
            s->ogg = file;
            s->ogg_len = (int)len;
            s->frames = (int)total;
            s->channels = ch >= 2 ? 2 : 1;
            s->rate = rate;
            s->state = SND_READY;
            s->bytes = len;
            g_snd_bytes += s->bytes;
            plat_mutex_unlock(g_mx);
            return;
        }
        {
            /* the whole of it (as stb_vorbis_decode_memory, from the decoder opened here) */
            int cap = (int)total + 4096, k;
            pcm = (short *)malloc(sizeof(short) * (size_t)cap * (size_t)ch);
            while (pcm) {
                if (cap - n < 4096) {
                    short *q = (short *)realloc(pcm, sizeof(short) * (size_t)(cap * 2) * (size_t)ch);
                    if (!q) { free(pcm); pcm = NULL; break; }
                    pcm = q;
                    cap *= 2;
                }
                k = stb_vorbis_get_samples_short_interleaved(v, ch, pcm + (size_t)n * (size_t)ch, (cap - n) * ch);
                if (k <= 0) break;
                n += k;
            }
        }
        stb_vorbis_close(v);
    }
    free(file);
    if (n <= 0 || !pcm) {
        free(pcm);
        plat_log("sound %s missing", s->name);
        plat_mutex_lock(g_mx);
        s->state = SND_FAILED;
        plat_mutex_unlock(g_mx);
        return;
    }
    if (ch > 2) {
        int f;
        for (f = 0; f < n; f++) { pcm[f * 2] = pcm[f * ch]; pcm[f * 2 + 1] = pcm[f * ch + 1]; }
    }
    plat_mutex_lock(g_mx);
    s->pcm = pcm;
    s->frames = n;
    s->channels = ch >= 2 ? 2 : 1;
    s->rate = rate;
    s->state = SND_READY;
    s->bytes = (size_t)n * (size_t)ch * 2u;
    g_snd_bytes += s->bytes;
    plat_mutex_unlock(g_mx);
#ifndef __vita__
    if (getenv("SCP_DEBUG_SOUNDS")) plat_log("sound %s: %u KB decoded (cache %u KB)", s->name, (unsigned)(s->bytes / 1024u), (unsigned)(g_snd_bytes / 1024u));
#endif
}

static void sound_free(Sound *s)
{
    free(s->pcm);
    free(s->ogg);
    free(s);
}

/* a channel's stream decoder (under g_mx) */
static void ch_close_stream(Channel *c)
{
    if (c->v) stb_vorbis_close(c->v);
    free(c->sbuf);
    c->v = NULL;
    c->sbuf = NULL;
    c->sbuf_n = c->sbuf_pos = 0;
}

/* mixes a streamed sound's channel (the mixer, under g_mx) */
static void mix_streamed(Channel *c, const Sound *s, float *acc, int frames, float gl, float gr)
{
    int i;
    double step;
    if (!c->v) {
        c->v = vorbis_open(s->ogg, s->ogg_len);
        c->sbuf = (int16_t *)malloc(sizeof(int16_t) * 2 * SBUF_FRAMES);
        if (!c->v || !c->sbuf) { ch_close_stream(c); c->active = 0; return; }
        c->vch = stb_vorbis_get_info(c->v).channels >= 2 ? 2 : 1;
        c->sbuf_n = c->sbuf_pos = 0;
        c->frac = 0;
    }
    step = (double)c->step * (double)c->pitch;
    for (i = 0; i < frames; i++) {
        float a, b;
        while (c->sbuf_pos >= c->sbuf_n) {
            int n = stb_vorbis_get_samples_short_interleaved(c->v, c->vch, c->sbuf, SBUF_FRAMES * c->vch);
            c->sbuf_pos = 0;
            c->sbuf_n = n;
            if (n <= 0) {
                if (c->loop && stb_vorbis_seek_start(c->v)) continue;
                ch_close_stream(c);
                c->active = 0;
                return;
            }
        }
        if (c->vch == 2) { a = c->sbuf[c->sbuf_pos * 2]; b = c->sbuf[c->sbuf_pos * 2 + 1]; }
        else a = b = c->sbuf[c->sbuf_pos];
        acc[i * 2] += a * gl;
        acc[i * 2 + 1] += b * gr;
        c->frac += step;
        while (c->frac >= 1.0) { c->frac -= 1.0; c->sbuf_pos++; if (c->sbuf_pos >= c->sbuf_n) break; }
    }
}

/* opens a music / ambience stream and puts it in place if it is still the one wanted (any thread) */
static void open_stream_job(const DecJob *j)
{
    Stream st;
    int ok = stream_open(&st, j->rel, j->amb ? j->vol : 0.0f, 1) == 0;
    plat_mutex_lock(g_mx);
    if (j->amb) {
        if (!strcmp(g_amb_pending, j->rel)) {
            g_amb_pending[0] = 0;
            if (ok) {
                st.vol = st.target = g_amb_pending_vol;
                stream_close(&g_amb);
                g_amb = st;
                ok = 0;
            }
        }
    } else if (!strcmp(g_mus_pending, j->rel)) {
        g_mus_pending[0] = 0;
        if (!ok) str_copy(g_mus_failed, j->rel, sizeof(g_mus_failed));   /* (not asked for again every frame) */
        if (ok) {
            st.target = j->vol;
            st.fade = 0.5f;
            stream_close(&g_mus[1]);
            g_mus[1] = g_mus[0];
            if (g_mus[1].v) { g_mus[1].target = 0.0f; g_mus[1].fade = -0.5f; g_mus[1].dying = 1; }
            g_mus[0] = st;
            ok = 0;
        }
    }
    plat_mutex_unlock(g_mx);
    if (ok) stream_close(&st);                  /* (asked for something else meanwhile) */
}

static void decoder_main(void *arg)
{
    (void)arg;
    for (;;) {
        DecJob j;
        int have = 0;
        plat_sem_wait(g_qsem);
        if (g_dec_quit) break;
        plat_mutex_lock(g_qmx);
        if (g_qhead != g_qtail) { j = g_q[g_qhead]; g_qhead = (g_qhead + 1) % DEC_Q; have = 1; }
        plat_mutex_unlock(g_qmx);
        if (!have) continue;
        if (j.s) decode_sound(j.s);
        else open_stream_job(&j);
    }
}

static void job_queue(const DecJob *j)
{
    if (!g_dec) {
        if (j->s) decode_sound(j->s);
        else open_stream_job(j);
        return;
    }
    plat_mutex_lock(g_qmx);
    if ((g_qtail + 1) % DEC_Q == g_qhead) {
        /* (full: a burst of stream changes; the sound jobs alone cannot fill it) */
        plat_mutex_unlock(g_qmx);
        if (j->s) decode_sound(j->s);
        else open_stream_job(j);
        return;
    }
    g_q[g_qtail] = *j;
    g_qtail = (g_qtail + 1) % DEC_Q;
    plat_mutex_unlock(g_qmx);
    plat_sem_post(g_qsem);
}

static void decode_queue(Sound *s)
{
    DecJob j;
    memset(&j, 0, sizeof(j));
    j.s = s;
    job_queue(&j);
}

static void stream_close(Stream *s)
{
    if (s->v) stb_vorbis_close(s->v);
    free(s->file);
    memset(s, 0, sizeof(*s));
}

static int stream_open(Stream *s, const char *rel, float vol, int loop)
{
    char path[600];
    size_t len;
    stb_vorbis_info info;
    unsigned char *f = (unsigned char *)file_read_all(data_path(path, sizeof(path), rel), &len);
    if (!f) { plat_log("audio: %s missing", rel); return -1; }
    memset(s, 0, sizeof(*s));
    s->v = vorbis_open(f, (int)len);
    if (!s->v) { free(f); plat_log("audio: %s: not a vorbis file", rel); return -1; }
    info = stb_vorbis_get_info(s->v);
    s->file = f;
    s->channels = info.channels;
    s->rate = (int)info.sample_rate;
    s->vol = vol;
    s->target = vol;
    s->loop = loop;
    str_copy(s->name, rel, sizeof(s->name));
    return 0;
}

/* mixes a stream into acc (float stereo) */
static void stream_mix(Stream *s, float *acc, int frames, float master, float dt_frame)
{
    double step;
    int i;
    if (!s->v) return;
    step = (double)s->rate / (double)AUDIO_RATE;
    for (i = 0; i < frames; i++) {
        float l, r;
        int idx;
        while (s->buf_pos >= s->buf_n) {
            int n = stb_vorbis_get_samples_short_interleaved(s->v, 2, s->buf, 4096);
            s->buf_pos = 0;
            s->buf_n = n;
            if (n <= 0) {
                if (s->loop) { stb_vorbis_seek_start(s->v); continue; }
                s->buf_n = 0;
                stream_close(s);
                return;
            }
        }
        idx = s->buf_pos * 2;
        l = (float)s->buf[idx];
        r = (float)s->buf[idx + 1];
        acc[i * 2] += l * s->vol * master;
        acc[i * 2 + 1] += r * s->vol * master;
        s->frac += step;
        while (s->frac >= 1.0) { s->frac -= 1.0; s->buf_pos++; if (s->buf_pos >= s->buf_n) break; }
        if (s->fade != 0.0f) {
            s->vol += s->fade * dt_frame;
            if ((s->fade < 0 && s->vol <= s->target) || (s->fade > 0 && s->vol >= s->target)) {
                s->vol = s->target;
                s->fade = 0.0f;
                if (s->dying && s->vol <= 0.0f) { stream_close(s); return; }
            }
        }
    }
}

static void mix(int16_t *out, int frames, void *user)
{
    static float acc[4096 * 2];
    int i, c;
    const float dtf = 1.0f / (float)AUDIO_RATE;
    (void)user;
    if (frames > 4096) frames = 4096;
    memset(acc, 0, sizeof(float) * 2 * (size_t)frames);
    plat_mutex_lock(g_mx);
    for (c = 0; c < MAX_CH; c++) {
        Channel *ch = &g_ch[c];
        const Sound *s = ch->snd;
        float gl, gr;
        if (!ch->active && ch->v) ch_close_stream(ch);           /* (stopped: its decoder goes) */
        if (!ch->active || !s || ch->paused || s->state == SND_QUEUED) continue;
        if (s->state != SND_READY || s->frames <= 0) { ch->active = 0; continue; }
        if (ch->step <= 0.0f) ch->step = (float)s->rate / (float)AUDIO_RATE;
        gl = ch->gain_l * g_sfx_vol;
        gr = ch->gain_r * g_sfx_vol;
        if (s->ogg) { mix_streamed(ch, s, acc, frames, gl, gr); continue; }
        for (i = 0; i < frames; i++) {
            int p0 = (int)ch->pos;
            float k = (float)(ch->pos - p0), a, b;
            int p1 = p0 + 1;
            if (p0 >= s->frames) {
                if (ch->loop) { ch->pos -= s->frames; p0 = (int)ch->pos; p1 = p0 + 1; k = (float)(ch->pos - p0); }
                else { ch->active = 0; break; }
            }
            if (p1 >= s->frames) p1 = ch->loop ? 0 : p0;
            if (s->channels == 2) {
                a = s->pcm[p0 * 2] + (s->pcm[p1 * 2] - s->pcm[p0 * 2]) * k;
                b = s->pcm[p0 * 2 + 1] + (s->pcm[p1 * 2 + 1] - s->pcm[p0 * 2 + 1]) * k;
            } else {
                a = s->pcm[p0] + (s->pcm[p1] - s->pcm[p0]) * k;
                b = a;
            }
            acc[i * 2] += a * gl;
            acc[i * 2 + 1] += b * gr;
            ch->pos += ch->step * ch->pitch;
        }
    }
    stream_mix(&g_mus[0], acc, frames, g_mus_vol, dtf);
    stream_mix(&g_mus[1], acc, frames, g_mus_vol, dtf);
    stream_mix(&g_amb, acc, frames, g_sfx_vol, dtf);
    plat_mutex_unlock(g_mx);
    for (i = 0; i < frames * 2; i++) {
        float v = acc[i];
        if (v > 32767.0f) v = 32767.0f;
        if (v < -32768.0f) v = -32768.0f;
        out[i] = (int16_t)v;
    }
}

int audio_init(void)
{
    g_mx = plat_mutex_new();
    g_qmx = plat_mutex_new();
    g_vmx = plat_mutex_new();
    g_qsem = plat_sem_new(0);
    g_dec = plat_thread_start("snddecode", decoder_main, NULL, 2);
    g_ok = plat_audio_start(mix, NULL) == 0;
    plat_log("audio: %s", g_ok ? "started" : "unavailable");
    return g_ok ? 0 : -1;
}

void audio_shutdown(void)
{
    int i;
    plat_audio_stop();
    if (g_dec) {
        g_dec_quit = 1;
        plat_sem_post(g_qsem);
        plat_thread_join(g_dec);
        g_dec = NULL;
    }
    for (i = 0; i < MAX_SOUNDS; i++)
        if (g_snd[i]) { sound_free(g_snd[i]); g_snd[i] = NULL; }
    for (i = 0; i < MAX_CH; i++) ch_close_stream(&g_ch[i]);
    memset(g_hslot, 0, sizeof(g_hslot));
    g_snd_bytes = 0;
    stream_close(&g_mus[0]);
    stream_close(&g_mus[1]);
    stream_close(&g_amb);
}

void audio_set_volumes(float sfx, float music)
{
    g_sfx_vol = clampf(sfx, 0, 1);
    g_mus_vol = clampf(music, 0, 1);
}

/* the cache's index: name hash -> slot + 1 (open addressing; rebuilt when audio_trim frees sounds). snd_get is
 * asked a few times a frame (the looping sounds), and the scan of 512 names was the cost. */
static void snd_budget(void);

static unsigned snd_hash(const char *s)
{
    unsigned h = 2166136261u;
    while (*s) { h ^= (unsigned char)*s++; h *= 16777619u; }
    return h & (SND_HASH - 1);
}

static void snd_hash_rebuild(void)
{
    int i;
    memset(g_hslot, 0, sizeof(g_hslot));
    for (i = 0; i < MAX_SOUNDS; i++) {
        unsigned h;
        if (!g_snd[i]) continue;
        for (h = snd_hash(g_snd[i]->name); g_hslot[h]; h = (h + 1) & (SND_HASH - 1)) {}
        g_hslot[h] = (short)(i + 1);
    }
}

Sound *snd_get(const char *rel)
{
    char r2[128];
    int i, free_slot = -1;
    unsigned h;
    size_t n;
    Sound *s;
    if (!rel || !rel[0] || !g_ok) return NULL;     /* (no sound out: nothing decoded) */
    n = strlen(rel);
    if (n + 9 >= sizeof(r2)) return NULL;
    memcpy(r2, "SFX/", 4);
    memcpy(r2 + 4, rel, n + 1);
    if (!strstr(rel, ".ogg")) memcpy(r2 + 4 + n, ".ogg", 5);
    for (h = snd_hash(r2); g_hslot[h]; h = (h + 1) & (SND_HASH - 1)) {
        /* (a missing file stays in the cache as failed: the looping callers ask every frame, and a file open is
         * slow on the Vita) */
        s = g_snd[g_hslot[h] - 1];
        if (!strcmp(s->name, r2)) { s->last_use = plat_time(); return s->state == SND_FAILED ? NULL : s; }
    }
    snd_budget();
    for (i = 0; i < MAX_SOUNDS && free_slot < 0; i++)
        if (!g_snd[i]) free_slot = i;
    if (free_slot < 0) { audio_trim(); for (i = 0; i < MAX_SOUNDS; i++) if (!g_snd[i]) { free_slot = i; break; } }
    if (free_slot < 0) return NULL;
    s = (Sound *)calloc(1, sizeof(Sound));
    str_copy(s->name, r2, sizeof(s->name));
    s->state = SND_QUEUED;
    s->last_use = plat_time();
    g_snd[free_slot] = s;
    for (h = snd_hash(r2); g_hslot[h]; h = (h + 1) & (SND_HASH - 1)) {}
    g_hslot[h] = (short)(free_slot + 1);
    decode_queue(s);
    return s->state == SND_FAILED ? NULL : s;
}

unsigned audio_cache_kb(void) { return (unsigned)(g_snd_bytes / 1024u); }

float snd_length(const Sound *s) { return s && s->state == SND_READY && s->rate > 0 ? (float)s->frames / (float)s->rate : 0.0f; }
void snd_pin(Sound *s) { if (s) s->pinned = 1; }

void audio_trim(void)
{
    int i, c;
    plat_mutex_lock(g_mx);
    for (i = 0; i < MAX_SOUNDS; i++) {
        Sound *s = g_snd[i];
        int used = 0;
        if (!s || s->pinned || s->state == SND_QUEUED) continue;
        for (c = 0; c < MAX_CH; c++)
            if (g_ch[c].active && g_ch[c].snd == s) used = 1;
        if (used) continue;
        g_snd_bytes -= s->bytes;
        sound_free(s);
        g_snd[i] = NULL;
    }
    plat_mutex_unlock(g_mx);
    snd_hash_rebuild();
}

/* frees the least recently used sounds that are not playing until the cache is under 3/4 of its budget */
static void snd_budget(void)
{
    int freed = 0;
    if (g_snd_bytes <= SND_BUDGET) return;
    plat_mutex_lock(g_mx);
    while (g_snd_bytes > SND_BUDGET / 4u * 3u) {
        int i, c, best = -1;
        for (i = 0; i < MAX_SOUNDS; i++) {
            Sound *s = g_snd[i];
            int used = 0;
            if (!s || s->pinned || s->state != SND_READY) continue;
            for (c = 0; c < MAX_CH; c++)
                if (g_ch[c].active && g_ch[c].snd == s) used = 1;
            if (used) continue;
            if (best < 0 || s->last_use < g_snd[best]->last_use) best = i;
        }
        if (best < 0) break;
        g_snd_bytes -= g_snd[best]->bytes;
        sound_free(g_snd[best]);
        g_snd[best] = NULL;
        freed++;
    }
    plat_mutex_unlock(g_mx);
    if (freed) { snd_hash_rebuild(); plat_log("sounds: %d freed, %u KB kept", freed, (unsigned)(g_snd_bytes / 1024u)); }
}

static void gains3d(Channel *c)
{
    float d = v3dist(c->p, g_lpos), v, pan, ang;
    if (c->range <= 0) c->range = 10;
    v = 1.0f - d / c->range;
    if (v < 0) v = 0;
    /* pan: the sound's direction relative to the listener's facing */
    ang = angle_dist(point_yaw(g_lpos, c->p), g_lyaw);
    pan = -sinf(ang * DEG2RAD);
    if (d < 0.3f) pan *= d / 0.3f;
    c->gain_l = c->vol * v * (pan > 0 ? 1.0f - pan * 0.8f : 1.0f);
    c->gain_r = c->vol * v * (pan < 0 ? 1.0f + pan * 0.8f : 1.0f);
}

static int start(Sound *s, float vol, float pan, int loop, int is3d, vec3 p, float range)
{
    int i, best = -1;
    Channel *c;
    if (!s || !g_ok) return 0;
#ifndef __vita__
    if (getenv("SCP_SOLO_SOUND") && !strstr(s->name, getenv("SCP_SOLO_SOUND"))) return 0;   /* (tests: only that one heard) */
#endif
    plat_mutex_lock(g_mx);
    for (i = 0; i < MAX_CH; i++)
        if (!g_ch[i].active) { best = i; break; }
    if (best < 0) {
        /* steal the quietest non-looping channel */
        float q = 1e9f;
        for (i = 0; i < MAX_CH; i++) {
            float v = g_ch[i].gain_l + g_ch[i].gain_r;
            if (!g_ch[i].loop && v < q) { q = v; best = i; }
        }
    }
    if (best < 0) { plat_mutex_unlock(g_mx); return 0; }
    c = &g_ch[best];
    ch_close_stream(c);
    memset(c, 0, sizeof(*c));
    c->id = g_next_id++;
    if (g_next_id > 0x7ffffff0) g_next_id = 1;
    c->snd = s;
    c->step = s->state == SND_READY ? (float)s->rate / (float)AUDIO_RATE : 0.0f;   /* (else the mixer sets it) */
    c->pitch = 1.0f;
    c->vol = g_deaf ? 0.0f : vol;
    c->loop = loop;
    c->is3d = is3d;
    c->p = p;
    c->range = range;
    if (is3d) gains3d(c);
    else {
        c->gain_l = vol * (pan > 0 ? 1.0f - pan : 1.0f);
        c->gain_r = vol * (pan < 0 ? 1.0f + pan : 1.0f);
    }
    c->active = 1;
    s->last_use = plat_time();
    i = c->id;
    plat_mutex_unlock(g_mx);
    return i;
}

int snd_play(Sound *s, float vol, float pan, int loop) { return start(s, vol, pan, loop, 0, v3(0, 0, 0), 0); }
int snd_play3d(Sound *s, vec3 pos, float range, float vol, int loop) { return start(s, vol, 0, loop, 1, pos, range); }

static Channel *find(int id)
{
    int i;
    if (id <= 0) return NULL;
    for (i = 0; i < MAX_CH; i++)
        if (g_ch[i].id == id && g_ch[i].active) return &g_ch[i];
    return NULL;
}

void ch_set_pos(int id, vec3 p)
{
    Channel *c;
    plat_mutex_lock(g_mx);
    if ((c = find(id))) { c->p = p; if (c->is3d) gains3d(c); }
    plat_mutex_unlock(g_mx);
}

void ch_set_vol(int id, float v)
{
    Channel *c;
    plat_mutex_lock(g_mx);
    if ((c = find(id))) {
        float old = c->vol;
        c->vol = v;
        if (c->is3d) gains3d(c);
        else if (old > 0) { c->gain_l *= v / old; c->gain_r *= v / old; }
        else { c->gain_l = c->gain_r = v; }
    }
    plat_mutex_unlock(g_mx);
}

void ch_set_pitch(int id, float p)
{
    Channel *c;
    plat_mutex_lock(g_mx);
    if ((c = find(id))) c->pitch = p;
    plat_mutex_unlock(g_mx);
}

void ch_set_range(int id, float r)
{
    Channel *c;
    plat_mutex_lock(g_mx);
    if ((c = find(id))) c->range = r;
    plat_mutex_unlock(g_mx);
}

void ch_stop(int id)
{
    Channel *c;
    plat_mutex_lock(g_mx);
    if ((c = find(id))) c->active = 0;
    plat_mutex_unlock(g_mx);
}

int ch_playing(int id)
{
    int r;
    plat_mutex_lock(g_mx);
    r = find(id) != NULL;
    plat_mutex_unlock(g_mx);
    return r;
}

void audio_stop_all(void)
{
    int i;
    plat_mutex_lock(g_mx);
    for (i = 0; i < MAX_CH; i++) g_ch[i].active = 0;
    plat_mutex_unlock(g_mx);
}

void audio_pause(int paused)
{
    int i;
    g_paused = paused;
    plat_mutex_lock(g_mx);
    for (i = 0; i < MAX_CH; i++) g_ch[i].paused = paused;
    plat_mutex_unlock(g_mx);
}

void audio_listener(vec3 pos, float yaw)
{
    g_lpos = pos;
    g_lyaw = yaw;
}

void audio_update(float dt)
{
    int i;
    (void)dt;
    plat_mutex_lock(g_mx);
    for (i = 0; i < MAX_CH; i++)
        if (g_ch[i].active && g_ch[i].is3d) gains3d(&g_ch[i]);
    plat_mutex_unlock(g_mx);
}

void music_play(const char *name, float vol)
{
    char rel[128];
    DecJob j;
    if (!g_ok) return;
    snprintf(rel, sizeof(rel), "SFX/Music/%s.ogg", name);
    str_copy(g_mus_asked, rel, sizeof(g_mus_asked));
    plat_mutex_lock(g_mx);
    if (g_mus[0].v && !strcmp(g_mus[0].name, rel)) {
        g_mus_pending[0] = 0;                   /* (back to the one playing: forget one being opened) */
        g_mus[0].target = vol;
        g_mus[0].fade = vol > g_mus[0].vol ? 0.5f : -0.5f;
        plat_mutex_unlock(g_mx);
        return;
    }
    if (!strcmp(g_mus_pending, rel) || !strcmp(g_mus_failed, rel)) { plat_mutex_unlock(g_mx); return; }
    str_copy(g_mus_pending, rel, sizeof(g_mus_pending));
    plat_mutex_unlock(g_mx);
    memset(&j, 0, sizeof(j));
    str_copy(j.rel, rel, sizeof(j.rel));
    j.vol = vol;
    job_queue(&j);
}

void music_stop(void)
{
    g_mus_asked[0] = 0;
    plat_mutex_lock(g_mx);
    g_mus_pending[0] = 0;
    if (g_mus[0].v) { g_mus[0].target = 0; g_mus[0].fade = -0.5f; g_mus[0].dying = 1; }
    stream_close(&g_mus[1]);
    g_mus[1] = g_mus[0];
    memset(&g_mus[0], 0, sizeof(g_mus[0]));
    plat_mutex_unlock(g_mx);
}

void music_volume(float vol)
{
    plat_mutex_lock(g_mx);
    if (g_mus[0].v) { g_mus[0].target = vol; g_mus[0].fade = vol > g_mus[0].vol ? 0.5f : -0.5f; }
    plat_mutex_unlock(g_mx);
}

/* the music last asked for (the main thread's own copy: the callers ask every frame whether to change it, and the
 * mixer holds g_mx while it decodes) */
const char *music_current(void) { return g_mus_asked; }

void ambient_play(const char *rel, float vol)
{
    char r2[128];
    DecJob j;
    if (!g_ok) return;
    snprintf(r2, sizeof(r2), "SFX/%s.ogg", rel);
    plat_mutex_lock(g_mx);
    if (!strcmp(g_amb_pending, r2)) { plat_mutex_unlock(g_mx); return; }
    if (g_amb.v && !strcmp(g_amb.name, r2)) { g_amb_pending[0] = 0; plat_mutex_unlock(g_mx); return; }
    str_copy(g_amb_pending, r2, sizeof(g_amb_pending));
    g_amb_pending_vol = vol;
    plat_mutex_unlock(g_mx);
    memset(&j, 0, sizeof(j));
    str_copy(j.rel, r2, sizeof(j.rel));
    j.vol = vol;
    j.amb = 1;
    job_queue(&j);
}

void ambient_volume(float vol)
{
    plat_mutex_lock(g_mx);
    if (g_amb_pending[0]) g_amb_pending_vol = vol;
    if (g_amb.v) {
        g_amb.target = vol;
        g_amb.fade = vol > g_amb.vol ? 2.0f : -2.0f;
    }
    plat_mutex_unlock(g_mx);
}

void ambient_stop(void)
{
    plat_mutex_lock(g_mx);
    g_amb_pending[0] = 0;
    stream_close(&g_amb);
    plat_mutex_unlock(g_mx);
}
