#include "gpu.h"
#include "profile.h"
#include "scene.h"

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static_assert(GW_LAYERS * GW_FINS == 570, "scene fins count");
static_assert(offsetof(gw_uniforms, params) == 0 && offsetof(gw_uniforms, fins) == (size_t)GW_PARAMS * 16u &&
                  sizeof(gw_uniforms) == (size_t)(GW_PARAMS + GW_LAYERS * GW_FINS) * 16u,
              "scene std140 layout");

#define CHECK(expr)                                                                                                    \
    do {                                                                                                               \
        if (!(expr)) {                                                                                                 \
            fprintf(stderr, "%s:%d: %s (%s)\n", __FILE__, __LINE__, #expr, SDL_GetError());                            \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

static void fill_image(uint8_t *buf, int w, int h, uint32_t salt) {
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            size_t i = ((size_t)y * (size_t)w + (size_t)x) * 4u;
            buf[i + 0] = (uint8_t)((x * 7 + y * 3 + (int)salt) & 255);
            buf[i + 1] = (uint8_t)((x * 5 + y * 11 + (int)salt * 3) & 255);
            buf[i + 2] = (uint8_t)((x * 13 + y * 17 + (int)salt * 7) & 255);
            buf[i + 3] = 255;
        }
    }
}

static gw_uniforms make_scene(int w, int h) {
    gw_uniforms u = {0};
    u.params[0][0] = (float)w;
    u.params[0][1] = (float)h;
    u.params[0][2] = 1.0f;
    return u;
}

static void test_residency_and_resize(uint8_t *art) {
    gw_gpu_close(NULL);
    CHECK(!gw_gpu_set_scale(NULL, 1.f));
    gw_gpu *gpu = gw_gpu_open(NULL);
    CHECK(gpu != NULL);
    CHECK(gw_gpu_set_scale(gpu, .75f));

    const int w1 = 137;
    const int h1 = 91;
    const size_t bytes1 = (size_t)w1 * (size_t)h1 * 4u;
    uint8_t *ov1 = malloc(bytes1);
    uint8_t *out1 = malloc(bytes1);
    uint8_t *out2 = malloc(bytes1);
    CHECK(ov1 && out1 && out2);
    fill_image(ov1, w1, h1, 1);

    gw_uniforms u1 = make_scene(w1, h1);
    CHECK(!gw_gpu_draw(NULL, w1, h1, &u1, ov1, 0, art, 0, out1));
    CHECK(!gw_gpu_draw(gpu, w1, h1, NULL, ov1, 0, art, 0, out1));
    CHECK(!gw_gpu_draw(gpu, 0, h1, &u1, ov1, 0, art, 0, out1));
    CHECK(!gw_gpu_draw(gpu, w1, -1, &u1, ov1, 0, art, 0, out1));
    CHECK(!gw_gpu_draw(gpu, 65536, 65536, &u1, ov1, 0, art, 0, out1));
    CHECK(!gw_gpu_draw(gpu, w1, h1, &u1, NULL, 0, art, 0, out1));
    CHECK(!gw_gpu_draw(gpu, w1, h1, &u1, ov1, 0, NULL, 0, out1));

    CHECK(gw_gpu_draw(gpu, w1, h1, &u1, ov1, 0, art, 0, NULL));
    CHECK(gw_gpu_draw(gpu, w1, h1, &u1, NULL, 0, NULL, 0, out1));

    const float invalid[] = {-INFINITY, -.5f, 0.f, .25f, .74f, 2.f, INFINITY, NAN};
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        CHECK(!gw_gpu_set_scale(gpu, invalid[i]));
    }

    /* Mutate source buffers with unchanged revisions; output must remain identical. */
    memset(ov1, 0x33, bytes1);
    uint8_t saved[16];
    memcpy(saved, art, sizeof saved);
    memset(art, 0xcc, sizeof saved);
    CHECK(gw_gpu_draw(gpu, w1, h1, &u1, ov1, 0, art, 0, out2));
    CHECK(memcmp(out1, out2, bytes1) == 0);
    memcpy(art, saved, sizeof saved);

    /* Failed revision bumps and failed resizes must preserve existing resident state. */
    CHECK(!gw_gpu_draw(gpu, w1, h1, &u1, NULL, 1, NULL, 0, out2));
    CHECK(!gw_gpu_draw(gpu, w1, h1, &u1, NULL, 0, NULL, 1, out2));
    CHECK(!gw_gpu_draw(gpu, 211, 127, &u1, NULL, 0, NULL, 0, out2));
    CHECK(gw_gpu_draw(gpu, w1, h1, &u1, NULL, 0, NULL, 0, out2));
    CHECK(memcmp(out1, out2, bytes1) == 0);

    const int w2 = 211;
    const int h2 = 127;
    const size_t bytes2 = (size_t)w2 * (size_t)h2 * 4u;
    uint8_t *ov2 = malloc(bytes2);
    uint8_t *r1 = malloc(bytes2);
    uint8_t *r2 = malloc(bytes2);
    CHECK(ov2 && r1 && r2);
    fill_image(ov2, w2, h2, 9);

    gw_uniforms u2 = make_scene(w2, h2);
    CHECK(gw_gpu_set_scale(gpu, .5f));
    CHECK(gw_gpu_draw(gpu, w2, h2, &u2, ov2, 1, NULL, 0, r1));
    CHECK(gw_gpu_draw(gpu, w2, h2, &u2, NULL, 1, NULL, 0, r2));
    CHECK(memcmp(r1, r2, bytes2) == 0);

    free(ov1);
    free(out1);
    free(out2);
    free(ov2);
    free(r1);
    free(r2);
    gw_gpu_close(gpu);
}

