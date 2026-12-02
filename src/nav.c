/* Waypoint graph for NPC paths (data/roomnav.txt: room|x,y,z,tag;...|a-b;...), rooms joined at their exits. */
#include "nav.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game.h"

typedef struct {
    vec3 p;
    int room;
    char kind;                   /* 'w' waypoint, 'e' exit, 'd' door */
    int door;                    /* world door for 'd' nodes */
    int first, count;            /* edges */
} NavNode;

static NavNode *g_nodes;
static int g_nn;
static int *g_edges;
static int g_ne, g_cap_e;

typedef struct { int a, b; } Pair;

void nav_free(void)
{
    free(g_nodes);
    free(g_edges);
    g_nodes = NULL;
    g_edges = NULL;
    g_nn = g_ne = g_cap_e = 0;
}

int nav_build(World *w)
{
    char path[600], *buf;
    size_t size;
    Pair *pairs = NULL;
    int np = 0, cap_p = 0, cap_n = 0, ri, i, j;
    nav_free();
    buf = (char *)file_read_all(data_path(path, sizeof(path), "roomnav.txt"), &size);
    if (!buf) return -1;
    for (ri = 0; ri < w->nrooms; ri++) {
        const char *l = table_find(buf, world_room_name(w, ri));
        int base = g_nn;
        char line[4096], *wp, *ed;
        size_t len;
        if (!l) continue;
        len = strcspn(l, "\n\r");
        if (len >= sizeof(line)) len = sizeof(line) - 1;
        memcpy(line, l, len);
        line[len] = 0;
        wp = line;
        ed = strchr(line, '|');
        if (ed) *ed++ = 0;
        while (wp && *wp) {
            float x, y, z;
            char tag[8];
            if (sscanf(wp, "%f,%f,%f,%7[^;]", &x, &y, &z, tag) == 4) {
                NavNode *n;
                if (g_nn == cap_n) { cap_n = cap_n ? cap_n * 2 : 1024; g_nodes = (NavNode *)realloc(g_nodes, sizeof(NavNode) * (size_t)cap_n); }
                n = &g_nodes[g_nn++];
                memset(n, 0, sizeof(*n));
                n->p = world_room_point(w, ri, x, y, z);
                n->room = ri;
                n->kind = tag[0];
                n->door = -1;
                /* (the exits too: the doors between rooms stand there) */
                if (n->kind == 'd' || n->kind == 'e') n->door = world_door_near(w, n->p, 0.6f);
            }
            wp = strchr(wp, ';');
            if (wp) wp++;
        }
        while (ed && *ed) {
            int a, b;
            if (sscanf(ed, "%d-%d", &a, &b) == 2 && base + a < g_nn && base + b < g_nn) {
                if (np + 2 > cap_p) { cap_p = cap_p ? cap_p * 2 : 4096; pairs = (Pair *)realloc(pairs, sizeof(Pair) * (size_t)cap_p); }
                pairs[np].a = base + a; pairs[np].b = base + b; np++;
                pairs[np].a = base + b; pairs[np].b = base + a; np++;
            }
            ed = strchr(ed, ';');
            if (ed) ed++;
        }
    }
    free(buf);
    /* rooms meet at their exits (and at the doors between them) */
    for (i = 0; i < g_nn; i++) {
        if (g_nodes[i].kind != 'e' && g_nodes[i].kind != 'd') continue;
        for (j = i + 1; j < g_nn; j++) {
            if (g_nodes[j].room == g_nodes[i].room || (g_nodes[j].kind != 'e' && g_nodes[j].kind != 'd')) continue;
            if (v3dist(g_nodes[i].p, g_nodes[j].p) < 0.7f) {
                if (np + 2 > cap_p) { cap_p = cap_p ? cap_p * 2 : 4096; pairs = (Pair *)realloc(pairs, sizeof(Pair) * (size_t)cap_p); }
                pairs[np].a = i; pairs[np].b = j; np++;
                pairs[np].a = j; pairs[np].b = i; np++;
            }
        }
    }
    /* edges grouped by node */
    g_edges = (int *)malloc(sizeof(int) * (size_t)(np + 1));
    for (i = 0; i < g_nn; i++) g_nodes[i].count = 0;
    for (i = 0; i < np; i++) g_nodes[pairs[i].a].count++;
    {
        int acc = 0;
        for (i = 0; i < g_nn; i++) { g_nodes[i].first = acc; acc += g_nodes[i].count; g_nodes[i].count = 0; }
    }
    for (i = 0; i < np; i++) {
        NavNode *n = &g_nodes[pairs[i].a];
        g_edges[n->first + n->count++] = pairs[i].b;
    }
    g_ne = np;
    free(pairs);
    plat_log("nav: %d waypoints, %d links", g_nn, g_ne / 2);
    return 0;
}

