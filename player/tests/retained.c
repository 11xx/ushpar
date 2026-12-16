#include "gpu.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "profile.h"

#define CHECK(expr)                                                                                                    \
    do {                                                                                                               \
        if (!(expr)) {                                                                                                 \
            fprintf(stderr, "retained:%d: %s (%s)\n", __LINE__, #expr, SDL_GetError());                                \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

enum {
    TEST_W = 321,
    TEST_H = 181,
    TEST_BYTES = TEST_W * TEST_H * 4,
    BENCH_W = 1920,
    BENCH_H = 1080,
    BENCH_SAMPLES = 33,
};

static void fill_art(uint8_t *buf, uint32_t salt) {
    for (int y = 0; y < GW_ART_H; ++y) {
        for (int x = 0; x < GW_ART_W; ++x) {
            size_t i = ((size_t)y * (size_t)GW_ART_W + (size_t)x) * 4u;
            buf[i + 0] = (uint8_t)((x * 37 + y * 13 + (int)salt * 29) & 255);
            buf[i + 1] = (uint8_t)((x * 17 + y * 41 + (int)salt * 19) & 255);
            buf[i + 2] = (uint8_t)((x * 53 + y * 7 + (int)salt * 11) & 255);
            buf[i + 3] = 255;
        }
    }
}

static void fill_overlay(uint8_t *buf, int w, int h, uint32_t salt) {
    memset(buf, 0, (size_t)w * (size_t)h * 4u);
    int y0 = h / 8;
    int y1 = h / 4;
    int x0 = w / 6;
    int x1 = w / 2;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            size_t i = ((size_t)y * (size_t)w + (size_t)x) * 4u;
            uint8_t a = (uint8_t)(((x + y + (int)salt) & 1) ? 255 : 160);
            uint8_t r = (uint8_t)((x * 11 + (int)salt * 31) & 255);
            uint8_t g = (uint8_t)((y * 19 + (int)salt * 17) & 255);
            uint8_t b = (uint8_t)(((x ^ y) * 7 + (int)salt * 23) & 255);
            buf[i + 0] = (uint8_t)(((uint32_t)r * a) / 255u);
            buf[i + 1] = (uint8_t)(((uint32_t)g * a) / 255u);
            buf[i + 2] = (uint8_t)(((uint32_t)b * a) / 255u);
            buf[i + 3] = a;
        }
    }
}

static void patch_overlay(uint8_t *buf, int w, SDL_Rect r, uint32_t salt) {
    for (int y = r.y; y < r.y + r.h; ++y) {
        for (int x = r.x; x < r.x + r.w; ++x) {
            size_t i = ((size_t)y * (size_t)w + (size_t)x) * 4u;
            uint8_t a = 220;
            buf[i + 0] = (uint8_t)((((x * 23 + (int)salt * 13) & 255) * a) / 255);
            buf[i + 1] = (uint8_t)((((y * 29 + (int)salt * 7) & 255) * a) / 255);
            buf[i + 2] = (uint8_t)(((((x + y) * 17 + (int)salt * 37) & 255) * a) / 255);
            buf[i + 3] = a;
        }
    }
}

static gw_frame make_frame(bool playing, float volume) {
    return (gw_frame){
        .count = GW_TRACKS,
        .elapsed = 42.0,
        .duration = 180.0,
        .volume = volume,
        .connected = true,
        .playing = playing,
        .can_volume = true,
        .can_seek = true,
    };
}

static void build_scene(gw_uniforms *u, gw_layout *l, const gw_frame *f, const gw_input *in, int w, int h,
                        gw_style style, double clock) {
    gw_layout_build(l, f, w, h, style, false);
    gw_uniforms_build(u, l, f, in, style, false, clock, NULL);
    /* Populate extended optics, aurora palette, groove, and orbit slots. */
    u->params[120][0] = 0.7f;
    u->params[120][1] = 1.2f;
    u->params[120][2] = 0.0f;
    u->params[120][3] = 0.25f;
    u->params[121][0] = 0.9f;
    u->params[121][1] = 1.0f;
    u->params[121][2] = 0.8f;
    u->params[121][3] = 0.2f;
    u->params[122][0] = 0.96f;
    u->params[122][1] = 0.34f;
    u->params[122][2] = 0.14f;
    u->params[122][3] = 1.0f;
    u->params[123][0] = 0.16f;
    u->params[123][1] = 0.56f;
    u->params[123][2] = 0.88f;
    u->params[123][3] = 1.0f;
    u->params[124][0] = 0.2f;
    u->params[124][1] = 0.66f;
    u->params[124][2] = 1.0f;
    u->params[124][3] = 1.0f;
    u->params[128][0] = 1.0f;
    u->params[128][1] = 1.0f;
    u->params[128][2] = 1.0f;
    u->params[128][3] = 0.8f;
    u->params[129][0] = 0.03f;
    u->params[129][1] = 0.02f;
    u->params[129][2] = 0.07f;
    u->params[129][3] = 1.0f;
    u->params[130][0] = 0.95f;
    u->params[130][1] = 0.35f;
    u->params[130][2] = 0.16f;
    u->params[130][3] = 1.0f;
    u->params[131][0] = 0.34f;
    u->params[131][1] = 0.18f;
    u->params[131][2] = 0.88f;
    u->params[131][3] = 1.0f;
    u->params[132][0] = 1.0f;
    u->params[132][1] = 0.90f;
    u->params[132][2] = 0.78f;
    u->params[132][3] = 1.0f;
    u->params[133][0] = 0.12f;
    u->params[133][1] = 0.35f;
    u->params[133][2] = (float)(clock * 0.08);
    u->params[133][3] = 1.0f;
    u->params[134][0] = 0.4f;
    u->params[134][1] = 1.0f;
    u->params[134][2] = 1.0f;
    u->params[134][3] = 0.8f;
    memcpy(u->params[135], u->params[GW_MAIN_ART], sizeof u->params[135]);
    u->params[136][0] = 0.0f;
    u->params[136][1] = 1.0f;
    u->params[136][2] = 1.0f;
    u->params[136][3] = 0.0f;
    u->params[137][0] = 1.0f;
    u->params[137][1] = 1.0f;
    u->params[137][2] = 1.0f;
    u->params[137][3] = 0.0f;
}

static void assert_exact_vs_forced(gw_gpu *gpu, int w, int h, const gw_uniforms *u, const uint8_t *overlay,
                                   uint64_t ov_rev, const uint8_t *art, uint64_t art_rev, const SDL_Rect *dirty,
                                   uint8_t *out, uint8_t *ref, bool expect_reuse) {
    gw_gpu_stats before = {0};
    gw_gpu_stats after = {0};
    CHECK(gw_gpu_read_stats(gpu, &before));
    CHECK(gw_gpu_draw_region(gpu, w, h, u, overlay, ov_rev, art, art_rev, out, dirty));
    CHECK(gw_gpu_read_stats(gpu, &after));
    CHECK(after.draws == before.draws + 1);
    if (expect_reuse) {
        CHECK(after.backdrop_reuses == before.backdrop_reuses + 1);
        CHECK(after.backdrop_renders == before.backdrop_renders);
    } else {
        CHECK(after.backdrop_renders == before.backdrop_renders + 1);
        CHECK(after.backdrop_reuses == before.backdrop_reuses);
    }
    CHECK(gw_gpu_capture(gpu, w, h, u, overlay, art, ref));
    CHECK(memcmp(out, ref, (size_t)w * (size_t)h * 4u) == 0);
    /* gw_gpu_capture must not alter caller stats or retained cache. */
    gw_gpu_stats post_cap = {0};
    CHECK(gw_gpu_read_stats(gpu, &post_cap));
    CHECK(post_cap.draws == after.draws && post_cap.backdrop_renders == after.backdrop_renders &&
          post_cap.backdrop_reuses == after.backdrop_reuses && post_cap.copy_only == after.copy_only);
}

static int find_control(const gw_layout *l, gw_action action) {
    for (int i = 0; i < l->n; ++i) {
        if (l->control[i].action == action && l->control[i].enabled) {
            return i;
        }
    }
    return -1;
}

static void test_fast_paths(SDL_GPUDevice *dev, const uint8_t *art) {
    gw_gpu *gpu = gw_gpu_open_on(NULL, dev);
    CHECK(gpu != NULL);
    uint8_t *ov = malloc(TEST_BYTES);
    uint8_t *out = malloc(TEST_BYTES);
    uint8_t *ref = malloc(TEST_BYTES);
    CHECK(ov && out && ref);

    const gw_style styles[] = {GW_GLASS, GW_SLEEVE, GW_GROOVE, GW_AURORA};
    const float scales[] = {.75f, .5f};
    uint64_t ov_rev = 0;

    for (size_t si = 0; si < sizeof scales / sizeof *scales; ++si) {
        CHECK(gw_gpu_set_scale(gpu, scales[si]));
        for (size_t ti = 0; ti < sizeof styles / sizeof *styles; ++ti) {
            gw_style style = styles[ti];
            gw_frame f = make_frame(false, 0.55f);
            gw_input in = {.hover = -1, .focus = -1, .held = -1, .target = -1};
            gw_layout l = {0};
            gw_uniforms u = {0};
            build_scene(&u, &l, &f, &in, TEST_W, TEST_H, style, 12.5);
            fill_overlay(ov, TEST_W, TEST_H, (uint32_t)(ti * 17 + si * 5 + 1));

            /* Cold render for this style/scale. */
            assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ++ov_rev, art, 1, NULL, out, ref, false);

            /* 1. Paused with full overlay/text change -> backdrop reuse. */
            fill_overlay(ov, TEST_W, TEST_H, (uint32_t)(ti * 17 + si * 5 + 99));
            assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ++ov_rev, art, 1, NULL, out, ref, true);

            /* 2. Paused with dirty-rect partial overlay change -> backdrop reuse. */
            SDL_Rect dirty = {24, 18, 84, 32};
            patch_overlay(ov, TEST_W, dirty, (uint32_t)(ti * 31 + 7));
            assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ++ov_rev, art, 1, &dirty, out, ref, true);

            /* 3. Volume value + volume hover/press -> backdrop reuse. */
            f.volume = 0.85f;
            int vol_idx = find_control(&l, GW_VOLUME);
            in.hover = vol_idx;
            in.held = vol_idx;
            in.preview = 0.85;
            in.x = vol_idx >= 0 ? l.control[vol_idx].rect.x + 12.f : 40.f;
            in.y = vol_idx >= 0 ? l.control[vol_idx].rect.y + 4.f : 40.f;
            build_scene(&u, &l, &f, &in, TEST_W, TEST_H, style, 12.5);
            u.params[GW_POINTER][0] = in.x;
            u.params[GW_POINTER][1] = in.y;
            u.params[GW_POINTER][2] = (float)GW_VOLUME;
            u.params[GW_POINTER][3] = (float)GW_VOLUME;
            u.params[GW_CONTACT][0] = 0.9f;
            u.params[GW_CONTACT][1] = 0.8f;
            assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, 1, NULL, out, ref, true);

            /* 4. Action hovering & keyboard focus -> backdrop reuse. */
            int act_idx = find_control(&l, GW_FORWARD);
            in = (gw_input){.hover = act_idx, .focus = act_idx, .held = -1, .target = -1, .keyboard = true};
            build_scene(&u, &l, &f, &in, TEST_W, TEST_H, style, 12.5);
            u.params[GW_POINTER][0] = 110.f;
            u.params[GW_POINTER][1] = 140.f;
            u.params[GW_POINTER][2] = (float)GW_FORWARD;
            u.params[GW_CONTACT][0] = 0.75f;
            u.params[GW_LENS][3] = 1.0f;
            assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, 1, NULL, out, ref, true);

            /* 5. Queue drag -> backdrop reuse. */
            int q_idx = find_control(&l, GW_PLAY);
            if (q_idx >= 0) {
                in = (gw_input){
                    .hover = q_idx,
                    .focus = -1,
                    .held = q_idx,
                    .target = q_idx + 1 < l.n ? q_idx + 1 : q_idx,
                    .drag = true,
                    .start_x = l.control[q_idx].rect.x + 8.f,
                    .start_y = l.control[q_idx].rect.y + 8.f,
                    .x = l.control[q_idx].rect.x + 42.f,
                    .y = l.control[q_idx].rect.y - 10.f,
                };
                build_scene(&u, &l, &f, &in, TEST_W, TEST_H, style, 12.5);
                u.params[GW_POINTER][2] = (float)GW_PLAY;
                u.params[GW_POINTER][3] = (float)GW_PLAY;
                u.params[GW_CONTACT][0] = 1.0f;
                u.params[GW_CONTACT][1] = 1.0f;
                u.params[GW_SLOTS][0] = 1.0f;
                u.params[GW_SLOTS][1] = 1.0f;
                assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, 1, NULL, out, ref, true);
            }

            /* 6. Style-specific foreground-only uniforms -> backdrop reuse. */
            if (style == GW_GROOVE) {
                u.params[0][3] += .05f;
                u.params[18][0] += 13.f;
                u.params[120][0] += 1.3f;
                u.params[125][0] = 0.7f;
                u.params[127][0] = 0.8f;
                u.params[127][1] = 0.6f;
                assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, 1, NULL, out, ref, true);
            } else if (style == GW_AURORA) {
                u.params[134][0] += 1.1f;
                u.params[134][1] = 1.5f;
                u.params[136][0] = 0.25f;
                assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, 1, NULL, out, ref, true);
            }
        }
    }

    free(ov);
    free(out);
    free(ref);
    gw_gpu_close(gpu);
}