static void test_independent_devices(const uint8_t *art) {
    gw_gpu *a = gw_gpu_open(NULL);
    gw_gpu *b = gw_gpu_open(NULL);
    CHECK(a && b);

    const int wa = 43;
    const int ha = 29;
    const int wb = 59;
    const int hb = 37;
    size_t ba = (size_t)wa * (size_t)ha * 4u;
    size_t bb = (size_t)wb * (size_t)hb * 4u;
    uint8_t *ova = malloc(ba);
    uint8_t *ovb = malloc(bb);
    uint8_t *outa = malloc(ba);
    uint8_t *outb1 = malloc(bb);
    uint8_t *outb2 = malloc(bb);
    CHECK(ova && ovb && outa && outb1 && outb2);
    fill_image(ova, wa, ha, 3);
    fill_image(ovb, wb, hb, 17);

    gw_uniforms ua = make_scene(wa, ha);
    gw_uniforms ub = make_scene(wb, hb);
    CHECK(gw_gpu_draw(a, wa, ha, &ua, ova, 7, art, 7, outa));
    CHECK(gw_gpu_draw(b, wb, hb, &ub, ovb, 7, art, 7, outb1));
    gw_gpu_close(a);
    CHECK(gw_gpu_draw(b, wb, hb, &ub, NULL, 7, NULL, 7, outb2));
    CHECK(memcmp(outb1, outb2, bb) == 0);

    gw_gpu_close(b);
    free(ova);
    free(ovb);
    free(outa);
    free(outb1);
    free(outb2);
}

static void fill_overlay_pattern(uint8_t *buf, int w, int h, uint32_t salt) {
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            size_t i = ((size_t)y * (size_t)w + (size_t)x) * 4u;
            uint8_t a = (uint8_t)(((x * 19 + y * 29 + (int)salt * 41) % 5) * 63 + 3);
            if (((x + y + (int)salt) & 3) == 0) {
                a = 255;
            }
            uint8_t r = (uint8_t)((x * 7 + y * 3 + (int)salt * 13) & 255);
            uint8_t g = (uint8_t)((x * 5 + y * 11 + (int)salt * 23) & 255);
            uint8_t b = (uint8_t)((x * 13 + y * 17 + (int)salt * 31) & 255);
            buf[i + 0] = (uint8_t)(((uint32_t)r * (uint32_t)a) / 255u);
            buf[i + 1] = (uint8_t)(((uint32_t)g * (uint32_t)a) / 255u);
            buf[i + 2] = (uint8_t)(((uint32_t)b * (uint32_t)a) / 255u);
            buf[i + 3] = a;
        }
    }
}

static void copy_rect(uint8_t *dst, const uint8_t *src, int w, SDL_Rect r) {
    for (int y = r.y; y < r.y + r.h; y++) {
        size_t off = ((size_t)y * (size_t)w + (size_t)r.x) * 4u;
        memcpy(dst + off, src + off, (size_t)r.w * 4u);
    }
}

static void poison_outside(uint8_t *buf, int w, int h, SDL_Rect keep) {
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            if (x >= keep.x && x < keep.x + keep.w && y >= keep.y && y < keep.y + keep.h) {
                continue;
            }
            size_t i = ((size_t)y * (size_t)w + (size_t)x) * 4u;
            buf[i + 0] = 220;
            buf[i + 1] = 40;
            buf[i + 2] = 180;
            buf[i + 3] = 255;
        }
    }
}

static void test_dirty_region_crops(SDL_GPUDevice *dev, const uint8_t *art) {
    gw_gpu *dirty_gpu = gw_gpu_open_on(NULL, dev);
    gw_gpu *ref_gpu = gw_gpu_open_on(NULL, dev);
    CHECK(dirty_gpu && ref_gpu);

    const int w = 257;
    const int h = 149;
    const size_t bytes = (size_t)w * (size_t)h * 4u;
    uint8_t *expected = malloc(bytes);
    uint8_t *patch_src = malloc(bytes);
    uint8_t *poison = malloc(bytes);
    uint8_t *out_dirty = malloc(bytes);
    uint8_t *out_ref = malloc(bytes);
    CHECK(expected && patch_src && poison && out_dirty && out_ref);

    gw_uniforms u = make_scene(w, h);
    fill_overlay_pattern(expected, w, h, 10);
    uint64_t rev = 1;
    CHECK(gw_gpu_draw_region(dirty_gpu, w, h, &u, expected, rev, art, 1, out_dirty, NULL));
    CHECK(gw_gpu_draw(ref_gpu, w, h, &u, expected, rev, art, 1, out_ref));
    CHECK(memcmp(out_dirty, out_ref, bytes) == 0);

    const SDL_Rect crops[] = {
        {0, 0, 1, 1},     {w - 1, 0, 1, 1}, {0, h - 1, 1, 1}, {w - 1, h - 1, 1, 1},
        {0, 0, w, 1},     {0, h - 1, w, 1}, {0, 0, 1, h},     {w - 1, 0, 1, h},
        {17, 23, 73, 29}, {45, 31, 61, 37}, {0, 60, w, 19},   {10, 10, w - 20, h - 20},
        {0, 0, w, h},
    };
    for (size_t i = 0; i < sizeof crops / sizeof crops[0]; i++) {
        SDL_Rect r = crops[i];
        const float scales[] = {.75f, .5f, 1.f};
        CHECK(gw_gpu_set_scale(dirty_gpu, scales[i % 3]));
        CHECK(gw_gpu_set_scale(ref_gpu, scales[i % 3]));
        fill_overlay_pattern(patch_src, w, h, 30u + (uint32_t)i * 7u);
        copy_rect(expected, patch_src, w, r);
        memcpy(poison, expected, bytes);
        poison_outside(poison, w, h, r);

        rev++;
        CHECK(gw_gpu_draw_region(dirty_gpu, w, h, &u, poison, rev, NULL, 1, out_dirty, &r));
        CHECK(gw_gpu_draw(ref_gpu, w, h, &u, expected, rev, NULL, 1, out_ref));
        CHECK(memcmp(out_dirty, out_ref, bytes) == 0);
    }

    /* Unchanged revision ignores dirty pointer and source mutations. */
    SDL_Rect clock_box = {12, 12, 64, 24};
    memset(poison, 0x77, bytes);
    CHECK(gw_gpu_draw_region(dirty_gpu, w, h, &u, poison, rev, NULL, 1, out_dirty, &clock_box));
    CHECK(memcmp(out_dirty, out_ref, bytes) == 0);

    free(expected);
    free(patch_src);
    free(poison);
    free(out_dirty);
    free(out_ref);
    gw_gpu_close(dirty_gpu);
    gw_gpu_close(ref_gpu);
}

