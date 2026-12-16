#define _POSIX_C_SOURCE 200809L

#include "gw_snapshot.h"
#include "gw_source.h"
#include "profile.h"
#include "replay.h"
#include "tuning.h"
#include "viscous.h"
#include "../scenarios/scene_data.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(expr)                                                                                                    \
    do {                                                                                                               \
        if (!(expr)) {                                                                                                 \
            fprintf(stderr, "motion:%d %s (%s)\n", __LINE__, #expr, SDL_GetError());                                   \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

typedef struct tide_stats {
    double rms_200;
    double median_200;
    double p90_200;
    double max_200;
    double max_step;
} tide_stats;

static int cmp_double(const void *a, const void *b) {
    double da = *(const double *)a;
    double db = *(const double *)b;
    return (da > db) - (da < db);
}

static gw_material make_channels(float ambient, float direct, float coupling, float spread) {
    gw_material m = GW_DEFAULT_MATERIAL;
    m.ambient = ambient;
    m.direct = direct;
    m.coupling = coupling;
    m.spread = spread;
    return m;
}

static void make_solid_cover(uint8_t rgba[4], uint8_t r, uint8_t g, uint8_t b) {
    rgba[0] = r;
    rgba[1] = g;
    rgba[2] = b;
    rgba[3] = 255;
}

static gw_frame make_track_frame(double elapsed, bool playing, const uint8_t cover[4], uint64_t img_rev) {
    gw_frame f = gw_demo_sample(elapsed / 240.0, 0, false, false);
    f.count = 1;
    f.duration = 240.0;
    f.elapsed = elapsed;
    f.playing = playing;
    f.connected = true;
    f.can_seek = true;
    f.can_volume = true;
    memset(f.bands, 0, sizeof f.bands);
    if (cover) {
        f.tracks[0].rgba = cover;
        f.tracks[0].width = 1;
        f.tracks[0].height = 1;
        f.tracks[0].image_revision = img_rev;
    }
    return f;
}

static gw_program make_glass_program(const char *param_a, double val_a, const char *param_b, double val_b,
                                     const char *param_c, double val_c) {
    gw_program p = *gw_builtin(GW_GLASS);
    int wave = usp_find_site(&p, "wave");
    CHECK(wave >= 0);
    const char *names[3] = {param_a, param_b, param_c};
    double vals[3] = {val_a, val_b, val_c};
    for (int i = 0; i < 3; ++i) {
        if (!names[i]) {
            continue;
        }
        int idx = usp_find_param(&p, wave, names[i]);
        CHECK(idx >= 0);
        p.params[idx].value = vals[i];
    }
    return p;
}

static void fin_metrics(const gw_uniforms *a, const gw_uniforms *b, float *out_max_y, float *out_max_slope,
                        int *out_peak_fin) {
    float max_y = 0.0f, max_s = 0.0f;
    int peak = 0;
    for (int j = 0; j < GW_FINS; ++j) {
        float dy = fabsf(a->fins[0][j][0] - b->fins[0][j][0]);
        float ds = fabsf(a->fins[0][j][3] - b->fins[0][j][3]);
        if (dy > max_y) {
            max_y = dy;
            peak = j;
        }
        if (ds > max_s) {
            max_s = ds;
        }
    }
    if (out_max_y) {
        *out_max_y = max_y;
    }
    if (out_max_slope) {
        *out_max_slope = max_s;
    }
    if (out_peak_fin) {
        *out_peak_fin = peak;
    }
}

/* 1. Verify f(u) = 40 * 400^u Hz log-frequency assignment on front-bank fin mounts. */
static void test_log_frequency_mount_mapping(void) {
    gw_frame f = make_track_frame(48.0, true, NULL, 1);
    gw_input idle = gw_demo_idle_input();
    gw_layout l;
    gw_layout_build(&l, &f, 1672, 941, GW_GLASS, false);
    gw_material direct_only = make_channels(0.0f, 1.0f, 0.0f, 1.0f);

    gw_uniforms rest_u;
    gw_uniforms_tuned(&rest_u, &l, &f, &idle, GW_GLASS, false, 0.0, NULL, &direct_only);

    const size_t test_bands[] = {1, 6, 16, 24, 30};
    for (size_t k = 0; k < sizeof test_bands / sizeof *test_bands; ++k) {
        size_t b = test_bands[k];
        float bands[GW_BANDS] = {0};
        bands[b] = 0.90f;
        gw_viscous w = {0};
        for (int step = 0; step < 12; ++step) {
            gw_viscous_step(&w, 1.0 / 60.0, bands);
        }
        gw_uniforms cur;
        gw_uniforms_tuned(&cur, &l, &f, &idle, GW_GLASS, false, 0.0, &w, &direct_only);
        float max_y = 0.0f, max_slope = 0.0f;
        int peak_fin = 0;
        fin_metrics(&cur, &rest_u, &max_y, &max_slope, &peak_fin);
        float u_peak = ((float)peak_fin + 0.5f) / (float)GW_FINS;
        float u_expected = gw_wave_band_u(b);
        float hz_expected = gw_wave_freq_hz(u_expected);
        CHECK(fabsf(hz_expected - 40.0f * powf(400.0f, u_expected)) < 1.0e-2f);
        CHECK(max_y > 4.0f && max_slope > 0.02f);
        CHECK(fabsf(u_peak - u_expected) < 0.015f);
    }
    printf("[PASS] log_frequency_mount_mapping\n");
}

/* 2. Compare all 4 channel combinations + reduced motion on identical clock, viewport and inputs. */
static void test_four_channel_combinations(void) {
    gw_frame f = make_track_frame(48.0, true, NULL, 1);
    gw_input idle = gw_demo_idle_input();
    gw_layout l;
    gw_layout_build(&l, &f, 1672, 941, GW_GLASS, false);

    gw_material m_amb = make_channels(1.0f, 0.0f, 0.0f, 1.0f);
    gw_material m_dir = make_channels(0.0f, 1.0f, 0.0f, 1.0f);
    gw_material m_dc = make_channels(0.0f, 1.0f, 1.0f, 1.0f);
    gw_material m_all = make_channels(1.0f, 1.0f, 1.0f, 1.0f);

    float mid_imp[GW_BANDS] = {0};
    mid_imp[16] = 0.90f;
    float u16 = gw_wave_band_u(16);
    int fin_center = (int)floorf(u16 * (float)GW_FINS);
    int fin_nb = (int)floorf((u16 + 0.12f) * (float)GW_FINS);

    gw_uniforms dir_rest;
    gw_uniforms_tuned(&dir_rest, &l, &f, &idle, GW_GLASS, false, 0.0, NULL, &m_dir);
    gw_uniforms red_rest;
    gw_uniforms_tuned(&red_rest, &l, &f, &idle, GW_GLASS, true, 0.0, NULL, &m_all);

    gw_viscous w = {0};
    float dir_ctr_pk = 0.0f, dc_nb_pk = 0.0f;
    int dir_ctr_f = 0, dc_nb_f = 0;
    int fwhm_dir_100 = 0, fwhm_dir_200 = 0, fwhm_dc_200 = 0;

    for (int step = 0; step < 90; ++step) {
        double clock = 2.0 + (double)step / 60.0;
        gw_viscous_step(&w, 1.0 / 60.0, (step < 6) ? mid_imp : NULL);

        gw_uniforms u_amb_silent, u_amb_music, u_dir, u_dc, u_all, u_red;
        gw_uniforms_tuned(&u_amb_silent, &l, &f, &idle, GW_GLASS, false, clock, NULL, &m_amb);
        gw_uniforms_tuned(&u_amb_music, &l, &f, &idle, GW_GLASS, false, clock, &w, &m_amb);
        gw_uniforms_tuned(&u_dir, &l, &f, &idle, GW_GLASS, false, clock, &w, &m_dir);
        gw_uniforms_tuned(&u_dc, &l, &f, &idle, GW_GLASS, false, clock, &w, &m_dc);
        gw_uniforms_tuned(&u_all, &l, &f, &idle, GW_GLASS, false, clock, &w, &m_all);
        gw_uniforms_tuned(&u_red, &l, &f, &idle, GW_GLASS, true, clock, &w, &m_all);

        /* (A) Ambient only is completely immune to audio and moves continuously over time. */
        CHECK(!memcmp(&u_amb_silent, &u_amb_music, sizeof u_amb_silent));
        /* (E) Reduced motion matches frozen silent rest identically. */
        CHECK(!memcmp(&u_red, &red_rest, sizeof u_red));

        /* (B) Direct only has zero ambient drift and zero bleed outside excited band support. */
        float dy_ctr = fabsf(u_dir.fins[0][fin_center][0] - dir_rest.fins[0][fin_center][0]);
        float dy_bass = fabsf(u_dir.fins[0][10][0] - dir_rest.fins[0][10][0]);
        float dy_treble = fabsf(u_dir.fins[0][179][0] - dir_rest.fins[0][179][0]);
        float dy_nb_dir = fabsf(u_dir.fins[0][fin_nb][0] - dir_rest.fins[0][fin_nb][0]);
        CHECK(dy_bass == 0.0f && dy_treble == 0.0f && dy_nb_dir == 0.0f);
        CHECK(u_dir.fins[0][10][3] == 0.0f && u_dir.fins[0][179][3] == 0.0f);

        float dy_nb_dc = fabsf(u_dc.fins[0][fin_nb][0] - dir_rest.fins[0][fin_nb][0]);
        if (dy_ctr > dir_ctr_pk) {
            dir_ctr_pk = dy_ctr;
            dir_ctr_f = step;
        }
        if (dy_nb_dc > dc_nb_pk) {
            dc_nb_pk = dy_nb_dc;
            dc_nb_f = step;
        }

        if (step == 5 || step == 11) {
            float peak_d = 0.0f, peak_dc = 0.0f;
            for (int j = 0; j < GW_FINS; ++j) {
                peak_d = fmaxf(peak_d, fabsf(u_dir.fins[0][j][0] - dir_rest.fins[0][j][0]));
                peak_dc = fmaxf(peak_dc, fabsf(u_dc.fins[0][j][0] - dir_rest.fins[0][j][0]));
            }
            int wd = 0, wdc = 0;
            for (int j = 0; j < GW_FINS; ++j) {
                if (fabsf(u_dir.fins[0][j][0] - dir_rest.fins[0][j][0]) >= 0.5f * peak_d) {
                    ++wd;
                }
                if (fabsf(u_dc.fins[0][j][0] - dir_rest.fins[0][j][0]) >= 0.5f * peak_dc) {
                    ++wdc;
                }
            }
            if (step == 5) {
                fwhm_dir_100 = wd;
            } else {
                fwhm_dir_200 = wd;
                fwhm_dc_200 = wdc;
            }
        }

        /* (D) All three combines ambient spiral (visible on unexcited regions) with localized audio. */
        float diff_all_vs_amb = fabsf(u_all.fins[0][fin_center][0] - u_amb_silent.fins[0][fin_center][0]);
        if (step == 10) {
            CHECK(diff_all_vs_amb > 5.0f);
            CHECK(fabsf(u_all.fins[0][10][0] - u_amb_silent.fins[0][10][0]) < 1.0f);
            CHECK(fabsf(u_all.fins[0][10][0] - u_dc.fins[0][10][0]) > 5.0f);
        }
    }

    /* Check exact settling back to rest after silence. */
    double rest_s = 0.0;
    while (!gw_viscous_rest(&w) && rest_s < 6.0) {
        gw_viscous_step(&w, 1.0 / 60.0, NULL);
        rest_s += 1.0 / 60.0;
    }
    CHECK(gw_viscous_rest(&w));
    gw_uniforms after_rest, after_rest_t0;
    gw_uniforms_tuned(&after_rest, &l, &f, &idle, GW_GLASS, false, 10.0, &w, &m_dir);
    CHECK(!memcmp(after_rest.fins, dir_rest.fins, sizeof dir_rest.fins));
    gw_uniforms_tuned(&after_rest_t0, &l, &f, &idle, GW_GLASS, false, 0.0, &w, &m_dir);
    CHECK(!memcmp(&after_rest_t0, &dir_rest, sizeof dir_rest));

    CHECK(dir_ctr_pk > 7.0f);
    CHECK(fwhm_dir_100 >= 4 && fwhm_dir_100 <= 10);
    CHECK(fwhm_dir_200 >= 4 && fwhm_dir_200 <= 10);
    CHECK(fwhm_dc_200 >= fwhm_dir_200);
    CHECK(dc_nb_pk > 1.0f && dc_nb_pk < 0.5f * dir_ctr_pk);
    CHECK(dc_nb_f >= dir_ctr_f + 6);

    /* Compare spread=0, 0.5, 1.0, 2.0 on the same mid-band impulse. */
    const float spreads[4] = {0.0f, 0.5f, 1.0f, 2.0f};
    float nb_px[4] = {0};
    for (int k = 0; k < 4; ++k) {
        gw_viscous ws = {0};
        gw_material ms = make_channels(0.0f, 1.0f, 1.0f, spreads[k]);
        for (int step = 0; step < 90; ++step) {
            gw_viscous_step_spread(&ws, 1.0 / 60.0, (step < 6) ? mid_imp : NULL, spreads[k]);
            gw_uniforms us;
            gw_uniforms_tuned(&us, &l, &f, &idle, GW_GLASS, false, 0.0, &ws, &ms);
            float d = fabsf(us.fins[0][fin_nb][0] - dir_rest.fins[0][fin_nb][0]);
            if (d > nb_px[k]) {
                nb_px[k] = d;
            }
        }
    }
    CHECK(nb_px[0] == 0.0f && nb_px[1] > 0.2f && nb_px[2] > nb_px[1] && nb_px[3] > nb_px[2]);

    printf("[PASS] four_channel_combinations (mid16_dir=%.2fpx@f%d fwhm100=%d fwhm200_dir=%d fwhm200_dc=%d "
           "nb=%.2fpx@f%d lag=%dms ratio=%.2f rest=%.2fs spread_nb=[%.2f,%.2f,%.2f,%.2f])\n",
           (double)dir_ctr_pk, dir_ctr_f, fwhm_dir_100, fwhm_dir_200, fwhm_dc_200, (double)dc_nb_pk, dc_nb_f,
           (dc_nb_f - dir_ctr_f) * 1000 / 60, (double)(dc_nb_pk / dir_ctr_pk), rest_s + 1.5, (double)nb_px[0],
           (double)nb_px[1], (double)nb_px[2], (double)nb_px[3]);
}

/* 3. Signal test matrix: silence, held bass, single impulse, sweep, simultaneous ends, percussion, dense, stale. */
static void test_signal_matrix(void) {
    gw_frame f = make_track_frame(48.0, true, NULL, 1);
    gw_input idle = gw_demo_idle_input();
    gw_layout l;
    gw_layout_build(&l, &f, 1672, 941, GW_GLASS, false);
    gw_material m_dir = make_channels(0.0f, 1.0f, 0.0f, 1.0f);
    gw_material m_dc = make_channels(0.0f, 1.0f, 1.0f, 1.0f);

    gw_uniforms rest;
    gw_uniforms_tuned(&rest, &l, &f, &idle, GW_GLASS, false, 0.0, NULL, &m_dir);

    /* (a) Silence stays at exact rest. */
    gw_viscous w = {0};
    for (int i = 0; i < 60; ++i) {
        gw_viscous_step(&w, 1.0 / 60.0, NULL);
    }
    CHECK(gw_viscous_rest(&w));

    /* (b) Held bass rejects uniform bass-only motion: bass moves, mid/treble stay 0 at coupling=0. */
    float held_bass[GW_BANDS] = {0};
    for (int b = 0; b < 5; ++b) {
        held_bass[b] = 0.80f;
    }
    for (int i = 0; i < 120; ++i) {
        gw_viscous_step(&w, 1.0 / 60.0, held_bass);
    }
    gw_uniforms u_bass;
    gw_uniforms_tuned(&u_bass, &l, &f, &idle, GW_GLASS, false, 0.0, &w, &m_dir);
    float bass_disp = fabsf(u_bass.fins[0][12][0] - rest.fins[0][12][0]);
    float mid_disp = fabsf(u_bass.fins[0][95][0] - rest.fins[0][95][0]);
    float treble_disp = fabsf(u_bass.fins[0][178][0] - rest.fins[0][178][0]);
    CHECK(bass_disp > 6.0f && mid_disp == 0.0f && treble_disp == 0.0f);

    /* (c) Frequency sweep from 40 Hz to 16 kHz tracks monotonically across the 190 mounts. */
    gw_viscous_reset(&w);
    int prev_peak = -1;
    int sweep_peaks[5] = {0};
    for (int s = 0; s < 180; ++s) {
        float u_t = (float)s / 179.0f;
        float hz = gw_wave_freq_hz(u_t);
        float u_pos = gw_wave_freq_u(hz);
        int band = (int)floorf(u_pos * (float)GW_BANDS);
        if (band >= GW_BANDS) {
            band = GW_BANDS - 1;
        }
        float bands[GW_BANDS] = {0};
        bands[band] = 0.90f;
        gw_viscous_step(&w, 1.0 / 60.0, bands);
        if (s == 15 || s == 55 || s == 95 || s == 135 || s == 175) {
            gw_uniforms us;
            gw_uniforms_tuned(&us, &l, &f, &idle, GW_GLASS, false, 0.0, &w, &m_dir);
            int pk = 0;
            float my = 0.0f;
            fin_metrics(&us, &rest, &my, NULL, &pk);
            CHECK(my > 3.0f && pk > prev_peak);
            prev_peak = pk;
            sweep_peaks[(s - 15) / 40] = pk;
        }
    }
    CHECK(sweep_peaks[0] < 25 && sweep_peaks[2] > 75 && sweep_peaks[2] < 120 && sweep_peaks[4] > 165);

    /* (d) Simultaneous low + high ends excite both ends while leaving middle calm at coupling=0. */
    gw_viscous_reset(&w);
    float ends[GW_BANDS] = {0};
    ends[1] = ends[2] = 0.85f;
    ends[29] = ends[30] = 0.85f;
    for (int i = 0; i < 15; ++i) {
        gw_viscous_step(&w, 1.0 / 60.0, ends);
    }
    gw_uniforms u_ends;
    gw_uniforms_tuned(&u_ends, &l, &f, &idle, GW_GLASS, false, 0.0, &w, &m_dir);
    float lo_end = fabsf(u_ends.fins[0][11][0] - rest.fins[0][11][0]);
    float hi_end = fabsf(u_ends.fins[0][178][0] - rest.fins[0][178][0]);
    float center_gap = fabsf(u_ends.fins[0][95][0] - rest.fins[0][95][0]);
    CHECK(lo_end > 6.0f && hi_end > 5.0f && center_gap == 0.0f);

    /* (e) Percussion & dense audio remain bounded and dynamic without NaN or uniform slam. */
    gw_viscous_reset(&w);
    float perc_peak = 0.0f, dense_move = 0.0f;
    float prev_y[GW_FINS] = {0};
    for (int i = 0; i < 240; ++i) {
        float bands[GW_BANDS];
        bool hit = (i % 15) < 3;
        for (int b = 0; b < GW_BANDS; ++b) {
            float u = (float)b / (float)(GW_BANDS - 1);
            if (i < 120) {
                bands[b] = hit ? (0.85f * expf(-((u - 0.12f) * (u - 0.12f)) / 0.02f) +
                                  0.75f * expf(-((u - 0.55f) * (u - 0.55f)) / 0.025f))
                               : 0.0f;
            } else {
                float k = expf(-fmodf((float)(i - 120) / 60.0f, 0.5f) * 9.0f);
                bands[b] = fminf(1.0f, 0.58f - 0.10f * u + 0.22f * k * expf(-((u - 0.18f) * (u - 0.18f)) / 0.025f));
            }
        }
        gw_viscous_step(&w, 1.0 / 60.0, bands);
        gw_uniforms u;
        gw_uniforms_tuned(&u, &l, &f, &idle, GW_GLASS, false, 0.0, &w, &m_dc);
        for (int j = 0; j < GW_FINS; ++j) {
            CHECK(isfinite(u.fins[0][j][0]) && isfinite(u.fins[0][j][3]));
            float dy = fabsf(u.fins[0][j][0] - rest.fins[0][j][0]);
            if (i < 120 && dy > perc_peak) {
                perc_peak = dy;
            }
            if (i > 150) {
                dense_move = fmaxf(dense_move, fabsf(u.fins[0][j][0] - prev_y[j]));
            }
            prev_y[j] = u.fins[0][j][0];
        }
    }
    CHECK(perc_peak > 8.0f && perc_peak < 65.0f);
    CHECK(dense_move > 0.15f);

    /* (f) Missing / stale / corrupt samples recover cleanly. */
    float corrupt[GW_BANDS];
    for (int b = 0; b < GW_BANDS; ++b) {
        corrupt[b] = (b % 3 == 0) ? NAN : (b % 3 == 1) ? INFINITY : -4.0f;
    }
    gw_viscous_step(&w, 1.0 / 60.0, corrupt);
    for (int i = 0; i < 360; ++i) {
        gw_viscous_step(&w, 1.0 / 60.0, NULL);
    }
    CHECK(gw_viscous_rest(&w));

    /* Stale frozen spectrum settles smoothly with minimal oscillation. */
    for (int i = 0; i < 240; ++i) {
        gw_viscous_step(&w, 1.0 / 60.0, held_bass);
    }
    float stale_min = 1e9f, stale_max = -1e9f;
    for (int i = 0; i < 120; ++i) {
        gw_viscous_step(&w, 1.0 / 60.0, held_bass);
        float v = gw_viscous_sample(&w, 0.10f);
        stale_min = fminf(stale_min, v);
        stale_max = fmaxf(stale_max, v);
    }
    CHECK(stale_max - stale_min < 0.005f);

    printf("[PASS] signal_matrix (held_bass=%.1fpx sweep=[%d,%d,%d,%d,%d] ends=[%.1f,%.1f,gap=%.1f] perc=%.1fpx)\n",
           (double)bass_disp, sweep_peaks[0], sweep_peaks[1], sweep_peaks[2], sweep_peaks[3], sweep_peaks[4],
           (double)lo_end, (double)hi_end, (double)center_gap, (double)perc_peak);
}

/* 4. Lifecycle, cadences, pause, seek, reconnect, repeat position, resize, surface loss & progress/frequency split. */
static void test_lifecycle_and_cadences(void) {
    /* (a) 30/60/144/240 Hz framerate independence on gw_scene_tick. */
    const int rates[4] = {30, 60, 144, 240};
    gw_uniforms ref_u = {0};
    uint8_t cover[4];
    make_solid_cover(cover, 128, 128, 128);
    gw_viewport vp = {.placement = GW_FULL, .width = 320, .height = 180, .scale = 1, .visible = true};

    for (int r = 3; r >= 0; --r) {
        gw_scene *s = gw_scene_open(true);
        gw_view *v = gw_project(s, NULL, GW_GLASS, false, NULL);
        CHECK(s && v && gw_place(v, vp));
        int hz = rates[r];
        double dt = 1.0 / (double)hz;
        int steps = hz / 2;
        for (int i = 0; i <= steps; ++i) {
            gw_frame f = make_track_frame(40.0 + i * dt, true, cover, 1);
            f.bands[16] = 0.85f;
            gw_tick t = {.sequence = (uint64_t)i + 1, .now_sec = i * dt, .owner = 1};
            CHECK(gw_scene_tick(s, t, &f));
        }
        CHECK(gw_present(v, NULL));
        gw_snapshot snap;
        CHECK(gw_last_snapshot(v, &snap));
        if (r == 3) {
            ref_u = *snap.uniforms;
        } else {
            float max_y = 0.0f, max_s = 0.0f;
            fin_metrics(snap.uniforms, &ref_u, &max_y, &max_s, NULL);
            CHECK(max_y < 1.0e-3f && max_s < 1.0e-4f);
        }
        gw_close(v);
        gw_scene_close(s);
    }

    /* (b) Pause, seek, reconnect, repeat same position, resize, surface loss & progress/frequency separation. */
    gw_scene *s = gw_scene_open(true);
    gw_view *v = gw_project(s, NULL, GW_GLASS, false, NULL);
    CHECK(s && v && gw_place(v, vp));
    CHECK(gw_scene_wave(s, 0.0)); /* Disable coupling to check exact frequency pin across seek. */
    CHECK(!gw_scene_wave(s, -0.1) && !gw_scene_wave(s, 2.5) && !gw_scene_wave(s, NAN));

    gw_program direct_prog = make_glass_program("ambient", 0.0, "direct", 1.0, "coupling", 0.0);
    CHECK(gw_activate(v, &direct_prog, NULL));

    uint64_t seq = 0;
    double now = 0.0;
    gw_tick tick = {.owner = 7, .seek_generation = 1};

    /* Drive band 16 at elapsed=36s (15% progress). */
    for (int i = 0; i < 12; ++i) {
        now = i / 60.0;
        gw_frame f = make_track_frame(36.0 + now, true, cover, 1);
        f.bands[16] = 0.90f;
        tick.sequence = ++seq;
        tick.now_sec = now;
        CHECK(gw_scene_tick(s, tick, &f));
    }
    CHECK(gw_present(v, NULL));
    gw_snapshot snap_early;
    CHECK(gw_last_snapshot(v, &snap_early));
    float lens_early = snap_early.uniforms->params[GW_LENS][0];
    double clock_before_seek = snap_early.clock;
    int peak_early = 0;
    float best_early = 0.0f;
    for (int j = 0; j < GW_FINS; ++j) {
        float d = fabsf(snap_early.uniforms->fins[0][j][3]);
        if (d > best_early) {
            best_early = d;
            peak_early = j;
        }
    }
    CHECK(best_early > 0.02f);

    /* Seek to elapsed=192s (80% progress): wave flushes, lens moves, ambient clock does NOT jump/reset! */
    ++tick.seek_generation;
    now += 1.0 / 60.0;
    tick.sequence = ++seq;
    tick.now_sec = now;
    gw_frame f_seek = make_track_frame(192.0, true, cover, 1);
    f_seek.bands[16] = 0.90f;
    CHECK(gw_scene_tick(s, tick, &f_seek));
    gw_sample smp;
    CHECK(gw_scene_sample(s, &smp));
    CHECK(gw_viscous_rest(smp.wave));
    CHECK(fabs(smp.clock - (clock_before_seek + 1.0 / 60.0)) < 1.0e-9);

    /* Drive band 16 again at 80% progress: seek lens moved, but frequency coordinate stayed at peak_early! */
    for (int i = 0; i < 12; ++i) {
        now += 1.0 / 60.0;
        gw_frame f = make_track_frame(192.0 + i / 60.0, true, cover, 1);
        f.bands[16] = 0.90f;
        tick.sequence = ++seq;
        tick.now_sec = now;
        CHECK(gw_scene_tick(s, tick, &f));
    }
    CHECK(gw_present(v, NULL));
    gw_snapshot snap_late;
    CHECK(gw_last_snapshot(v, &snap_late));
    float lens_late = snap_late.uniforms->params[GW_LENS][0];
    CHECK(lens_late > lens_early + 100.0f);
    int peak_late = 0;
    float best_late = 0.0f;
    for (int j = 0; j < GW_FINS; ++j) {
        float d = fabsf(snap_late.uniforms->fins[0][j][3]);
        if (d > best_late) {
            best_late = d;
            peak_late = j;
        }
    }
    CHECK(abs(peak_late - peak_early) <= 1);

    /* Repeat the exact same elapsed position while wall clock advances: ambient clock advances smoothly. */
    double clock_rep0 = snap_late.clock;
    for (int i = 0; i < 15; ++i) {
        now += 1.0 / 60.0;
        gw_frame f = make_track_frame(192.0, true, cover, 1);
        tick.sequence = ++seq;
        tick.now_sec = now;
        CHECK(gw_scene_tick(s, tick, &f));
    }
    CHECK(gw_scene_sample(s, &smp));
    CHECK(fabs(smp.clock - (clock_rep0 + 15.0 / 60.0)) < 1.0e-9);

    /* Pause: demand drops to false, wave decays to exact rest, ambient clock keeps moving smoothly. */
    double clock_pause0 = smp.clock;
    for (int i = 0; i < 360; ++i) {
        now += 1.0 / 60.0;
        gw_frame f = make_track_frame(192.0, false, cover, 1);
        f.bands[16] = 0.90f;
        tick.sequence = ++seq;
        tick.now_sec = now;
        CHECK(gw_scene_tick(s, tick, &f));
        CHECK(!gw_scene_demand(s));
    }
    CHECK(gw_scene_sample(s, &smp));
    CHECK(gw_viscous_rest(smp.wave));
    CHECK(fabs(smp.clock - (clock_pause0 + 6.0)) < 1.0e-6);

    /* Disconnect & reconnect: wave flushes cleanly, ambient clock keeps continuity. */
    double clock_disc0 = smp.clock;
    now += 1.0 / 60.0;
    gw_frame f_disc = make_track_frame(192.0, false, cover, 1);
    f_disc.connected = false;
    tick.sequence = ++seq;
    tick.now_sec = now;
    CHECK(gw_scene_tick(s, tick, &f_disc));
    now += 1.0 / 60.0;
    gw_frame f_rec = make_track_frame(192.0, true, cover, 1);
    tick.sequence = ++seq;
    tick.now_sec = now;
    CHECK(gw_scene_tick(s, tick, &f_rec));
    CHECK(gw_scene_sample(s, &smp));
    CHECK(gw_viscous_rest(smp.wave));
    CHECK(fabs(smp.clock - (clock_disc0 + 2.0 / 60.0)) < 1.0e-9);

    /* Resize & surface loss (hidden -> visible): clock pauses while hidden and resumes with zero jump. */
    gw_viewport portrait = {.placement = GW_INSET, .width = 220, .height = 380, .scale = 1, .visible = true};
    CHECK(gw_place(v, portrait) && gw_present(v, NULL));
    double clock_hide = smp.clock;
    CHECK(gw_place(v, (gw_viewport){0}));
    for (int i = 0; i < 10; ++i) {
        now += 1.0 / 60.0;
        tick.sequence = ++seq;
        tick.now_sec = now;
        CHECK(gw_scene_tick(s, tick, &f_rec));
        CHECK(!gw_scene_demand(s));
    }
    CHECK(gw_scene_sample(s, &smp));
    CHECK(smp.clock == clock_hide);
    CHECK(gw_place(v, vp));
    now += 1.0 / 60.0;
    tick.sequence = ++seq;
    tick.now_sec = now;
    CHECK(gw_scene_tick(s, tick, &f_rec) && gw_present(v, NULL));
    CHECK(gw_scene_sample(s, &smp));
    CHECK(fabs(smp.clock - (clock_hide + 1.0 / 60.0)) < 1.0e-9);

    gw_close(v);
    gw_scene_close(s);
    printf("[PASS] lifecycle_and_cadences (lens %.1f->%.1f, fin_peak %d==%d)\n", (double)lens_early, (double)lens_late,
           peak_early, peak_late);
}

static double region_chroma(const uint8_t *rgba, int w, int y0, int y1, float lens_x, float lens_r) {
    double sum = 0.0;
    size_t n = 0;
    for (int y = y0; y < y1; ++y) {
        for (int x = 0; x < w; ++x) {
            if (fabsf((float)x - lens_x) <= lens_r + 6.0f) {
                continue;
            }
            const uint8_t *p = rgba + ((size_t)y * (size_t)w + (size_t)x) * 4u;
            /* Sample visible fin/bright pixels (above dark background ink floor). */
            int lum = (int)p[0] + (int)p[1] + (int)p[2];
            if (lum < 90) {
                continue;
            }
            int drg = abs((int)p[0] - (int)p[1]);
            int dgb = abs((int)p[1] - (int)p[2]);
            int drb = abs((int)p[0] - (int)p[2]);
            sum += (double)(drg + dgb + drb) / 3.0;
            ++n;
        }
    }
    return n ? sum / (double)n : 0.0;
}

static double region_hf_roughness(const uint8_t *rgba, int w, int y0, int y1) {
    double sum2 = 0.0;
    size_t n = 0;
    for (int y = y0; y < y1; ++y) {
        for (int x = 1; x < w; ++x) {
            const uint8_t *a = rgba + ((size_t)y * (size_t)w + (size_t)(x - 1)) * 4u;
            const uint8_t *b = rgba + ((size_t)y * (size_t)w + (size_t)x) * 4u;
            double la = 0.2126 * a[0] + 0.7152 * a[1] + 0.0722 * a[2];
            double lb = 0.2126 * b[0] + 0.7152 * b[1] + 0.0722 * b[2];
            double d = lb - la;
            sum2 += d * d;
            ++n;
        }
    }
    return n ? sqrt(sum2 / (double)n) : 0.0;
}

/* 5. Optical checks: zero beat-driven lamp flash, neutral vs saturated cover chroma, thinner/denser footprint
 * filtering, and replay patching — exercised on CPU or Vulkan (--gpu). */
static void test_optics_lamp_chroma_and_density(SDL_GPUDevice *device) {
    const int W = 480, H = 270;
    const size_t BYTES = (size_t)W * (size_t)H * 4u;
    uint8_t *img_a = malloc(BYTES);
    uint8_t *img_b = malloc(BYTES);
    uint8_t *img_c = malloc(BYTES);
    CHECK(img_a && img_b && img_c);

    uint8_t neutral_cover[4], sat_cover[4];
    make_solid_cover(neutral_cover, 128, 128, 128);
    make_solid_cover(sat_cover, 244, 42, 18);

    gw_host host = {.device = device};
    gw_view *v = gw_open_on(NULL, GW_GLASS, false, &host);
    CHECK(v && (!device || strcmp(gw_driver(v), "vulkan") == 0));

    /* (a) Lamp intensity NEVER flashes with the beat by default!
     * Hold ambient motion=0 and compare silence vs loud percussion vs dense audio. */
    gw_program steady_prog = make_glass_program("ambient", 1.0, "direct", 1.0, "coupling", 1.0);
    int scene_site = usp_find_site(&steady_prog, "scene");
    int motion_p = usp_find_param(&steady_prog, scene_site, "motion");
    CHECK(scene_site >= 0 && motion_p >= 0);
    steady_prog.params[motion_p].value = 0.0;
    CHECK(gw_activate(v, &steady_prog, NULL));

    gw_frame f_sil = make_track_frame(48.0, true, sat_cover, 1);
    CHECK(gw_draw(v, &f_sil, W, H, 1.0, img_a));
    gw_snapshot snap_sil;
    CHECK(gw_last_snapshot(v, &snap_sil));
    gw_uniforms u_sil = *snap_sil.uniforms;

    gw_frame f_perc = make_track_frame(48.0, true, sat_cover, 1);
    for (int b = 0; b < GW_BANDS; ++b) {
        f_perc.bands[b] = (b < 8 || (b >= 14 && b <= 20)) ? 0.95f : 0.45f;
    }
    for (int step = 0; step < 8; ++step) {
        CHECK(gw_draw(v, &f_perc, W, H, 1.0 + (step + 1) / 60.0, img_b));
    }
    gw_snapshot snap_perc;
    CHECK(gw_last_snapshot(v, &snap_perc));
    gw_uniforms u_perc = *snap_perc.uniforms;

    /* Lamps (params 122..124), accent (19), wave bend/glow (137) must stay bit-for-bit steady. */
    CHECK(!memcmp(u_sil.params[122], u_perc.params[122], sizeof u_sil.params[122]));
    CHECK(!memcmp(u_sil.params[123], u_perc.params[123], sizeof u_sil.params[123]));
    CHECK(!memcmp(u_sil.params[124], u_perc.params[124], sizeof u_sil.params[124]));
    CHECK(!memcmp(u_sil.params[GW_ACCENT], u_perc.params[GW_ACCENT], sizeof u_sil.params[GW_ACCENT]));
    CHECK(!memcmp(u_sil.params[137], u_perc.params[137], sizeof u_sil.params[137]));

    /* Backdrop sky pixels above the fin band must not flash on percussion. */
    int sky_end = (int)fmaxf(1.0f, floorf(gw_controls(v)->wave.y) - 2.0f);
    int max_sky_diff = 0;
    for (int y = 0; y < sky_end; ++y) {
        for (int x = 0; x < W; ++x) {
            /* Exclude main artwork cover rect and top controls if overlapping sky strip. */
            gw_box art = gw_controls(v)->artwork;
            if (x >= (int)art.x - 4 && x <= (int)(art.x + art.w) + 4) {
                continue;
            }
            size_t off = ((size_t)y * (size_t)W + (size_t)x) * 4u;
            for (int c = 0; c < 3; ++c) {
                int d = abs((int)img_a[off + c] - (int)img_b[off + c]);
                if (d > max_sky_diff) {
                    max_sky_diff = d;
                }
            }
        }
    }
    CHECK(max_sky_diff <= (device ? 1 : 0));
    /* Fins themselves DID move between silence and percussion. */
    CHECK(memcmp(img_a, img_b, BYTES) != 0);

    /* (b) Neutral vs saturated cover shimmer & explicit wave.chroma control (0, 1, 2). */
    gw_freeze(v, false);
    gw_program p_ch1 = make_glass_program("chroma", 1.0, "thickness", 1.0, "density", 1.0);
    gw_program p_ch0 = make_glass_program("chroma", 0.0, "thickness", 1.0, "density", 1.0);
    gw_program p_ch2 = make_glass_program("chroma", 2.0, "thickness", 1.0, "density", 1.0);

    gw_frame f_neut = make_track_frame(48.0, true, neutral_cover, 2);
    gw_frame f_sat = make_track_frame(48.0, true, sat_cover, 3);
    CHECK(gw_activate(v, &p_ch1, NULL));
    CHECK(gw_draw(v, &f_neut, W, H, 2.0, img_a));
    int fin_y0 = (int)gw_controls(v)->wave.y;
    int fin_y1 = (int)(gw_controls(v)->wave.y + gw_controls(v)->wave.h);
    gw_snapshot snap_fin;
    CHECK(gw_last_snapshot(v, &snap_fin));
    float lx = snap_fin.uniforms->params[GW_LENS][0], lr = snap_fin.uniforms->params[GW_LENS][2];
    double chroma_neut = region_chroma(img_a, W, fin_y0, fin_y1, lx, lr);

    CHECK(gw_draw(v, &f_sat, W, H, 2.0, img_b));
    double chroma_sat = region_chroma(img_b, W, fin_y0, fin_y1, lx, lr);

    CHECK(gw_activate(v, &p_ch0, NULL));
    CHECK(gw_draw(v, &f_sat, W, H, 2.0, img_a));
    double chroma_zero = region_chroma(img_a, W, fin_y0, fin_y1, lx, lr);

    CHECK(gw_activate(v, &p_ch2, NULL));
    CHECK(gw_draw(v, &f_sat, W, H, 2.0, img_c));
    double chroma_high = region_chroma(img_c, W, fin_y0, fin_y1, lx, lr);

    CHECK(chroma_sat > chroma_neut + 0.5);
    CHECK(chroma_zero < chroma_sat * 0.45);
    CHECK(chroma_high > chroma_sat + 1.0);

    /* (c) Thinner glass (thickness=0.35) & higher density (density=2.0) with footprint filtering. */
    gw_program p_thin = make_glass_program("thickness", 0.35, "density", 1.0, "chroma", 1.0);
    gw_program p_dense = make_glass_program("thickness", 1.0, "density", 2.0, "chroma", 1.0);
    gw_program p_thin_dense = make_glass_program("thickness", 0.35, "density", 2.0, "chroma", 1.0);

    CHECK(gw_activate(v, &p_ch1, NULL) && gw_draw(v, &f_sat, W, H, 2.0, img_a));
    CHECK(gw_activate(v, &p_thin, NULL) && gw_draw(v, &f_sat, W, H, 2.0, img_b));
    CHECK(gw_activate(v, &p_dense, NULL) && gw_draw(v, &f_sat, W, H, 2.0, img_c));
    CHECK(memcmp(img_a, img_b, BYTES) != 0);
    CHECK(memcmp(img_a, img_c, BYTES) != 0);

    /* Sub-pixel narrow viewport (240x360) with 380 thin fins (pitch = 0.63 px < Nyquist):
     * verify footprint filtering keeps spatial roughness and temporal shimmer cleanly bounded! */
    const int NW = 240, NH = 360;
    const size_t NBYTES = (size_t)NW * (size_t)NH * 4u;
    uint8_t *narrow_prev = malloc(NBYTES);
    uint8_t *narrow_cur = malloc(NBYTES);
    CHECK(narrow_prev && narrow_cur);

    if (device) {
        gw_quality(v, 0.5f); /* Exercise 2px backdrop footprint in Vulkan too! */
    }
    CHECK(gw_activate(v, &p_ch1, NULL) && gw_draw(v, &f_sat, NW, NH, 3.0, narrow_prev));
    int ny0 = (int)gw_controls(v)->wave.y;
    int ny1 = (int)(gw_controls(v)->wave.y + gw_controls(v)->wave.h);
    double rough_base = region_hf_roughness(narrow_prev, NW, ny0, ny1);

    CHECK(gw_activate(v, &p_thin_dense, NULL) && gw_draw(v, &f_sat, NW, NH, 3.0, narrow_prev));
    double rough_thin_dense = region_hf_roughness(narrow_prev, NW, ny0, ny1);
    double max_temporal_rms = 0.0;
    for (int f_idx = 1; f_idx <= 6; ++f_idx) {
        CHECK(gw_draw(v, &f_sat, NW, NH, 3.0 + f_idx / 60.0, narrow_cur));
        double sum2 = 0.0;
        size_t n = 0;
        for (int y = ny0; y < ny1; ++y) {
            for (int x = 0; x < NW; ++x) {
                size_t off = ((size_t)y * (size_t)NW + (size_t)x) * 4u;
                double d = (double)narrow_cur[off] - (double)narrow_prev[off];
                sum2 += d * d;
                ++n;
            }
        }
        max_temporal_rms = fmax(max_temporal_rms, sqrt(sum2 / (double)n));
        memcpy(narrow_prev, narrow_cur, NBYTES);
    }
    /* Footprint filtering prevents thin/dense sub-pixel fins from blowing up roughness or strobing. */
    CHECK(rough_thin_dense < rough_base * 1.65 + 4.0);
    CHECK(max_temporal_rms < 12.0);
    if (device) {
        gw_quality(v, 1.0f);
    }

    /* (d) Replay compatibility: capture Glasswave pin, patch wave.thickness/density/chroma, and re-render. */
    size_t src_len = 0, sig_count = 0;
    const char *src = gw_builtin_source(GW_GLASS, &src_len);
    const usp_signal *sigs = gw_signals(&sig_count);
    usp_error err = {0};
    usp_editor *ed = usp_editor_open(src, src_len, sigs, sig_count, gw_validate, NULL, &err);
    CHECK(ed && gw_activate(v, usp_editor_program(ed), &err));
    CHECK(gw_draw(v, &f_sat, W, H, 2.25, img_a));
    gw_target wave_target;
    CHECK(gw_site_target(v, "wave", &wave_target));

    const char *root = getenv("XDG_CACHE_HOME");
    char dir[PATH_MAX];
    int dn = snprintf(dir, sizeof dir, "%s/motion-replay-XXXXXX", root && *root ? root : ".");
    CHECK(dn > 0 && (size_t)dn < sizeof dir && mkdtemp(dir));
    char stem[PATH_MAX + 16];
    CHECK(snprintf(stem, sizeof stem, "%s/pin", dir) < (int)sizeof stem);
    CHECK(gw_replay_save(stem, v, ed, &wave_target, 0.5f, 0.5f, &err));

    char rpath[PATH_MAX + 32];
    CHECK(snprintf(rpath, sizeof rpath, "%s.replay", stem) < (int)sizeof rpath);
    gw_replay *rep = gw_replay_open(rpath, &err);
    CHECK(rep);
    gw_gpu *rgpu = device ? gw_gpu_open_on(NULL, device) : NULL;
    CHECK(!device || rgpu);
    CHECK(gw_replay_render(rep, rgpu, NULL, img_b, &err));
    CHECK(gw_replay_render(rep, rgpu, &p_thin_dense, img_c, &err));
    CHECK(memcmp(img_b, img_c, BYTES) != 0);
    CHECK(gw_replay_render(rep, rgpu, &p_ch0, img_c, &err));
    CHECK(memcmp(img_b, img_c, BYTES) != 0);

    gw_gpu_close(rgpu);
    gw_replay_close(rep);
    usp_editor_close(ed);
    char upath[PATH_MAX + 32], jpath[PATH_MAX + 32];
    CHECK(snprintf(upath, sizeof upath, "%s.ush", stem) < (int)sizeof upath);
    CHECK(snprintf(jpath, sizeof jpath, "%s.replay.json", stem) < (int)sizeof jpath);
    CHECK(!unlink(rpath) && !unlink(upath) && !unlink(jpath) && !rmdir(dir));

    free(narrow_prev);
    free(narrow_cur);
    free(img_a);
    free(img_b);
    free(img_c);
    gw_close(v);

    printf("[PASS] optics_lamp_chroma_density_%s (sky_diff=%d chroma=[neut=%.2f,sat=%.2f,ch0=%.2f,ch2=%.2f] "
           "narrow_rough=[base=%.2f,thin_dense=%.2f] shimmer_rms=%.2f)\n",
           device ? "vulkan" : "cpu", max_sky_diff, chroma_neut, chroma_sat, chroma_zero, chroma_high, rough_base,
           rough_thin_dense, max_temporal_rms);
}

typedef struct band_row {
    float v[GW_BANDS];
} band_row;

static tide_stats measure_tide_channel(const band_row *rows, int n_rows, const gw_layout *l,
                                       const gw_material *m, bool advance_clock, float (*out_y)[GW_FINS]) {
    gw_frame f = make_track_frame(98.0, true, NULL, 1);
    gw_input idle = gw_demo_idle_input();
    gw_viscous w = {0};
    int frames = n_rows * 2;
    float (*pos)[GW_FINS] = out_y ? out_y : malloc((size_t)frames * sizeof *pos);
    CHECK(pos != NULL);

    for (int i = 0; i < frames; ++i) {
        const float *bands = rows[i / 2].v;
        if (i > 0) {
            gw_viscous_step_spread(&w, 1.0 / 60.0, bands, m->spread);
        }
        gw_uniforms u;
        double clock = advance_clock ? ((double)i / 60.0) : 0.0;
        gw_uniforms_tuned(&u, l, &f, &idle, GW_GLASS, false, clock, &w, m);
        for (int j = 0; j < GW_FINS; ++j) {
            pos[i][j] = u.fins[0][j][0];
        }
    }

    int start = 120;
    int end = frames < 540 ? frames : 540;
    CHECK(end > start + 12);
    size_t count = (size_t)(end - start - 12) * GW_FINS;
    double *deltas = malloc(count * sizeof *deltas);
    CHECK(deltas != NULL);
    size_t idx = 0;
    double sum2 = 0.0, max_step = 0.0;
    for (int i = start; i < end - 12; ++i) {
        for (int j = 0; j < GW_FINS; ++j) {
            double d = fabs((double)pos[i + 12][j] - (double)pos[i][j]);
            deltas[idx++] = d;
            sum2 += d * d;
        }
    }
    for (int i = start; i < end - 1; ++i) {
        for (int j = 0; j < GW_FINS; ++j) {
            double d = fabs((double)pos[i + 1][j] - (double)pos[i][j]);
            if (d > max_step) {
                max_step = d;
            }
        }
    }
    qsort(deltas, count, sizeof *deltas, cmp_double);
    tide_stats st = {
        .rms_200 = sqrt(sum2 / (double)count),
        .median_200 = deltas[count / 2],
        .p90_200 = deltas[(size_t)((double)count * 0.9)],
        .max_200 = deltas[count - 1],
        .max_step = max_step,
    };
    free(deltas);
    if (!out_y) {
        free(pos);
    }
    return st;
}

/* 6. Nine-second Tide comparison across all 4 channel combinations (same clock, inputs, viewport). */
static void test_tide_four_channels(void) {
    FILE *fp = fopen("measurements/tide/spectrum.txt", "r");
    if (!fp) {
        fp = fopen("player/measurements/tide/spectrum.txt", "r");
    }
    CHECK(fp != NULL);
    band_row *rows = malloc(512 * sizeof *rows);
    CHECK(rows != NULL);
    int n_rows = 0;
    while (n_rows < 512 && fscanf(fp, "%f", &rows[n_rows].v[0]) == 1) {
        for (int b = 1; b < GW_BANDS; ++b) {
            CHECK(fscanf(fp, "%f", &rows[n_rows].v[b]) == 1);
        }
        ++n_rows;
    }
    fclose(fp);
    CHECK(n_rows >= 270);

    gw_frame f = make_track_frame(98.0, true, NULL, 1);
    gw_layout l;
    gw_layout_build(&l, &f, 1672, 941, GW_GLASS, false);

    gw_material m_amb = make_channels(1.0f, 0.0f, 0.0f, 1.0f);
    gw_material m_dir = make_channels(0.0f, 1.0f, 0.0f, 1.0f);
    gw_material m_dc = make_channels(0.0f, 1.0f, 1.0f, 1.0f);
    gw_material m_all = make_channels(1.0f, 1.0f, 1.0f, 1.0f);
    gw_material m_dc_static = make_channels(1.0f, 1.0f, 1.0f, 1.0f);

    int frames = n_rows * 2;
    float (*y_all)[GW_FINS] = malloc((size_t)frames * sizeof *y_all);
    float (*y_dc_static)[GW_FINS] = malloc((size_t)frames * sizeof *y_dc_static);
    CHECK(y_all && y_dc_static);

    tide_stats s_amb = measure_tide_channel(rows, n_rows, &l, &m_amb, true, NULL);
    tide_stats s_dir = measure_tide_channel(rows, n_rows, &l, &m_dir, true, NULL);
    tide_stats s_dc = measure_tide_channel(rows, n_rows, &l, &m_dc, true, NULL);
    tide_stats s_all = measure_tide_channel(rows, n_rows, &l, &m_all, true, y_all);
    tide_stats s_audio_only = measure_tide_channel(rows, n_rows, &l, &m_dc_static, false, y_dc_static);

    /* Quantify ambient visibility THROUGH music by comparing All-Three vs frozen-ambient Audio-Only. */
    double amb_through_music_sum2 = 0.0;
    size_t n = 0;
    for (int i = 120; i < 540 - 12; ++i) {
        for (int j = 0; j < GW_FINS; ++j) {
            double d_all = (double)y_all[i + 12][j] - (double)y_all[i][j];
            double d_aud = (double)y_dc_static[i + 12][j] - (double)y_dc_static[i][j];
            double diff = d_all - d_aud;
            amb_through_music_sum2 += diff * diff;
            ++n;
        }
    }
    double amb_through_music_rms = sqrt(amb_through_music_sum2 / (double)n);

    /* Ambient spiral produces clearly legible continuous motion and stays visible through music. */
    CHECK(s_amb.rms_200 >= 1.1 && s_amb.rms_200 <= 3.5);
    CHECK(amb_through_music_rms >= 1.0);
    /* Audio-only Tide response matches check.py bounds cleanly. */
    CHECK(s_audio_only.median_200 > 1.0 && s_audio_only.median_200 < 5.0);
    CHECK(s_audio_only.max_200 > 7.0 && s_audio_only.max_200 < 30.0);
    CHECK(s_audio_only.max_step < 3.0);
    /* Adding coupling to direct increases median 200ms wave spread across the bank. */
    CHECK(s_dc.median_200 > s_dir.median_200);

    printf("[PASS] tide_four_channels:\n"
           "  ambient_only       : rms=%.3f median=%.3f p90=%.3f max=%.3f step=%.3f\n"
           "  direct_only        : rms=%.3f median=%.3f p90=%.3f max=%.3f step=%.3f\n"
           "  direct_plus_coupled: rms=%.3f median=%.3f p90=%.3f max=%.3f step=%.3f\n"
           "  all_three          : rms=%.3f median=%.3f p90=%.3f max=%.3f step=%.3f (ambient_through_music_rms=%.3f)\n",
           s_amb.rms_200, s_amb.median_200, s_amb.p90_200, s_amb.max_200, s_amb.max_step, s_dir.rms_200,
           s_dir.median_200, s_dir.p90_200, s_dir.max_200, s_dir.max_step, s_dc.rms_200, s_dc.median_200, s_dc.p90_200,
           s_dc.max_200, s_dc.max_step, s_all.rms_200, s_all.median_200, s_all.p90_200, s_all.max_200, s_all.max_step,
           amb_through_music_rms);

    free(y_all);
    free(y_dc_static);
    free(rows);
}

int main(int argc, char **argv) {
    bool gpu = argc == 2 && !strcmp(argv[1], "--gpu");
    CHECK(argc == 1 || gpu);
    CHECK(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "offscreen", SDL_HINT_OVERRIDE));
    CHECK(SDL_Init(SDL_INIT_VIDEO));

    SDL_GPUDevice *device = gpu ? SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, "vulkan") : NULL;
    CHECK(!gpu || device);

    if (!gpu) {
        test_log_frequency_mount_mapping();
        test_four_channel_combinations();
        test_signal_matrix();
        test_lifecycle_and_cadences();
        test_tide_four_channels();
    }
    test_optics_lamp_chroma_and_density(device);

    if (device) {
        SDL_DestroyGPUDevice(device);
    }
    SDL_Quit();
    printf("Independent ambient, direct, coupled wave motion and optical protocol passed (%s)\n",
           gpu ? "Vulkan" : "software");
    return 0;
}