static void test_invalidations(SDL_GPUDevice *dev, uint8_t *art) {
    gw_gpu *gpu = gw_gpu_open_on(NULL, dev);
    CHECK(gpu != NULL);
    uint8_t *ov = malloc(TEST_BYTES);
    uint8_t *out = malloc(TEST_BYTES);
    uint8_t *ref = malloc(TEST_BYTES);
    CHECK(ov && out && ref);

    CHECK(gw_gpu_set_scale(gpu, .5f));
    gw_frame f = make_frame(false, 0.5f);
    gw_input in = {.hover = -1, .focus = -1, .held = -1, .target = -1};
    gw_layout l = {0};
    gw_uniforms u = {0};
    build_scene(&u, &l, &f, &in, TEST_W, TEST_H, GW_GLASS, 4.0);
    fill_overlay(ov, TEST_W, TEST_H, 11);

    uint64_t art_rev = 1;
    uint64_t ov_rev = 1;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, art_rev, NULL, out, ref, false);
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, art_rev, NULL, out, ref, true);

    /* Live time / clock change invalidates. */
    gw_uniforms u_time = u;
    u_time.params[0][3] += 0.05f;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u_time, ov, ov_rev, art, art_rev, NULL, out, ref, false);

    /* Single fin change invalidates in Glass. */
    gw_uniforms u_fin = u_time;
    u_fin.fins[2][189][1] += 2.0f;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u_fin, ov, ov_rev, art, art_rev, NULL, out, ref, false);

    /* Water mode, fold table, play spring/wake, light, optics flags invalidate. */
    gw_uniforms u_mod = u_fin;
    u_mod.params[72][2] += 0.25f;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u_mod, ov, ov_rev, art, art_rev, NULL, out, ref, false);
    u_mod.params[43][0] += 0.01f;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u_mod, ov, ov_rev, art, art_rev, NULL, out, ref, false);
    u_mod.params[67][2] = 0.4f;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u_mod, ov, ov_rev, art, art_rev, NULL, out, ref, false);
    u_mod.params[67][3] = 0.35f;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u_mod, ov, ov_rev, art, art_rev, NULL, out, ref, false);
    u_mod.params[122][0] = 0.5f;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u_mod, ov, ov_rev, art, art_rev, NULL, out, ref, false);
    u_mod.params[124][0] = 0.9f;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u_mod, ov, ov_rev, art, art_rev, NULL, out, ref, false);
    u_mod.params[136][3] = 2.f;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u_mod, ov, ov_rev, art, art_rev, NULL, out, ref, false);
    u_mod.params[137][0] = 0.7f;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u_mod, ov, ov_rev, art, art_rev, NULL, out, ref, false);

    /* The final pass resolves live optics and the projected queue. */
    u_mod.params[138][0] = 7.f;
    u_mod.params[140][1] = 1.f;
    u_mod.params[149][0] = 81.f;
    u_mod.params[149][1] = 42.f;
    u_mod.params[149][2] = 50.f;
    u_mod.params[149][3] = .3f;
    u_mod.params[159][0] = .84f;
    u_mod.params[162][0] = 1.f;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u_mod, ov, ov_rev, art, art_rev, NULL, out, ref, true);
    /* Unassigned extension slots conservatively invalidate on any changed byte. */
    u_mod.params[163][0] = -0.0f;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u_mod, ov, ov_rev, art, art_rev, NULL, out, ref, false);
    u_mod.params[165][2] = 1.25f;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u_mod, ov, ov_rev, art, art_rev, NULL, out, ref, false);
    u_mod.params[191][3] = 0.5f;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u_mod, ov, ov_rev, art, art_rev, NULL, out, ref, false);
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u_mod, ov, ov_rev, art, art_rev, NULL, out, ref, true);

    /* Art revision change conservatively invalidates in Glass and Sleeve. */
    fill_art(art, 42);
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u_mod, ov, ov_rev, art, ++art_rev, NULL, out, ref, false);

    /* Sleeve art revision change updates sampled backdrop. */
    build_scene(&u, &l, &f, &in, TEST_W, TEST_H, GW_SLEEVE, 4.0);
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, art_rev, NULL, out, ref, false);
    fill_art(art, 99);
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, ++art_rev, NULL, out, ref, false);
    u.params[18][0] += 30.f;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, art_rev, NULL, out, ref, false);
    u.params[65][2] = 1.5f;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, art_rev, NULL, out, ref, false);

    /* Aurora optics redraw the field. Text shielding is resolved on top. */
    build_scene(&u, &l, &f, &in, TEST_W, TEST_H, GW_AURORA, 4.0);
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, art_rev, NULL, out, ref, false);
    u.params[128][2] = 1.4f;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, art_rev, NULL, out, ref, false);
    u.params[133][2] += 0.2f;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, art_rev, NULL, out, ref, false);
    u.params[138][1] = 3.0f;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, art_rev, NULL, out, ref, true);

    /* Non-finite style never reuses. */
    gw_uniforms u_nan = u;
    u_nan.params[1][3] = NAN;
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u_nan, ov, ov_rev, art, art_rev, NULL, out, ref, false);
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u_nan, ov, ov_rev, art, art_rev, NULL, out, ref, false);

    /* Failed scale preserves scale & cache; valid scale change invalidates. */
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, art_rev, NULL, out, ref, false);
    CHECK(!gw_gpu_set_scale(gpu, NAN));
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, art_rev, NULL, out, ref, true);
    CHECK(gw_gpu_set_scale(gpu, .75f));
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, art_rev, NULL, out, ref, false);
    CHECK(gw_gpu_set_scale(gpu, 1.0f));
    gw_gpu_stats s0 = {0};
    gw_gpu_stats s1 = {0};
    CHECK(gw_gpu_read_stats(gpu, &s0));
    CHECK(gw_gpu_draw(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, art_rev, out));
    CHECK(gw_gpu_read_stats(gpu, &s1));
    CHECK(s1.draws == s0.draws + 1 && s1.backdrop_renders == s0.backdrop_renders &&
          s1.backdrop_reuses == s0.backdrop_reuses);
    CHECK(gw_gpu_set_scale(gpu, .75f));
    assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, ov_rev, art, art_rev, NULL, out, ref, false);

    /* Resize where two native widths (199 and 200) round to the same 0.5x backdrop width (100). */
    CHECK(gw_gpu_set_scale(gpu, .5f));
    uint8_t *ov_a = malloc(200 * 100 * 4);
    uint8_t *out_a = malloc(200 * 100 * 4);
    uint8_t *ref_a = malloc(200 * 100 * 4);
    CHECK(ov_a && out_a && ref_a);
    fill_overlay(ov_a, 199, 100, 3);
    build_scene(&u, &l, &f, &in, 199, 100, GW_GLASS, 4.0);
    assert_exact_vs_forced(gpu, 199, 100, &u, ov_a, ++ov_rev, art, art_rev, NULL, out_a, ref_a, false);
    fill_overlay(ov_a, 200, 100, 4);
    build_scene(&u, &l, &f, &in, 200, 100, GW_GLASS, 4.0);
    assert_exact_vs_forced(gpu, 200, 100, &u, ov_a, ++ov_rev, art, art_rev, NULL, out_a, ref_a, false);
    assert_exact_vs_forced(gpu, 200, 100, &u, ov_a, ov_rev, art, art_rev, NULL, out_a, ref_a, true);

    /* Stats API bounds & reset; failed draw preserves counters. */
    gw_gpu_stats s = {0};
    CHECK(!gw_gpu_read_stats(NULL, &s));
    CHECK(!gw_gpu_read_stats(gpu, NULL));
    gw_gpu_reset_stats(NULL);
    gw_gpu_reset_stats(gpu);
    CHECK(gw_gpu_read_stats(gpu, &s));
    CHECK(s.draws == 0 && s.backdrop_renders == 0 && s.backdrop_reuses == 0 && s.copy_only == 0);
    CHECK(!gw_gpu_draw(gpu, 200, 100, &u, NULL, ov_rev + 5, NULL, art_rev, out_a));
    CHECK(gw_gpu_read_stats(gpu, &s));
    CHECK(s.draws == 0 && s.backdrop_renders == 0 && s.backdrop_reuses == 0);

    /* Independent gw_gpu instances on the same device do not share cache. */
    gw_gpu *other = gw_gpu_open_on(NULL, dev);
    CHECK(other != NULL);
    CHECK(gw_gpu_set_scale(other, .5f));
    assert_exact_vs_forced(other, 200, 100, &u, ov_a, 1, art, art_rev, NULL, out_a, ref_a, false);
    gw_gpu_close(other);
    /* Closing sibling leaves original retained backdrop usable. */
    assert_exact_vs_forced(gpu, 200, 100, &u, ov_a, ov_rev, art, art_rev, NULL, out_a, ref_a, true);

    free(ov_a);
    free(out_a);
    free(ref_a);
    free(ov);
    free(out);
    free(ref);
    gw_gpu_close(gpu);
}