static void test_stale_recovery_and_invalid_rects(SDL_GPUDevice *dev, const uint8_t *art) {
    gw_gpu *gpu = gw_gpu_open_on(NULL, dev);
    gw_gpu *ref = gw_gpu_open_on(NULL, dev);
    CHECK(gpu && ref);

    const int w = 131;
    const int h = 89;
    const size_t bytes = (size_t)w * (size_t)h * 4u;
    uint8_t *ov = malloc(bytes);
    uint8_t *ov_next = malloc(bytes);
    uint8_t *out = malloc(bytes);
    uint8_t *out_ref = malloc(bytes);
    CHECK(ov && ov_next && out && out_ref);

    gw_uniforms u = make_scene(w, h);
    SDL_Rect small = {8, 8, 24, 16};

    /* First draw with a valid dirty rect must still upload the entire overlay. */
    fill_overlay_pattern(ov, w, h, 101);
    CHECK(gw_gpu_draw_region(gpu, w, h, &u, ov, 1, art, 2, out, &small));
    CHECK(gw_gpu_draw(ref, w, h, &u, ov, 1, art, 2, out_ref));
    CHECK(memcmp(out, out_ref, bytes) == 0);

    /* Nonconsecutive revisions (skip forward, jump backward) must upload full. */
    const uint64_t stale_revs[] = {3, 2, 10, UINT64_MAX};
    uint64_t rev = 1;
    for (size_t i = 0; i < sizeof stale_revs / sizeof stale_revs[0]; i++) {
        rev = stale_revs[i];
        fill_overlay_pattern(ov, w, h, 120u + (uint32_t)i * 11u);
        CHECK(gw_gpu_draw_region(gpu, w, h, &u, ov, rev, NULL, 2, out, &small));
        CHECK(gw_gpu_draw(ref, w, h, &u, ov, rev, NULL, 2, out_ref));
        CHECK(memcmp(out, out_ref, bytes) == 0);
    }

    /* Unsigned wraparound UINT64_MAX -> 0 is consecutive and uploads partial. */
    fill_overlay_pattern(ov_next, w, h, 199);
    copy_rect(ov, ov_next, w, small);
    memcpy(ov_next, ov, bytes);
    poison_outside(ov_next, w, h, small);
    rev = 0;
    CHECK(gw_gpu_draw_region(gpu, w, h, &u, ov_next, rev, NULL, 2, out, &small));
    CHECK(gw_gpu_draw(ref, w, h, &u, ov, rev, NULL, 2, out_ref));
    CHECK(memcmp(out, out_ref, bytes) == 0);

    /* Invalid dirty rects must fall back to full upload without failing. */
    const SDL_Rect invalid[] = {
        {10, 10, 0, 10}, {10, 10, 10, 0},    {10, 10, -4, 10},   {10, 10, 10, -4},
        {-1, 5, 10, 10}, {5, -1, 10, 10},    {w - 5, 10, 6, 10}, {10, h - 5, 10, 6},
        {w, 0, 1, 1},    {INT_MAX, 0, 1, 1}, {1, 0, INT_MAX, 1},
    };
    for (size_t i = 0; i < sizeof invalid / sizeof invalid[0]; i++) {
        rev++;
        fill_overlay_pattern(ov, w, h, 210u + (uint32_t)i * 5u);
        CHECK(gw_gpu_draw_region(gpu, w, h, &u, ov, rev, NULL, 2, out, &invalid[i]));
        CHECK(gw_gpu_draw(ref, w, h, &u, ov, rev, NULL, 2, out_ref));
        CHECK(memcmp(out, out_ref, bytes) == 0);
    }

    /* Failed revision bump or missing art preserves residency; next skipped rev recovers via full upload. */
    CHECK(!gw_gpu_draw_region(gpu, w, h, &u, NULL, rev + 1, NULL, 2, out, &small));
    CHECK(!gw_gpu_draw_region(gpu, w, h, &u, ov, rev + 1, NULL, 3, out, &small));
    CHECK(gw_gpu_draw_region(gpu, w, h, &u, NULL, rev, NULL, 2, out, &small));
    CHECK(memcmp(out, out_ref, bytes) == 0);

    rev += 2;
    fill_overlay_pattern(ov, w, h, 311);
    CHECK(gw_gpu_draw_region(gpu, w, h, &u, ov, rev, NULL, 2, out, &small));
    CHECK(gw_gpu_draw(ref, w, h, &u, ov, rev, NULL, 2, out_ref));
    CHECK(memcmp(out, out_ref, bytes) == 0);

    free(ov);
    free(ov_next);
    free(out);
    free(out_ref);
    gw_gpu_close(gpu);
    gw_gpu_close(ref);
}

