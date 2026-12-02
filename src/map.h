/* Facility layout: CreateMap() from MapSystem.bb, plus the areas the game places outside the grid. */
#ifndef MAP_H_
#define MAP_H_

#define MAP_MAX_SIZE   24        /* the game's map size is 18 */
#define MAP_MAX_ROOMS  1024
#define MAP_MAX_DOORS  1024
#define MAP_SPACING    8.0f

enum { SHAPE_NONE = 0, ROOM1 = 1, ROOM2 = 2, ROOM2C = 3, ROOM3 = 4, ROOM4 = 5 };

typedef struct {
    char name[32];
    int shape;
    int zone[5];
    int commonness;
    int no_overlap;              /* DisableOverlapCheck */
    int baked;
    float bmin[3], bmax[3];      /* unrotated extents (world units) */
    int nexits;
    float exits[4][4];
    char descr[160];
} MapTemplate;

typedef struct {
    MapTemplate *t;
    int count;
} MapTemplates;

typedef struct {
    int tmpl;
    int cx, cz;                  /* grid cell (on-grid rooms); off-grid rooms: -1000 */
    float x, y, z;               /* world position of the room origin */
    int angle;                   /* 0, 90, 180, 270 (Blitz yaw) */
    int zone;                    /* 1 light, 2 heavy, 3 entrance, 0 special */
    float ext_min[3], ext_max[3];
    int adj[4];                  /* +x, -z, -x, +z neighbours (room index or -1) */
    int adj_door[4];             /* door index or -1 */
    int offgrid;
} MapRoom;

typedef struct {
    float x, y, z;
    int angle;                   /* 0: door plane along X (between z cells), 90: along Z */
    int room;
    int open;
    int big;                     /* 0 standard, 1 containment, 2 heavy */
    int autoclose;
} MapDoor;

/* the maintenance tunnels (room2tunnel's event): a 19 x 19 maze of pieces 2 units apart, off the grid */
#define MT_GRID 19
typedef struct {
    int on;
    int room;                    /* room2tunnel */
    int first_room, nrooms;
    float ox, oy, oz;
    signed char grid[MT_GRID * MT_GRID];
    unsigned char angle[MT_GRID * MT_GRID];
    short tile[MT_GRID * MT_GRID];
    int first, last, gen;
    float wmin[3], wmax[3];
} MapTunnels;

#define FOREST_GRID 10
#define FOREST_TILE 12.0f
typedef struct {
    int on;
    int room;                    /* room860 */
    int first_room, nrooms;
    float ox, oy, oz;
    signed char grid[FOREST_GRID * FOREST_GRID + 11];
    short tile[FOREST_GRID * FOREST_GRID];
    int wall[2];
    float wmin[3], wmax[3];
} MapForest;

typedef struct {
    int size;
    char seed[32];
    unsigned char temp[MAP_MAX_SIZE + 4][MAP_MAX_SIZE + 4];
    short cell_room[MAP_MAX_SIZE + 4][MAP_MAX_SIZE + 4];
    int nrooms;
    MapRoom rooms[MAP_MAX_ROOMS];
    int ndoors;
    MapDoor doors[MAP_MAX_DOORS];
    int start_room, pd_room, intro_room, gatea_room, d1499_room;
    MapTunnels mt;
    MapForest fr;
} Map;

int map_templates_load(MapTemplates *mt);
void map_templates_free(MapTemplates *mt);
int map_template_find(const MapTemplates *mt, const char *name);

int map_generate(Map *m, const MapTemplates *mt, const char *seed, int size, int intro);
int map_seed_number(const char *seed);
/* adds a room outside the grid at a world position; returns its index */
int map_add_free(Map *m, const MapTemplates *mt, const char *name, float x, float y, float z, int angle, int zone);
int map_room_named(const Map *m, const MapTemplates *mt, const char *name);   /* first room of a template */
void map_rotate(int angle, float x, float z, float *ox, float *oz);
void map_room_local_to_world(const MapRoom *r, float lx, float ly, float lz, float *wx, float *wy, float *wz);
/* random seed text like the game's (letters and digits) */
void map_random_seed(char *out, int len);
int map_add_tunnels(Map *m, const MapTemplates *mt);
int map_tunnel_room_at(const Map *m, float x, float z);
int map_add_forest(Map *m, const MapTemplates *mt);
int map_forest_room_at(const Map *m, float x, float z);
int map_offgrid_room_at(const Map *m, float x, float z);

#endif
