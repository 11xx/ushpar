#include "glasswave.h"
#include "gpu.h"
#include "gw_snapshot.h"
#include "profile.h"
#include "scene.h"
#include "../scenarios/scene_data.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr)                                                                                                    \
    do {                                                                                                               \
        if (!(expr)) {                                                                                                 \
            fprintf(stderr, "focus:%d: %s (%s)\n", __LINE__, #expr, SDL_GetError());                                   \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

static void fill_asymmetric_bright_cover(uint8_t *rgba, int side, float cx, float cy) {
    for (int y = 0; y < side; ++y) {
        float v = ((float)y + 0.5f) / (float)side;
        for (int x = 0; x < side; ++x) {
            float u = ((float)x + 0.5f) / (float)side;
            float dx = u - cx;
            float dy = v - cy;
            float r = sqrtf(dx * dx + dy * dy);
            float disc = r < 0.16f ? 1.0f : expf(-((r - 0.16f) * (r - 0.16f)) / 0.012f);
            float sky_r = 12.0f + 16.0f * (1.0f - v);
            float sky_g = 22.0f + 34.0f * (1.0f - v);
            float sky_b = 52.0f + 78.0f * (1.0f - v);
            float rr = sky_r + disc * (255.0f - sky_r);
            float gg = sky_g + disc * (178.0f - sky_g);
            float bb = sky_b + disc * (42.0f - sky_b);
            if (v > 0.62f) {
                float sea = fminf(1.0f, (v - 0.62f) / 0.38f);
                rr *= 0.25f + 0.55f * expf(-dx * dx * 38.0f) * (1.0f - 0.4f * sea);
                gg *= 0.28f + 0.45f * expf(-dx * dx * 38.0f) * (1.0f - 0.4f * sea);
                bb = fminf(255.0f, bb * 0.45f + 18.0f);
            }
            size_t off = ((size_t)y * (size_t)side + (size_t)x) * 4u;
            rgba[off + 0] = (uint8_t)fminf(255.0f, fmaxf(0.0f, rr));
            rgba[off + 1] = (uint8_t)fminf(255.0f, fmaxf(0.0f, gg));
            rgba[off + 2] = (uint8_t)fminf(255.0f, fmaxf(0.0f, bb));
            rgba[off + 3] = 255u;
        }
    }
}

static void fill_monochrome_cover(uint8_t *rgba, int side) {
    for (int y = 0; y < side; ++y) {
        float v = ((float)y + 0.5f) / (float)side;
        for (int x = 0; x < side; ++x) {
            float u = ((float)x + 0.5f) / (float)side;
            float g = 28.0f + 160.0f * expf(-((u - 0.5f) * (u - 0.5f) + (v - 0.42f) * (v - 0.42f)) * 7.0f);
            uint8_t val = (uint8_t)fminf(255.0f, fmaxf(0.0f, g));
            size_t off = ((size_t)y * (size_t)side + (size_t)x) * 4u;
            rgba[off + 0] = val;
            rgba[off + 1] = val;
            rgba[off + 2] = val;
            rgba[off + 3] = 255u;
        }
    }
}

static double region_rms(const uint8_t *a, const uint8_t *b, int w, int x0, int y0, int x1, int y1) {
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

static int region_max_abs(const uint8_t *a, const uint8_t *b, int w, int h) {
    int worst = 0;
    size_t n = (size_t)w * (size_t)h * 4u;
    for (size_t i = 0; i < n; i += 4u) {
        for (int c = 0; c < 3; ++c) {
            int d = abs((int)a[i + c] - (int)b[i + c]);
            if (d > worst) {
                worst = d;
            }
        }
    }
    return worst;
}

static bool boxes_overlap(gw_box a, gw_box b) {
    if (a.w <= 0.0f || a.h <= 0.0f || b.w <= 0.0f || b.h <= 0.0f) {
        return false;
    }
    return a.x < b.x + b.w && a.x + a.w > b.x && a.y < b.y + b.h && a.y + a.h > b.y;
}

static gw_frame make_track_frame(const uint8_t *cover_rgba, int cover_side, uint64_t img_rev, double progress) {
    gw_frame f = gw_demo_sample(progress, 0, false, false);
    f.connected = true;
    f.playing = true;
    f.can_seek = true;
    f.can_volume = true;
    f.can_like = true;
    f.can_move = true;
    f.duration = 272.0;
    f.elapsed = progress * f.duration;
    f.tracks[0].rgba = cover_rgba;
    f.tracks[0].width = cover_rgba ? cover_side : 0;
    f.tracks[0].height = cover_rgba ? cover_side : 0;
    f.tracks[0].image_revision = img_rev;
    for (int i = 0; i < GW_BANDS; ++i) {
        f.bands[i] = 0.25f + 0.35f * sinf((float)i * 0.4f + 0.5f) * sinf((float)i * 0.4f + 0.5f);
    }
    return f;
}

static gw_view *open_view(gw_scene *s, SDL_GPUDevice *dev, bool reduced) {
    gw_host host = {.device = dev};
    gw_view *v = gw_project(s, NULL, GW_GLASS, reduced, dev ? &host : NULL);
    CHECK(v != NULL);
    CHECK(!strcmp(gw_driver(v), dev ? "vulkan" : "cpu"));
    return v;
}

static void test_hints_validation_and_t0_bit_identity(SDL_GPUDevice *dev) {
    const int w = 320, h = 200;
    const size_t bytes = (size_t)w * (size_t)h * 4u;
    uint8_t *cover = malloc(128u * 128u * 4u);
    uint8_t *img_leg = malloc(bytes);
    uint8_t *img_foc = malloc(bytes);
    uint8_t *img_dock = malloc(bytes);
    CHECK(cover && img_leg && img_foc && img_dock);
    fill_asymmetric_bright_cover(cover, 128, 0.68f, 0.32f);

    gw_scene *s = gw_scene_open(true);
    CHECK(s != NULL);
    gw_view *v_leg = open_view(s, dev, false);
    gw_view *v_foc = open_view(s, dev, false);
    gw_view *v_dock = open_view(s, dev, false);

    gw_viewport vp_full = {.placement = GW_FULL, .width = w, .height = h, .scale = 1.0f, .visible = true};
    gw_viewport vp_focus = {.placement = GW_FOCUS_VIEW, .width = w, .height = h, .scale = 1.0f, .visible = true};
    gw_viewport vp_dock = {.placement = GW_DOCK, .width = w, .height = h, .scale = 1.0f, .visible = true};
    CHECK(gw_place(v_leg, vp_full) && gw_place(v_foc, vp_focus) && gw_place(v_dock, vp_dock));

    /* NaN/Inf/out-of-range hints must clamp safely without crashing. */
    gw_set_focus(NULL, NULL);
    gw_focus_hints bad = {
        .focus_t = NAN,
        .focal_u = INFINITY,
        .focal_v = -INFINITY,
        .horizon_y = NAN,
        .chroma_sat = 99.0f,
        .abstract_fallback = false,
    };
    gw_set_focus(v_foc, &bad);

    /* Dock placement must ignore focus_t = 1.0 (bit-identical to focus_t = 0.0 on GW_DOCK)
     * and apply bounded tapered dock optics (distinct from GW_FULL). */
    gw_frame f = make_track_frame(cover, 128, 1, 0.36);
    CHECK(gw_scene_tick(s, (gw_tick){.sequence = 1, .now_sec = 2.5}, &f));
    uint8_t *img_dock0 = malloc(bytes);
    CHECK(img_dock0 != NULL);
    CHECK(gw_present(v_dock, img_dock0));
    gw_focus_hints dock_hints = {
        .focus_t = 1.0f, .focal_u = 0.5f, .focal_v = 0.4f, .horizon_y = 0.52f, .chroma_sat = 0.7f};
    gw_set_focus(v_dock, &dock_hints);

    CHECK(gw_present(v_leg, img_leg) && gw_present(v_foc, img_foc) && gw_present(v_dock, img_dock));
    /* focus_t == 0 (including from NaN fallback) must be bit-identical to legacy Listen! */
    CHECK(memcmp(img_leg, img_foc, bytes) == 0);
    /* GW_DOCK must ignore focus_t = 1.0 and stay bounded/tapered (distinct from GW_FULL). */
    CHECK(memcmp(img_dock0, img_dock, bytes) == 0);
    CHECK(memcmp(img_leg, img_dock, bytes) != 0);
    gw_snapshot dock_snap;
    CHECK(gw_last_snapshot(v_dock, &dock_snap));
    CHECK(dock_snap.uniforms->params[GW_WAVE_GEOM][0] == 1.0f);
    CHECK(dock_snap.uniforms->params[GW_WAVE_GEOM][2] == 1.0f);
    free(img_dock0);

    gw_snapshot snap;
    CHECK(gw_last_snapshot(v_foc, &snap));
    for (int r = GW_FOCUS_STATE; r <= GW_FOCUS_CHROME; ++r) {
        for (int c = 0; c < 4; ++c) {
            CHECK(snap.uniforms->params[r][c] == 0.0f);
        }
    }

    /* Out-of-bounds finite values clamp strictly into valid ranges. */
    gw_focus_hints oob = {
        .focus_t = 5.0f,
        .focal_u = -3.0f,
        .focal_v = 4.0f,
        .horizon_y = -2.0f,
        .chroma_sat = 7.0f,
        .abstract_fallback = false,
    };
    gw_set_focus(v_foc, &oob);
    CHECK(gw_present(v_foc, img_foc) && gw_last_snapshot(v_foc, &snap));
    CHECK(snap.uniforms->params[GW_FOCUS_STATE][0] == 1.0f);
    CHECK(snap.uniforms->params[GW_FOCUS_STATE][1] >= 0.15f && snap.uniforms->params[GW_FOCUS_STATE][1] <= 0.80f);
    CHECK(snap.uniforms->params[GW_FOCUS_FOCAL][0] == 0.0f && snap.uniforms->params[GW_FOCUS_FOCAL][1] == 1.0f);
    CHECK(snap.uniforms->params[GW_FOCUS_FOCAL][3] == 1.0f);

    /* Leaving GW_FOCUS_VIEW back to GW_FULL must cleanly reset Focus and match legacy bit-for-bit. */
    CHECK(gw_place(v_foc, vp_full));
    CHECK(gw_present(v_foc, img_foc));
    CHECK(memcmp(img_leg, img_foc, bytes) == 0);

    gw_close(v_dock);
    gw_close(v_foc);
    gw_close(v_leg);
    gw_scene_close(s);
    free(cover);
    free(img_leg);
    free(img_foc);
    free(img_dock);
    printf("[PASS] hints_validation_and_t0_bit_identity (%s)\n", dev ? "vulkan" : "cpu");
}

static void test_continuous_expansion_and_collapse(SDL_GPUDevice *dev) {
    const int w = 480, h = 300;
    const size_t bytes = (size_t)w * (size_t)h * 4u;
    uint8_t *cover = malloc(128u * 128u * 4u);
    uint8_t *img0 = malloc(bytes);
    uint8_t *img_mid = malloc(bytes);
    uint8_t *img1 = malloc(bytes);
    uint8_t *img_back = malloc(bytes);
    uint8_t *img_listen = malloc(bytes);
    CHECK(cover && img0 && img_mid && img1 && img_back && img_listen);
    fill_asymmetric_bright_cover(cover, 128, 0.50f, 0.34f);

    gw_scene *s = gw_scene_open(true);
    CHECK(s != NULL);
    gw_view *v_listen = open_view(s, dev, false);
    gw_view *v_focus = open_view(s, dev, false);
    CHECK(gw_place(v_listen, (gw_viewport){.placement = GW_FULL, .width = w, .height = h, .scale = 1, .visible = true}));
    CHECK(gw_place(v_focus,
                   (gw_viewport){.placement = GW_FOCUS_VIEW, .width = w, .height = h, .scale = 1, .visible = true}));

    gw_frame f = make_track_frame(cover, 128, 10, 0.36);
    CHECK(gw_scene_tick(s, (gw_tick){.sequence = 1, .now_sec = 4.0}, &f));
    gw_sample smp;
    CHECK(gw_scene_sample(s, &smp) && smp.solver_steps == 1);

    gw_focus_hints hints = {
        .focus_t = 0.0f, .focal_u = 0.50f, .focal_v = 0.34f, .horizon_y = 0.52f, .chroma_sat = 0.85f};
    gw_set_focus(v_focus, &hints);
    CHECK(gw_present(v_listen, img_listen) && gw_present(v_focus, img0));
    CHECK(memcmp(img_listen, img0, bytes) == 0);

    hints.focus_t = 0.5f;
    gw_set_focus(v_focus, &hints);
    CHECK(gw_present(v_focus, img_mid));
    gw_snapshot snap_mid;
    CHECK(gw_last_snapshot(v_focus, &snap_mid));
    CHECK(fabsf(snap_mid.uniforms->params[GW_FOCUS_STATE][0] - 0.5f) < 1e-4f);
    CHECK(fabsf(snap_mid.uniforms->params[GW_WATER_SURFACE][0] - 0.5f) < 1e-4f);

    hints.focus_t = 1.0f;
    gw_set_focus(v_focus, &hints);
    CHECK(gw_present(v_focus, img1));
    gw_snapshot snap_full;
    CHECK(gw_last_snapshot(v_focus, &snap_full));
    CHECK(fabsf(snap_full.uniforms->params[GW_FOCUS_STATE][0] - 1.0f) < 1e-4f);
    CHECK(fabsf(snap_full.uniforms->params[GW_WATER_SURFACE][0] - 1.0f) < 1e-4f);
    CHECK(snap_full.uniforms->params[GW_FOCUS_CHROME][3] == 1.0f);
    CHECK(gw_controls(v_focus)->visible == 0);

    double d0_mid = region_rms(img0, img_mid, w, 0, 0, w, h);
    double dmid_1 = region_rms(img_mid, img1, w, 0, 0, w, h);
    double d0_1 = region_rms(img0, img1, w, 0, 0, w, h);
    CHECK(d0_mid > 6.0 && dmid_1 > 6.0 && d0_1 > 12.0);

    /* Collapse back to t = 0.0 on the exact same scene clock: must restore bit-identical Listen output! */
    hints.focus_t = 0.0f;
    gw_set_focus(v_focus, &hints);
    CHECK(gw_present(v_focus, img_back));
    CHECK(memcmp(img_listen, img_back, bytes) == 0);

    /* Confirm single shared scene stepped once total despite presenting two views multiple times. */
    CHECK(gw_scene_sample(s, &smp) && smp.solver_steps == 1 && smp.clock == 4.0);

    gw_close(v_focus);
    gw_close(v_listen);
    gw_scene_close(s);
    free(cover);
    free(img0);
    free(img_mid);
    free(img1);
    free(img_back);
    free(img_listen);
    printf("[PASS] continuous_expansion_and_collapse (%s: rms 0->0.5=%.2f 0.5->1=%.2f 0->1=%.2f)\n",
           dev ? "vulkan" : "cpu", d0_mid, dmid_1, d0_1);
}

static void test_curved_seek_crossing_and_track_change(void) {
    const int dims[2][2] = {{1280, 800}, {1920, 1080}};
    uint8_t *cover = malloc(128u * 128u * 4u);
    CHECK(cover != NULL);
    fill_asymmetric_bright_cover(cover, 128, 0.52f, 0.35f);

    for (int di = 0; di < 2; ++di) {
        int w = dims[di][0], h = dims[di][1];
        gw_scene *s = gw_scene_open(true);
        gw_view *v = open_view(s, NULL, false);
        CHECK(gw_place(v, (gw_viewport){.placement = GW_FOCUS_VIEW, .width = w, .height = h, .scale = 1, .visible = true}));

        gw_frame f = make_track_frame(cover, 128, 20, 0.36);
        gw_tick tk = {.sequence = 1, .now_sec = 3.0};
        CHECK(gw_scene_tick(s, tk, &f));

        /* Record Listen Up-Next card positions at t = 0 to test zero ghost hits at t = 1. */
        CHECK(gw_present(v, NULL));
        gw_layout listen_layout = *gw_controls(v);
        CHECK(listen_layout.visible >= 3);

        gw_focus_hints hints = {
            .focus_t = 1.0f, .focal_u = 0.52f, .focal_v = 0.35f, .horizon_y = 0.52f, .chroma_sat = 0.85f};
        gw_set_focus(v, &hints);
        CHECK(gw_present(v, NULL));
        const gw_layout *l = gw_controls(v);

        /* 1. Verify minimal chrome & zero Up-Next shelf controls. */
        CHECK(l->visible == 0);
        int c_exit = 0, c_seek = 0, c_prev = 0, c_tog = 0, c_fwd = 0;
        for (int i = 0; i < l->n; ++i) {
            gw_action a = l->control[i].action;
            CHECK(a == GW_EXIT || a == GW_SEEK || a == GW_PREVIOUS || a == GW_TOGGLE || a == GW_FORWARD);
            if (a == GW_EXIT) {
                ++c_exit;
                CHECK(strstr(l->control[i].name, "Focus") != NULL);
            } else if (a == GW_SEEK) {
                ++c_seek;
            } else if (a == GW_PREVIOUS) {
                ++c_prev;
            } else if (a == GW_TOGGLE) {
                ++c_tog;
            } else if (a == GW_FORWARD) {
                ++c_fwd;
            }
        }
        CHECK(c_exit == 1 && c_seek == 1 && c_prev == 1 && c_tog == 1 && c_fwd == 1);

        /* Zero ghost hits when clicking where Listen Up-Next cards used to sit. */
        for (int ci = 0; ci < listen_layout.visible; ++ci) {
            gw_box card = listen_layout.cards[ci];
            float cx = card.x + 0.5f * card.w, cy = card.y + 0.5f * card.h;
            SDL_Event down = {.button = {.type = SDL_EVENT_MOUSE_BUTTON_DOWN, .button = SDL_BUTTON_LEFT, .x = cx, .y = cy}};
            SDL_Event up = {.button = {.type = SDL_EVENT_MOUSE_BUTTON_UP, .button = SDL_BUTTON_LEFT, .x = cx, .y = cy}};
            gw_intent out = {0};
            gw_event(v, NULL, &down, &out);
            CHECK(out.action != GW_PLAY);
            gw_event(v, NULL, &up, &out);
            CHECK(out.action != GW_PLAY);
        }

        /* 2. Verify strictly monotone straight horizontal Focus axis (zero Z-axis recession warp). */
        float prev_x = -1e9f, min_z = 1e9f, max_z = -1e9f, min_sc = 1e9f, max_sc = -1e9f;
        for (int i = 0; i <= 100; ++i) {
            gw_focus_point pt;
            CHECK(gw_focus_sample_u(l, (float)i / 100.0f, &pt));
            CHECK(pt.x > prev_x);
            prev_x = pt.x;
            if (pt.z < min_z) {
                min_z = pt.z;
            }
            if (pt.z > max_z) {
                max_z = pt.z;
            }
            if (pt.scale < min_sc) {
                min_sc = pt.scale;
            }
            if (pt.scale > max_sc) {
                max_sc = pt.scale;
            }
        }
        CHECK(fabsf(min_z) < 1e-3f && fabsf(max_z) < 1e-3f && fabsf(min_sc - 1.0f) < 1e-3f &&
              fabsf(max_sc - 1.0f) < 1e-3f);

        /* 3. Exact pointer click seek at 15%, 36%, and 80% on the curved wave path. */
        const float targets[3] = {0.15f, 0.36f, 0.80f};
        for (int ti = 0; ti < 3; ++ti) {
            gw_focus_point pt;
            CHECK(gw_focus_sample_u(l, targets[ti], &pt));
            SDL_Event down = {
                .button = {.type = SDL_EVENT_MOUSE_BUTTON_DOWN, .button = SDL_BUTTON_LEFT, .x = pt.x, .y = pt.y}};
            SDL_Event up = {
                .button = {.type = SDL_EVENT_MOUSE_BUTTON_UP, .button = SDL_BUTTON_LEFT, .x = pt.x, .y = pt.y}};
            gw_intent out = {0};
            CHECK(gw_event(v, NULL, &down, &out) && out.action == GW_NONE);
            CHECK(gw_selection(v)->held_action == GW_SEEK);
            CHECK(gw_event(v, NULL, &up, &out) && out.action == GW_SEEK);
            CHECK(fabs(out.value - (double)targets[ti]) < 0.005);
        }

        /* 4. Continuous drag from 15% -> 36% -> 80% across depth inflections: monotone, zero jumps. */
        gw_focus_point p15, p80;
        CHECK(gw_focus_sample_u(l, 0.15f, &p15) && gw_focus_sample_u(l, 0.80f, &p80));
        SDL_Event d_start = {
            .button = {.type = SDL_EVENT_MOUSE_BUTTON_DOWN, .button = SDL_BUTTON_LEFT, .x = p15.x, .y = p15.y}};
        gw_intent out = {0};
        CHECK(gw_event(v, NULL, &d_start, &out) && gw_selection(v)->held_action == GW_SEEK);
        double prev_u = gw_selection(v)->preview;
        for (int step = 1; step <= 26; ++step) {
            float u = 0.15f + (0.80f - 0.15f) * ((float)step / 26.0f);
            gw_focus_point pm;
            CHECK(gw_focus_sample_u(l, u, &pm));
            SDL_Event mot = {.motion = {.type = SDL_EVENT_MOUSE_MOTION, .x = pm.x, .y = pm.y}};
            gw_event(v, NULL, &mot, &out);
            CHECK(out.action == GW_NONE && gw_selection(v)->held_action == GW_SEEK);
            double cur_u = gw_selection(v)->preview;
            CHECK(cur_u >= prev_u - 1e-4 && fabs(cur_u - (double)u) < 0.01);
            prev_u = cur_u;
        }
        SDL_Event d_end = {
            .button = {.type = SDL_EVENT_MOUSE_BUTTON_UP, .button = SDL_BUTTON_LEFT, .x = p80.x, .y = p80.y}};
        CHECK(gw_event(v, NULL, &d_end, &out) && out.action == GW_SEEK);
        CHECK(fabs(out.value - 0.80) < 0.005);

        /* 5. Keyboard seek Left/Right and Escape collapse. */
        SDL_Event right = {.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_RIGHT}};
        SDL_Event left = {.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_LEFT}};
        SDL_Event esc = {.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_ESCAPE}};
        CHECK(gw_event(v, NULL, &right, &out) && out.action == GW_SEEK &&
              fabs(out.value - (f.elapsed + 5.0) / f.duration) < 1e-5);
        CHECK(gw_event(v, NULL, &left, &out) && out.action == GW_SEEK &&
              fabs(out.value - (f.elapsed - 5.0) / f.duration) < 1e-5);
        CHECK(gw_event(v, NULL, &esc, &out) && out.action == GW_EXIT);

        /* 6. Track change mid-gesture must cancel cleanly without emitting a stale seek jump. */
        gw_focus_point p36, p62;
        CHECK(gw_focus_sample_u(l, 0.36f, &p36) && gw_focus_sample_u(l, 0.62f, &p62));
        SDL_Event d_mid = {
            .button = {.type = SDL_EVENT_MOUSE_BUTTON_DOWN, .button = SDL_BUTTON_LEFT, .x = p36.x, .y = p36.y}};
        SDL_Event m_mid = {.motion = {.type = SDL_EVENT_MOUSE_MOTION, .x = p62.x, .y = p62.y}};
        SDL_Event u_mid = {
            .button = {.type = SDL_EVENT_MOUSE_BUTTON_UP, .button = SDL_BUTTON_LEFT, .x = p62.x, .y = p62.y}};
        CHECK(gw_event(v, NULL, &d_mid, &out) && gw_selection(v)->held_action == GW_SEEK);
        gw_event(v, NULL, &m_mid, &out);
        CHECK(fabs(gw_selection(v)->preview - 0.62) < 0.01);
        ++tk.sequence;
        tk.now_sec += 0.1;
        ++f.epoch;
        snprintf(f.tracks[0].id, sizeof f.tracks[0].id, "occurrence-next-track");
        snprintf(f.tracks[0].title, sizeof f.tracks[0].title, "Different Track");
        f.elapsed = 0.0;
        CHECK(gw_scene_tick(s, tk, &f));
        CHECK(gw_selection(v)->held < 0);
        CHECK(gw_present(v, NULL));
        CHECK(!gw_event(v, NULL, &u_mid, &out) && out.action == GW_NONE);

        /* 7. Verify zero bounding-box overlap among text & chrome at 1280x800 and 1920x1080. */
        l = gw_controls(v);
        gw_box elapsed_box = {l->track.x, l->track.y + 7.0f * l->scale, 172.0f * l->scale, 40.0f * l->scale};
        gw_box total_box = {l->track.x + l->track.w - 172.0f * l->scale, l->track.y + 7.0f * l->scale,
                            172.0f * l->scale, 40.0f * l->scale};
        CHECK(!boxes_overlap(elapsed_box, total_box));
        CHECK(!boxes_overlap(elapsed_box, l->hero));
        CHECK(!boxes_overlap(total_box, l->hero));
        CHECK(!boxes_overlap(l->hero, l->byline));
        CHECK(!boxes_overlap(l->byline, l->dial));
        CHECK(!boxes_overlap(l->wave, l->hero));
        for (int i = 0; i < l->n; ++i) {
            if (l->control[i].action == GW_EXIT) {
                CHECK(!boxes_overlap(l->control[i].rect, l->hero));
                CHECK(!boxes_overlap(l->control[i].rect, l->wave));
            }
            if (l->control[i].action == GW_PREVIOUS || l->control[i].action == GW_FORWARD) {
                CHECK(!boxes_overlap(l->control[i].rect, l->byline));
                CHECK(!boxes_overlap(l->control[i].rect, l->dial));
            }
        }

        gw_close(v);
        gw_scene_close(s);
    }

    free(cover);
    printf("[PASS] curved_seek_crossing_and_track_change (1280x800 & 1920x1080)\n");
}

static void test_lens_parallax_angle_and_contact_patch(SDL_GPUDevice *dev) {
    const int w = 480, h = 270;
    const size_t bytes = (size_t)w * (size_t)h * 4u;
    uint8_t *cover = malloc(128u * 128u * 4u);
    uint8_t *imgs[3] = {malloc(bytes), malloc(bytes), malloc(bytes)};
    CHECK(cover && imgs[0] && imgs[1] && imgs[2]);
    /* Asymmetric bright warm disc on the upper-right of a cool indigo sky. */
    fill_asymmetric_bright_cover(cover, 128, 0.72f, 0.28f);

    const float seeks[3] = {0.15f, 0.36f, 0.80f};
    float lens_x[3], lens_y[3], lens_r[3];
    double lens_warm_cx[3];

    gw_scene *s = gw_scene_open(true);
    gw_view *v = open_view(s, dev, false);
    CHECK(gw_place(v, (gw_viewport){.placement = GW_FOCUS_VIEW, .width = w, .height = h, .scale = 1, .visible = true}));

    gw_focus_hints hints = {
        .focus_t = 1.0f,
        .focal_u = 0.72f,
        .focal_v = 0.28f,
        .horizon_y = 0.50f,
        .chroma_sat = 0.85f,
        .abstract_fallback = false,
    };
    gw_set_focus(v, &hints);

    for (int k = 0; k < 3; ++k) {
        gw_frame f = make_track_frame(cover, 128, 30, seeks[k]);
        CHECK(gw_scene_tick(s, (gw_tick){.sequence = (uint64_t)(k + 1), .now_sec = 2.0, .seek_generation = (uint64_t)(k + 1)},
                            &f));
        CHECK(gw_present(v, imgs[k]));
        gw_snapshot snap;
        CHECK(gw_last_snapshot(v, &snap));
        /* Confirm distant parallax < 1 so near fins move faster than the distant horizon feature. */
        CHECK(snap.uniforms->params[GW_ENV_ARTWORK][3] < 0.45f);
        lens_x[k] = snap.uniforms->params[GW_FOCUS_LENS][0];
        lens_y[k] = snap.uniforms->params[GW_FOCUS_LENS][1];
        lens_r[k] = snap.uniforms->params[GW_FOCUS_LENS][3];
        CHECK(fabsf(lens_x[k] - snap.uniforms->params[GW_LENS][0]) < 1e-3f);
        CHECK(fabsf(lens_y[k] - snap.uniforms->params[GW_LENS][1]) < 1e-3f);

        /* Compare artwork lens vs abstract-only lens to isolate the distant bright artwork feature inside the lens! */
        gw_uniforms u_art = *snap.uniforms;
        gw_uniforms u_abs = u_art;
        u_abs.params[GW_FOCUS_STATE][3] = 1.0f;
        u_abs.params[GW_ENV_HORIZON][3] = 0.0f;
        memset(u_art.fins, 0, sizeof u_art.fins);
        memset(u_abs.fins, 0, sizeof u_abs.fins);
        uint8_t *a_buf = malloc(bytes);
        uint8_t *b_buf = malloc(bytes);
        CHECK(a_buf && b_buf);
        CHECK(gw_software(w, h, &u_art, NULL, snap.atlas, a_buf));
        CHECK(gw_software(w, h, &u_abs, NULL, snap.atlas, b_buf));

        /* Measure horizontal centroid (normalized in [-1, 1] inside the lens) of the bright distant feature! */
        double wx = 0.0, ws = 0.0;
        int lx = (int)lens_x[k], ly = (int)lens_y[k], lr = (int)(lens_r[k] * 0.85f);
        for (int dy = -lr; dy <= lr; ++dy) {
            int yy = ly + dy;
            if (yy < 0 || yy >= h) {
                continue;
            }
            for (int dx = -lr; dx <= lr; ++dx) {
                if (dx * dx + dy * dy > lr * lr) {
                    continue;
                }
                int xx = lx + dx;
                if (xx < 0 || xx >= w) {
                    continue;
                }
                size_t off = ((size_t)yy * (size_t)w + (size_t)xx) * 4u;
                double da = ((double)a_buf[off] - (double)a_buf[off + 2]) -
                            ((double)b_buf[off] - (double)b_buf[off + 2]);
                if (da > 6.0) {
                    double nx = (double)dx / (double)lr;
                    wx += nx * da;
                    ws += da;
                }
            }
        }
        CHECK(ws > 500.0);
        lens_warm_cx[k] = wx / ws;
        free(a_buf);
        free(b_buf);
    }

    /* Straight horizontal Focus path sweeps lens_x cleanly across 15%, 36%, 80% with uniform scale. */
    CHECK(lens_x[0] + 40.0f < lens_x[1] && lens_x[1] + 80.0f < lens_x[2]);
    CHECK(fabsf(lens_y[0] - lens_y[1]) < 1.0f && fabsf(lens_r[0] - lens_r[1]) < 1.0f);
    /* Distant bright feature refracts through the converging sphere at a measurably shifting
     * angle across 15% -> 36% -> 80% (inverted ball-lens image moves left -> right as the orb
     * sweeps rightward past the distant feature). */
    if (!(lens_warm_cx[0] < lens_warm_cx[1] && lens_warm_cx[1] < lens_warm_cx[2] &&
          lens_warm_cx[2] - lens_warm_cx[0] > 0.12)) {
        fprintf(stderr, "focus lens angle shift failed: feature_nx=[%.3f, %.3f, %.3f]\n",
                lens_warm_cx[0], lens_warm_cx[1], lens_warm_cx[2]);
        exit(1);
    }

    /* Contact reflection patch on the water surface beneath the orb tracks lens_x across 15%, 36%, 80%. */
    for (int k = 0; k < 3; ++k) {
        int other = (k + 2) % 3;
        int cx = (int)lens_x[k];
        int py0 = (int)(lens_y[k] + 0.90f * lens_r[k]);
        int py1 = py0 + 18;
        if (py0 < 0) {
            py0 = 0;
        }
        if (py1 > h) {
            py1 = h;
        }
        double sum_here = 0.0, sum_away = 0.0;
        for (int y = py0; y < py1; ++y) {
            for (int dx = -16; dx <= 16; ++dx) {
                int xx = cx + dx;
                if (xx < 0 || xx >= w) {
                    continue;
                }
                size_t off = ((size_t)y * (size_t)w + (size_t)xx) * 4u;
                sum_here += (double)imgs[k][off] + imgs[k][off + 1] + imgs[k][off + 2];
                sum_away += (double)imgs[other][off] + imgs[other][off + 1] + imgs[other][off + 2];
            }
        }
        CHECK(sum_here > sum_away + 1500.0);
    }

    gw_close(v);
    gw_scene_close(s);
    free(cover);
    free(imgs[0]);
    free(imgs[1]);
    free(imgs[2]);
    printf("[PASS] lens_parallax_angle_and_contact_patch (%s: feature_nx=[%.3f, %.3f, %.3f])\n",
           dev ? "vulkan" : "cpu", lens_warm_cx[0], lens_warm_cx[1], lens_warm_cx[2]);
}

static void test_fallbacks_and_reduced_motion(SDL_GPUDevice *dev) {
    const int w = 360, h = 225;
    const size_t bytes = (size_t)w * (size_t)h * 4u;
    uint8_t *mono = malloc(128u * 128u * 4u);
    uint8_t *art = malloc(128u * 128u * 4u);
    uint8_t *out_a = malloc(bytes);
    uint8_t *out_b = malloc(bytes);
    CHECK(mono && art && out_a && out_b);
    fill_monochrome_cover(mono, 128);
    fill_asymmetric_bright_cover(art, 128, 0.5f, 0.35f);

    gw_scene *s = gw_scene_open(true);
    gw_view *v = open_view(s, dev, false);
    CHECK(gw_place(v, (gw_viewport){.placement = GW_FOCUS_VIEW, .width = w, .height = h, .scale = 1, .visible = true}));

    /* 1. Monochrome abstract continuation: must NOT leak hardcoded sunset orange into sky! */
    gw_frame f_mono = make_track_frame(mono, 128, 40, 0.36);
    CHECK(gw_scene_tick(s, (gw_tick){.sequence = 1, .now_sec = 1.5}, &f_mono));
    gw_focus_hints h_mono = {
        .focus_t = 1.0f,
        .focal_u = 0.5f,
        .focal_v = 0.42f,
        .horizon_y = 0.52f,
        .chroma_sat = 0.02f,
        .abstract_fallback = true,
    };
    gw_set_focus(v, &h_mono);
    CHECK(gw_present(v, out_a));
    gw_snapshot snap;
    CHECK(gw_last_snapshot(v, &snap));
    CHECK(snap.uniforms->params[GW_FOCUS_STATE][3] == 1.0f);
    CHECK(snap.uniforms->params[GW_ENV_HORIZON][3] == 0.0f);
    double chroma_sum = 0.0;
    int sky_px = 0;
    for (int y = 8; y < (int)(0.35f * h); ++y) {
        for (int x = 16; x < w - 16; ++x) {
            size_t off = ((size_t)y * (size_t)w + (size_t)x) * 4u;
            int r = out_a[off], g = out_a[off + 1], b = out_a[off + 2];
            int hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
            int lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
            chroma_sum += (double)(hi - lo);
            ++sky_px;
        }
    }
    double mean_sky_chroma = chroma_sum / (double)sky_px;
    CHECK(mean_sky_chroma < 16.0);

    /* 2. Portrait abstract fallback with saturated cover differs cleanly from artwork sky. */
    gw_frame f_art = make_track_frame(art, 128, 41, 0.36);
    CHECK(gw_scene_tick(s, (gw_tick){.sequence = 2, .now_sec = 2.0}, &f_art));
    gw_focus_hints h_port = {
        .focus_t = 1.0f,
        .focal_u = 0.5f,
        .focal_v = 0.35f,
        .horizon_y = 0.52f,
        .chroma_sat = 0.78f,
        .abstract_fallback = true,
    };
    gw_set_focus(v, &h_port);
    CHECK(gw_present(v, out_a));
    h_port.abstract_fallback = false;
    gw_set_focus(v, &h_port);
    CHECK(gw_present(v, out_b));
    CHECK(region_rms(out_a, out_b, w, 20, 10, w - 20, (int)(0.38f * h)) > 15.0);

    /* 3. Unavailable / missing artwork (count = 0): renders cleanly, opaque, abstract_mode = 1. */
    gw_frame f_empty = {.connected = true, .count = 0, .volume = 0.5f, .can_volume = true};
    CHECK(gw_scene_tick(s, (gw_tick){.sequence = 3, .now_sec = 2.5}, &f_empty));
    gw_set_focus(v, &h_port);
    CHECK(gw_present(v, out_a));
    CHECK(gw_last_snapshot(v, &snap) && snap.uniforms->params[GW_FOCUS_STATE][3] == 1.0f);
    for (size_t i = 3; i < bytes; i += 4u) {
        CHECK(out_a[i] == 255u);
    }

    /* 4. Reduced motion: snaps focus_t at 0.5 and stays calm/static across clock ticks. */
    gw_view *v_red = open_view(s, dev, true);
    CHECK(gw_place(v_red,
                   (gw_viewport){.placement = GW_FOCUS_VIEW, .width = w, .height = h, .scale = 1, .visible = true}));
    CHECK(gw_scene_tick(s, (gw_tick){.sequence = 4, .now_sec = 3.0}, &f_art));
    gw_focus_hints hr = {.focus_t = 0.35f, .focal_u = 0.5f, .focal_v = 0.35f, .horizon_y = 0.52f, .chroma_sat = 0.8f};
    gw_set_focus(v_red, &hr);
    CHECK(gw_present(v_red, out_a) && gw_last_snapshot(v_red, &snap));
    CHECK(snap.uniforms->params[GW_FOCUS_STATE][0] == 0.0f);

    hr.focus_t = 0.65f;
    gw_set_focus(v_red, &hr);
    CHECK(gw_present(v_red, out_a) && gw_last_snapshot(v_red, &snap));
    CHECK(snap.uniforms->params[GW_FOCUS_STATE][0] == 1.0f);

    hr.focus_t = 1.0f;
    gw_set_focus(v_red, &hr);
    CHECK(gw_scene_tick(s, (gw_tick){.sequence = 5, .now_sec = 8.5}, &f_art));
    CHECK(gw_present(v_red, out_b));
    CHECK(memcmp(out_a, out_b, bytes) == 0);

    gw_close(v_red);
    gw_close(v);
    gw_scene_close(s);
    free(mono);
    free(art);
    free(out_a);
    free(out_b);
    printf("[PASS] fallbacks_and_reduced_motion (%s: mono_sky_chroma=%.2f)\n", dev ? "vulkan" : "cpu", mean_sky_chroma);
}

static void test_gpu_cpu_parity_and_legibility(SDL_GPUDevice *dev) {
    const int w = 480, h = 270;
    const size_t bytes = (size_t)w * (size_t)h * 4u;
    uint8_t *cover = malloc(128u * 128u * 4u);
    uint8_t *cpu_img = malloc(bytes);
    uint8_t *gpu_img = malloc(bytes);
    CHECK(cover && cpu_img && gpu_img);
    fill_asymmetric_bright_cover(cover, 128, 0.55f, 0.32f);

    gw_scene *s = gw_scene_open(true);
    gw_view *v_cpu = open_view(s, NULL, false);
    gw_view *v_gpu = dev ? open_view(s, dev, false) : NULL;
    gw_viewport vp = {.placement = GW_FOCUS_VIEW, .width = w, .height = h, .scale = 1, .visible = true};
    CHECK(gw_place(v_cpu, vp));
    if (v_gpu) {
        CHECK(gw_place(v_gpu, vp));
    }

    const struct {
        const char *tag;
        float focus_t;
        float progress;
        bool abstract_fb;
        float chroma;
    } cases[] = {
        {"t0.5_mid", 0.5f, 0.36f, false, 0.85f},
        {"t1.0_art_36", 1.0f, 0.36f, false, 0.85f},
        {"t1.0_art_80", 1.0f, 0.80f, false, 0.85f},
        {"t1.0_abstract_mono", 1.0f, 0.36f, true, 0.05f},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        gw_frame f = make_track_frame(cover, 128, 50, cases[i].progress);
        CHECK(gw_scene_tick(s, (gw_tick){.sequence = i + 1, .now_sec = 3.2, .seek_generation = i + 1}, &f));
        gw_focus_hints hints = {
            .focus_t = cases[i].focus_t,
            .focal_u = 0.55f,
            .focal_v = 0.32f,
            .horizon_y = 0.52f,
            .chroma_sat = cases[i].chroma,
            .abstract_fallback = cases[i].abstract_fb,
        };
        gw_set_focus(v_cpu, &hints);
        CHECK(gw_present(v_cpu, cpu_img));
        if (v_gpu) {
            gw_set_focus(v_gpu, &hints);
            CHECK(gw_present(v_gpu, gpu_img));
            double rms = region_rms(gpu_img, cpu_img, w, 0, 0, w, h);
            int worst = region_max_abs(gpu_img, cpu_img, w, h);
            /* Vulkan runs hardware-rasterized HDR caustics + AOT sphere footprints + mipmapped artEnv,
             * while CPU runs fast analytical fallback; verify structural parity without regressions. */
            if (rms > 42.0) {
                fprintf(stderr, "focus parity %s failed: rms=%.3f worst=%d\n", cases[i].tag, rms, worst);
                exit(1);
            }
            printf("[PASS] gpu_cpu_parity %s (rms=%.3f max_abs=%d)\n", cases[i].tag, rms, worst);
        }
    }

    /* Check Title/Artist label legibility contrast at 1280x800 in Focus. */
    const int lw = 1280, lh = 800;
    uint8_t *full_img = malloc((size_t)lw * (size_t)lh * 4u);
    uint8_t *bg_only = malloc((size_t)lw * (size_t)lh * 4u);
    CHECK(full_img && bg_only);
    gw_view *v_leg = open_view(s, dev, false);
    CHECK(gw_place(v_leg, (gw_viewport){.placement = GW_FOCUS_VIEW, .width = lw, .height = lh, .scale = 1, .visible = true}));
    gw_focus_hints h_leg = {
        .focus_t = 1.0f, .focal_u = 0.55f, .focal_v = 0.32f, .horizon_y = 0.52f, .chroma_sat = 0.85f};
    gw_set_focus(v_leg, &h_leg);
    CHECK(gw_present(v_leg, full_img));
    gw_snapshot snap;
    CHECK(gw_last_snapshot(v_leg, &snap));
    CHECK(gw_software(lw, lh, snap.uniforms, NULL, snap.atlas, bg_only));
    gw_box hero = gw_controls(v_leg)->hero;
    double fg_sum = 0.0, bg_sum = 0.0;
    int fg_n = 0;
    int x0 = (int)fmaxf(0.0f, hero.x), x1 = (int)fminf((float)lw, hero.x + hero.w);
    int y0 = (int)fmaxf(0.0f, hero.y), y1 = (int)fminf((float)lh, hero.y + hero.h);
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            size_t off = ((size_t)y * (size_t)lw + (size_t)x) * 4u;
            uint8_t oa = snap.labels[off + 3];
            if (oa > 200u) {
                fg_sum += 0.2126 * full_img[off] + 0.7152 * full_img[off + 1] + 0.0722 * full_img[off + 2];
                bg_sum += 0.2126 * bg_only[off] + 0.7152 * bg_only[off + 1] + 0.0722 * bg_only[off + 2];
                ++fg_n;
            }
        }
    }
    CHECK(fg_n > 200);
    double contrast_delta = (fg_sum - bg_sum) / (double)fg_n;
    CHECK(contrast_delta > 110.0);
    printf("[PASS] title_legibility_contrast (%s: fg_px=%d delta_luma=%.1f/255)\n", dev ? "vulkan" : "cpu", fg_n,
           contrast_delta);

    free(full_img);
    free(bg_only);
    gw_close(v_leg);
    if (v_gpu) {
        gw_close(v_gpu);
    }
    gw_close(v_cpu);
    gw_scene_close(s);
    free(cover);
    free(cpu_img);
    free(gpu_img);
}