int nav_nearest(vec3 p, float maxd)
{
    int i, best = -1;
    float bd = maxd;
    for (i = 0; i < g_nn; i++) {
        float d = v3dist(p, g_nodes[i].p);
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

vec3 nav_pos(int node) { return node >= 0 && node < g_nn ? g_nodes[node].p : v3(0, 0, 0); }
int nav_count(void) { return g_nn; }
int nav_door(int node) { return node >= 0 && node < g_nn ? g_nodes[node].door : -1; }
int nav_room(int node) { return node >= 0 && node < g_nn ? g_nodes[node].room : -1; }
int nav_links(int node, int *out, int max)
{
    int i, n = 0;
    if (node < 0 || node >= g_nn) return 0;
    for (i = 0; i < g_nodes[node].count && n < max; i++) out[n++] = g_edges[g_nodes[node].first + i];
    return n;
}

/* A* over the waypoints; doors: closed locked doors block (open_doors: 1 NPCs that open them, 2 ones that
 * break any door open (SCP-096)) */
int nav_find(vec3 from, vec3 to, int *out, int max, int open_doors)
{
    static float *g = NULL, *f = NULL;
    static int *prev = NULL, *open = NULL;
    static unsigned char *closed = NULL;
    static int cap = 0;
    int s = nav_nearest(from, 6.0f), t = nav_nearest(to, 6.0f), nopen = 0, i, n = 0;
    if (s < 0 || t < 0) return 0;
    if (cap < g_nn) {
        cap = g_nn;
        g = (float *)realloc(g, sizeof(float) * (size_t)cap);
        f = (float *)realloc(f, sizeof(float) * (size_t)cap);
        prev = (int *)realloc(prev, sizeof(int) * (size_t)cap);
        open = (int *)realloc(open, sizeof(int) * (size_t)cap);
        closed = (unsigned char *)realloc(closed, (size_t)cap);
    }
    for (i = 0; i < g_nn; i++) { g[i] = 1e30f; prev[i] = -1; closed[i] = 0; }
    g[s] = 0;
    f[s] = v3dist(nav_pos(s), nav_pos(t));
    open[nopen++] = s;
    while (nopen) {
        int bi = 0, cur, k;
        for (k = 1; k < nopen; k++)
            if (f[open[k]] < f[open[bi]]) bi = k;
        cur = open[bi];
        open[bi] = open[--nopen];
        if (cur == t) break;
        if (closed[cur]) continue;
        closed[cur] = 1;
        for (k = 0; k < g_nodes[cur].count; k++) {
            int nb = g_edges[g_nodes[cur].first + k];
            float ng;
            if (closed[nb]) continue;
            if (g_nodes[nb].door >= 0) {
                const WDoor *d = &G.w->doors[g_nodes[nb].door];
                if (!d->open && open_doors < 2 && (d->locked || !open_doors || d->keycard || d->code[0])) continue;
            }
            ng = g[cur] + v3dist(g_nodes[cur].p, g_nodes[nb].p);
            if (ng < g[nb]) {
                g[nb] = ng;
                f[nb] = ng + v3dist(g_nodes[nb].p, g_nodes[t].p);
                prev[nb] = cur;
                if (nopen < cap) open[nopen++] = nb;
            }
        }
    }
    if (prev[t] < 0 && t != s) return 0;
    {
        /* (longer than max: the first max nodes, from the start) */
        int c = t, len = 0;
        while (c >= 0) { len++; c = prev[c]; }
        c = t;
        for (i = len - 1; i >= 0 && c >= 0; i--) { if (i < max) out[i] = c; c = prev[c]; }
        n = len < max ? len : max;
    }
    return n;
}
