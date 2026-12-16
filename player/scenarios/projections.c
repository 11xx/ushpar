#include "gw_snapshot.h"
#include "scene_data.h"
#include <stdlib.h>
#include <string.h>

/* Two independently clipped RGBA targets in a synthetic 896 x 432 host. */
enum { WIDTH = 896, HEIGHT = 432, FRAMES = 60 };
static uint8_t canvas[HEIGHT][WIDTH][4], target[HEIGHT * WIDTH * 4];

static bool compose(gw_view *view, gw_viewport p, int x, int y) {
    if (x < 0 || x + p.width > WIDTH || y < 0 || y + p.height > HEIGHT || !gw_stage(view, target)) {
        return false;
    }
    for (int row = 0; row < p.height; ++row) {
        memcpy(canvas[y + row][x], target + (size_t)row * p.width * 4, p.width * 4);
    }
    return true;
}

static bool film(gw_scene *scene, gw_view *fixed, gw_view *moving) {
    const gw_viewport inset = {.placement = GW_INSET, .width = 248, .height = 400, .scale = 1, .visible = true};
    static const gw_viewport stops[] = {
        {.placement = GW_DOCK, .width = 400, .height = 156, .scale = 1, .visible = true},
        {.placement = GW_INSET, .width = 448, .height = 272, .scale = 1, .visible = true},
        {.placement = GW_FULL, .width = 600, .height = 336, .scale = 1, .visible = true},
        {.placement = GW_FOCUS_VIEW, .width = 600, .height = 400, .scale = 1, .visible = true},
    };
    if (!gw_place(fixed, inset)) {
        return false;
    }
    for (int i = 0; i < FRAMES; i++) {
        double now = i / 15.;
        int j = i / 15;
        gw_viewport p = stops[j];
        if (j > 0) {
            double u = fmin(1, (i % 15) / 9.);
            u = u * u * (3 - 2 * u);
            p.width = lround(stops[j - 1].width * (1 - u) + p.width * u);
            p.height = lround(stops[j - 1].height * (1 - u) + p.height * u);
        }
        gw_frame f = gw_demo_sample(.37 + now / 272., 0, false, false);
        gw_demo_pulse(&f, now);
        gw_tick tick = {.sequence = i + 1, .owner = 1, .now_sec = now};
        if (!gw_place(moving, p) || !gw_scene_tick(scene, tick, &f)) {
            return false;
        }
        for (int y = 0; y < HEIGHT; y++) {
            for (int x = 0; x < WIDTH; x++) {
                memcpy(canvas[y][x], "\x09\x0c\x13\xff", 4);
            }
        }
        if (!compose(fixed, inset, 16, 16) || !compose(moving, p, 580 - p.width / 2, HEIGHT - 16 - p.height)) {
            return false;
        }
        bool sent = fwrite(canvas, 1, sizeof canvas, stdout) == sizeof canvas && !fflush(stdout);
        if (!gw_finish(fixed, sent) || !gw_finish(moving, sent) || !sent) {
            return false;
        }
        if (i % 15 == 14) {
            gw_sample m;
            if (!gw_scene_sample(scene, &m) || gw_time(fixed) != m.clock || gw_time(moving) != m.clock) {
                return false;
            }
            fprintf(stderr, "frame %d: %dx%d clock %.3f steps %llu art %llu angle %.3f\n", i + 1, p.width, p.height,
                    m.clock, (unsigned long long)m.solver_steps, (unsigned long long)m.art_revision, m.angle);
        }
    }
    return true;
}

int main(void) {
    if (!SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE) || !SDL_Init(SDL_INIT_VIDEO)) {
        return EXIT_FAILURE;
    }
    gw_scene *s = gw_scene_open(true);
    gw_view *fixed = gw_project(s, NULL, GW_GROOVE, false, NULL);
    gw_view *moving = gw_project(s, NULL, GW_GLASS, false, NULL);
    bool ok = fixed && moving && film(s, fixed, moving);
    if (!ok) {
        fprintf(stderr, "Projection host failed: %s\n", SDL_GetError());
    }
    gw_close(fixed);
    gw_close(moving);
    gw_scene_close(s);
    SDL_Quit();
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
