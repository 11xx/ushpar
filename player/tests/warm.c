#include "gpu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "scene.h"

#define CHECK(expr)                                                                                                    \
    do {                                                                                                               \
        if (!(expr)) {                                                                                                 \
            fprintf(stderr, "warm:%d %s (%s)\n", __LINE__, #expr, SDL_GetError());                                     \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

enum { WIDTH = 303, HEIGHT = 171, BYTES = WIDTH * HEIGHT * 4 };

typedef struct fixture {
    uint8_t art[GW_ART_W * GW_ART_H * 4];
    uint8_t labels[BYTES];
    uint8_t expected[BYTES];
    uint8_t actual[BYTES];
    gw_uniforms scene;
} fixture;

static double elapsed(uint64_t start) {
    return (double)(SDL_GetTicksNS() - start) * 1e-6;
}

static void prepare(fixture *f, int w, int h) {
    f->scene = (gw_uniforms){
        .params =
            {
                [GW_SIZE] = {(float)w, (float)h, .25f, 1.f},
                [GW_STATE] = {.46f, .7f, 0, GW_AURORA},
                [GW_MAIN_ART] = {42, 18, 80, 80},
                [GW_PLAY_BOX] = {70, 130, 24, 24},
                [GW_VOLUME_BOX] = {16, 118, 86, 9},
                [GW_TRACK_BOX] = {16, 110, 102, 2},
                [GW_FLAGS] = {1, 1, 0, 1},
                [GW_AVAILABLE] = {1},
            },
    };
    for (size_t i = 0; i < WIDTH; ++i) {
        f->labels[4 * i] = 187;
        f->labels[4 * i + 1] = (uint8_t)(i % 127);
        f->labels[4 * i + 2] = 5;
        f->labels[4 * i + 3] = 255;
    }
}

static SDL_Window *make_window(int w, int h) {
    SDL_Window *window = SDL_CreateWindow("Pipeline warmup", w, h, SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE);
    CHECK(window);
    return window;
}

static void show(SDL_Window *window) {
    CHECK(SDL_ShowWindow(window) && SDL_SyncWindow(window));
    SDL_PumpEvents();
    CHECK(!(SDL_GetWindowFlags(window) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_OCCLUDED | SDL_WINDOW_MINIMIZED)));
}

static void wait_redraw(gw_gpu *gpu) {
    uint64_t start = SDL_GetTicksNS();
    while (!gw_gpu_redraw(gpu)) {
        CHECK(elapsed(start) < 90000.);
        SDL_PumpEvents();
        SDL_Delay(5);
    }
}

static void cold(gw_gpu *gpu, SDL_Window *window, fixture *f) {
    prepare(f, HEIGHT, WIDTH);
    CHECK(!gw_gpu_ready(gpu) && !gw_gpu_open_replay(gpu));
    CHECK(!gw_gpu_draw(gpu, HEIGHT, WIDTH, &f->scene, NULL, 1, f->art, 1, NULL));
    CHECK(!gw_gpu_capture(gpu, HEIGHT, WIDTH, &f->scene, NULL, f->art, f->actual));
    CHECK(gw_gpu_draw(gpu, HEIGHT, WIDTH, &f->scene, f->labels, 1, f->art, 1, NULL));
    gw_gpu_stats stats;
    CHECK(gw_gpu_read_stats(gpu, &stats) && stats.draws == 0 && stats.copy_only == 0);
    show(window);

    uint64_t start = SDL_GetTicksNS();
    CHECK(gw_gpu_draw(gpu, HEIGHT, WIDTH, &f->scene, f->labels, 1, f->art, 1, NULL));
    printf("First live submission %.2f ms\n", elapsed(start));
    CHECK(gw_gpu_read_stats(gpu, &stats) && stats.draws == 1 && stats.backdrop_renders == 0);
    CHECK(!gw_gpu_ready(gpu));
    CHECK(gw_software(HEIGHT, WIDTH, &f->scene, f->labels, f->art, f->expected));
    CHECK(gw_gpu_capture(gpu, HEIGHT, WIDTH, &f->scene, f->labels, f->art, f->actual));
    CHECK(memcmp(f->actual, f->expected, BYTES) == 0);

    CHECK(SDL_HideWindow(window) && SDL_SyncWindow(window));
    CHECK(SDL_SetWindowSize(window, WIDTH, HEIGHT) && SDL_SyncWindow(window));
    prepare(f, WIDTH, HEIGHT);
    CHECK(gw_gpu_draw(gpu, WIDTH, HEIGHT, &f->scene, f->labels, 2, f->art, 1, NULL));
    CHECK(gw_gpu_read_stats(gpu, &stats) && stats.draws == 1 && stats.copy_only == 0);
    show(window);
    wait_redraw(gpu);
    printf("Native pipeline available %.2f ms\n", elapsed(start));
    CHECK(!gw_gpu_ready(gpu));
    CHECK(gw_software(WIDTH, HEIGHT, &f->scene, f->labels, f->art, f->expected));
    CHECK(gw_gpu_capture(gpu, WIDTH, HEIGHT, &f->scene, f->labels, f->art, f->actual));
    CHECK(memcmp(f->actual, f->expected, BYTES) == 0);
    SDL_Rect patch = {2, 4, 17, 22};
    start = SDL_GetTicksNS();
    CHECK(gw_gpu_draw_region(gpu, WIDTH, HEIGHT, &f->scene, f->labels, 2, f->art, 1, NULL, &patch));
    CHECK(gw_gpu_ready(gpu) && !gw_gpu_redraw(gpu));
    printf("First native submission %.2f ms\n", elapsed(start));
    CHECK(gw_gpu_capture(gpu, WIDTH, HEIGHT, &f->scene, f->labels, f->art, f->actual));
    CHECK(memcmp(f->actual, f->expected, BYTES) != 0);
}

static void adaptive(gw_gpu *gpu, fixture *f) {
    gw_gpu_stats stats;
    uint64_t start = SDL_GetTicksNS();
    CHECK(!gw_gpu_set_scale(gpu, .75f));
    printf("Adaptive request %.3f ms\n", elapsed(start));
    CHECK(gw_gpu_draw(gpu, WIDTH, HEIGHT, &f->scene, NULL, 2, NULL, 1, NULL));
    CHECK(gw_gpu_ready(gpu));
    CHECK(gw_gpu_read_stats(gpu, &stats) && stats.backdrop_renders == 0);
    wait_redraw(gpu);
    printf("Adaptive pipelines available %.2f ms\n", elapsed(start));
    start = SDL_GetTicksNS();
    CHECK(gw_gpu_set_scale(gpu, .75f) && !gw_gpu_redraw(gpu));
    CHECK(gw_gpu_draw(gpu, WIDTH, HEIGHT, &f->scene, NULL, 2, NULL, 1, NULL));
    CHECK(gw_gpu_draw(gpu, WIDTH, HEIGHT, &f->scene, NULL, 2, NULL, 1, NULL));
    printf("First adaptive pair %.2f ms\n", elapsed(start));
    CHECK(gw_gpu_read_stats(gpu, &stats) && stats.backdrop_renders == 1 && stats.backdrop_reuses == 1);
    f->scene.params[124][0] = .74f;
    CHECK(gw_gpu_draw(gpu, WIDTH, HEIGHT, &f->scene, NULL, 2, NULL, 1, NULL));
    CHECK(gw_gpu_read_stats(gpu, &stats) && stats.backdrop_renders == 2);
}

static void captures(gw_gpu *gpu, fixture *f) {
    gw_gpu *replay = gw_gpu_open_replay(gpu);
    CHECK(replay && gw_gpu_ready(replay) && gw_gpu_device(replay) == gw_gpu_device(gpu));
    const float scales[] = {.75f, 1.f, .5f, 1.f};
    for (size_t i = 0; i < sizeof scales / sizeof *scales; i++) {
        CHECK(gw_gpu_set_scale(replay, scales[i]));
        CHECK(gw_gpu_set_scale(gpu, scales[i]));
        CHECK(gw_gpu_draw(replay, WIDTH, HEIGHT, &f->scene, f->labels, 1, f->art, 1, f->expected));
        CHECK(!memcmp(f->expected, f->labels, WIDTH * 4u));
        uint64_t start = SDL_GetTicksNS();
        CHECK(gw_gpu_capture(gpu, WIDTH, HEIGHT, &f->scene, f->labels, f->art, f->actual));
        printf("Capture %.2fx %.2f ms\n", (double)scales[i], elapsed(start));
        CHECK(!memcmp(f->actual, f->expected, BYTES));
        CHECK(gw_gpu_draw(gpu, WIDTH, HEIGHT, &f->scene, NULL, 2, NULL, 1, NULL));
    }
    gw_gpu_close(replay);
}

static void shared(SDL_GPUDevice *device, fixture *f) {
    gw_gpu_pool *pool = gw_gpu_pool_open(device);
    CHECK(pool);
    SDL_Window *window = make_window(HEIGHT, WIDTH);
    CHECK(!gw_gpu_open_live(NULL, device, pool, gw_software));
    CHECK(!gw_gpu_open_live(window, device, pool, NULL));
    CHECK(!gw_gpu_open_live(window, NULL, pool, gw_software));
    uint64_t start = SDL_GetTicksNS();
    gw_gpu *gpu = gw_gpu_open_live(window, device, pool, gw_software);
    CHECK(gpu && gw_gpu_device(gpu) == device);
    printf("Cold view open %.2f ms\n", elapsed(start));
    cold(gpu, window, f);
    adaptive(gpu, f);
    captures(gpu, f);
    gw_gpu_close(gpu);
    SDL_DestroyWindow(window);

    window = make_window(WIDTH, HEIGHT);
    start = SDL_GetTicksNS();
    gpu = gw_gpu_open_live(window, device, pool, gw_software);
    CHECK(gw_gpu_ready(gpu) && gw_gpu_set_scale(gpu, .5f));
    printf("Warm view open with adaptive tier %.2f ms\n", elapsed(start));
    show(window);
    CHECK(gw_gpu_draw(gpu, WIDTH, HEIGHT, &f->scene, f->labels, 1, f->art, 1, NULL));
    gw_gpu_close(gpu);
    SDL_DestroyWindow(window);
    gw_gpu_pool_close(pool);
}

static void retire(SDL_GPUDevice *device, fixture *f) {
    gw_gpu_pool *pool = gw_gpu_pool_open(device);
    CHECK(pool);
    SDL_Window *window = make_window(WIDTH, HEIGHT);
    gw_gpu *gpu = gw_gpu_open_live(window, device, pool, gw_software);
    CHECK(gpu && !gw_gpu_set_scale(gpu, .5f));
    show(window);
    CHECK(gw_gpu_draw(gpu, WIDTH, HEIGHT, &f->scene, f->labels, 1, f->art, 1, NULL));
    uint64_t start = SDL_GetTicksNS();
    gw_gpu_close(gpu);
    SDL_DestroyWindow(window);
    printf("Early view close %.2f ms\n", elapsed(start));
    gw_gpu_pool_close(pool);
    CHECK(SDL_WaitForGPUIdle(device));

    window = make_window(WIDTH, HEIGHT);
    gpu = gw_gpu_open_live(window, device, NULL, gw_software);
    CHECK(gpu && !gw_gpu_ready(gpu));
    gw_gpu_close(gpu);
    SDL_DestroyWindow(window);
    CHECK(SDL_WaitForGPUIdle(device));
}

int main(int argc, char **argv) {
    if (argc != 2 || strcmp(argv[1], "--window")) {
        fprintf(stderr, "Use --window with an isolated display.\n");
        return 2;
    }
    CHECK(SDL_Init(SDL_INIT_VIDEO));
    SDL_GPUDevice *device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, true, "vulkan");
    CHECK(device);
    fixture *f = calloc(1, sizeof *f);
    CHECK(f);
    CHECK(!gw_gpu_pool_open(NULL) && !gw_gpu_ready(NULL) && !gw_gpu_redraw(NULL));
    gw_gpu_pool_close(NULL);
    shared(device, f);
    retire(device, f);
    free(f);
    SDL_DestroyGPUDevice(device);
    SDL_Quit();
    puts("Live pipeline warmup and capture checks passed");
    return 0;
}
