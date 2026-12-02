/*
 * Facility layout: CreateMap() from MapSystem.bb, step for step, with Blitz3D's random number
 * generator seeded the way the game seeds it. The PC game also draws random numbers while filling
 * rooms (FillRoom), which happens elsewhere here, so a seed gives a layout of the same kind as on
 * PC but not always the identical one.
 */
#include "map.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "plat.h"
#include "util.h"

int map_seed_number(const char *seed)
{
    int temp = 0, shift = 0;
    const unsigned char *s = (const unsigned char *)seed;
    for (; *s; s++) {
        temp ^= (int)((unsigned)*s << shift);
        shift = (shift + 1) % 24;
    }
    return temp;
}

void map_random_seed(char *out, int len)
{
    static const char ch[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
    int i;
    unsigned v = (unsigned)(plat_time() * 1000003.0);
    for (i = 0; i < len; i++) {
        v = v * 1103515245u + 12345u;
        out[i] = ch[(v >> 16) % (sizeof(ch) - 1)];
    }
    out[len] = 0;
}

int map_templates_load(MapTemplates *mt)
{
    char path[600], *buf, *line;
    size_t size;
    int cap = 128;
    memset(mt, 0, sizeof(*mt));
    buf = (char *)file_read_all(data_path(path, sizeof(path), "maptemplates.txt"), &size);
    if (!buf) return -1;
    mt->t = (MapTemplate *)calloc((size_t)cap, sizeof(MapTemplate));
    line = buf;
    while (line && *line) {
        char *nl = strchr(line, '\n'), fld[8][256];
        int i;
        MapTemplate t;
        if (nl) *nl = 0;
        memset(&t, 0, sizeof(t));
        for (i = 0; i < 8; i++) field_get(line, '|', i, fld[i], sizeof(fld[i]));
        if (fld[0][0]) {
            str_copy(t.name, fld[0], sizeof(t.name));
            t.shape = atoi(fld[1]);
            sscanf(fld[2], "%d,%d,%d,%d,%d", &t.zone[0], &t.zone[1], &t.zone[2], &t.zone[3], &t.zone[4]);
            t.commonness = atoi(fld[3]);
            t.no_overlap = atoi(fld[4]);
            t.baked = atoi(fld[5]);
            if (fld[6][0])
                sscanf(fld[6], "%f,%f,%f,%f,%f,%f", &t.bmin[0], &t.bmin[1], &t.bmin[2], &t.bmax[0], &t.bmax[1], &t.bmax[2]);
            else
                t.baked = 0;
            if (fld[7][0]) {
                char *ex = fld[7];
                while (ex && *ex && t.nexits < 4) {
                    float *e = t.exits[t.nexits];
                    if (sscanf(ex, "%f,%f,%f,%f", &e[0], &e[1], &e[2], &e[3]) == 4) t.nexits++;
                    ex = strchr(ex, ';');
                    if (ex) ex++;
                }
            }
            if (mt->count == cap) {
                cap *= 2;
                mt->t = (MapTemplate *)realloc(mt->t, sizeof(MapTemplate) * (size_t)cap);
            }
            mt->t[mt->count++] = t;
        }
        line = nl ? nl + 1 : NULL;
    }
    free(buf);
    /* descriptions (rooms.txt: name|zone|text) */
    buf = (char *)file_read_all(data_path(path, sizeof(path), "rooms.txt"), &size);
    if (buf) {
        int i;
        for (i = 0; i < mt->count; i++) {
            const char *l = table_find(buf, mt->t[i].name);
            if (l) field_get(l, '|', 1, mt->t[i].descr, sizeof(mt->t[i].descr));
        }
        free(buf);
    }
    plat_log("map templates: %d", mt->count);
    return mt->count ? 0 : -1;
}

void map_templates_free(MapTemplates *mt)
{
    free(mt->t);
    memset(mt, 0, sizeof(*mt));
}

int map_template_find(const MapTemplates *mt, const char *name)
{
    int i;
    for (i = 0; i < mt->count; i++)
        if (!strcmp(mt->t[i].name, name)) return i;
    return -1;
}

void map_rotate(int angle, float x, float z, float *ox, float *oz)
{
    switch (((angle % 360) + 360) % 360) {
    case 90: *ox = -z; *oz = x; break;
    case 180: *ox = -x; *oz = -z; break;
    case 270: *ox = z; *oz = -x; break;
    default: rot_xz((float)angle, x, z, ox, oz); break;
    }
}

void map_room_local_to_world(const MapRoom *r, float lx, float ly, float lz, float *wx, float *wy, float *wz)
{
    float rx, rz;
    map_rotate(r->angle, lx, lz, &rx, &rz);
    *wx = r->x + rx;
    *wy = r->y + ly;
    *wz = r->z + rz;
}

/* ---------------------------------------------------------------- generator */

typedef struct {
    Map *m;
    const MapTemplates *mt;
    int w, h;
    int max_rooms;
    char (*map_room)[32];
    char (*map_name)[32];
    int map_room_id[7];
} Gen;

static int T(Gen *G, int x, int y)
{
    if (x < 0 || y < 0 || x > G->w + 1 || y > G->h + 1) return 0;
    return G->m->temp[x][y];
}

static void TSET(Gen *G, int x, int y, int v)
{
    if (x < 0 || y < 0 || x > G->w + 1 || y > G->h + 1) return;
    G->m->temp[x][y] = (unsigned char)(v < 0 ? 0 : (v > 255 ? 255 : v));
}

static int m1(int v) { return v < 1 ? v : 1; }
static int imin(int a, int b) { return a < b ? a : b; }
static int imax(int a, int b) { return a > b ? a : b; }

static char *MR(Gen *G, int type, int pos)
{
    static char dummy[32];
    if (type < 0 || type > 6 || pos < 0 || pos > G->max_rooms) { dummy[0] = 0; return dummy; }
    return G->map_room[type * (G->max_rooms + 1) + pos];
}

static char *MN(Gen *G, int x, int y)
{
    static char dummy[32];
    if (x < 0 || y < 0 || x > G->w + 1 || y > G->h + 1) { dummy[0] = 0; return dummy; }
    return G->map_name[x * (G->h + 2) + y];
}

static int get_zone(Gen *G, int y) { return (int)minf(floorf((float)(G->w - y) / (float)G->w * 3.0f), 2.0f); }

static int set_room(Gen *G, const char *name, int type, int pos, int min_pos, int max_pos)
{
    int looped = 0;
    while (MR(G, type, pos)[0]) {
        pos++;
        if (pos > max_pos) {
            if (!looped) { pos = min_pos + 1; looped = 1; }
            else return 0;
        }
    }
    snprintf(MR(G, type, pos), 32, "%s", name);
    return 1;
}

static void calc_extents(const MapTemplates *mt, MapRoom *r)
{
    const MapTemplate *t = &mt->t[r->tmpl];
    const float shrink = 0.05f;
    float ax, az, bx, bz;
    map_rotate(r->angle, t->bmin[0], t->bmin[2], &ax, &az);
    map_rotate(r->angle, t->bmax[0], t->bmax[2], &bx, &bz);
    r->ext_min[0] = minf(ax, bx) + shrink + r->x;
    r->ext_max[0] = maxf(ax, bx) - shrink + r->x;
    r->ext_min[2] = minf(az, bz) + shrink + r->z;
    r->ext_max[2] = maxf(az, bz) - shrink + r->z;
    r->ext_min[1] = t->bmin[1] + shrink + r->y;
    r->ext_max[1] = t->bmax[1] - shrink + r->y;
}

static int new_room(Map *m, int tmpl, int zone, float x, float y, float z)
{
    MapRoom *r;
    int i;
    if (m->nrooms >= MAP_MAX_ROOMS) return -1;
    r = &m->rooms[m->nrooms];
    memset(r, 0, sizeof(*r));
    r->tmpl = tmpl;
    r->zone = zone;
    r->x = x;
    r->y = y;
    r->z = z;
    r->cx = (int)floorf(x / MAP_SPACING + 0.5f);
    r->cz = (int)floorf(z / MAP_SPACING + 0.5f);
    for (i = 0; i < 4; i++) { r->adj[i] = -1; r->adj_door[i] = -1; }
    return m->nrooms++;
}

/* CreateRoom: a named template if it exists, otherwise a random one for the zone and shape */
static int create_room(Gen *G, int zone, int shape, int cx, int cz, const char *name)
{
    const MapTemplates *mt = G->mt;
    int tmpl = -1, i, k, temp = 0, pick, ri;
    if (name && name[0]) tmpl = map_template_find(mt, name);
    if (tmpl < 0) {
        for (i = 0; i < mt->count; i++)
            for (k = 0; k < 5; k++)
                if (mt->t[i].zone[k] == zone) {
                    if (mt->t[i].shape == shape) { temp += mt->t[i].commonness; break; }
                }
        pick = Rand(1, temp);
        temp = 0;
        for (i = 0; i < mt->count && tmpl < 0; i++)
            for (k = 0; k < 5; k++)
                if (mt->t[i].zone[k] == zone && mt->t[i].shape == shape) {
                    temp += mt->t[i].commonness;
                    if (pick > temp - mt->t[i].commonness && pick <= temp) { tmpl = i; break; }
                }
        if (tmpl < 0) return -1;
    }
    ri = new_room(G->m, tmpl, zone, (float)cx * MAP_SPACING, 0.0f, (float)cz * MAP_SPACING);
    if (ri >= 0) calc_extents(mt, &G->m->rooms[ri]);
    return ri;
}

static int overlap(const MapRoom *a, const MapRoom *b)
{
    if (a->ext_max[0] <= b->ext_min[0] || a->ext_max[1] <= b->ext_min[1] || a->ext_max[2] <= b->ext_min[2]) return 0;
    if (a->ext_min[0] >= b->ext_max[0] || a->ext_min[1] >= b->ext_max[1] || a->ext_min[2] >= b->ext_max[2]) return 0;
    return 1;
}

static int skip_overlap(Gen *G, const MapRoom *r) { return r->offgrid || G->mt->t[r->tmpl].no_overlap; }

static int is_fixed(Gen *G, const MapRoom *r)
{
    const char *n = G->mt->t[r->tmpl].name;
    return !strcmp(n, "checkpoint1") || !strcmp(n, "checkpoint2") || !strcmp(n, "start");
}

static void place(Gen *G, MapRoom *r, int cx, int cz, int angle)
{
    r->cx = cx;
    r->cz = cz;
    r->x = (float)cx * MAP_SPACING;
    r->z = (float)cz * MAP_SPACING;
    r->angle = angle;
    calc_extents(G->mt, r);
}

/* PreventRoomOverlap */
static void prevent_overlap(Gen *G, int ri)
{
    Map *m = G->m;
    MapRoom *r = &m->rooms[ri];
    int i, j, hit = 0;
    if (skip_overlap(G, r) || is_fixed(G, r)) return;
    for (i = 0; i < m->nrooms; i++)
        if (i != ri && !skip_overlap(G, &m->rooms[i]) && overlap(r, &m->rooms[i])) { hit = 1; break; }
    if (!hit) return;
    hit = 0;
    if (G->mt->t[r->tmpl].shape == ROOM2) {
        r->angle += 180;
        calc_extents(G->mt, r);
        for (i = 0; i < m->nrooms; i++)
            if (i != ri && !skip_overlap(G, &m->rooms[i]) && overlap(r, &m->rooms[i])) {
                hit = 1;
                r->angle -= 180;
                calc_extents(G->mt, r);
                break;
            }
    } else
        hit = 1;
    if (!hit) { r->angle = (int)wrap_angle((float)r->angle); return; }
    for (i = 0; i < m->nrooms; i++) {
        MapRoom *r2 = &m->rooms[i];
        int x, y, rot, x2, y2, rot2;
        if (i == ri || skip_overlap(G, r2)) continue;
        if (G->mt->t[r->tmpl].shape != G->mt->t[r2->tmpl].shape || r->zone != r2->zone || is_fixed(G, r2)) continue;
        x = r->cx;
        y = r->cz;
        rot = r->angle;
        x2 = r2->cx;
        y2 = r2->cz;
        rot2 = r2->angle;
        hit = 0;
        place(G, r, x2, y2, rot2);
        place(G, r2, x, y, rot);
        for (j = 0; j < m->nrooms; j++) {
            MapRoom *r3 = &m->rooms[j];
            if (skip_overlap(G, r3)) continue;
            if (j != ri && overlap(r, r3)) { hit = 1; break; }
            if (j != i && overlap(r2, r3)) { hit = 1; break; }
        }
        if (hit) {
            place(G, r, x, y, rot);
            place(G, r2, x2, y2, rot2);
            hit = 0;
        }
    }
}

static int add_door(Map *m, float x, float z, int angle, int room, int big)
{
    MapDoor *d;
    int open = imax(Rand(-3, 1), 0);
    if (m->ndoors >= MAP_MAX_DOORS) return -1;
    d = &m->doors[m->ndoors];
    memset(d, 0, sizeof(*d));
    d->x = x;
    d->y = 0.0f;
    d->z = z;
    d->angle = angle;
    d->room = room;
    d->open = open;
    d->big = big;
    if (d->open && !big && Rand(1, 8) == 1) d->autoclose = 1;
    return m->ndoors++;
}

int map_add_free(Map *m, const MapTemplates *mt, const char *name, float x, float y, float z, int angle, int zone)
{
    int t = map_template_find(mt, name), ri;
    if (t < 0 || !mt->t[t].baked) return -1;
    ri = new_room(m, t, zone, x, y, z);
    if (ri < 0) return -1;
    m->rooms[ri].angle = angle;
    m->rooms[ri].offgrid = 1;
    m->rooms[ri].cx = m->rooms[ri].cz = -1000;
    calc_extents(mt, &m->rooms[ri]);
    return ri;
}

int map_room_named(const Map *m, const MapTemplates *mt, const char *name)
{
    int i;
    for (i = 0; i < m->nrooms; i++)
        if (!strcmp(mt->t[m->rooms[i].tmpl].name, name)) return i;
    return -1;
}

/* Port addition, used when the original's ROOM2C forcing finds no dead end with room around it (about one map
 * in ten, mostly in the entrance zone, which then has no room2ccont and the gate lockdown can never be lifted):
 * branch off a straight corridor piece S instead, S -> A (straight) -> C (corner) -> N (dead end). S becomes a
 * ROOM3. Every new cell and the cells around it have to be empty and inside the zone's rows. */
static int zone_row_ok(Gen *G, int y, int zone)
{
    return y >= 2 && y <= G->h - 2 && get_zone(G, y) == zone && get_zone(G, y + 1) == zone;    /* not a checkpoint row */
}

static int force_branch_2c(Gen *G, int zone)
{
    static const int dirs[4][2] = { { 0, -1 }, { 0, 1 }, { -1, 0 }, { 1, 0 } };
    int x, y, d, sd, k;
    for (y = 2; y <= G->h - 2; y++)
        for (x = 2; x <= G->w - 2; x++) {
            int horiz, vert;
            if (T(G, x, y) != 2 || !zone_row_ok(G, y, zone)) continue;
            horiz = T(G, x - 1, y) > 0 && T(G, x + 1, y) > 0;
            vert = T(G, x, y - 1) > 0 && T(G, x, y + 1) > 0;
            if (!horiz && !vert) continue;
            for (d = 0; d < 4; d++) {
                int dx = dirs[d][0], dy = dirs[d][1];
                if (horiz ? dx != 0 : dy != 0) continue;    /* branch off sideways */
                for (sd = -1; sd <= 1; sd += 2) {
                    int sx = dy != 0 ? sd : 0, sy = dx != 0 ? sd : 0;    /* the corner's turn */
                    int ax = x + dx, ay = y + dy, cx = x + 2 * dx, cy = y + 2 * dy, nx = cx + sx, ny = cy + sy;
                    /* the cells that must be empty: the three new ones and everything around them but S */
                    int cells[][2] = { { ax, ay }, { cx, cy }, { nx, ny }, { ax + sx, ay + sy }, { ax - sx, ay - sy },
                                       { cx - sx, cy - sy }, { cx + dx, cy + dy }, { nx + sx, ny + sy }, { nx + dx, ny + dy } };
                    int ok = 1;
                    for (k = 0; k < (int)(sizeof(cells) / sizeof(cells[0])) && ok; k++) {
                        int qx = cells[k][0], qy = cells[k][1];
                        if (qx < 2 || qx > G->w - 2 || qy < 1 || qy > G->h - 1) { ok = 0; break; }
                        if (k < 3 && !zone_row_ok(G, qy, zone)) { ok = 0; break; }
                        if (T(G, qx, qy)) ok = 0;
                    }
                    if (!ok) continue;
                    TSET(G, x, y, 3);
                    TSET(G, ax, ay, 2);
                    TSET(G, cx, cy, 2);
                    TSET(G, nx, ny, 1);
                    if (getenv("SCPV_MAPDBG")) plat_log("map: ROOM2C branched off %d,%d, corner at %d,%d", x, y, cx, cy);
                    return 1;
                }
            }
        }
    return 0;
}

int map_generate(Map *m, const MapTemplates *mt, const char *seed, int size, int intro)
{
    Gen g, *G = &g;
    int x, y, temp = 0, i, x2, y2, width, height, zone, temp2, yhallways, tempheight;
    int room1[3] = { 0 }, room2[3] = { 0 }, room2c[3] = { 0 }, room3[3] = { 0 }, room4[3] = { 0 };
    int min_pos, max_pos;
    if (size < 8) size = 8;
    if (size > MAP_MAX_SIZE) size = MAP_MAX_SIZE;
    memset(m, 0, sizeof(*m));
    m->size = size;
    str_copy(m->seed, seed, sizeof(m->seed));
    m->start_room = m->pd_room = m->intro_room = m->gatea_room = m->d1499_room = -1;
    memset(G, 0, sizeof(*G));
    G->m = m;
    G->mt = mt;
    G->w = G->h = size;
    SeedRnd(map_seed_number(seed));
    G->map_name = (char (*)[32])calloc((size_t)(G->w + 2) * (size_t)(G->h + 2), 32);

    x = G->w / 2;
    y = G->h - 2;
    for (i = y; i <= G->h - 1; i++) TSET(G, x, i, 1);
    do {
        width = Rand(10, 15);
        if ((float)x > (float)G->w * 0.6f) width = -width;
        else if ((float)x > (float)G->w * 0.4f) x = x - width / 2;
        if (x + width > G->w - 3) width = G->w - 3 - x;
        else if (x + width < 2) width = -x + 2;
        x = imin(x, x + width);
        width = abs(width);
        for (i = x; i <= x + width; i++) TSET(G, imin(i, G->w), y, 1);
        height = Rand(3, 4);
        if (y - height < 1) height = y - 1;
        yhallways = Rand(4, 5);
        if (get_zone(G, y - height) != get_zone(G, y - height + 1)) height--;
        for (i = 1; i <= yhallways; i++) {
            x2 = imax(imin(Rand(x, x + width - 1), G->w - 2), 2);
            while (T(G, x2, y - 1) || T(G, x2 - 1, y - 1) || T(G, x2 + 1, y - 1)) x2++;
            if (x2 < x + width) {
                if (i == 1) {
                    tempheight = height;
                    if (Rand(1, 2) == 1) x2 = x;
                    else x2 = x + width;
                } else
                    tempheight = Rand(1, height);
                for (y2 = y - tempheight; y2 <= y; y2++) {
                    if (get_zone(G, y2) != get_zone(G, y2 + 1)) TSET(G, x2, y2, 255);
                    else TSET(G, x2, y2, 1);
                }
                if (tempheight == height) temp = x2;
            }
        }
        x = temp;
        y = y - height;
    } while (y >= 2);

    for (y = 1; y <= G->h - 1; y++) {
        zone = get_zone(G, y);
        for (x = 1; x <= G->w - 1; x++) {
            if (T(G, x, y) > 0) {
                temp = m1(T(G, x + 1, y)) + m1(T(G, x - 1, y)) + m1(T(G, x, y + 1)) + m1(T(G, x, y - 1));
                if (T(G, x, y) < 255) TSET(G, x, y, temp);
                switch (T(G, x, y)) {
                case 1: room1[zone]++; break;
                case 2:
                    if (m1(T(G, x + 1, y)) + m1(T(G, x - 1, y)) == 2) room2[zone]++;
                    else if (m1(T(G, x, y + 1)) + m1(T(G, x, y - 1)) == 2) room2[zone]++;
                    else room2c[zone]++;
                    break;
                case 3: room3[zone]++; break;
                case 4: room4[zone]++; break;
                }
            }
        }
    }

    for (i = 0; i <= 2; i++) {
        temp = -room1[i] + 5;
        if (temp > 0) {
            int y0 = (G->h / 3) * (2 - i) + 1, y1 = (int)((float)(G->h / 3) * ((float)(2 - i) + 1.0f)) - 2;
            for (y = y0; y <= y1; y++) {
                for (x = 2; x <= G->w - 2; x++) {
                    if (T(G, x, y) == 0) {
                        if (m1(T(G, x + 1, y)) + m1(T(G, x - 1, y)) + m1(T(G, x, y + 1)) + m1(T(G, x, y - 1)) == 1) {
                            int placed = 0;
                            x2 = x;
                            y2 = y;
                            if (T(G, x + 1, y)) { x2 = x + 1; y2 = y; }
                            else if (T(G, x - 1, y)) { x2 = x - 1; y2 = y; }
                            else if (T(G, x, y + 1)) { x2 = x; y2 = y + 1; }
                            else if (T(G, x, y - 1)) { x2 = x; y2 = y - 1; }
                            if (T(G, x2, y2) > 1 && T(G, x2, y2) < 4) {
                                switch (T(G, x2, y2)) {
                                case 2:
                                    if (m1(T(G, x2 + 1, y2)) + m1(T(G, x2 - 1, y2)) == 2) { room2[i]--; room3[i]++; placed = 1; }
                                    else if (m1(T(G, x2, y2 + 1)) + m1(T(G, x2, y2 - 1)) == 2) { room2[i]--; room3[i]++; placed = 1; }
                                    break;
                                case 3: room3[i]--; room4[i]++; placed = 1; break;
                                }
                                if (placed) {
                                    TSET(G, x2, y2, T(G, x2, y2) + 1);
                                    TSET(G, x, y, 1);
                                    room1[i]++;
                                    temp--;
                                }
                            }
                        }
                    }
                    if (temp == 0) break;
                }
                if (temp == 0) break;
            }
        }
    }

    for (i = 0; i <= 2; i++) {
        int zfrom, zto;
        switch (i) {
        case 2: zfrom = 2; zto = G->h / 3; break;
        case 1: zfrom = G->h / 3 + 1; zto = (int)((float)G->h * (2.0f / 3.0f) - 1.0f); break;
        default: zfrom = (int)((float)G->h * (2.0f / 3.0f) + 1.0f); zto = G->h - 2; break;
        }
        if (room4[i] < 1) {
            temp = 0;
            for (y = zfrom; y <= zto; y++) {
                for (x = 2; x <= G->w - 2; x++) {
                    if (T(G, x, y) == 3) {
                        if (!(T(G, x + 1, y) | T(G, x + 1, y + 1) | T(G, x + 1, y - 1) | T(G, x + 2, y))) { TSET(G, x + 1, y, 1); temp = 1; }
                        else if (!(T(G, x - 1, y) | T(G, x - 1, y + 1) | T(G, x - 1, y - 1) | T(G, x - 2, y))) { TSET(G, x - 1, y, 1); temp = 1; }
                        else if (!(T(G, x, y + 1) | T(G, x + 1, y + 1) | T(G, x - 1, y + 1) | T(G, x, y + 2))) { TSET(G, x, y + 1, 1); temp = 1; }
                        else if (!(T(G, x, y - 1) | T(G, x + 1, y - 1) | T(G, x - 1, y - 1) | T(G, x, y - 2))) { TSET(G, x, y - 1, 1); temp = 1; }
                        if (temp == 1) {
                            TSET(G, x, y, 4);
                            room4[i]++;
                            room3[i]--;
                            room1[i]++;
                        }
                    }
                    if (temp == 1) break;
                }
                if (temp == 1) break;
            }
        }
        if (room2c[i] < 1) {
            /* the original's checks miss the cell on the far side of the new corner, so with some seeds ("hello")
             * the "corner" gets a third neighbour and turns into a ROOM3: no room2ccont, no way to lift the gate
             * lockdown. The extra term in each check below fixes that (maps that weren't hit are unchanged). */
            temp = 0;
            zfrom++;
            zto--;
            for (y = zfrom; y <= zto; y++) {
                for (x = 3; x <= G->w - 3; x++) {
                    if (T(G, x, y) == 1) {
                        if (T(G, x - 1, y) > 0) {
                            if (T(G, x, y - 1) + T(G, x, y + 1) + T(G, x + 2, y) == 0) {
                                if (T(G, x + 1, y - 2) + T(G, x + 2, y - 1) + T(G, x + 1, y - 1) + T(G, x + 1, y + 1) == 0) {
                                    TSET(G, x, y, 2); TSET(G, x + 1, y, 2); TSET(G, x + 1, y - 1, 1); temp = 1;
                                } else if (T(G, x + 1, y + 2) + T(G, x + 2, y + 1) + T(G, x + 1, y + 1) + T(G, x + 1, y - 1) == 0) {
                                    TSET(G, x, y, 2); TSET(G, x + 1, y, 2); TSET(G, x + 1, y + 1, 1); temp = 1;
                                }
                            }
                        } else if (T(G, x + 1, y) > 0) {
                            if (T(G, x, y - 1) + T(G, x, y + 1) + T(G, x - 2, y) == 0) {
                                if (T(G, x - 1, y - 2) + T(G, x - 2, y - 1) + T(G, x - 1, y - 1) + T(G, x - 1, y + 1) == 0) {
                                    TSET(G, x, y, 2); TSET(G, x - 1, y, 2); TSET(G, x - 1, y - 1, 1); temp = 1;
                                } else if (T(G, x - 1, y + 2) + T(G, x - 2, y + 1) + T(G, x - 1, y + 1) + T(G, x - 1, y - 1) == 0) {
                                    TSET(G, x, y, 2); TSET(G, x - 1, y, 2); TSET(G, x - 1, y + 1, 1); temp = 1;
                                }
                            }
                        } else if (T(G, x, y - 1) > 0) {
                            if (T(G, x - 1, y) + T(G, x + 1, y) + T(G, x, y + 2) == 0) {
                                if (T(G, x - 2, y + 1) + T(G, x - 1, y + 2) + T(G, x - 1, y + 1) + T(G, x + 1, y + 1) == 0) {
                                    TSET(G, x, y, 2); TSET(G, x, y + 1, 2); TSET(G, x - 1, y + 1, 1); temp = 1;
                                } else if (T(G, x + 2, y + 1) + T(G, x + 1, y + 2) + T(G, x + 1, y + 1) + T(G, x - 1, y + 1) == 0) {
                                    TSET(G, x, y, 2); TSET(G, x, y + 1, 2); TSET(G, x + 1, y + 1, 1); temp = 1;
                                }
                            }
                        } else if (T(G, x, y + 1) > 0) {
                            if (T(G, x - 1, y) + T(G, x + 1, y) + T(G, x, y - 2) == 0) {
                                if (T(G, x - 2, y - 1) + T(G, x - 1, y - 2) + T(G, x - 1, y - 1) + T(G, x + 1, y - 1) == 0) {
                                    TSET(G, x, y, 2); TSET(G, x, y - 1, 2); TSET(G, x - 1, y - 1, 1); temp = 1;
                                } else if (T(G, x + 2, y - 1) + T(G, x + 1, y - 2) + T(G, x + 1, y - 1) + T(G, x - 1, y - 1) == 0) {
                                    TSET(G, x, y, 2); TSET(G, x, y - 1, 2); TSET(G, x + 1, y - 1, 1); temp = 1;
                                }
                            }
                        }
                        if (temp == 1) {
                            room2c[i]++;
                            room2[i]++;
                            if (getenv("SCPV_MAPDBG")) plat_log("map: ROOM2C forced at %d,%d in zone %d", x, y, i);
                        }
                    }
                    if (temp == 1) break;
                }
                if (temp == 1) break;
            }
            if (temp == 0) {
                if (force_branch_2c(G, i)) { room2c[i]++; room1[i]++; room3[i]++; }
                else if (getenv("SCPV_MAPDBG")) plat_log("map: couldn't place a ROOM2C in zone %d", i);
            }
        }
    }

    G->max_rooms = 55 * G->w / 20;
    G->max_rooms = imax(G->max_rooms, room1[0] + room1[1] + room1[2] + 1);
    G->max_rooms = imax(G->max_rooms, room2[0] + room2[1] + room2[2] + 1);
    G->max_rooms = imax(G->max_rooms, room2c[0] + room2c[1] + room2c[2] + 1);
    G->max_rooms = imax(G->max_rooms, room3[0] + room3[1] + room3[2] + 1);
    G->max_rooms = imax(G->max_rooms, room4[0] + room4[1] + room4[2] + 1);
    G->map_room = (char (*)[32])calloc((size_t)7 * (size_t)(G->max_rooms + 1), 32);

    /* light containment */
    min_pos = 1;
    max_pos = room1[0] - 1;
    snprintf(MR(G, ROOM1, 0), 32, "start");
    set_room(G, "roompj", ROOM1, (int)floorf(0.1f * (float)room1[0]), min_pos, max_pos);
    set_room(G, "914", ROOM1, (int)floorf(0.3f * (float)room1[0]), min_pos, max_pos);
    set_room(G, "room1archive", ROOM1, (int)floorf(0.5f * (float)room1[0]), min_pos, max_pos);
    set_room(G, "room205", ROOM1, (int)floorf(0.6f * (float)room1[0]), min_pos, max_pos);
    snprintf(MR(G, ROOM2C, 0), 32, "lockroom");
    min_pos = 1;
    max_pos = room2[0] - 1;
    snprintf(MR(G, ROOM2, 0), 32, "room2closets");
    set_room(G, "room2testroom2", ROOM2, (int)floorf(0.1f * (float)room2[0]), min_pos, max_pos);
    set_room(G, "room2scps", ROOM2, (int)floorf(0.2f * (float)room2[0]), min_pos, max_pos);
    set_room(G, "room2storage", ROOM2, (int)floorf(0.3f * (float)room2[0]), min_pos, max_pos);
    set_room(G, "room2gw_b", ROOM2, (int)floorf(0.4f * (float)room2[0]), min_pos, max_pos);
    set_room(G, "room2sl", ROOM2, (int)floorf(0.5f * (float)room2[0]), min_pos, max_pos);
    set_room(G, "room012", ROOM2, (int)floorf(0.55f * (float)room2[0]), min_pos, max_pos);
    set_room(G, "room2scps2", ROOM2, (int)floorf(0.6f * (float)room2[0]), min_pos, max_pos);
    set_room(G, "room1123", ROOM2, (int)floorf(0.7f * (float)room2[0]), min_pos, max_pos);
    set_room(G, "room2elevator", ROOM2, (int)floorf(0.85f * (float)room2[0]), min_pos, max_pos);
    snprintf(MR(G, ROOM3, (int)floorf(Rnd(0.2f, 0.8f) * (float)room3[0])), 32, "room3storage");
    snprintf(MR(G, ROOM2C, (int)floorf(0.5f * (float)room2c[0])), 32, "room1162");
    snprintf(MR(G, ROOM4, (int)floorf(0.3f * (float)room4[0])), 32, "room4info");
    /* heavy containment */
    min_pos = room1[0];
    max_pos = room1[0] + room1[1] - 1;
    set_room(G, "room079", ROOM1, room1[0] + (int)floorf(0.15f * (float)room1[1]), min_pos, max_pos);
    set_room(G, "room106", ROOM1, room1[0] + (int)floorf(0.3f * (float)room1[1]), min_pos, max_pos);
    set_room(G, "008", ROOM1, room1[0] + (int)floorf(0.4f * (float)room1[1]), min_pos, max_pos);
    set_room(G, "room035", ROOM1, room1[0] + (int)floorf(0.5f * (float)room1[1]), min_pos, max_pos);
    set_room(G, "coffin", ROOM1, room1[0] + (int)floorf(0.7f * (float)room1[1]), min_pos, max_pos);
    min_pos = room2[0];
    max_pos = room2[0] + room2[1] - 1;
    snprintf(MR(G, ROOM2, room2[0] + (int)floorf(0.1f * (float)room2[1])), 32, "room2nuke");
    set_room(G, "room2tunnel", ROOM2, room2[0] + (int)floorf(0.25f * (float)room2[1]), min_pos, max_pos);
    set_room(G, "room049", ROOM2, room2[0] + (int)floorf(0.4f * (float)room2[1]), min_pos, max_pos);
    set_room(G, "room2shaft", ROOM2, room2[0] + (int)floorf(0.6f * (float)room2[1]), min_pos, max_pos);
    set_room(G, "testroom", ROOM2, room2[0] + (int)floorf(0.7f * (float)room2[1]), min_pos, max_pos);
    set_room(G, "room2servers", ROOM2, room2[0] + (int)floorf(0.9f * (float)room2[1]), min_pos, max_pos);
    snprintf(MR(G, ROOM3, room3[0] + (int)floorf(0.3f * (float)room3[1])), 32, "room513");
    snprintf(MR(G, ROOM3, room3[0] + (int)floorf(0.6f * (float)room3[1])), 32, "room966");
    snprintf(MR(G, ROOM2C, room2c[0] + (int)floorf(0.5f * (float)room2c[1])), 32, "room2cpit");
    /* entrance zone */
    snprintf(MR(G, ROOM1, room1[0] + room1[1] + room1[2] - 2), 32, "exit1");
    snprintf(MR(G, ROOM1, room1[0] + room1[1] + room1[2] - 1), 32, "gateaentrance");
    snprintf(MR(G, ROOM1, room1[0] + room1[1]), 32, "room1lifts");
    min_pos = room2[0] + room2[1];
    max_pos = room2[0] + room2[1] + room2[2] - 1;
    snprintf(MR(G, ROOM2, min_pos + (int)floorf(0.1f * (float)room2[2])), 32, "room2poffices");
    set_room(G, "room2cafeteria", ROOM2, min_pos + (int)floorf(0.2f * (float)room2[2]), min_pos, max_pos);
    set_room(G, "room2sroom", ROOM2, min_pos + (int)floorf(0.3f * (float)room2[2]), min_pos, max_pos);
    set_room(G, "room2servers2", ROOM2, min_pos + (int)floorf(0.4f * (float)room2[2]), min_pos, max_pos);
    set_room(G, "room2offices", ROOM2, min_pos + (int)floorf(0.45f * (float)room2[2]), min_pos, max_pos);
    set_room(G, "room2offices4", ROOM2, min_pos + (int)floorf(0.5f * (float)room2[2]), min_pos, max_pos);
    set_room(G, "room860", ROOM2, min_pos + (int)floorf(0.6f * (float)room2[2]), min_pos, max_pos);
    set_room(G, "medibay", ROOM2, min_pos + (int)floorf(0.7f * (float)room2[2]), min_pos, max_pos);
    set_room(G, "room2poffices2", ROOM2, min_pos + (int)floorf(0.8f * (float)room2[2]), min_pos, max_pos);
    set_room(G, "room2offices2", ROOM2, min_pos + (int)floorf(0.9f * (float)room2[2]), min_pos, max_pos);
    snprintf(MR(G, ROOM2C, room2c[0] + room2c[1]), 32, "room2ccont");
    snprintf(MR(G, ROOM2C, room2c[0] + room2c[1] + 1), 32, "lockroom2");
    snprintf(MR(G, ROOM3, room3[0] + room3[1] + (int)floorf(0.3f * (float)room3[2])), 32, "room3servers");
    snprintf(MR(G, ROOM3, room3[0] + room3[1] + (int)floorf(0.7f * (float)room3[2])), 32, "room3servers2");
    snprintf(MR(G, ROOM3, room3[0] + room3[1] + (int)floorf(0.5f * (float)room3[2])), 32, "room3offices");

    for (x = 0; x < MAP_MAX_SIZE + 4; x++)
        for (y = 0; y < MAP_MAX_SIZE + 4; y++) m->cell_room[x][y] = -1;

    for (y = G->h - 1; y >= 1; y--) {
        if (y < G->h / 3 + 1) zone = 3;
        else if ((float)y < (float)G->h * (2.0f / 3.0f)) zone = 2;
        else zone = 1;
        for (x = 1; x <= G->w - 2; x++) {
            int ri = -1, *id;
            MapRoom *r;
            if (T(G, x, y) == 255) {
                ri = create_room(G, zone, ROOM2, x, y, y > G->h / 2 ? "checkpoint1" : "checkpoint2");
            } else if (T(G, x, y) > 0) {
                temp = m1(T(G, x + 1, y)) + m1(T(G, x - 1, y)) + m1(T(G, x, y + 1)) + m1(T(G, x, y - 1));
                switch (temp) {
                case 1:
                    id = &G->map_room_id[ROOM1];
                    if (*id < G->max_rooms && !MN(G, x, y)[0] && MR(G, ROOM1, *id)[0]) str_copy(MN(G, x, y), MR(G, ROOM1, *id), 32);
                    ri = create_room(G, zone, ROOM1, x, y, MN(G, x, y));
                    if (ri >= 0) {
                        r = &m->rooms[ri];
                        if (T(G, x, y + 1)) r->angle = 180;
                        else if (T(G, x - 1, y)) r->angle = 270;
                        else if (T(G, x + 1, y)) r->angle = 90;
                        else r->angle = 0;
                    }
                    (*id)++;
                    break;
                case 2:
                    if (T(G, x - 1, y) > 0 && T(G, x + 1, y) > 0) {
                        id = &G->map_room_id[ROOM2];
                        if (*id < G->max_rooms && !MN(G, x, y)[0] && MR(G, ROOM2, *id)[0]) str_copy(MN(G, x, y), MR(G, ROOM2, *id), 32);
                        ri = create_room(G, zone, ROOM2, x, y, MN(G, x, y));
                        if (ri >= 0) m->rooms[ri].angle = Rand(1, 2) == 1 ? 90 : 270;
                        else Rand(1, 2);
                        (*id)++;
                    } else if (T(G, x, y - 1) > 0 && T(G, x, y + 1) > 0) {
                        id = &G->map_room_id[ROOM2];
                        if (*id < G->max_rooms && !MN(G, x, y)[0] && MR(G, ROOM2, *id)[0]) str_copy(MN(G, x, y), MR(G, ROOM2, *id), 32);
                        ri = create_room(G, zone, ROOM2, x, y, MN(G, x, y));
                        if (ri >= 0) m->rooms[ri].angle = Rand(1, 2) == 1 ? 180 : 0;
                        else Rand(1, 2);
                        (*id)++;
                    } else {
                        id = &G->map_room_id[ROOM2C];
                        if (*id < G->max_rooms && !MN(G, x, y)[0] && MR(G, ROOM2C, *id)[0]) str_copy(MN(G, x, y), MR(G, ROOM2C, *id), 32);
                        ri = create_room(G, zone, ROOM2C, x, y, MN(G, x, y));
                        if (ri >= 0) {
                            r = &m->rooms[ri];
                            if (T(G, x - 1, y) > 0 && T(G, x, y + 1) > 0) r->angle = 180;
                            else if (T(G, x + 1, y) > 0 && T(G, x, y + 1) > 0) r->angle = 90;
                            else if (T(G, x - 1, y) > 0 && T(G, x, y - 1) > 0) r->angle = 270;
                        }
                        (*id)++;
                    }
                    break;
                case 3:
                    id = &G->map_room_id[ROOM3];
                    if (*id < G->max_rooms && !MN(G, x, y)[0] && MR(G, ROOM3, *id)[0]) str_copy(MN(G, x, y), MR(G, ROOM3, *id), 32);
                    ri = create_room(G, zone, ROOM3, x, y, MN(G, x, y));
                    if (ri >= 0) {
                        r = &m->rooms[ri];
                        if (!T(G, x, y - 1)) r->angle = 180;
                        else if (!T(G, x - 1, y)) r->angle = 90;
                        else if (!T(G, x + 1, y)) r->angle = 270;
                    }
                    (*id)++;
                    break;
                case 4:
                    id = &G->map_room_id[ROOM4];
                    if (*id < G->max_rooms && !MN(G, x, y)[0] && MR(G, ROOM4, *id)[0]) str_copy(MN(G, x, y), MR(G, ROOM4, *id), 32);
                    ri = create_room(G, zone, ROOM4, x, y, MN(G, x, y));
                    (*id)++;
                    break;
                }
            }
            if (ri >= 0) calc_extents(mt, &m->rooms[ri]);
        }
    }

    /* the room counts can come out one short (forced rooms near zone borders), which would leave the last
     * names of the list unplaced: make sure the exits exist by taking over generic dead ends */
    {
        static const char *const need[2] = { "gateaentrance", "exit1" };
        int k;
        for (k = 0; k < 2; k++) {
            int nt = map_template_find(mt, need[k]);
            if (nt < 0 || map_room_named(m, mt, need[k]) >= 0) continue;
            for (i = m->nrooms - 1; i >= 0; i--) {
                MapRoom *r = &m->rooms[i];
                const char *n = mt->t[r->tmpl].name;
                if (r->zone == 3 && mt->t[r->tmpl].shape == ROOM1 && (!strcmp(n, "endroom") || !strcmp(n, "endroom2"))) {
                    plat_log("map: %s placed in place of a dead end at %d,%d", need[k], r->cx, r->cz);
                    r->tmpl = nt;
                    calc_extents(mt, r);
                    break;
                }
            }
        }
    }
    for (i = 0; i < m->nrooms; i++) prevent_overlap(G, i);
    for (i = 0; i < m->nrooms; i++) {
        MapRoom *r = &m->rooms[i];
        r->angle = (int)wrap_angle((float)r->angle);
        calc_extents(mt, r);
        if (r->cx >= 0 && r->cz >= 0 && r->cx < MAP_MAX_SIZE + 4 && r->cz < MAP_MAX_SIZE + 4 && m->cell_room[r->cx][r->cz] < 0)
            m->cell_room[r->cx][r->cz] = (short)i;
        if (!strcmp(mt->t[r->tmpl].name, "start")) m->start_room = i;
    }

    /* doors between neighbouring cells */
    for (y = 0; y <= G->h; y++)
        for (x = 0; x <= G->w; x++) TSET(G, x, y, m1(T(G, x, y)));
    for (y = G->h; y >= 0; y--) {
        if (y < 7 - 1) zone = 3;
        else if (y < 13 - 1) zone = 2;
        else zone = 1;
        for (x = G->w; x >= 0; x--) {
            int ri, sh, a, spawn;
            MapRoom *r;
            if (T(G, x, y) <= 0) continue;
            temp2 = zone == 2 ? 2 : 0;
            ri = (x < MAP_MAX_SIZE + 4 && y < MAP_MAX_SIZE + 4) ? m->cell_room[x][y] : -1;
            if (ri < 0) continue;
            r = &m->rooms[ri];
            sh = mt->t[r->tmpl].shape;
            a = r->angle;
            switch (sh) {
            case ROOM1: spawn = a == 90; break;
            case ROOM2: spawn = a == 90 || a == 270; break;
            case ROOM2C: spawn = a == 0 || a == 90; break;
            case ROOM3: spawn = a == 0 || a == 180 || a == 90; break;
            default: spawn = 1; break;
            }
            if (spawn && x + 1 < G->w + 1 && T(G, x + 1, y) > 0)
                r->adj_door[0] = add_door(m, (float)x * MAP_SPACING + MAP_SPACING / 2.0f, (float)y * MAP_SPACING, 90, ri, temp2);
            switch (sh) {
            case ROOM1: spawn = a == 180; break;
            case ROOM2: spawn = a == 0 || a == 180; break;
            case ROOM2C: spawn = a == 180 || a == 90; break;
            case ROOM3: spawn = a == 180 || a == 90 || a == 270; break;
            default: spawn = 1; break;
            }
            if (spawn && y + 1 < G->h + 1 && T(G, x, y + 1) > 0)
                r->adj_door[3] = add_door(m, (float)x * MAP_SPACING, (float)y * MAP_SPACING + MAP_SPACING / 2.0f, 0, ri, temp2);
        }
    }
    /* neighbours */
    for (i = 0; i < m->nrooms; i++) {
        MapRoom *r = &m->rooms[i];
        int k;
        for (k = 0; k < m->nrooms; k++) {
            MapRoom *r2 = &m->rooms[k];
            if (k == i || r2->offgrid || r->offgrid) continue;
            if (r2->z == r->z) {
                if (r2->x == r->x + 8.0f) { r->adj[0] = k; if (r->adj_door[0] < 0) r->adj_door[0] = r2->adj_door[2]; }
                else if (r2->x == r->x - 8.0f) { r->adj[2] = k; if (r->adj_door[2] < 0) r->adj_door[2] = r2->adj_door[0]; }
            } else if (r2->x == r->x) {
                if (r2->z == r->z - 8.0f) { r->adj[1] = k; if (r->adj_door[1] < 0) r->adj_door[1] = r2->adj_door[3]; }
                else if (r2->z == r->z + 8.0f) { r->adj[3] = k; if (r->adj_door[3] < 0) r->adj_door[3] = r2->adj_door[1]; }
            }
        }
    }

    /* the areas the game keeps outside the grid; here placed clear of it in x/z instead of high above */
    m->gatea_room = map_add_free(m, mt, "gatea", -112.0f, 0.0f, 16.0f, 0, 3);
    m->pd_room = map_add_free(m, mt, "pocketdimension", (float)(G->w + 2) * MAP_SPACING, 0.0f, (float)(G->h + 2) * MAP_SPACING, 0, 0);
    if (intro) m->intro_room = map_add_free(m, mt, "173", -48.0f, 0.0f, (float)(G->h - 1) * MAP_SPACING, 0, 0);
    m->d1499_room = map_add_free(m, mt, "dimension1499", -112.0f, 800.0f, 100.0f, 0, 0);     /* (800 up, as in the game) */
    map_add_tunnels(m, mt);
    map_add_forest(m, mt);

    if (getenv("SCPV_MAPDBG")) {
        int k;
        for (k = 0; k < m->nrooms; k++)
            if (!m->rooms[k].offgrid) plat_log("room %d %s shape %d zone %d cell %d,%d", k, mt->t[m->rooms[k].tmpl].name, mt->t[m->rooms[k].tmpl].shape, m->rooms[k].zone, m->rooms[k].cx, m->rooms[k].cz);
        for (k = 0; k < 8; k++) plat_log("MapRoom 2C %d = %s", k, MR(G, ROOM2C, k));
    }
    free(G->map_room);
    free(G->map_name);
    plat_log("map \"%s\": %d rooms, %d doors (room1 %d/%d/%d room2 %d/%d/%d room2c %d/%d/%d room3 %d/%d/%d room4 %d/%d/%d)",
             seed, m->nrooms, m->ndoors, room1[0], room1[1], room1[2], room2[0], room2[1], room2[2], room2c[0], room2c[1],
             room2c[2], room3[0], room3[1], room3[2], room4[0], room4[1], room4[2]);
    return m->nrooms > 0 && m->start_room >= 0 ? 0 : -1;
}


/* ---------------------------------------------------- the maintenance tunnels */

#define MTG MT_GRID

static int mt_get(const signed char *g, int x, int y)
{
    if (x < 0 || y < 0 || x >= MTG || y >= MTG) return 0;
    return g[x + y * MTG];
}

/* the maze (UpdateEvents.bb "room2tunnel", e\room\grid = Null): a random walk of 100 cells, then each
 * cell's number of ways out, the generator room left of the first column, the two elevators */
static int mt_make_grid(signed char *g, int *first, int *last)
{
    int dir, ix, iy, count, i, maxx, can_retry;
    int fx = -1, fy = 0, lx = 0, ly = -1;
    memset(g, 0, MTG * MTG);
    dir = Rand(0, 1) << 1;
    ix = MTG / 2 + Rand(-2, 2);
    iy = MTG / 2 + Rand(-2, 2);
    g[ix + iy * MTG] = 1;
    if (dir == 2) g[(ix + 1) + iy * MTG] = 1;
    else g[(ix - 1) + iy * MTG] = 1;
    count = 2;
    while (count < 100) {
        int a = Rand(1, 5), b = Rand(1, 2), n = a << b;
        for (i = 1; i <= n; i++) {
            int ok = 1;
            switch (dir) {
            case 0: if (ix < MTG - 2 - (i % 2)) ix++; else ok = 0; break;
            case 1: if (iy < MTG - 2 - (i % 2)) iy++; else ok = 0; break;
            case 2: if (ix > 1 + (i % 2)) ix--; else ok = 0; break;
            default: if (iy > 1 + (i % 2)) iy--; else ok = 0; break;
            }
            if (!ok) break;
            if (g[ix + iy * MTG] == 0) { g[ix + iy * MTG] = 1; count++; }
        }
        dir += (Rand(0, 1) << 1) - 1;
        while (dir < 0) dir += 4;
        while (dir > 3) dir -= 4;
    }
    for (iy = 0; iy < MTG; iy++)
        for (ix = 0; ix < MTG; ix++)
            if (g[ix + iy * MTG] > 0)
                g[ix + iy * MTG] = (signed char)((mt_get(g, ix, iy + 1) > 0) + (mt_get(g, ix, iy - 1) > 0) +
                                                 (mt_get(g, ix + 1, iy) > 0) + (mt_get(g, ix - 1, iy) > 0));
    /* the generator: left of the first column with a way in that has room around it (maxX stops the
     * loop at that column; a column with places but no luck is tried again) */
    maxx = MTG - 1;
    can_retry = 0;
    for (ix = 0; ix <= maxx && ix < MTG - 1; ix++) {
        for (iy = 0; iy < MTG; iy++) {
            if (mt_get(g, ix + 1, iy) > 0) {
                maxx = ix;
                if (mt_get(g, ix + 1, iy + 1) < 3 && mt_get(g, ix + 1, iy - 1) < 3) {
                    can_retry = 1;
                    if (Rand(0, 1) == 1) {
                        g[ix + 1 + iy * MTG]++;
                        g[ix + iy * MTG] = 7;
                        can_retry = 0;
                        break;
                    }
                }
            }
        }
        if (can_retry) ix--;
    }
    /* the elevators: straight pieces with nothing much around them, the first and the last one */
    for (iy = 0; iy < MTG; iy++)
        for (ix = 0; ix < MTG; ix++) {
            int quiet;
            if (g[ix + iy * MTG] != 2) continue;
            if (!((mt_get(g, ix + 1, iy) > 0 && mt_get(g, ix - 1, iy) > 0) ||
                  (mt_get(g, ix, iy + 1) > 0 && mt_get(g, ix, iy - 1) > 0)))
                continue;
            quiet = mt_get(g, ix - 1, iy) < 3 && mt_get(g, ix + 1, iy) < 3 && mt_get(g, ix, iy - 1) < 3 &&
                    mt_get(g, ix, iy + 1) < 3 && mt_get(g, ix - 1, iy - 1) < 1 && mt_get(g, ix + 1, iy - 1) < 1 &&
                    mt_get(g, ix - 1, iy + 1) < 1;
            if (!quiet) continue;
            if (fx == -1 || fy == -1) { fx = ix; fy = iy; }
            lx = ix;
            ly = iy;
        }
    if (fx < 0 || ly < 0 || (fx == lx && fy == ly)) return -1;
    *first = fx + fy * MTG;
    *last = lx + ly * MTG;
    return 0;
}

int map_add_tunnels(Map *m, const MapTemplates *mt)
{
    static const char *const names[7] = { "mt1", "mt2", "mt2c", "mt3", "mt4", "mt_elevator", "mt_generator" };
    MapTunnels *T = &m->mt;
    signed char *g = T->grid;
    int tm[7], i, ix, iy, tries, saved = RndSeed(), room = -1;
    static const float cand[][2] = { { 24.0f, -90.0f }, { -90.0f, -90.0f }, { 230.0f, 24.0f }, { 24.0f, 250.0f },
                                     { -200.0f, 120.0f } };

    T->on = 0;
    for (i = 0; i < m->nrooms; i++)
        if (!strcmp(mt->t[m->rooms[i].tmpl].name, "room2tunnel")) { room = i; break; }
    if (room < 0) return -1;
    for (i = 0; i < 7; i++) {
        tm[i] = map_template_find(mt, names[i]);
        if (tm[i] < 0 || !mt->t[tm[i]].baked) return -1;
    }
    /* SeedRnd GenerateSeedNumber(RandomSeed); the game stops with "could not be generated" when the
     * elevators come out in the same place: here the next seed is tried */
    for (tries = 0; tries < 8; tries++) {
        SeedRnd(map_seed_number(m->seed) + tries);
        if (mt_make_grid(g, &T->first, &T->last) == 0) break;
    }
    if (tries == 8) { SeedRnd(saved); return -1; }

    /* the pieces and their turns (Rand for the straight ones and the crossings, in the game's order) */
    T->gen = -1;
    for (iy = 0; iy < MTG; iy++)
        for (ix = 0; ix < MTG; ix++) {
            int c = ix + iy * MTG, v = g[c], ia, ib, ic, id, a = 0;
            if (v <= 0) continue;
            ia = mt_get(g, ix, iy + 1); ib = mt_get(g, ix, iy - 1);
            ic = mt_get(g, ix + 1, iy); id = mt_get(g, ix - 1, iy);
            switch (v) {
            case 1:
            case 7:
                if (ic > 0) a = 1;
                else if (id > 0) a = 3;
                else if (ia > 0) a = 2;
                else a = 0;
                if (v == 7) T->gen = c;
                break;
            case 2:
                if (c == T->first || c == T->last) g[c] = 6;
                if (ic > 0 && id > 0) a = Rand(0, 1) * 2 + 1;
                else if (ia > 0 && ib > 0) a = Rand(0, 1) * 2;
                else {
                    g[c] = 8;                        /* a corner (mt2c) for now */
                    if (ia > 0 && ic > 0) a = 0;
                    else if (ia > 0 && id > 0) a = 1;
                    else if (ib > 0 && ic > 0) a = 3;
                    else a = 2;
                }
                if (c == T->first) g[c] = 5;
                break;
            case 3:
                if (ia > 0 && ic > 0 && id > 0) a = 1;
                else if (ib > 0 && ic > 0 && id > 0) a = 3;
                else if (ic > 0 && ia > 0 && ib > 0) a = 0;
                else a = 2;
                break;
            default:
                a = Rand(0, 3);
                break;
            }
            T->angle[c] = (unsigned char)a;
        }
    SeedRnd(saved);

    /* where it goes: well away from everything else */
    {
        int k, j;
        for (k = 0; k < (int)(sizeof(cand) / sizeof(cand[0])); k++) {
            float lo0 = cand[k][0] - 8.0f, hi0 = cand[k][0] + 2.0f * MTG + 8.0f;
            float lo2 = cand[k][1] - 8.0f, hi2 = cand[k][1] + 2.0f * MTG + 8.0f;
            int clash = 0;
            for (j = 0; j < m->nrooms && !clash; j++) {
                const MapRoom *r = &m->rooms[j];
                if (r->ext_max[0] + 25.0f > lo0 && r->ext_min[0] - 25.0f < hi0 && r->ext_max[2] + 25.0f > lo2 &&
                    r->ext_min[2] - 25.0f < hi2)
                    clash = 1;
            }
            if (!clash) break;
        }
        if (k == (int)(sizeof(cand) / sizeof(cand[0]))) return -1;
        T->ox = cand[k][0];
        T->oy = 0.0f;
        T->oz = cand[k][1];
    }

    T->room = room;
    T->first_room = m->nrooms;
    T->nrooms = 0;
    T->wmin[0] = T->wmin[1] = T->wmin[2] = 1e9f;
    T->wmax[0] = T->wmax[1] = T->wmax[2] = -1e9f;
    for (i = 0; i < MTG * MTG; i++) T->tile[i] = -1;
    for (iy = 0; iy < MTG; iy++)
        for (ix = 0; ix < MTG; ix++) {
            int c = ix + iy * MTG, v = g[c], piece, k;
            MapRoom *r;
            const MapTemplate *t;
            float ax, az, bx, bz;
            if (v <= 0) continue;
            if (m->nrooms >= MAP_MAX_ROOMS) break;
            piece = v == 8 ? 2 : (v == 7 ? 6 : (v >= 5 ? 5 : (v == 1 ? 0 : (v == 2 ? 1 : v))));
            if (v == 8) g[c] = 2;
            r = &m->rooms[m->nrooms];
            memset(r, 0, sizeof(*r));
            r->tmpl = tm[piece];
            r->cx = r->cz = -1000;
            r->zone = m->rooms[room].zone;
            r->angle = T->angle[c] * 90;
            r->offgrid = 1;
            r->x = T->ox + (float)ix * 2.0f;
            r->y = T->oy;
            r->z = T->oz + (float)iy * 2.0f;
            for (k = 0; k < 4; k++) { r->adj[k] = -1; r->adj_door[k] = -1; }
            t = &mt->t[r->tmpl];
            map_rotate(r->angle, t->bmin[0], t->bmin[2], &ax, &az);
            map_rotate(r->angle, t->bmax[0], t->bmax[2], &bx, &bz);
            r->ext_min[0] = minf(ax, bx) + r->x;
            r->ext_max[0] = maxf(ax, bx) + r->x;
            r->ext_min[2] = minf(az, bz) + r->z;
            r->ext_max[2] = maxf(az, bz) + r->z;
            r->ext_min[1] = t->bmin[1] + r->y;
            r->ext_max[1] = t->bmax[1] + r->y;
            for (k = 0; k < 3; k++) {
                if (r->ext_min[k] < T->wmin[k]) T->wmin[k] = r->ext_min[k];
                if (r->ext_max[k] > T->wmax[k]) T->wmax[k] = r->ext_max[k];
            }
            T->tile[c] = (short)m->nrooms;
            m->nrooms++;
            T->nrooms++;
        }
    /* r\Adjacent: the pieces next to each other */
    for (iy = 0; iy < MTG; iy++)
        for (ix = 0; ix < MTG; ix++) {
            int c = ix + iy * MTG;
            MapRoom *r;
            if (T->tile[c] < 0) continue;
            r = &m->rooms[T->tile[c]];
            if (ix + 1 < MTG) r->adj[0] = T->tile[c + 1];
            if (iy > 0) r->adj[1] = T->tile[c - MTG];
            if (ix > 0) r->adj[2] = T->tile[c - 1];
            if (iy + 1 < MTG) r->adj[3] = T->tile[c + MTG];
        }
    T->on = T->nrooms > 0;
    plat_log("map: maintenance tunnels, %d pieces at %.0f %.0f (elevators at cells %d %d, generator %d)", T->nrooms,
             T->ox, T->oz, T->first, T->last, T->gen);
    return T->on ? 0 : -1;
}

int map_tunnel_room_at(const Map *m, float x, float z)
{
    const MapTunnels *T = &m->mt;
    int ix, iy, best = -1, i;
    float bd = 1e9f;
    if (!T->on || x < T->wmin[0] - 0.5f || x > T->wmax[0] + 0.5f || z < T->wmin[2] - 0.5f || z > T->wmax[2] + 0.5f)
        return -1;
    ix = (int)floorf((x - T->ox) / 2.0f + 0.5f);
    iy = (int)floorf((z - T->oz) / 2.0f + 0.5f);
    if (ix >= 0 && iy >= 0 && ix < MTG && iy < MTG && T->tile[ix + iy * MTG] >= 0) return T->tile[ix + iy * MTG];
    /* the generator and the elevator cars reach past their cells */
    for (i = T->first_room; i < T->first_room + T->nrooms; i++) {
        const MapRoom *r = &m->rooms[i];
        float dx = x < r->ext_min[0] ? r->ext_min[0] - x : (x > r->ext_max[0] ? x - r->ext_max[0] : 0.0f);
        float dz = z < r->ext_min[2] ? r->ext_min[2] - z : (z > r->ext_max[2] ? z - r->ext_max[2] : 0.0f);
        float d = dx * dx + dz * dz;
        if (d < bd) { bd = d; best = i; }
    }
    return bd < 1.0f ? best : -1;
}


/* ------------------------------------------------------------- SCP-860-1's forest */

#define FG FOREST_GRID

static int fr_chance(int c) { return Rand(0, 100) <= c; }

static int fr_move(int dir, int x, int y, int retval)
{
    if (dir == 1) return retval == 0 ? x : y + 1;
    return retval == 0 ? x - 1 + dir : y;
}

static int fr_turn(int maxdev, int x, int centre, int dir, int retval)
{
    int dev = centre - x, deviated = 0;
    if ((dir == 0 && dev >= maxdev) || (dir == 2 && dev <= -maxdev)) {
        dir = (dir + 2) % 4;
        deviated = 1;
    }
    return retval == 0 ? dir : deviated;
}

static int fr_get(const signed char *g, int i) { return i >= 0 && i < FG * FG + 11 ? g[i] : 0; }
static void fr_set(signed char *g, int i, int v) { if (i >= 0 && i < FG * FG + 11) g[i] = (signed char)v; }

/* GenForestGrid */
static void fr_make_grid(signed char *g)
{
    int door1, door2, x, y, dir, deviated, new_y, temp_y, new_x, i, j;
    memset(g, 0, FG * FG + 11);
    door1 = Rand(3, 7);
    door2 = Rand(3, 7);
    g[door1] = 3;
    g[(FG - 1) * FG + door2] = 3;
    x = door2;
    y = 1;
    dir = 1;
    fr_set(g, (FG - 1 - y) * FG + x, 1);
    while (y < FG - 4) {
        if (dir == 1) {
            if (fr_chance(40)) {
                dir = 2 * Rand(0, 1);
                dir = fr_turn(3, x, 5, dir, 0);
                deviated = fr_turn(3, x, 5, dir, 1);
                if (deviated) fr_set(g, (FG - 1 - y) * FG + x, 1);
                x = fr_move(dir, x, y, 0);
                y = fr_move(dir, x, y, 1);
            }
        } else {
            int ch;
            dir = fr_turn(3, x, 5, dir, 0);
            deviated = fr_turn(3, x, 5, dir, 1);
            ch = fr_chance(27);                      /* (Or: both sides are worked out) */
            if (deviated || ch) dir = 1;
            x = fr_move(dir, x, y, 0);
            y = fr_move(dir, x, y, 1);
            if (dir == 1) {
                fr_set(g, (FG - 1 - y) * FG + x, 1);
                x = fr_move(dir, x, y, 0);
                y = fr_move(dir, x, y, 1);
            }
        }
        fr_set(g, (FG - 1 - y) * FG + x, 1);
    }
    dir = 1;
    while (y < FG - 2) {
        x = fr_move(dir, x, y, 0);
        y = fr_move(dir, x, y, 1);
        fr_set(g, (FG - 1 - y) * FG + x, 1);
    }
    if (x != door1) {
        dir = door1 > x ? 2 : 0;
        while (x != door1) {
            x = fr_move(dir, x, y, 0);
            y = fr_move(dir, x, y, 1);
            fr_set(g, (FG - 1 - y) * FG + x, 1);
        }
    }
    /* the branches: every 4 rows, off the left or right end of the path, up to 4 long */
    new_y = -3;
    while (new_y < FG - 6) {
        new_y += 4;
        temp_y = new_y;
        new_x = 0;
        if (fr_chance(65)) {
            int type = -1, pos, left = FG, right = 0, n;
            if (fr_chance(0)) type = -2;              /* (cobble_chance: never set) */
            pos = 2 * Rand(0, 1);
            for (i = 0; i <= FG; i++)
                if (fr_get(g, (FG - 1 - new_y) * FG + i) == 1) {
                    if (i < left) left = i;
                    if (i > right) right = i;
                }
            new_x = pos == 0 ? left - 1 : right + 1;
            if ((temp_y != 0 && fr_get(g, (FG - 1 - temp_y + 1) * FG + new_x) == 1) ||
                fr_get(g, (FG - 1 - temp_y - 1) * FG + new_x) == 1)
                break;
            fr_set(g, (FG - 1 - temp_y) * FG + new_x, type);
            new_x = pos == 0 ? left - 2 : right + 2;
            fr_set(g, (FG - 1 - temp_y) * FG + new_x, type);
            i = 2;
            while (i < 4) {
                i++;
                if (fr_chance(18)) break;
                if (Rand(0, 3) == 0) new_x += pos == 0 ? -1 : 1;
                else temp_y++;
                n = (FG - 1 - temp_y + 1) * FG + new_x;
                if (n < FG - 1 && temp_y != 0 && fr_get(g, n) == 1) break;
                n = (FG - 1 - temp_y - 1) * FG + new_x;
                if (n > 0 && fr_get(g, n) == 1) break;
                fr_set(g, (FG - 1 - temp_y) * FG + new_x, type);
                if (temp_y >= FG - 2) break;
            }
        }
    }
    for (i = 0; i < FG; i++)
        for (j = 0; j < FG; j++)
            if (g[i * FG + j] < 0) g[i * FG + j] = 1;
}

static int fr_room(Map *m, int tmpl, float x, float y, float z, int angle, int zone, const MapTemplates *mt)
{
    MapRoom *r;
    const MapTemplate *t = &mt->t[tmpl];
    float ax, az, bx, bz;
    int k;
    if (m->nrooms >= MAP_MAX_ROOMS) return -1;
    r = &m->rooms[m->nrooms];
    memset(r, 0, sizeof(*r));
    r->tmpl = tmpl;
    r->cx = r->cz = -1000;
    r->zone = zone;
    r->angle = angle;
    r->offgrid = 1;
    r->x = x;
    r->y = y;
    r->z = z;
    for (k = 0; k < 4; k++) { r->adj[k] = -1; r->adj_door[k] = -1; }
    map_rotate(angle, t->bmin[0], t->bmin[2], &ax, &az);
    map_rotate(angle, t->bmax[0], t->bmax[2], &bx, &bz);
    r->ext_min[0] = minf(ax, bx) + x;
    r->ext_max[0] = maxf(ax, bx) + x;
    r->ext_min[2] = minf(az, bz) + z;
    r->ext_max[2] = maxf(az, bz) + z;
    r->ext_min[1] = t->bmin[1] + y;
    r->ext_max[1] = t->bmax[1] + y;
    for (k = 0; k < 3; k++) {
        if (r->ext_min[k] < m->fr.wmin[k]) m->fr.wmin[k] = r->ext_min[k];
        if (r->ext_max[k] > m->fr.wmax[k]) m->fr.wmax[k] = r->ext_max[k];
    }
    m->fr.nrooms++;
    return m->nrooms++;
}

int map_add_forest(Map *m, const MapTemplates *mt)
{
    static const char *const names[6] = { "forest1", "forest2", "forest2c", "forest3", "forest4", "forestwall" };
    static const float cand[][2] = { { 400.0f, 0.0f }, { 400.0f, 200.0f }, { -400.0f, 0.0f }, { 0.0f, -400.0f } };
    MapForest *F = &m->fr;
    signed char *g = F->grid;
    int tm[6], i, k, tx, ty, room = -1, saved = RndSeed(), zone;
    F->on = 0;
    for (i = 0; i < m->nrooms; i++)
        if (!strcmp(mt->t[m->rooms[i].tmpl].name, "room860")) { room = i; break; }
    if (room < 0) return -1;
    for (i = 0; i < 6; i++) {
        tm[i] = map_template_find(mt, names[i]);
        if (tm[i] < 0 || !mt->t[tm[i]].baked) return -1;
    }
    SeedRnd(map_seed_number(m->seed) + 860);
    fr_make_grid(g);
    SeedRnd(saved);

    /* where it goes */
    for (k = 0; k < (int)(sizeof(cand) / sizeof(cand[0])); k++) {
        float lo0 = cand[k][0] - 10.0f, hi0 = cand[k][0] + FOREST_TILE * FG + 10.0f;
        float lo2 = cand[k][1] - 10.0f, hi2 = cand[k][1] + FOREST_TILE * FG + 10.0f;
        int clash = 0, j;
        for (j = 0; j < m->nrooms && !clash; j++) {
            const MapRoom *r = &m->rooms[j];
            if (r->ext_max[0] + 30.0f > lo0 && r->ext_min[0] - 30.0f < hi0 && r->ext_max[2] + 30.0f > lo2 &&
                r->ext_min[2] - 30.0f < hi2)
                clash = 1;
        }
        if (!clash) break;
    }
    if (k == (int)(sizeof(cand) / sizeof(cand[0]))) return -1;
    F->room = room;
    F->ox = cand[k][0];
    F->oy = 0.0f;
    F->oz = cand[k][1];
    F->first_room = m->nrooms;
    F->nrooms = 0;
    F->wall[0] = F->wall[1] = -1;
    F->wmin[0] = F->wmin[1] = F->wmin[2] = 1e9f;
    F->wmax[0] = F->wmax[1] = F->wmax[2] = -1e9f;
    for (i = 0; i < FG * FG; i++) F->tile[i] = -1;
    zone = m->rooms[room].zone;

    /* PlaceForest: the tiles, turned to fit the path */
    for (tx = 1; tx < FG; tx++)
        for (ty = 1; ty < FG; ty++) {
            int c = ty * FG + tx, type = 0, angle = 0, shape;
            int up, down, left, right;
            if (g[c] != 1) continue;
            right = tx + 1 < FG && g[c + 1] > 0;
            left = tx - 1 >= 0 && g[c - 1] > 0;
            up = ty + 1 < FG && g[c + FG] > 0;
            down = ty - 1 >= 0 && g[c - FG] > 0;
            type = right + left + up + down;
            switch (type) {
            case 1:
                shape = 0;
                if (up) angle = 180;
                else if (left) angle = 270;
                else if (right) angle = 90;
                break;
            case 2:
                if (down && up) shape = 1;
                else if (right && left) { shape = 1; angle = 90; }
                else {
                    shape = 2;
                    if (left && up) angle = 180;
                    else if (right && down) angle = 0;
                    else if (left && down) angle = 270;
                    else angle = 90;
                }
                break;
            case 3:
                shape = 3;
                if (!down) angle = 180;
                else if (!left) angle = 90;
                else if (!right) angle = 270;
                break;
            case 4: shape = 4; break;
            default: continue;
            }
            F->tile[c] = (short)fr_room(m, tm[shape], F->ox + tx * FOREST_TILE, F->oy, F->oz + ty * FOREST_TILE, angle, zone, mt);
        }
    /* the walls with the doors */
    for (i = 0; i < 2; i++) {
        ty = (FG - 1) * i;
        for (tx = 1; tx < FG; tx++)
            if (g[ty * FG + tx] == 3)
                F->wall[i] = fr_room(m, tm[5], F->ox + tx * FOREST_TILE, F->oy,
                                     F->oz + ty * FOREST_TILE + FOREST_TILE / 2.0f - FOREST_TILE * i, 180 * i, zone, mt);
    }
    /* r\Adjacent: the tiles next to each other */
    for (ty = 0; ty < FG; ty++)
        for (tx = 0; tx < FG; tx++) {
            int c = ty * FG + tx;
            MapRoom *r;
            if (F->tile[c] < 0) continue;
            r = &m->rooms[F->tile[c]];
            if (tx + 1 < FG) r->adj[0] = F->tile[c + 1];
            if (ty > 0) r->adj[1] = F->tile[c - FG];
            if (tx > 0) r->adj[2] = F->tile[c - 1];
            if (ty + 1 < FG) r->adj[3] = F->tile[c + FG];
        }
    F->on = F->nrooms > 2 && F->wall[0] >= 0 && F->wall[1] >= 0;
    if (getenv("SCPV_MAPDBG"))
        for (ty = FG - 1; ty >= 0; ty--) {
            char line[FG + 1];
            for (tx = 0; tx < FG; tx++) line[tx] = g[ty * FG + tx] ? (char)('0' + g[ty * FG + tx]) : '.';
            line[FG] = 0;
            printf("forest %d %s\n", ty, line);
        }
    plat_log("map: SCP-860-1's forest, %d pieces at %.0f %.0f", F->nrooms, F->ox, F->oz);
    return F->on ? 0 : -1;
}

int map_forest_room_at(const Map *m, float x, float z)
{
    const MapForest *F = &m->fr;
    int tx, ty, i, best = -1;
    float bd = 1e9f;
    if (!F->on || x < F->wmin[0] - 1.0f || x > F->wmax[0] + 1.0f || z < F->wmin[2] - 1.0f || z > F->wmax[2] + 1.0f)
        return -1;
    tx = (int)floorf((x - F->ox) / FOREST_TILE + 0.5f);
    ty = (int)floorf((z - F->oz) / FOREST_TILE + 0.5f);
    if (tx >= 0 && ty >= 0 && tx < FG && ty < FG && F->tile[ty * FG + tx] >= 0) return F->tile[ty * FG + tx];
    for (i = F->first_room; i < F->first_room + F->nrooms; i++) {
        const MapRoom *r = &m->rooms[i];
        float dx = x < r->ext_min[0] ? r->ext_min[0] - x : (x > r->ext_max[0] ? x - r->ext_max[0] : 0.0f);
        float dz = z < r->ext_min[2] ? r->ext_min[2] - z : (z > r->ext_max[2] ? z - r->ext_max[2] : 0.0f);
        float d = dx * dx + dz * dz;
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

int map_offgrid_room_at(const Map *m, float x, float z)
{
    int r = map_tunnel_room_at(m, x, z);
    return r >= 0 ? r : map_forest_room_at(m, x, z);
}