static void validation_log(void *userdata, int category, SDL_LogPriority priority, const char *message) {
    SDL_AtomicInt *errors = userdata;
    (void)category;
    if (priority >= SDL_LOG_PRIORITY_ERROR || strstr(message, "SYNC-HAZARD") || strstr(message, "Validation Error")) {
        SDL_AtomicIncRef(errors);
        fprintf(stderr, "validation: %s\n", message);
    }
}

static void test_interleaved_validation(uint8_t *art) {
    SDL_LogOutputFunction prev_fn = NULL;
    void *prev_ud = NULL;
    SDL_GetLogOutputFunction(&prev_fn, &prev_ud);
    SDL_AtomicInt errors = {0};
    SDL_SetLogOutputFunction(validation_log, &errors);

    SDL_GPUDevice *dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, true, "vulkan");
    CHECK(dev != NULL);

    test_fast_paths(dev, art);
    test_invalidations(dev, art);

    /* Stress rapid render -> reuse -> dirty-rect reuse -> render cycles under validation. */
    gw_gpu *gpu = gw_gpu_open_on(NULL, dev);
    CHECK(gpu != NULL);
    CHECK(gw_gpu_set_scale(gpu, .5f));
    uint8_t *ov = malloc(TEST_BYTES);
    uint8_t *out = malloc(TEST_BYTES);
    uint8_t *ref = malloc(TEST_BYTES);
    CHECK(ov && out && ref);
    fill_overlay(ov, TEST_W, TEST_H, 77);

    gw_frame f = make_frame(false, 0.4f);
    gw_input in = {.hover = -1, .focus = -1, .held = -1, .target = -1};
    gw_layout l = {0};
    gw_uniforms u = {0};
    uint64_t rev = 1;
    for (int cycle = 0; cycle < 8; ++cycle) {
        build_scene(&u, &l, &f, &in, TEST_W, TEST_H, (cycle & 1) ? GW_AURORA : GW_GLASS, 2.0 + cycle * 0.5);
        CHECK(gw_gpu_draw(gpu, TEST_W, TEST_H, &u, cycle == 0 ? ov : NULL, rev, cycle == 0 ? art : NULL, 1, NULL));
        for (int hit = 0; hit < 4; ++hit) {
            SDL_Rect r = {10 + hit * 16, 12, 24, 16};
            patch_overlay(ov, TEST_W, r, (uint32_t)(cycle * 10 + hit));
            u.params[GW_STATE][1] = 0.2f + 0.15f * (float)hit;
            u.params[GW_POINTER][0] = 30.f + (float)hit * 25.f;
            CHECK(gw_gpu_draw_region(gpu, TEST_W, TEST_H, &u, ov, ++rev, NULL, 1, NULL, &r));
        }
        assert_exact_vs_forced(gpu, TEST_W, TEST_H, &u, ov, rev, art, 1, NULL, out, ref, true);
    }

    gw_gpu_stats s = {0};
    CHECK(gw_gpu_read_stats(gpu, &s));
    CHECK(s.backdrop_renders == 8 && s.backdrop_reuses == 40 && s.draws == 48);

    free(ov);
    free(out);
    free(ref);
    gw_gpu_close(gpu);
    SDL_DestroyGPUDevice(dev);

    SDL_SetLogOutputFunction(prev_fn, prev_ud);
    CHECK(SDL_GetAtomicInt(&errors) == 0);
}

