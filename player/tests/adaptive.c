#include "gpu.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "profile.h"

#define CHECK(expr)                                                                                                    \
    do {                                                                                                               \
        if (!(expr)) {                                                                                                 \
            fprintf(stderr, "adaptive:%d %s (%s)\n", __LINE__, #expr, SDL_GetError());                                 \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

#ifdef GW_ADAPTIVE_HD
enum { WIDTH = 1921, HEIGHT = 1081, SAMPLES = 99 };
#else
enum { WIDTH = 801, HEIGHT = 451, SAMPLES = 15 };
#endif

enum { BYTES = WIDTH * HEIGHT * 4 };

typedef struct fixture {
    uint8_t art[GW_ART_W * GW_ART_H * 4];
    uint8_t overlay[BYTES];
    uint8_t reference[2][BYTES];
    uint8_t reduced[2][BYTES];
    uint8_t capture[BYTES];
    gw_layout layout;
    gw_uniforms scene[2];
} fixture;

static void prepare(fixture *f) {
    gw_frame frame = {
        .count = GW_TRACKS,
        .elapsed = 37,
        .duration = 100,
        .volume = .6f,
        .connected = true,
        .playing = true,
        .can_volume = true,
        .can_seek = true,
    };
    gw_input input = {.hover = -1, .focus = -1, .held = -1, .target = -1};
    gw_layout_build(&f->layout, &frame, WIDTH, HEIGHT, GW_GLASS, false);
    for (int j = 0; j < 2; ++j) {
        gw_uniforms_build(&f->scene[j], &f->layout, &frame, &input, GW_GLASS, false, 3.0 + j / 30.0, NULL);
    }
    for (int y = 0; y < GW_ART_H; ++y) {
        for (int x = 0; x < GW_ART_W; ++x) {
            uint8_t *p = f->art + 4 * (y * GW_ART_W + x);
            p[0] = (uint8_t)(x * 43);
            p[1] = (uint8_t)(y * 37);
            p[2] = (uint8_t)((x ^ y) * 17);
            p[3] = 255;
        }
    }
    /* Alternating one-pixel strokes expose any filtering of the text plane. */
    for (int y = 40; y < 80; ++y) {
        for (int x = WIDTH / 2; x < WIDTH * 3 / 4; ++x) {
            uint8_t *p = f->overlay + 4 * (y * WIDTH + x);
            memset(p, ((x + y) & 1) ? 255 : 0, 3);
            p[3] = 255;
        }
    }
}

typedef struct error {
    uint64_t total;
    uint64_t temporal;
    uint64_t samples;
} error;

static void compare(error *e, const fixture *f, int offset) {
    for (int k = offset; k < offset + 3; ++k) {
        int a = f->reference[0][k] - f->reduced[0][k];
        int b = f->reference[1][k] - f->reduced[1][k];
        e->total += (uint64_t)abs(a) + (uint64_t)abs(b);
        e->temporal += (uint64_t)abs(b - a);
        ++e->samples;
    }
}

static double mean(error e) {
    CHECK(e.samples);
    return (double)e.total / (2. * (double)e.samples);
}

static bool inside(gw_box b, float x, float y, float margin) {
    return x >= b.x + margin && x < b.x + b.w - margin && y >= b.y + margin && y < b.y + b.h - margin;
}

static void quality(const fixture *f, float scale) {
    const gw_layout *l = &f->layout;
    const float *lens = f->scene[0].params[GW_LENS];
    error all = {0}, fins = {0}, water = {0}, crystal = {0}, play = {0}, bead = {0}, covers = {0};
    for (int j = 0; j < HEIGHT; ++j) {
        for (int i = 0; i < WIDTH; ++i) {
            float x = (float)i + .5f;
            float y = (float)j + .5f;
            int off = (j * WIDTH + i) * 4;
            CHECK(f->reduced[0][off + 3] == 255 && f->reduced[1][off + 3] == 255);
            compare(&all, f, off);
            if (f->overlay[off + 3]) {
                CHECK(!memcmp(f->reduced[0] + off, f->overlay + off, 4));
                CHECK(!memcmp(f->reduced[1] + off, f->overlay + off, 4));
            } else if (inside(l->artwork, x, y, 3.f) || inside(l->covers[0], x, y, 3.f)) {
                compare(&covers, f, off);
            } else if (inside(l->volume, x, y, -6.f)) {
                compare(&bead, f, off);
            } else if (hypotf(x - l->dial.x - .5f * l->dial.w, y - l->dial.y - .5f * l->dial.h) <= .5f * l->dial.w) {
                compare(&play, f, off);
            } else if (fabsf(hypotf(x - lens[0], y - lens[1]) - lens[2]) <= 2.f) {
                compare(&crystal, f, off);
            } else if (inside(l->wave, x, y, 0.f)) {
                compare(&fins, f, off);
            } else if (y > l->track.y && y < l->footer.y) {
                compare(&water, f, off);
            }
        }
    }
    double temporal = (double)all.temporal / (double)all.samples;
    printf("scale %.2f RGB mean absolute error /255 full %.3f fins %.3f water %.3f crystal rim %.3f "
           "play %.3f volume %.3f covers %.3f frame delta %.3f\n",
           scale, mean(all), mean(fins), mean(water), mean(crystal), mean(play), mean(bead), mean(covers), temporal);
    CHECK(mean(all) > .01 && mean(all) < (scale == .75f ? 3.6 : 5.2));
    CHECK(mean(fins) < (scale == .75f ? 11.5 : 16.5) && mean(water) < 2.5);
    CHECK(mean(play) < .5 && mean(crystal) < 7. && mean(bead) < .5 && mean(covers) < .1);
    CHECK(temporal < 1.);
}

static void test_scales(gw_gpu *gpu, fixture *f) {
    CHECK(gw_gpu_draw(gpu, WIDTH, HEIGHT, &f->scene[0], f->overlay, 1, f->art, 1, f->reference[0]));
    CHECK(gw_gpu_draw(gpu, WIDTH, HEIGHT, &f->scene[1], NULL, 1, NULL, 1, f->reference[1]));
    CHECK(memcmp(f->reference[0], f->reference[1], BYTES));
    const float scales[] = {.75f, .5f};
    for (size_t i = 0; i < sizeof scales / sizeof *scales; ++i) {
        CHECK(gw_gpu_set_scale(gpu, scales[i]));
        for (int j = 0; j < 2; ++j) {
            gw_uniforms u = f->scene[j];
            CHECK(gw_gpu_draw(gpu, WIDTH, HEIGHT, &u, NULL, 1, NULL, 1, f->reduced[j]));
            CHECK(!memcmp(u.params, f->scene[j].params, sizeof u.params));
            CHECK(!memcmp(u.fins, f->scene[j].fins, sizeof u.fins));
        }
        CHECK(memcmp(f->reduced[0], f->reduced[1], BYTES));
        if (i) {
            CHECK(memcmp(f->capture, f->reduced[0], BYTES));
        }
        quality(f, scales[i]);
        CHECK(!gw_gpu_set_scale(gpu, NAN));
        CHECK(gw_gpu_capture(gpu, WIDTH, HEIGHT, &f->scene[1], f->overlay, f->art, f->capture));
        CHECK(!memcmp(f->capture, f->reduced[1], BYTES));
        CHECK(gw_gpu_draw(gpu, WIDTH, HEIGHT, &f->scene[0], NULL, 1, NULL, 1, f->capture));
        CHECK(!memcmp(f->capture, f->reduced[0], BYTES));
    }
    CHECK(gw_gpu_set_scale(gpu, 1.f));
    CHECK(gw_gpu_draw(gpu, WIDTH, HEIGHT, &f->scene[1], NULL, 1, NULL, 1, f->capture));
    CHECK(!memcmp(f->capture, f->reference[1], BYTES));
}

static int compare_time(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a;
    uint64_t y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

static void benchmark(gw_gpu *gpu, const fixture *f) {
    const float scales[] = {1.f, .75f, .5f};
    uint64_t timings[3][SAMPLES] = {0};
    for (int block = 0; block < 3; ++block) {
        for (int pass = 0; pass < 3; ++pass) {
            int index = (pass + block) % 3;
            CHECK(gw_gpu_set_scale(gpu, scales[index]));
            CHECK(gw_gpu_draw(gpu, WIDTH, HEIGHT, &f->scene[0], NULL, 1, NULL, 1, NULL));
            for (int j = 0; j < SAMPLES / 3; ++j) {
                uint64_t start = SDL_GetTicksNS();
                CHECK(gw_gpu_draw(gpu, WIDTH, HEIGHT, &f->scene[j % 2], NULL, 1, NULL, 1, NULL));
                timings[index][block * (SAMPLES / 3) + j] = SDL_GetTicksNS() - start;
            }
        }
    }
    for (int i = 0; i < 3; ++i) {
        qsort(timings[i], SAMPLES, sizeof timings[i][0], compare_time);
        printf("Vulkan %dx%d synchronous resident draw, no download, scale %.2f, n=%d median %.3f ms\n", WIDTH, HEIGHT,
               scales[i], SAMPLES, (double)timings[i][SAMPLES / 2] * 1e-6);
    }
}

int main(int argc, char **argv) {
    CHECK(argc == 1 || (argc == 2 && !strcmp(argv[1], "--bench")));
    CHECK(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "offscreen", SDL_HINT_OVERRIDE));
    CHECK(SDL_Init(SDL_INIT_VIDEO));
    gw_gpu *gpu = gw_gpu_open(NULL);
    fixture *f = calloc(1, sizeof *f);
    CHECK(gpu && f);
    prepare(f);
    test_scales(gpu, f);
    if (argc == 2) {
        benchmark(gpu, f);
    }
    free(f);
    gw_gpu_close(gpu);
    SDL_Quit();
    return 0;
}