static void test_focus_elapsed_label_clears_on_seek(SDL_GPUDevice *dev) {
    const int w = 640, h = 400;
    const size_t bytes = (size_t)w * (size_t)h * 4u;
    uint8_t *cover = malloc(128u * 128u * 4u);
    uint8_t *img_a = malloc(bytes);
    uint8_t *img_b = malloc(bytes);
    uint8_t *img_fresh = malloc(bytes);
    CHECK(cover && img_a && img_b && img_fresh);
    fill_asymmetric_bright_cover(cover, 128, 0.50f, 0.34f);

    gw_scene *s1 = gw_scene_open(true);
    gw_scene *s2 = gw_scene_open(true);
    CHECK(s1 && s2);
    gw_view *v1 = open_view(s1, dev, false);
    gw_view *v2 = open_view(s2, dev, false);
    gw_viewport vp = {.placement = GW_FOCUS_VIEW, .width = w, .height = h, .scale = 1.0f, .visible = true};
    CHECK(gw_place(v1, vp) && gw_place(v2, vp));

    gw_focus_hints hints = {
        .focus_t = 1.0f, .focal_u = 0.50f, .focal_v = 0.34f, .horizon_y = 0.52f, .chroma_sat = 0.85f};
    gw_set_focus(v1, &hints);
    gw_set_focus(v2, &hints);

    gw_frame f1 = make_track_frame(cover, 128, 10, 0.30);
    CHECK(gw_scene_tick(s1, (gw_tick){.sequence = 1, .now_sec = 4.0}, &f1));
    CHECK(gw_present(v1, img_a));

    /* Advance elapsed so Focus Seek Sphere & elapsed label move right; must match a fresh render bit-for-bit. */
    gw_frame f2 = make_track_frame(cover, 128, 10, 0.65);
    CHECK(gw_scene_tick(s1, (gw_tick){.sequence = 2, .now_sec = 4.0}, &f2));
    CHECK(gw_present(v1, img_b));

    CHECK(gw_scene_tick(s2, (gw_tick){.sequence = 1, .now_sec = 4.0}, &f2));
    CHECK(gw_present(v2, img_fresh));
    double rms = region_rms(img_b, img_fresh, w, 0, 0, w, h);
    CHECK(rms < 0.05);

    gw_close(v1);
    gw_close(v2);
    gw_scene_close(s1);
    gw_scene_close(s2);
    free(cover);
    free(img_a);
    free(img_b);
    free(img_fresh);
    printf("[PASS] focus_elapsed_label_clears_on_seek (%s: rms=%.4f)\n", dev ? "vulkan" : "cpu", rms);
}

int main(int argc, char **argv) {
    bool gpu = argc == 2 && !strcmp(argv[1], "--gpu");
    CHECK(argc == 1 || gpu);
    CHECK(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, gpu ? "offscreen" : "dummy", SDL_HINT_OVERRIDE) &&
          SDL_Init(SDL_INIT_VIDEO));
    SDL_GPUDevice *dev = NULL;
    if (gpu) {
        dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, true, "vulkan");
        CHECK(dev != NULL);
    }

    test_hints_validation_and_t0_bit_identity(dev);
    test_continuous_expansion_and_collapse(dev);
    test_curved_seek_crossing_and_track_change();
    test_lens_parallax_angle_and_contact_patch(dev);
    test_fallbacks_and_reduced_motion(dev);
    test_gpu_cpu_parity_and_legibility(dev);
    test_focus_elapsed_label_clears_on_seek(dev);

    if (dev) {
        SDL_DestroyGPUDevice(dev);
    }
    SDL_Quit();
    printf("Focus view checks passed (%s)\n", gpu ? "vulkan" : "cpu");
    return 0;
}