static void test_same_size_resize(SDL_GPUDevice *dev, const uint8_t *art) {
    gw_gpu *gpu = gw_gpu_open_on(NULL, dev);
    gw_gpu *ref = gw_gpu_open_on(NULL, dev);
    CHECK(gpu && ref);

    CHECK(gw_gpu_set_scale(gpu, .75f));
    CHECK(gw_gpu_set_scale(ref, .75f));

    /* 160x90 and 90x160 have identical byte counts but different dimensions. */
    const int wa = 160;
    const int ha = 90;
    const int wb = 90;
    const int hb = 160;
    const size_t bytes = (size_t)wa * (size_t)ha * 4u;
    uint8_t *ov = malloc(bytes);
    uint8_t *patch = malloc(bytes);
    uint8_t *poison = malloc(bytes);
    uint8_t *out = malloc(bytes);
    uint8_t *out_ref = malloc(bytes);
    CHECK(ov && patch && poison && out && out_ref);

    gw_uniforms ua = make_scene(wa, ha);
    gw_uniforms ub = make_scene(wb, hb);
    SDL_Rect shared = {8, 8, 32, 32};

    fill_overlay_pattern(ov, wa, ha, 401);
    CHECK(gw_gpu_draw_region(gpu, wa, ha, &ua, ov, 1, art, 4, out, NULL));
    CHECK(gw_gpu_draw(ref, wa, ha, &ua, ov, 1, art, 4, out_ref));
    CHECK(memcmp(out, out_ref, bytes) == 0);

    /* Dimension swap with same byte size and consecutive rev must upload full. */
    fill_overlay_pattern(ov, wb, hb, 409);
    CHECK(gw_gpu_draw_region(gpu, wb, hb, &ub, ov, 2, NULL, 4, out, &shared));
    CHECK(gw_gpu_draw(ref, wb, hb, &ub, ov, 2, NULL, 4, out_ref));
    CHECK(memcmp(out, out_ref, bytes) == 0);

    /* Partial upload after dimension swap must preserve surrounding pixels. */
    fill_overlay_pattern(patch, wb, hb, 421);
    copy_rect(ov, patch, wb, shared);
    memcpy(poison, ov, bytes);
    poison_outside(poison, wb, hb, shared);
    CHECK(gw_gpu_draw_region(gpu, wb, hb, &ub, poison, 3, NULL, 4, out, &shared));
    CHECK(gw_gpu_draw(ref, wb, hb, &ub, ov, 3, NULL, 4, out_ref));
    CHECK(memcmp(out, out_ref, bytes) == 0);

    /* Round-trip back to original dimensions with consecutive rev must upload full. */
    fill_overlay_pattern(ov, wa, ha, 433);
    CHECK(gw_gpu_draw_region(gpu, wa, ha, &ua, ov, 4, NULL, 4, out, &shared));
    CHECK(gw_gpu_draw(ref, wa, ha, &ua, ov, 4, NULL, 4, out_ref));
    CHECK(memcmp(out, out_ref, bytes) == 0);

    fill_overlay_pattern(patch, wa, ha, 449);
    copy_rect(ov, patch, wa, shared);
    memcpy(poison, ov, bytes);
    poison_outside(poison, wa, ha, shared);
    CHECK(gw_gpu_draw_region(gpu, wa, ha, &ua, poison, 5, NULL, 4, out, &shared));
    CHECK(gw_gpu_draw(ref, wa, ha, &ua, ov, 5, NULL, 4, out_ref));
    CHECK(memcmp(out, out_ref, bytes) == 0);

    free(ov);
    free(patch);
    free(poison);
    free(out);
    free(out_ref);
    gw_gpu_close(gpu);
    gw_gpu_close(ref);
}

static void validation_log(void *userdata, int category, SDL_LogPriority priority, const char *message) {
    SDL_AtomicInt *errors = userdata;
    (void)category;
    if (priority >= SDL_LOG_PRIORITY_ERROR || strstr(message, "SYNC-HAZARD") || strstr(message, "Validation Error")) {
        SDL_AtomicIncRef(errors);
        fprintf(stderr, "validation: %s\n", message);
    }
}

static void test_window(SDL_GPUDevice *dev, const uint8_t *art) {
    enum { W = 223, H = 137 };
    SDL_Window *window = SDL_CreateWindow("GPU presentation", W, H, SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE);
    CHECK(window);
    gw_gpu *gpu = gw_gpu_open_on(window, dev);
    CHECK(gpu);
    uint8_t *overlay = malloc(W * H * 4);
    CHECK(overlay);
    uint64_t rev = 0;
    const float scales[] = {.75f, .5f, 1.f, .5f, .75f};
    for (size_t i = 0; i < sizeof scales / sizeof *scales; ++i) {
        int w = i % 2 ? H : W;
        int h = i % 2 ? W : H;
        CHECK(SDL_HideWindow(window) && SDL_SyncWindow(window));
        CHECK(SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN);
        CHECK(SDL_SetWindowSize(window, w, h) && SDL_SyncWindow(window));
        gw_uniforms u = make_scene(w, h);
        CHECK(gw_gpu_set_scale(gpu, scales[i]));
        fill_image(overlay, w, h, (uint32_t)i);
        ++rev;
        CHECK(gw_gpu_draw(gpu, w, h, &u, overlay, rev, i ? NULL : art, 1, NULL));
        CHECK(gw_gpu_draw(gpu, w, h, &u, NULL, rev, NULL, 1, NULL));
        SDL_Rect patch = {1, 1, 9, 7};
        ++rev;
        CHECK(gw_gpu_draw_region(gpu, w, h, &u, overlay, rev, NULL, 1, NULL, &patch));
        CHECK(SDL_ShowWindow(window) && SDL_SyncWindow(window));
        SDL_PumpEvents();
        int actual_w = 0, actual_h = 0;
        CHECK(SDL_GetWindowSizeInPixels(window, &actual_w, &actual_h));
        CHECK(actual_w == w && actual_h == h);
        CHECK(!(SDL_GetWindowFlags(window) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED)));
        CHECK(gw_gpu_draw(gpu, w, h, &u, NULL, rev, NULL, 1, NULL));
        for (size_t j = 0; j < sizeof scales / sizeof *scales; ++j) {
            CHECK(gw_gpu_set_scale(gpu, scales[j]));
            ++rev;
            CHECK(gw_gpu_draw_region(gpu, w, h, &u, overlay, rev, NULL, 1, NULL, &patch));
            CHECK(gw_gpu_draw(gpu, w, h, &u, NULL, rev, NULL, 1, NULL));
        }
    }
    free(overlay);
    gw_gpu_close(gpu);
    SDL_DestroyWindow(window);
    CHECK(SDL_WaitForGPUIdle(dev));
    puts("Window scale changes, partial uploads, hide/show and resize passed");
}

