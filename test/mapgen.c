#include <stdio.h>
#include <string.h>
#include "../src/map.h"
#include "../src/util.h"
#include "../src/plat.h"
static Map m;
int main(int argc, char **argv) {
    MapTemplates mt; int x, y, i;
    if (map_templates_load(&mt)) { printf("no templates\n"); return 1; }
    map_generate(&m, &mt, argc > 1 ? argv[1] : "hello", 18, 1);
    for (y = 0; y <= 18; y++) { for (x = 0; x <= 18; x++) { int r = m.cell_room[x][y]; putchar(r < 0 ? '.' : "0123456"[mt.t[m.rooms[r].tmpl].shape]); } putchar('\n'); }
    for (i = 0; i < m.nrooms; i++) printf("%s(%d,%d a%d z%d) ", mt.t[m.rooms[i].tmpl].name, m.rooms[i].cx, m.rooms[i].cz, m.rooms[i].angle, m.rooms[i].zone);
    printf("\ndoors %d start %d\n", m.ndoors, m.start_room);
    return 0;
}
