#include "gw_snapshot.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expression)                                                                                              \
    do {                                                                                                               \
        if (!(expression)) {                                                                                           \
            fprintf(stderr, "handoff:%d %s (%s)\n", __LINE__, #expression, SDL_GetError());                            \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

enum { WIDTH = 533, HEIGHT = 311, BYTES = WIDTH * HEIGHT * 4 };
static bool fail_acquire, skip_present;

extern SDL_GPUCommandBuffer *__real_SDL_AcquireGPUCommandBuffer(SDL_GPUDevice *);
SDL_GPUCommandBuffer *__wrap_SDL_AcquireGPUCommandBuffer(SDL_GPUDevice *device) {
    if (fail_acquire) {
        SDL_SetError("Simulated command buffer exhaustion");
        fail_acquire = false;
        return NULL;
    }
    return __real_SDL_AcquireGPUCommandBuffer(device);
}

extern bool __real_SDL_WaitAndAcquireGPUSwapchainTexture(SDL_GPUCommandBuffer *, SDL_Window *, SDL_GPUTexture **,
                                                         Uint32 *, Uint32 *);
bool __wrap_SDL_WaitAndAcquireGPUSwapchainTexture(SDL_GPUCommandBuffer *cmd, SDL_Window *window,
                                                  SDL_GPUTexture **target, Uint32 *w, Uint32 *h) {
    if (skip_present) {
        *target = NULL;
        skip_present = false;
        return true;
    }
    return __real_SDL_WaitAndAcquireGPUSwapchainTexture(cmd, window, target, w, h);
}

SDL_GPUGraphicsPipeline *__wrap_SDL_CreateGPUGraphicsPipeline(SDL_GPUDevice *device,
                                                              const SDL_GPUGraphicsPipelineCreateInfo *info) {
    (void)device;
    (void)info;
    SDL_SetError("Simulated pipeline failure");
    return NULL;
}

static void skip(gw_view *v, gw_frame *f) {
    uint8_t *a = malloc(BYTES), *b = malloc(BYTES);
    CHECK(a && b && gw_capture(v, a, WIDTH, HEIGHT));
    f->count = 1;
    f->can_seek = true;
    f->duration = 220;
    f->elapsed = 100;
    strcpy(f->tracks[0].title, "New occurrence");
    strcpy(f->tracks[0].id, "next");
    f->tracks[0].seed = 491;
    skip_present = true;
    CHECK(gw_draw(v, f, WIDTH, HEIGHT, .5, NULL));
    gw_snapshot snap;
    CHECK(!skip_present && !gw_submitted(v) && gw_art_waiting(v));
    CHECK(!gw_last_snapshot(v, &snap) && !gw_capture(v, b, WIDTH, HEIGHT));
    gw_target target;
    CHECK(!gw_pick(v, 12, 20, &target));
    SDL_Event key = {.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_RIGHT}};
    gw_intent intent;
    CHECK(!gw_event(v, f, &key, &intent) && intent.action == GW_NONE);
    CHECK(gw_draw(v, f, WIDTH, HEIGHT, .55, NULL) && gw_submitted(v));
    CHECK(gw_last_snapshot(v, &snap) && gw_capture(v, b, WIDTH, HEIGHT));
    CHECK(memcmp(a, b, BYTES));
    free(a);
    free(b);
}

static void fallback(gw_view *view, const gw_frame *frame) {
    CHECK(gw_compare(view, gw_builtin(GW_GLASS)));
    fail_acquire = true;
    CHECK(gw_draw(view, frame, WIDTH, HEIGHT, .60, NULL));
    CHECK(!fail_acquire && gw_comparing(view) && gw_submitted(view));
    CHECK(gw_draw(view, frame, WIDTH, HEIGHT, .65, NULL));
    CHECK(gw_comparing(view) && gw_submitted(view));
    CHECK(gw_compare(view, NULL) && gw_draw(view, frame, WIDTH, HEIGHT, .7, NULL));
    CHECK(!gw_comparing(view) && gw_submitted(view));
}

int main(int argc, char **argv) {
    CHECK(argc == 2 && !strcmp(argv[1], "--window"));
    CHECK(SDL_Init(SDL_INIT_VIDEO));
    SDL_Window *win = SDL_CreateWindow("Frame submission", WIDTH, HEIGHT, SDL_WINDOW_HIDDEN);
    CHECK(win);
    SDL_GPUDevice *device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, "vulkan");
    CHECK(device);
    gw_gpu_pool *pool = gw_gpu_pool_open(device);
    CHECK(pool);
    const gw_host host = {.device = device, .pool = pool};
    gw_view *v = gw_open_on(win, GW_GLASS, true, &host);
    CHECK(v && !gw_submitted(v));
    CHECK(SDL_ShowWindow(win) && SDL_SyncWindow(win));
    SDL_PumpEvents();
    CHECK(!(SDL_GetWindowFlags(win) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED)));
    gw_frame f = {.connected = true, .volume = .5};
    CHECK(gw_draw(v, &f, WIDTH, HEIGHT, .25, NULL) && gw_submitted(v));
    skip(v, &f);
    fallback(v, &f);
    gw_close(v);
    SDL_DestroyWindow(win);
    gw_gpu_pool_close(pool);
    SDL_DestroyGPUDevice(device);
    SDL_Quit();
    puts("Skipped submission, pin visibility, retry and comparison fallback passed");
}