static void fill_asymmetric_print(uint8_t *atlas) {
    memset(atlas, 0, (size_t)GW_ART_W * (size_t)GW_ART_H * 4u);
    for (int y = 0; y < GW_ART_SIDE; ++y) {
        float v = ((float)y + 0.5f) / (float)GW_ART_SIDE;
        uint8_t *dst = atlas + ((size_t)y * (size_t)GW_ART_W) * 4u;
        for (int x = 0; x < GW_ART_SIDE; ++x) {
            float u = ((float)x + 0.5f) / (float)GW_ART_SIDE;
            float r = 10.0f + 8.0f * (1.0f - v);
            float g = 28.0f + 16.0f * (1.0f - v);
            float b = 52.0f + 26.0f * (1.0f - v);
            float dx = u - 0.76f;
            float dy = v - 0.24f;
            float d = sqrtf(dx * dx + dy * dy);
            float halo = exp2f(-(d / 0.22f) * (d / 0.22f));
            r += 165.0f * halo;
            g += 68.0f * halo;
            b += 6.0f * halo;
            if (d < 0.16f) {
                float core = 1.0f - (d / 0.16f) * (d / 0.16f);
                r = 252.0f + 3.0f * core;
                g = 128.0f + 102.0f * core;
                b = 20.0f + 56.0f * core;
            }
            dst[x * 4 + 0] = (uint8_t)fminf(fmaxf(r, 0.0f), 255.0f);
            dst[x * 4 + 1] = (uint8_t)fminf(fmaxf(g, 0.0f), 255.0f);
            dst[x * 4 + 2] = (uint8_t)fminf(fmaxf(b, 0.0f), 255.0f);
            dst[x * 4 + 3] = 255u;
        }
    }
}

static void configure_optics(gw_uniforms *u, float surface_mode, float waterline_y, float lx, float ly, float lz,
                             float art_present, float dispersion, float mask) {
    float len = sqrtf(lx * lx + ly * ly + lz * lz);
    u->params[GW_ENV_LIGHT][0] = lx / len;
    u->params[GW_ENV_LIGHT][1] = ly / len;
    u->params[GW_ENV_LIGHT][2] = lz / len;
    u->params[GW_ENV_LIGHT][3] = 1.0f;
    u->params[GW_ENV_COLOR][0] = 1.0f;
    u->params[GW_ENV_COLOR][1] = 0.88f;
    u->params[GW_ENV_COLOR][2] = 0.68f;
    u->params[GW_ENV_COLOR][3] = 1.25f;
    u->params[GW_ENV_ARTWORK][0] = 0.0f;
    u->params[GW_ENV_ARTWORK][1] = 0.0f;
    u->params[GW_ENV_ARTWORK][2] = 1.0f;
    u->params[GW_ENV_ARTWORK][3] = 0.65f;
    u->params[GW_ENV_HORIZON][0] = 0.42f;
    u->params[GW_ENV_HORIZON][1] = 0.0f;
    u->params[GW_ENV_HORIZON][2] = 0.20f;
    u->params[GW_ENV_HORIZON][3] = art_present;
    u->params[GW_WATER_SURFACE][0] = surface_mode;
    u->params[GW_WATER_SURFACE][1] = waterline_y;
    u->params[GW_WATER_SURFACE][2] = 1.35f;
    u->params[GW_WATER_SURFACE][3] = 1.20f;
    u->params[GW_WATER_ABSORB][0] = 1.35f;
    u->params[GW_WATER_ABSORB][1] = 0.42f;
    u->params[GW_WATER_ABSORB][2] = 0.20f;
    u->params[GW_WATER_ABSORB][3] = 0.65f;
    u->params[GW_WATER_CAUSTIC][0] = 0.50f;
    u->params[GW_WATER_CAUSTIC][1] = 0.72f;
    u->params[GW_WATER_CAUSTIC][2] = 0.95f;
    u->params[GW_WATER_CAUSTIC][3] = 1.35f;
    u->params[GW_LENS_OPTICS][0] = 1.50f;
    u->params[GW_LENS_OPTICS][1] = dispersion;
    u->params[GW_LENS_OPTICS][2] = 0.60f;
    u->params[GW_LENS_OPTICS][3] = 1.20f;
    u->params[GW_LENS_TINT][0] = 1.0f;
    u->params[GW_LENS_TINT][1] = 1.0f;
    u->params[GW_LENS_TINT][2] = 1.0f;
    u->params[GW_LENS_TINT][3] = 1.0f;
    u->params[GW_OPTICS_OVERRIDES][0] = 0.0f;
    u->params[GW_OPTICS_OVERRIDES][1] = 0.0f;
    u->params[GW_OPTICS_OVERRIDES][2] = 1.25f;
    u->params[GW_OPTICS_OVERRIDES][3] = mask;
}

