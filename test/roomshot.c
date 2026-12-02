/* test: renders one room from a point and saves a PNG */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/gfx.h"
#include "../src/room.h"
#include "stb_image_write.h"
int main(int argc, char **argv)
{
    int w, h; Room r; Input in; memset(&in, 0, sizeof(in));
    const char *id = argc > 1 ? argv[1] : "room2";
    float x = argc > 2 ? atof(argv[2]) : 0, y = argc > 3 ? atof(argv[3]) : 1.0f, z = argc > 4 ? atof(argv[4]) : -3.0f;
    float yaw = argc > 5 ? atof(argv[5]) : 0, pitch = argc > 6 ? atof(argv[6]) : 0;
    plat_init(&w, &h); gfx_init(w, h);
    if (room_read(&r, id)) return 1;
    room_upload(&r);
    printf("room %s: %u batches, gpu %zu KB, tex %zu KB\n", id, r.hdr.num_batches, r.gpu_bytes / 1024, g_tex_bytes / 1024);
    for (int f = 0; f < 3; f++) {
        plat_poll(&in);
        glClearColor(0.1f, 0, 0.1f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glEnable(GL_CULL_FACE); glCullFace(GL_BACK); glFrontFace(GL_CW);
        g_cam.fog_near = 0.5f; g_cam.fog_far = 12.0f;
        gfx_camera(v3(x, y, z), pitch, yaw, 0, 74, 0.05f, 20.0f);
        g_draw_stats.draws = 0;
        room_draw(&r, v3(0, 0, 0), 0, 0, 0);
        room_draw(&r, v3(0, 0, 0), 0, 1, 0);
        if (f == 2) {
            unsigned char *px = malloc(w * h * 4);
            glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
            stbi_flip_vertically_on_write(1);
            stbi_write_png("roomshot.png", w, h, 4, px, w * 4);
            printf("draws %d tris %d\n", g_draw_stats.draws, g_draw_stats.tris);
        }
        plat_swap();
    }
    return 0;
}
