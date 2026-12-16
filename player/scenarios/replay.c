#include "scene_data.h"
#include "tuning.h"
#include "profile.h"
#include <stdlib.h>
#include <string.h>

/* 30 Hz normalized spectrum on stdin. Zero ambient speed isolates the sound
 * response. Poses are sampled in reference pixels, independent of readback. */
int main(int argc, char **argv) {
    bool film = argc > 1 && !strcmp(argv[1], "film");
    gw_frame frame = gw_demo_sample(.36, 0, false, false);
    gw_material m = GW_DEFAULT_MATERIAL;
    m.motion = 0;
    if (argc > 2) {
        m.response = (float)strtod(argv[2], NULL);
    }
    if (film) {
        SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "offscreen", SDL_HINT_OVERRIDE);
        if (!SDL_Init(SDL_INIT_VIDEO)) {
            return 1;
        }
    }
    gw_view *view = film ? gw_open(NULL, GW_GLASS, false, false) : NULL;
    if (film && (!view || strcmp(gw_driver(view), "vulkan"))) {
        return 1;
    }
    if (view) {
        gw_tune(view, &m, false);
    }
    gw_viscous wave = {0};
    gw_input idle = gw_demo_idle_input();
    gw_layout l;
    gw_layout_build(&l, &frame, 1672, 941, GW_GLASS, false);
    enum { W = 1152, H = 648 };
    uint8_t *bytes = film ? malloc(W * H * 4) : NULL;
    if (film && !bytes) {
        return 1;
    }
    int n = 0;
    while (scanf("%f", &frame.bands[0]) == 1) {
        for (int i = 1; i < GW_BANDS; i++) {
            if (scanf("%f", &frame.bands[i]) != 1) {
                return 1;
            }
        }
        for (int step = 0; step < 2; step++, n++) {
            if (film) {
                frame.elapsed = 98. + n / 60.;
                if (!gw_draw(view, &frame, W, H, n / 60., bytes) || fwrite(bytes, 1, W * H * 4, stdout) != W * H * 4) {
                    return 1;
                }
            } else {
                if (n) {
                    gw_viscous_step(&wave, 1. / 60., frame.bands);
                }
                gw_uniforms u;
                gw_uniforms_tuned(&u, &l, &frame, &idle, GW_GLASS, false, 0, &wave, &m);
                for (int j = 0; j < GW_FINS; j++) {
                    printf("%.5f%c", u.fins[0][j][0], j == GW_FINS - 1 ? '\n' : ' ');
                }
            }
        }
    }
    free(bytes);
    gw_close(view);
    if (film) {
        SDL_Quit();
    }
    return n ? 0 : 1;
}