static void check_gpu_cpu_parity(const char *tag, gw_gpu *gpu, int w, int h, const gw_uniforms *u, const uint8_t *ov,
                                 const uint8_t *atlas, uint8_t *gpu_out, uint8_t *cpu_out, double max_rms, int max_abs) {
    CHECK(gw_gpu_draw(gpu, w, h, u, ov, 1, atlas, 1, gpu_out));
    CHECK(gw_software(w, h, u, ov, atlas, cpu_out));
    double sum2 = 0.0;
    int worst = 0;
    size_t n = (size_t)w * (size_t)h;
    for (size_t i = 0; i < n; ++i) {
        for (int c = 0; c < 3; ++c) {
            int d = abs((int)gpu_out[i * 4 + c] - (int)cpu_out[i * 4 + c]);
            sum2 += (double)d * (double)d;
            if (d > worst) {
                worst = d;
            }
        }
    }
    double rms = sqrt(sum2 / (double)(n * 3u));
    if (rms > max_rms || worst > max_abs) {
        fprintf(stderr, "parity %s failed: rms=%.3f (max %.3f), worst=%d (max %d)\n", tag, rms, max_rms, worst,
                max_abs);
        exit(1);
    }
}

static double img_region_rms(const uint8_t *a, const uint8_t *b, int w, int x0, int y0, int x1, int y1) {
    double sum2 = 0.0;
    size_t n = 0;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            size_t off = ((size_t)y * (size_t)w + (size_t)x) * 4u;
            for (int c = 0; c < 3; ++c) {
                double d = (double)a[off + c] - (double)b[off + c];
                sum2 += d * d;
                ++n;
            }
        }
    }
    return n ? sqrt(sum2 / (double)n) : 0.0;
}

static double img_centroid_x(const uint8_t *img, int w, int x0, int y0, int x1, int y1, double thresh) {
    double wx = 0.0, ws = 0.0;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            size_t off = ((size_t)y * (size_t)w + (size_t)x) * 4u;
            double lum = 0.2126 * img[off] + 0.7152 * img[off + 1] + 0.0722 * img[off + 2];
            if (lum > thresh) {
                double wt = (lum - thresh) * (lum - thresh);
                wx += (double)x * wt;
                ws += wt;
            }
        }
    }
    return ws > 0.0 ? wx / ws : 0.5 * (double)(x0 + x1);
}