static int compare_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a;
    uint64_t y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

static void run_benchmark(const uint8_t *art) {
    uint8_t *ov = calloc((size_t)BENCH_W * (size_t)BENCH_H, 4u);
    CHECK(ov != NULL);
    fill_overlay(ov, BENCH_W, BENCH_H, 5);

    /* Measure cold pipeline creation + first draw latency on a fresh non-validated device. */
    uint64_t t_open0 = SDL_GetTicksNS();
    gw_gpu *gpu = gw_gpu_open(NULL);
    uint64_t t_open1 = SDL_GetTicksNS();
    CHECK(gpu != NULL);

    gw_frame f = make_frame(false, 0.6f);
    gw_input in = {.hover = -1, .focus = -1, .held = -1, .target = -1};
    gw_layout l = {0};
    gw_uniforms u_cold = {0};
    build_scene(&u_cold, &l, &f, &in, BENCH_W, BENCH_H, GW_GLASS, 3.0);

    uint64_t t_draw0 = SDL_GetTicksNS();
    CHECK(gw_gpu_draw(gpu, BENCH_W, BENCH_H, &u_cold, ov, 1, art, 1, NULL));
    uint64_t t_draw1 = SDL_GetTicksNS();

    uint64_t t_scale0 = SDL_GetTicksNS();
    CHECK(gw_gpu_set_scale(gpu, .5f));
    uint64_t t_scale1 = SDL_GetTicksNS();

    uint64_t t_scaled_first0 = SDL_GetTicksNS();
    CHECK(gw_gpu_draw(gpu, BENCH_W, BENCH_H, &u_cold, NULL, 1, NULL, 1, NULL));
    uint64_t t_scaled_first1 = SDL_GetTicksNS();

    printf("Cold timings (%dx%d): open+glass_pipe %.2f ms, first 1.0x draw %.2f ms, "
           "set_scale(0.5)+pipes %.2f ms, first 0.5x draw %.2f ms\n",
           BENCH_W, BENCH_H, (double)(t_open1 - t_open0) * 1e-6, (double)(t_draw1 - t_draw0) * 1e-6,
           (double)(t_scale1 - t_scale0) * 1e-6, (double)(t_scaled_first1 - t_scaled_first0) * 1e-6);

    const gw_style styles[] = {GW_GLASS, GW_AURORA};
    const char *names[] = {"glass", "aurora"};
    const float scales[] = {.75f, .5f};

    for (size_t ti = 0; ti < sizeof styles / sizeof *styles; ++ti) {
        gw_uniforms live[2] = {0};
        gw_uniforms paused[2] = {0};
        build_scene(&live[0], &l, &f, &in, BENCH_W, BENCH_H, styles[ti], 5.0);
        build_scene(&live[1], &l, &f, &in, BENCH_W, BENCH_H, styles[ti], 5.05);
        paused[0] = live[0];
        paused[1] = live[0];
        paused[1].params[GW_STATE][1] = 0.85f;
        paused[1].params[GW_POINTER][0] = 640.f;
        paused[1].params[GW_POINTER][2] = (float)GW_VOLUME;
        paused[1].params[GW_CONTACT][0] = 0.8f;

        for (size_t si = 0; si < sizeof scales / sizeof *scales; ++si) {
            CHECK(gw_gpu_set_scale(gpu, scales[si]));
            CHECK(gw_gpu_draw(gpu, BENCH_W, BENCH_H, &live[0], NULL, 1, NULL, 1, NULL));

            uint64_t live_ns[BENCH_SAMPLES] = {0};
            uint64_t reuse_ns[BENCH_SAMPLES] = {0};

            gw_gpu_reset_stats(gpu);
            for (int j = 0; j < BENCH_SAMPLES; ++j) {
                uint64_t t0 = SDL_GetTicksNS();
                CHECK(gw_gpu_draw(gpu, BENCH_W, BENCH_H, &live[(j + 1) & 1], NULL, 1, NULL, 1, NULL));
                live_ns[j] = SDL_GetTicksNS() - t0;
            }
            gw_gpu_stats st_live = {0};
            CHECK(gw_gpu_read_stats(gpu, &st_live));
            CHECK(st_live.backdrop_renders == BENCH_SAMPLES && st_live.backdrop_reuses == 0);

            CHECK(gw_gpu_draw(gpu, BENCH_W, BENCH_H, &paused[0], NULL, 1, NULL, 1, NULL));
            gw_gpu_reset_stats(gpu);
            for (int j = 0; j < BENCH_SAMPLES; ++j) {
                uint64_t t0 = SDL_GetTicksNS();
                CHECK(gw_gpu_draw(gpu, BENCH_W, BENCH_H, &paused[j & 1], NULL, 1, NULL, 1, NULL));
                reuse_ns[j] = SDL_GetTicksNS() - t0;
            }
            gw_gpu_stats st_reuse = {0};
            CHECK(gw_gpu_read_stats(gpu, &st_reuse));
            CHECK(st_reuse.backdrop_renders == 0 && st_reuse.backdrop_reuses == BENCH_SAMPLES);

            qsort(live_ns, BENCH_SAMPLES, sizeof live_ns[0], compare_u64);
            qsort(reuse_ns, BENCH_SAMPLES, sizeof reuse_ns[0], compare_u64);
            double med_live = (double)live_ns[BENCH_SAMPLES / 2] * 1e-6;
            double med_reuse = (double)reuse_ns[BENCH_SAMPLES / 2] * 1e-6;
            printf("bench %-6s %dx%d scale %.2f (n=%d): live %.3f ms, retained %.3f ms (%.2fx)\n", names[ti], BENCH_W,
                   BENCH_H, scales[si], BENCH_SAMPLES, med_live, med_reuse,
                   med_reuse > 0.0 ? med_live / med_reuse : 0.0);
        }
    }

    gw_gpu_close(gpu);
    free(ov);
}

int main(int argc, char **argv) {
    bool bench = argc == 2 && strcmp(argv[1], "--bench") == 0;
    CHECK(argc == 1 || bench);
    if (!SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "offscreen", SDL_HINT_OVERRIDE) ||
        !SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        fprintf(stderr, "%s\n", SDL_GetError());
        return 1;
    }

    uint8_t *art = malloc((size_t)GW_ART_W * (size_t)GW_ART_H * 4u);
    CHECK(art != NULL);
    fill_art(art, 1);

    test_interleaved_validation(art);
    puts("retained backdrop tests passed");

    if (bench) {
        run_benchmark(art);
    }

    free(art);
    SDL_Quit();
    return 0;
}
