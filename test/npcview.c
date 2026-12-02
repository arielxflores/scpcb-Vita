/* renders every animated model from the front and the side at a frame, raw (no scale) fitted to its bounds */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/gfx.h"
#include "../src/model.h"
#include "../src/room.h"
#include "stb_image_write.h"
int main(int argc, char **argv)
{
    int w, h, i; Input in; memset(&in, 0, sizeof(in));
    plat_init(&w, &h); gfx_init(w, h); font_init();
    for (i = 1; i < argc; i++) {
        char name[64]; float frame = 0; AnimModel *m;
        sscanf(argv[i], "%63[^:]:%f", name, &frame);
        m = anim_get(name);
        if (!m) continue;
        for (int pass = 0; pass < 3; pass++) {
            plat_poll(&in);
            glClearColor(0.2f, 0.2f, 0.3f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDisable(GL_CULL_FACE);
            float cx = (m->bmin[0]+m->bmax[0])/2, cy=(m->bmin[1]+m->bmax[1])/2, cz=(m->bmin[2]+m->bmax[2])/2;
            float r = fmaxf(fmaxf(m->bmax[0]-m->bmin[0], m->bmax[1]-m->bmin[1]), m->bmax[2]-m->bmin[2]);
            if (r < 0.01f) r = 2;
            g_cam.fog_near = 1000; g_cam.fog_far = 2000;
            /* pass 0: look along +z, 1: along -x, 2: down along -y */
            vec3 eye = pass == 0 ? v3(cx, cy, cz - r * 1.6f) : (pass == 1 ? v3(cx + r * 1.6f, cy, cz) : v3(cx, cy + r * 1.6f, cz));
            float yaw = pass == 1 ? 90 : 0, pitch = pass == 2 ? 89.9f : 0;
            gfx_camera(eye, pitch, yaw, 0, 60, r * 0.05f, r * 5);
            ModelLight l; model_light_flat(&l, 1.0f);
            mat4 xf = m4_identity();
            anim_draw(m, frame, &xf, &l);
            ui_begin(); char buf[128]; snprintf(buf, sizeof(buf), "%s f%.0f view %s  (x right in view 0)", name, frame, pass==0?"+z":pass==1?"-x":"-y"); text_draw(FONT_MED, 10, 10, buf, COL_WHITE, 0); ui_end();
            unsigned char *px = malloc(w*h*4); glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,px);
            char out[256]; snprintf(out, sizeof(out), "%s_%d.png", name, pass);
            stbi_flip_vertically_on_write(1); stbi_write_png(out, w, h, 4, px, w*4); free(px);
            plat_swap();
        }
    }
    return 0;
}