static void test_env_optics_and_parity(SDL_GPUDevice *dev) {
    const int w = 400, h = 225;
    const size_t bytes = (size_t)w * (size_t)h * 4u;
    gw_gpu *gpu = gw_gpu_open_on(NULL, dev);
    CHECK(gpu != NULL);
    uint8_t *atlas = malloc((size_t)GW_ART_W * (size_t)GW_ART_H * 4u);
    uint8_t *ov = calloc(bytes, 1u);
    uint8_t *g_a = malloc(bytes);
    uint8_t *g_b = malloc(bytes);
    uint8_t *g_c = malloc(bytes);
    uint8_t *c_out = malloc(bytes);
    CHECK(atlas && ov && g_a && g_b && g_c && c_out);
    fill_asymmetric_print(atlas);

    gw_frame f = {
        .count = 1,
        .duration = 240.0,
        .elapsed = 120.0,
        .volume = 0.70f,
        .connected = true,
        .playing = true,
        .can_volume = true,
        .can_seek = true,
    };
    gw_input idle = {.hover = -1, .focus = -1, .held = -1, .target = -1};
    gw_layout l;
    gw_layout_build(&l, &f, w, h, GW_GLASS, false);
    gw_uniforms base;
    gw_uniforms_build(&base, &l, &f, &idle, GW_GLASS, false, 2.4, NULL);

    /* 1. Legacy authored == 0 bit-identity on Vulkan. */
    gw_uniforms u_leg_mut = base;
    configure_optics(&u_leg_mut, 1.0f, 0.43f, 0.5f, -0.5f, 0.7f, 1.0f, 1.2f, 31.0f);
    u_leg_mut.params[GW_ENV_LIGHT][3] = 0.0f;
    CHECK(gw_gpu_draw(gpu, w, h, &base, ov, 1, atlas, 1, g_a));
    CHECK(gw_gpu_draw(gpu, w, h, &u_leg_mut, NULL, 1, NULL, 1, g_b));
    CHECK(memcmp(g_a, g_b, bytes) == 0);

    /* 2. GPU vs CPU structural parity across obsidian, waterline, abstract dome, dispersion on/off, all-disabled,
     * plus Tier 1 AOT & Tier 2 Async Art-JIT bake caching invariants (zero per-frame re-baking!). */
    gw_uniforms u_obs = base;
    configure_optics(&u_obs, 0.0f, 0.54f, -0.50f, -0.55f, 0.67f, 1.0f, 0.95f, 31.0f);
    check_gpu_cpu_parity("obsidian", gpu, w, h, &u_obs, ov, atlas, g_a, c_out, 40.0, 255);
    gw_gpu_stats st_after_first = {0};
    CHECK(gw_gpu_read_stats(gpu, &st_after_first));
    CHECK(st_after_first.aot_bakes >= 1 && st_after_first.art_bakes >= 1 && st_after_first.caustic_passes >= 1);

    gw_uniforms u_wat = base;
    configure_optics(&u_wat, 1.0f, 0.43f, -0.45f, -0.55f, 0.70f, 1.0f, 0.95f, 31.0f);
    check_gpu_cpu_parity("waterline", gpu, w, h, &u_wat, ov, atlas, g_a, c_out, 42.0, 255);
    gw_gpu_stats st_after_second = {0};
    CHECK(gw_gpu_read_stats(gpu, &st_after_second));
    CHECK(st_after_second.aot_bakes == st_after_first.aot_bakes);
    CHECK(st_after_second.art_bakes == st_after_first.art_bakes);
    CHECK(st_after_second.caustic_passes > st_after_first.caustic_passes);

    gw_uniforms u_abs = base;
    configure_optics(&u_abs, 1.0f, 0.43f, -0.45f, -0.55f, 0.70f, 0.0f, 0.95f, 31.0f);
    check_gpu_cpu_parity("abstract_dome", gpu, w, h, &u_abs, ov, atlas, g_a, c_out, 42.0, 255);

    gw_uniforms u_nodisp = base;
    configure_optics(&u_nodisp, 1.0f, 0.43f, 0.55f, -0.50f, 0.67f, 1.0f, 0.0f, 31.0f);
    check_gpu_cpu_parity("dispersion_off", gpu, w, h, &u_nodisp, ov, atlas, g_a, c_out, 42.0, 255);

    gw_uniforms u_disp = base;
    configure_optics(&u_disp, 1.0f, 0.43f, 0.55f, -0.50f, 0.67f, 1.0f, 1.4f, 31.0f);
    check_gpu_cpu_parity("dispersion_on", gpu, w, h, &u_disp, ov, atlas, g_b, c_out, 42.0, 255);
    CHECK(img_region_rms(g_a, g_b, w, (int)l.track.x, (int)l.wave.y, (int)(l.track.x + l.track.w),
                         (int)(l.wave.y + l.wave.h)) > 0.3);

    gw_uniforms u_zero = base;
    configure_optics(&u_zero, 1.0f, 0.43f, -0.45f, -0.55f, 0.70f, 1.0f, 0.95f, 0.0f);
    check_gpu_cpu_parity("all_disabled", gpu, w, h, &u_zero, ov, atlas, g_a, c_out, 40.0, 255);

    /* 3. Vulkan coherent light shift across lens, play orb, and water. */
    float lxs[3] = {-0.70f, 0.0f, 0.70f};
    double l_cx[3], o_cx[3], w_cx[3];
    int lx = (int)base.params[GW_LENS][0], ly = (int)base.params[GW_LENS][1], lr = (int)base.params[GW_LENS][2];
    int ox0 = (int)base.params[GW_PLAY_BOX][0], oy0 = (int)base.params[GW_PLAY_BOX][1];
    int ox1 = ox0 + (int)base.params[GW_PLAY_BOX][2], oy1 = oy0 + (int)base.params[GW_PLAY_BOX][3];
    for (int k = 0; k < 3; ++k) {
        gw_uniforms uk = base;
        configure_optics(&uk, 0.0f, 0.54f, lxs[k], -0.45f, 0.55f, 0.0f, 0.65f, 31.0f);
        uk.params[GW_ENV_COLOR][3] = 1.85f;
        gw_uniforms uk0 = uk;
        uk0.params[GW_OPTICS_OVERRIDES][3] = 30.0f;
        CHECK(gw_gpu_draw(gpu, w, h, &uk, NULL, 1, NULL, 1, g_a));
        CHECK(gw_gpu_draw(gpu, w, h, &uk0, NULL, 1, NULL, 1, g_b));
        for (size_t i = 0; i < (size_t)w * (size_t)h; ++i) {
            for (int c = 0; c < 3; ++c) {
                int d = (int)g_a[i * 4 + c] - (int)g_b[i * 4 + c];
                g_c[i * 4 + c] = (uint8_t)(d > 0 ? d : 0);
            }
            g_c[i * 4 + 3] = 255u;
        }
        l_cx[k] = img_centroid_x(g_c, w, lx - lr, ly - lr, lx + lr, ly + lr, 8.0);
        o_cx[k] = img_centroid_x(g_c, w, ox0, oy0, ox1, oy1, 8.0);
        w_cx[k] = img_centroid_x(g_c, w, 20, (int)(0.58f * h), w - 20, (int)(0.73f * h), 4.0);
    }
    CHECK(l_cx[0] + 4.0 < l_cx[1] && l_cx[1] + 4.0 < l_cx[2]);
    CHECK(o_cx[0] + 3.0 < o_cx[1] && o_cx[1] + 3.0 < o_cx[2]);
    CHECK(w_cx[0] + 20.0 < w_cx[1] && w_cx[1] + 20.0 < w_cx[2]);

    /* 4. Vulkan strict zero caustic energy outside [caustic_min_y, caustic_max_y] + all 5 ablation bits. */
    gw_uniforms u_full = base;
    u_full.params[GW_LENS][0] = 0.72f * (float)w;
    u_full.params[GW_STATE][0] = 0.72f;
    configure_optics(&u_full, 1.0f, 0.43f, 0.50f, -0.52f, 0.68f, 1.0f, 1.0f, 31.0f);
    u_full.params[GW_WATER_CAUSTIC][0] = 0.54f;
    u_full.params[GW_WATER_CAUSTIC][1] = 0.68f;
    u_full.params[GW_WATER_CAUSTIC][3] = 1.60f;
    CHECK(gw_gpu_draw(gpu, w, h, &u_full, NULL, 1, NULL, 1, g_a));
    for (int bit = 0; bit < 5; ++bit) {
        gw_uniforms u_ab = u_full;
        u_ab.params[GW_OPTICS_OVERRIDES][3] = (float)(31 & ~(1 << bit));
        CHECK(gw_gpu_draw(gpu, w, h, &u_ab, NULL, 1, NULL, 1, g_b));
        double rms = img_region_rms(g_a, g_b, w, 0, 0, w, h);
        CHECK(rms > 0.6 && rms < 120.0);
        if (bit == 3) {
            int cy0 = (int)floorf(0.54f * (float)h);
            int cy1 = (int)ceilf(0.68f * (float)h);
            CHECK(img_region_rms(g_a, g_b, w, 0, 0, w, cy0) == 0.0);
            CHECK(img_region_rms(g_a, g_b, w, 0, cy1 + 1, w, h) == 0.0);
            CHECK(img_region_rms(g_a, g_b, w, 20, cy0 + 3, w - 20, cy1 - 3) > 3.0);
        }
    }

    free(atlas);
    free(ov);
    free(g_a);
    free(g_b);
    free(g_c);
    free(c_out);
    gw_gpu_close(gpu);
}

static void test_hidden_offscreen_and_validation(const uint8_t *art, bool window) {
    SDL_LogOutputFunction prev_fn = NULL;
    void *prev_ud = NULL;
    SDL_GetLogOutputFunction(&prev_fn, &prev_ud);
    SDL_AtomicInt validation_errors = {0};
    SDL_SetLogOutputFunction(validation_log, &validation_errors);

    SDL_GPUDevice *dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, true, "vulkan");
    CHECK(dev != NULL);

    if (window) {
        test_window(dev, art);
    } else {
        test_env_optics_and_parity(dev);
    }
    test_dirty_region_crops(dev, art);
    test_stale_recovery_and_invalid_rects(dev, art);
    test_same_size_resize(dev, art);

    gw_gpu *gpu = gw_gpu_open_on(NULL, dev);
    gw_gpu *ref = gw_gpu_open_on(NULL, dev);
    CHECK(gpu && ref);

    CHECK(gw_gpu_set_scale(gpu, .5f));
    CHECK(gw_gpu_set_scale(ref, .5f));
    const int w = 193;
    const int h = 113;
    const size_t bytes = (size_t)w * (size_t)h * 4u;
    uint8_t *expected = malloc(bytes);
    uint8_t *patch = malloc(bytes);
    uint8_t *poison = malloc(bytes);
    uint8_t *out = malloc(bytes);
    uint8_t *out_ref = malloc(bytes);
    CHECK(expected && patch && poison && out && out_ref);

    gw_uniforms u = make_scene(w, h);
    fill_overlay_pattern(expected, w, h, 501);
    /* Hidden/no-readback initial upload followed by chained no-readback partial uploads. */
    CHECK(gw_gpu_draw_region(gpu, w, h, &u, expected, 1, art, 9, NULL, NULL));

    const SDL_Rect hidden_crops[] = {
        {5, 7, 43, 19},
        {90, 40, 57, 23},
        {30, 15, 71, 35},
    };
    uint64_t rev = 1;
    for (size_t i = 0; i < sizeof hidden_crops / sizeof hidden_crops[0]; i++) {
        SDL_Rect r = hidden_crops[i];
        fill_overlay_pattern(patch, w, h, 520u + (uint32_t)i * 13u);
        copy_rect(expected, patch, w, r);
        memcpy(poison, expected, bytes);
        poison_outside(poison, w, h, r);
        rev++;
        CHECK(gw_gpu_draw_region(gpu, w, h, &u, poison, rev, NULL, 9, NULL, &r));
    }

    /* Readback at resident revision must reflect every prior no-readback partial upload. */
    CHECK(gw_gpu_draw_region(gpu, w, h, &u, NULL, rev, NULL, 9, out, NULL));
    CHECK(gw_gpu_draw(ref, w, h, &u, expected, rev, art, 9, out_ref));
    CHECK(memcmp(out, out_ref, bytes) == 0);

    /* Subsequent partial upload with readback on the validated device. */
    SDL_Rect final_crop = {120, 70, 48, 28};
    fill_overlay_pattern(patch, w, h, 577);
    copy_rect(expected, patch, w, final_crop);
    memcpy(poison, expected, bytes);
    poison_outside(poison, w, h, final_crop);
    rev++;
    CHECK(gw_gpu_draw_region(gpu, w, h, &u, poison, rev, NULL, 9, out, &final_crop));
    CHECK(gw_gpu_draw(ref, w, h, &u, expected, rev, NULL, 9, out_ref));
    CHECK(memcmp(out, out_ref, bytes) == 0);

    /* Closing one gw_gpu on a borrowed device must leave the shared device usable. */
    gw_gpu_close(gpu);
    gw_gpu *second = gw_gpu_open_on(NULL, dev);
    CHECK(second != NULL);
    CHECK(gw_gpu_set_scale(second, .5f));
    CHECK(gw_gpu_draw_region(second, w, h, &u, expected, 1, art, 9, out, NULL));
    CHECK(memcmp(out, out_ref, bytes) == 0);

    gw_gpu_close(second);
    gw_gpu_close(ref);
    SDL_DestroyGPUDevice(dev);

    SDL_SetLogOutputFunction(prev_fn, prev_ud);
    CHECK(SDL_GetAtomicInt(&validation_errors) == 0);

    free(expected);
    free(patch);
    free(poison);
    free(out);
    free(out_ref);
}

int main(int argc, char **argv) {
    bool window = argc == 2 && !strcmp(argv[1], "--window");
    CHECK(argc == 1 || window);
    if ((!window && !SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "offscreen", SDL_HINT_OVERRIDE)) ||
        !SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        fprintf(stderr, "%s\n", SDL_GetError());
        return 1;
    }
    uint8_t *art = malloc((size_t)GW_ART_W * (size_t)GW_ART_H * 4u);
    CHECK(art != NULL);
    fill_image(art, GW_ART_W, GW_ART_H, 5);

    test_residency_and_resize(art);
    test_independent_devices(art);
    test_hidden_offscreen_and_validation(art, window);

    free(art);
    SDL_Quit();
    puts("gpu tests passed");
    return 0;
}
