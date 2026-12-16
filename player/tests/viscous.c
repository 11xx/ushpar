#include "viscous.h"

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static uint32_t rng_next(uint32_t *state) {
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static float rng_unit(uint32_t *state) {
    return (float)(rng_next(state) & 0x00FFFFFFu) / 16777215.0f;
}

static void fail_check(const char *expr, const char *file, int line) {
    fprintf(stderr, "FAIL %s:%d: %s\n", file, line, expr);
    exit(1);
}

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fail_check(#cond, __FILE__, __LINE__);                                                                     \
        }                                                                                                              \
    } while (0)

static void sample_profile(const gw_viscous *s, float out[GW_VISCOUS_NODES]) {
    for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
        float x = (float)i / (float)(GW_VISCOUS_NODES - 1);
        out[i] = gw_viscous_sample(s, x);
    }
}

static float profile_max_abs(const float p[GW_VISCOUS_NODES]) {
    float m = 0.0f;
    for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
        float a = fabsf(p[i]);
        if (a > m) {
            m = a;
        }
    }
    return m;
}

static float profile_mean(const float p[GW_VISCOUS_NODES]) {
    float sum = 0.0f;
    for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
        sum += p[i];
    }
    return sum / (float)GW_VISCOUS_NODES;
}

static float profile_max_grad(const float p[GW_VISCOUS_NODES]) {
    float m = 0.0f;
    for (size_t i = 1; i < GW_VISCOUS_NODES; ++i) {
        float g = fabsf(p[i] - p[i - 1]);
        if (g > m) {
            m = g;
        }
    }
    return m;
}

static float profile_rms_grad(const float p[GW_VISCOUS_NODES]) {
    float sum2 = 0.0f;
    for (size_t i = 1; i < GW_VISCOUS_NODES; ++i) {
        float g = p[i] - p[i - 1];
        sum2 += g * g;
    }
    return sqrtf(sum2 / (float)(GW_VISCOUS_NODES - 1));
}

static float profile_max_diff(const float a[GW_VISCOUS_NODES], const float b[GW_VISCOUS_NODES]) {
    float m = 0.0f;
    for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
        float d = fabsf(a[i] - b[i]);
        if (d > m) {
            m = d;
        }
    }
    return m;
}

static void fill_musical_bands(float bands[GW_VISCOUS_BANDS], float level) {
    for (size_t b = 0; b < GW_VISCOUS_BANDS; ++b) {
        float t = (float)b / (float)(GW_VISCOUS_BANDS - 1);
        float bass = 0.85f * expf(-((t - 0.14f) * (t - 0.14f)) / 0.018f);
        float mid = 0.55f * expf(-((t - 0.48f) * (t - 0.48f)) / 0.030f);
        float air = 0.25f * expf(-((t - 0.82f) * (t - 0.82f)) / 0.025f);
        float v = level * (0.12f + bass + mid + air);
        bands[b] = (v > 1.0f) ? 1.0f : v;
    }
}

static void step_for_hz(gw_viscous *s, double duration, int hz, const float bands[GW_VISCOUS_BANDS]) {
    double dt = 1.0 / (double)hz;
    int steps = (int)llround(duration * (double)hz);
    for (int i = 0; i < steps; ++i) {
        gw_viscous_step(s, dt, bands);
    }
}

static void test_zero_init_and_guards(void) {
    gw_viscous z = {0};
    CHECK(gw_viscous_rest(&z));
    CHECK(gw_viscous_rest(NULL));
    CHECK(gw_viscous_sample(NULL, 0.5f) == 0.0f);
    CHECK(gw_viscous_sample(&z, 0.5f) == 0.0f);
    CHECK(gw_viscous_sample(&z, -2.0f) == 0.0f);
    CHECK(gw_viscous_sample(&z, 3.0f) == 0.0f);
    CHECK(gw_viscous_sample(&z, NAN) == 0.0f);

    gw_viscous_reset(NULL);
    gw_viscous_step(NULL, 0.016, NULL);
    gw_viscous_impulse(NULL, 0.5f, 1.0f);

    gw_viscous_impulse(&z, 0.5f, 0.0f);
    gw_viscous_impulse(&z, 0.5f, -0.5f);
    gw_viscous_impulse(&z, NAN, 1.0f);
    gw_viscous_impulse(&z, 0.5f, NAN);
    CHECK(gw_viscous_rest(&z));

    float zeros[GW_VISCOUS_BANDS] = {0};
    gw_viscous_step(&z, 1.0 / 60.0, NULL);
    gw_viscous_step(&z, 1.0 / 60.0, zeros);
    gw_viscous_step(&z, -1.0, zeros);
    gw_viscous_step(&z, NAN, zeros);
    gw_viscous_step(&z, INFINITY, zeros);
    CHECK(gw_viscous_rest(&z));

    printf("[PASS] zero_init_and_guards\n");
}

static void test_impulse_travel_and_decay(void) {
    gw_viscous s;
    gw_viscous_reset(&s);
    gw_viscous_impulse(&s, 0.5f, 1.0f);
    CHECK(!gw_viscous_rest(&s));

    float peak_center = 0.0f;
    float peak_wing = 0.0f;
    float max_grad = 0.0f;
    float prof[GW_VISCOUS_NODES];
    double dt = 1.0 / 60.0;

    for (int f = 0; f < 120; ++f) {
        gw_viscous_step(&s, dt, NULL);
        sample_profile(&s, prof);
        float c = fabsf(gw_viscous_sample(&s, 0.5f));
        float w = fabsf(gw_viscous_sample(&s, 0.25f));
        if (c > peak_center) {
            peak_center = c;
        }
        if (w > peak_wing) {
            peak_wing = w;
        }
        float g = profile_max_grad(prof);
        if (g > max_grad) {
            max_grad = g;
        }
        for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
            CHECK(isfinite(prof[i]) && prof[i] >= -1.0f && prof[i] <= 1.0f);
        }
        float sym = fabsf(gw_viscous_sample(&s, 0.25f) - gw_viscous_sample(&s, 0.75f));
        CHECK(sym < 1.0e-5f);
    }

    CHECK(peak_center >= 0.20f && peak_center <= 0.55f);
    CHECK(peak_wing >= 0.04f && peak_wing < peak_center);
    CHECK(max_grad < 0.05f);

    double decay_time = 2.0;
    while (!gw_viscous_rest(&s) && decay_time < 8.0) {
        gw_viscous_step(&s, dt, NULL);
        decay_time += dt;
    }
    CHECK(gw_viscous_rest(&s));
    for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
        float x = (float)i / (float)(GW_VISCOUS_NODES - 1);
        CHECK(gw_viscous_sample(&s, x) == 0.0f);
    }

    gw_viscous half = {0};
    gw_viscous full = {0};
    gw_viscous_impulse(&half, 0.35f, 0.4f);
    gw_viscous_impulse(&full, 0.35f, 0.8f);
    step_for_hz(&half, 0.12, 60, NULL);
    step_for_hz(&full, 0.12, 60, NULL);
    CHECK(fabsf(gw_viscous_sample(&full, 0.35f)) > fabsf(gw_viscous_sample(&half, 0.35f)) * 1.7f);

    gw_viscous left = {0};
    gw_viscous right = {0};
    gw_viscous_impulse(&left, 0.0f, 0.9f);
    gw_viscous_impulse(&right, 1.0f, 0.9f);
    step_for_hz(&left, 0.15, 60, NULL);
    step_for_hz(&right, 0.15, 60, NULL);
    CHECK(fabsf(gw_viscous_sample(&left, 0.0f) - gw_viscous_sample(&right, 1.0f)) < 1.0e-5f);
    CHECK(fabsf(gw_viscous_sample(&left, 0.10f) - gw_viscous_sample(&right, 0.90f)) < 1.0e-5f);
    CHECK(gw_viscous_sample(&left, 0.05f) > 0.05f);
    step_for_hz(&left, 5.0, 60, NULL);
    CHECK(gw_viscous_rest(&left));

    printf("[PASS] impulse_travel_and_decay (center=%.3f wing=%.3f max_grad=%.4f rest=%.2fs)\n", (double)peak_center,
           (double)peak_wing, (double)max_grad, decay_time);
}

static void test_steady_spectrum(void) {
    gw_viscous s = {0};
    float bands[GW_VISCOUS_BANDS];
    fill_musical_bands(bands, 0.75f);

    step_for_hz(&s, 2.5, 60, bands);
    CHECK(!gw_viscous_rest(&s));

    float prof[GW_VISCOUS_NODES];
    sample_profile(&s, prof);
    float peak = profile_max_abs(prof);
    float mean = profile_mean(prof);
    float max_grad = profile_max_grad(prof);
    CHECK(peak >= 0.10f && peak <= 0.45f);
    CHECK(fabsf(mean) < 0.04f);
    CHECK(max_grad < 0.025f);

    float uniform[GW_VISCOUS_BANDS];
    for (size_t b = 0; b < GW_VISCOUS_BANDS; ++b) {
        uniform[b] = 0.55f;
    }
    gw_viscous_reset(&s);
    step_for_hz(&s, 2.5, 60, uniform);
    sample_profile(&s, prof);
    float uni_peak = profile_max_abs(prof);
    float uni_mean = profile_mean(prof);
    /* A flat uniform spectrum with no spectral contrast stays calm and bounded. */
    CHECK(uni_peak <= 0.15f);
    CHECK(fabsf(uni_mean) < 0.03f);

    float bass_only[GW_VISCOUS_BANDS] = {0};
    float treble_only[GW_VISCOUS_BANDS] = {0};
    for (size_t b = 0; b < 6; ++b) {
        bass_only[b] = 0.75f;
        treble_only[GW_VISCOUS_BANDS - 1 - b] = 0.75f;
    }
    gw_viscous sb = {0};
    gw_viscous st = {0};
    step_for_hz(&sb, 1.5, 60, bass_only);
    step_for_hz(&st, 1.5, 60, treble_only);
    CHECK(gw_viscous_sample(&sb, 0.10f) > gw_viscous_sample(&sb, 0.85f) + 0.08f);
    CHECK(gw_viscous_sample(&st, 0.90f) > gw_viscous_sample(&st, 0.15f) + 0.04f);

    printf("[PASS] steady_spectrum (musical_peak=%.3f mean=%.4f grad=%.4f uniform_peak=%.3f)\n", (double)peak,
           (double)mean, (double)max_grad, (double)uni_peak);
}

static void test_beat_transient_responsiveness(void) {
    gw_viscous s = {0};
    float bed[GW_VISCOUS_BANDS];
    fill_musical_bands(bed, 0.25f);
    step_for_hz(&s, 2.0, 60, bed);

    float prof[GW_VISCOUS_NODES];
    sample_profile(&s, prof);
    float steady_peak = profile_max_abs(prof);
    float mid_before = fabsf(gw_viscous_sample(&s, 0.45f));

    float hit[GW_VISCOUS_BANDS];
    for (size_t b = 0; b < GW_VISCOUS_BANDS; ++b) {
        hit[b] = bed[b];
    }
    for (size_t b = 0; b < 8; ++b) {
        hit[b] = 0.92f;
    }

    float beat_peak = 0.0f;
    float mid_peak = 0.0f;
    int beat_peak_frame = 0;
    int mid_peak_frame = 0;
    double dt = 1.0 / 60.0;
    for (int f = 0; f < 60; ++f) {
        const float *cur = (f < 6) ? hit : bed;
        gw_viscous_step(&s, dt, cur);
        sample_profile(&s, prof);
        float p = profile_max_abs(prof);
        if (p > beat_peak) {
            beat_peak = p;
            beat_peak_frame = f;
        }
        float mid = fabsf(gw_viscous_sample(&s, 0.45f));
        if (mid > mid_peak) {
            mid_peak = mid;
            mid_peak_frame = f;
        }
    }

    CHECK(beat_peak >= 0.20f && beat_peak <= 0.55f);
    CHECK(beat_peak > steady_peak * 2.5f);
    CHECK(mid_peak > mid_before + 0.03f);
    CHECK(mid_peak_frame > beat_peak_frame + 10);

    printf("[PASS] beat_transient_responsiveness (steady=%.3f beat=%.3f@f%d mid=%.3f@f%d)\n", (double)steady_peak,
           (double)beat_peak, beat_peak_frame, (double)mid_peak, mid_peak_frame);
}

static void test_noisy_spectrum_smoothness(void) {
    gw_viscous s = {0};
    uint32_t rng = 0x51A7C0DEu;
    float bands[GW_VISCOUS_BANDS];
    float prof[GW_VISCOUS_NODES];
    float prev[GW_VISCOUS_NODES] = {0};

    float max_peak = 0.0f;
    float max_rms_grad = 0.0f;
    float max_frame_delta = 0.0f;

    for (int f = 0; f < 180; ++f) {
        for (size_t b = 0; b < GW_VISCOUS_BANDS; ++b) {
            bands[b] = rng_unit(&rng);
        }
        gw_viscous_step(&s, 1.0 / 60.0, bands);
        sample_profile(&s, prof);

        float peak = profile_max_abs(prof);
        float rgrad = profile_rms_grad(prof);
        float fdelta = profile_max_diff(prof, prev);
        if (peak > max_peak) {
            max_peak = peak;
        }
        if (rgrad > max_rms_grad) {
            max_rms_grad = rgrad;
        }
        if (f > 10 && fdelta > max_frame_delta) {
            max_frame_delta = fdelta;
        }
        for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
            CHECK(isfinite(prof[i]) && prof[i] >= -1.0f && prof[i] <= 1.0f);
            prev[i] = prof[i];
        }
    }

    CHECK(max_peak <= 0.45f);
    CHECK(max_rms_grad < 0.006f);
    CHECK(max_frame_delta < 0.06f);

    step_for_hz(&s, 6.0, 60, NULL);
    CHECK(gw_viscous_rest(&s));

    printf("[PASS] noisy_spectrum_smoothness (peak=%.3f rms_grad=%.5f max_frame_delta=%.4f)\n", (double)max_peak,
           (double)max_rms_grad, (double)max_frame_delta);
}

static void test_playback_pause_and_seek_flush(void) {
    gw_viscous s = {0};
    float bands[GW_VISCOUS_BANDS];
    fill_musical_bands(bands, 0.80f);

    step_for_hz(&s, 1.5, 60, bands);
    CHECK(!gw_viscous_rest(&s));
    float prof[GW_VISCOUS_NODES];
    sample_profile(&s, prof);
    CHECK(profile_max_abs(prof) > 0.10f);

    double t_pause = 0.0;
    while (!gw_viscous_rest(&s) && t_pause < 7.0) {
        gw_viscous_step(&s, 1.0 / 60.0, NULL);
        t_pause += 1.0 / 60.0;
    }
    CHECK(gw_viscous_rest(&s));
    for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
        float x = (float)i / (float)(GW_VISCOUS_NODES - 1);
        CHECK(gw_viscous_sample(&s, x) == 0.0f);
    }

    step_for_hz(&s, 0.5, 60, bands);
    CHECK(!gw_viscous_rest(&s));

    gw_viscous_reset(&s);
    CHECK(gw_viscous_rest(&s));
    for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
        float x = (float)i / (float)(GW_VISCOUS_NODES - 1);
        CHECK(gw_viscous_sample(&s, x) == 0.0f);
    }

    gw_viscous_impulse(&s, 0.5f, 1.0f);
    gw_viscous_step(&s, 10.0, NULL);
    CHECK(gw_viscous_rest(&s));

    printf("[PASS] playback_pause_and_seek_flush (pause_to_rest=%.2fs)\n", t_pause);
}

static void test_framerate_independence(void) {
    const int rates[] = {30, 60, 144, 240};
    const size_t rate_count = sizeof rates / sizeof *rates;
    float ref_imp[GW_VISCOUS_NODES];
    float ref_steady[GW_VISCOUS_NODES];
    float bands[GW_VISCOUS_BANDS];
    fill_musical_bands(bands, 0.70f);

    gw_viscous base = {0};
    gw_viscous_impulse(&base, 0.42f, 0.9f);
    step_for_hz(&base, 0.5, 240, NULL);
    sample_profile(&base, ref_imp);

    gw_viscous_reset(&base);
    step_for_hz(&base, 1.0, 240, bands);
    sample_profile(&base, ref_steady);

    float worst_imp = 0.0f;
    float worst_steady = 0.0f;
    for (size_t r = 0; r < rate_count; ++r) {
        gw_viscous s = {0};
        float cur[GW_VISCOUS_NODES];

        gw_viscous_impulse(&s, 0.42f, 0.9f);
        step_for_hz(&s, 0.5, rates[r], NULL);
        sample_profile(&s, cur);
        float d_imp = profile_max_diff(cur, ref_imp);
        if (d_imp > worst_imp) {
            worst_imp = d_imp;
        }
        CHECK(d_imp < 1.0e-5f);

        gw_viscous_reset(&s);
        step_for_hz(&s, 1.0, rates[r], bands);
        sample_profile(&s, cur);
        float d_steady = profile_max_diff(cur, ref_steady);
        if (d_steady > worst_steady) {
            worst_steady = d_steady;
        }
        CHECK(d_steady < 1.0e-5f);
    }

    gw_viscous jitter = {0};
    gw_viscous_impulse(&jitter, 0.42f, 0.9f);
    uint32_t rng = 0x12345678u;
    double elapsed = 0.0;
    while (elapsed < 0.5) {
        double dt = 0.002 + 0.035 * (double)rng_unit(&rng);
        if (elapsed + dt > 0.5) {
            dt = 0.5 - elapsed;
        }
        gw_viscous_step(&jitter, dt, NULL);
        elapsed += dt;
    }
    float jit_prof[GW_VISCOUS_NODES];
    sample_profile(&jitter, jit_prof);
    float d_jit = profile_max_diff(jit_prof, ref_imp);
    CHECK(d_jit < 1.0e-5f);

    gw_viscous mid144 = {0};
    gw_viscous mid240 = {0};
    gw_viscous_impulse(&mid144, 0.5f, 0.8f);
    gw_viscous_impulse(&mid240, 0.5f, 0.8f);
    double t144 = 0.0;
    for (int i = 0; i < 17; ++i) {
        gw_viscous_step(&mid144, 1.0 / 144.0, NULL);
        t144 += 1.0 / 144.0;
    }
    gw_viscous_step(&mid240, t144, NULL);
    float p144[GW_VISCOUS_NODES];
    float p240[GW_VISCOUS_NODES];
    sample_profile(&mid144, p144);
    sample_profile(&mid240, p240);
    float d_nonlattice = profile_max_diff(p144, p240);
    CHECK(d_nonlattice < 1.0e-5f);

    printf("[PASS] framerate_independence (imp=%.2e steady=%.2e jitter=%.2e nonlattice=%.2e)\n", (double)worst_imp,
           (double)worst_steady, (double)d_jit, (double)d_nonlattice);
}

static void test_dynamic_beat_framerates(void) {
    const int rates[] = {30, 60, 144, 240};
    const size_t rate_count = sizeof rates / sizeof *rates;
    float ref_music[GW_VISCOUS_NODES];
    float worst_music = 0.0f;

    for (size_t r = rate_count; r-- > 0;) {
        gw_viscous s = {0};
        int hz = rates[r];
        double dt = 1.0 / (double)hz;
        int steps = hz * 2;
        for (int k = 0; k < steps; ++k) {
            double t = ((double)k + 0.5) * dt;
            double beat_phase = fmod(t, 0.5);
            float pulse = (float)exp(-((beat_phase - 0.12) * (beat_phase - 0.12)) / 0.0025);
            float frame[GW_VISCOUS_BANDS];
            fill_musical_bands(frame, 0.25f + 0.65f * pulse);
            gw_viscous_step(&s, dt, frame);
        }
        float cur[GW_VISCOUS_NODES];
        sample_profile(&s, cur);
        if (r == rate_count - 1) {
            for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
                ref_music[i] = cur[i];
            }
        } else {
            float d = profile_max_diff(cur, ref_music);
            if (d > worst_music) {
                worst_music = d;
            }
            CHECK(d < 0.015f);
        }
    }

    printf("[PASS] dynamic_beat_framerates (30/60/144/240Hz max_diff=%.4f)\n", (double)worst_music);
}

static void test_stress_bounds_and_determinism(void) {
    gw_viscous s = {0};
    float bad[GW_VISCOUS_BANDS];
    for (size_t b = 0; b < GW_VISCOUS_BANDS; ++b) {
        if ((b % 4) == 0) {
            bad[b] = NAN;
        } else if ((b % 4) == 1) {
            bad[b] = INFINITY;
        } else if ((b % 4) == 2) {
            bad[b] = -9.0f;
        } else {
            bad[b] = 99.0f;
        }
    }

    for (int i = 0; i < 200; ++i) {
        gw_viscous_impulse(&s, 0.5f, 1.0f);
    }
    gw_viscous_step(&s, 100.0, bad);
    gw_viscous_step(&s, 1.0e-7, bad);
    gw_viscous_step(&s, 0.0, bad);
    gw_viscous_step(&s, -5.0, bad);

    float prof[GW_VISCOUS_NODES];
    sample_profile(&s, prof);
    for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
        CHECK(isfinite(prof[i]) && prof[i] >= -1.0f && prof[i] <= 1.0f);
    }

    step_for_hz(&s, 8.0, 60, NULL);
    CHECK(gw_viscous_rest(&s));

    gw_viscous a = {0};
    gw_viscous b = {0};
    float bands[GW_VISCOUS_BANDS];
    fill_musical_bands(bands, 0.65f);
    gw_viscous_impulse(&a, 0.3f, 0.7f);
    gw_viscous_impulse(&b, 0.3f, 0.7f);
    step_for_hz(&a, 0.8, 144, bands);
    step_for_hz(&b, 0.8, 144, bands);
    for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
        float x = (float)i / (float)(GW_VISCOUS_NODES - 1);
        CHECK(gw_viscous_sample(&a, x) == gw_viscous_sample(&b, x));
    }

    struct timespec t0;
    struct timespec t1;
    timespec_get(&t0, TIME_UTC);
    for (int f = 0; f < 1000; ++f) {
        gw_viscous_step(&a, 1.0 / 60.0, bands);
    }
    timespec_get(&t1, TIME_UTC);
    double ms = ((double)(t1.tv_sec - t0.tv_sec) * 1000.0) + ((double)(t1.tv_nsec - t0.tv_nsec) * 1.0e-6);

    printf("[PASS] stress_bounds_and_determinism (1000x60Hz=%.2fms, %.1fus/frame)\n", ms, ms);
}

static void test_log_db_music_responsiveness(void) {
    /*
     * Realistic 72 dB log-scaled 32-band input at 30 Hz (held across 60 Hz renders):
     * rhythmic bass/mid hits (~16-20 dB = +0.24..0.28 raw band delta, matching GstPlaybackAnalysis
     * on real tracks) and gentle harmonic swells on top of a warm spectral floor.
     */
    gw_viscous s = {0};
    float hist[360][GW_VISCOUS_NODES];
    float max_peak = 0.0f;
    float max_grad = 0.0f;
    float max_fdelta = 0.0f;
    float max_d250 = 0.0f;

    for (int f = 0; f < 360; ++f) {
        double t30 = (double)(f / 2) / 30.0;
        double beat = fmod(t30, 0.5);
        double bar = fmod(t30, 1.0);
        float kick = (float)exp(-beat * 9.0);
        float snare = (float)exp(-fmod(t30 + 0.5, 1.0) * 10.0);
        float swell = 0.5f + 0.5f * (float)sin(6.28318530717958647692 * 0.45 * t30);
        float bands[GW_VISCOUS_BANDS];
        for (size_t b = 0; b < GW_VISCOUS_BANDS; ++b) {
            float u = (float)b / (float)(GW_VISCOUS_BANDS - 1);
            float floor_v = 0.52f * (1.0f - 0.85f * u) + 0.04f;
            float bass_hit = 0.28f * kick * expf(-((u - 0.12f) * (u - 0.12f)) / 0.018f);
            float mid_hit =
                (0.24f * snare + 0.16f * (swell - 0.5f)) * expf(-((u - 0.42f) * (u - 0.42f)) / 0.032f);
            float dip = (bar > 0.72 && bar < 0.90) ? -0.14f * expf(-((u - 0.25f) * (u - 0.25f)) / 0.040f) : 0.0f;
            float v = floor_v + bass_hit + mid_hit + dip;
            bands[b] = (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
        }
        gw_viscous_step(&s, 1.0 / 60.0, bands);
        sample_profile(&s, hist[f]);
        if (f >= 150) {
            float pk = profile_max_abs(hist[f]);
            float mg = profile_max_grad(hist[f]);
            float fd = profile_max_diff(hist[f], hist[f - 1]);
            float d250 = profile_max_diff(hist[f], hist[f - 15]);
            if (pk > max_peak) {
                max_peak = pk;
            }
            if (mg > max_grad) {
                max_grad = mg;
            }
            if (fd > max_fdelta) {
                max_fdelta = fd;
            }
            if (d250 > max_d250) {
                max_d250 = d250;
            }
        }
    }

    CHECK(max_d250 >= 0.16f);
    CHECK(max_peak <= 0.70f);
    CHECK(max_grad < 0.020f);
    CHECK(max_fdelta < 0.045f);

    double t_rest = 0.0;
    while (!gw_viscous_rest(&s) && t_rest < 6.0) {
        gw_viscous_step(&s, 1.0 / 60.0, NULL);
        t_rest += 1.0 / 60.0;
    }
    CHECK(gw_viscous_rest(&s));

    /* Dense compressed track: high flat floor with modest (~10-12 dB) alternating kick/snare swings. */
    gw_viscous dense = {0};
    float d_max_d250 = 0.0f;
    for (int f = 0; f < 360; ++f) {
        double t30 = (double)(f / 2) / 30.0;
        float kick = (float)exp(-fmod(t30, 0.5) * 9.0);
        float snare = (float)exp(-fmod(t30 + 0.25, 0.5) * 10.0);
        float bands[GW_VISCOUS_BANDS];
        for (size_t b = 0; b < GW_VISCOUS_BANDS; ++b) {
            float u = (float)b / (float)(GW_VISCOUS_BANDS - 1);
            float v = 0.58f - 0.12f * u + 0.18f * kick * expf(-((u - 0.14f) * (u - 0.14f)) / 0.025f) +
                      0.15f * snare * expf(-((u - 0.52f) * (u - 0.52f)) / 0.035f);
            bands[b] = (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
        }
        gw_viscous_step(&dense, 1.0 / 60.0, bands);
        sample_profile(&dense, hist[f]);
        if (f >= 150) {
            float d250 = profile_max_diff(hist[f], hist[f - 15]);
            if (d250 > d_max_d250) {
                d_max_d250 = d250;
            }
        }
    }
    CHECK(d_max_d250 >= 0.06f);

    printf("[PASS] log_db_music_responsiveness (d250=%.3f dense_d250=%.3f peak=%.3f fdelta=%.4f grad=%.4f rest=%.2fs)\n",
           (double)max_d250, (double)d_max_d250, (double)max_peak, (double)max_fdelta, (double)max_grad, t_rest);
}

static void test_constant_spectrum_no_oscillation(void) {
    float steady_mus[GW_VISCOUS_BANDS];
    float steady_uni[GW_VISCOUS_BANDS];
    fill_musical_bands(steady_mus, 0.75f);
    for (size_t b = 0; b < GW_VISCOUS_BANDS; ++b) {
        steady_uni[b] = 0.55f;
    }

    const float *inputs[2] = {steady_mus, steady_uni};
    float worst_swing = 0.0f;
    for (size_t k = 0; k < 2; ++k) {
        gw_viscous s = {0};
        step_for_hz(&s, 3.5, 60, inputs[k]);
        float pmin[GW_VISCOUS_NODES];
        float pmax[GW_VISCOUS_NODES];
        sample_profile(&s, pmin);
        for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
            pmax[i] = pmin[i];
        }
        for (int f = 0; f < 300; ++f) {
            gw_viscous_step(&s, 1.0 / 60.0, inputs[k]);
            float cur[GW_VISCOUS_NODES];
            sample_profile(&s, cur);
            for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
                if (cur[i] < pmin[i]) {
                    pmin[i] = cur[i];
                }
                if (cur[i] > pmax[i]) {
                    pmax[i] = cur[i];
                }
            }
        }
        for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
            float sw = pmax[i] - pmin[i];
            if (sw > worst_swing) {
                worst_swing = sw;
            }
        }
    }
    CHECK(worst_swing < 0.005f);

    /* Small +/-0.012 FFT-leakage jitter around a constant chord stays below deadzone. */
    gw_viscous jit = {0};
    uint32_t rng = 0x2468ACE1u;
    float prev[GW_VISCOUS_NODES] = {0};
    float ring[16][GW_VISCOUS_NODES];
    float max_jfd = 0.0f;
    float max_jd250 = 0.0f;
    float cur_bands[GW_VISCOUS_BANDS];
    for (int f = 0; f < 420; ++f) {
        if ((f % 2) == 0) {
            for (size_t b = 0; b < GW_VISCOUS_BANDS; ++b) {
                float v = steady_mus[b] + 0.024f * (rng_unit(&rng) - 0.5f);
                cur_bands[b] = (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
            }
        }
        gw_viscous_step(&jit, 1.0 / 60.0, cur_bands);
        float cur[GW_VISCOUS_NODES];
        sample_profile(&jit, cur);
        for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
            ring[f & 15][i] = cur[i];
        }
        if (f >= 210) {
            float fd = profile_max_diff(cur, prev);
            float d250 = profile_max_diff(cur, ring[(f - 15) & 15]);
            if (fd > max_jfd) {
                max_jfd = fd;
            }
            if (d250 > max_jd250) {
                max_jd250 = d250;
            }
        }
        for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
            prev[i] = cur[i];
        }
    }
    CHECK(max_jfd < 0.001f);
    CHECK(max_jd250 < 0.005f);

    printf("[PASS] constant_spectrum_no_oscillation (swing=%.5f jitter_d250=%.5f jitter_fd=%.5f)\n",
           (double)worst_swing, (double)max_jd250, (double)max_jfd);
}

static void test_log_frequency_and_dual_channels(void) {
    CHECK(fabsf(gw_wave_freq_hz(0.0f) - 40.0f) < 1.0e-4f);
    CHECK(fabsf(gw_wave_freq_hz(0.5f) - 800.0f) < 1.0e-3f);
    CHECK(fabsf(gw_wave_freq_hz(1.0f) - 16000.0f) < 1.0e-2f);
    CHECK(gw_wave_freq_u(40.0f) == 0.0f);
    CHECK(fabsf(gw_wave_freq_u(800.0f) - 0.5f) < 1.0e-5f);
    CHECK(gw_wave_freq_u(16000.0f) == 1.0f);
    CHECK(gw_wave_freq_u(NAN) == 0.0f && gw_wave_freq_u(10.0f) == 0.0f && gw_wave_freq_u(99000.0f) == 1.0f);
    for (int i = 0; i <= 100; ++i) {
        float u = (float)i / 100.0f;
        float rt = gw_wave_freq_u(gw_wave_freq_hz(u));
        CHECK(fabsf(rt - u) < 1.0e-5f);
    }
    for (size_t b = 0; b < GW_VISCOUS_BANDS; ++b) {
        float u = gw_wave_band_u(b);
        float expected_hz = 40.0f * powf(400.0f, ((float)b + 0.5f) / (float)GW_VISCOUS_BANDS);
        CHECK(fabsf(gw_wave_freq_hz(u) - expected_hz) < 1.0e-2f);
    }

    /* Single mid-band impulse: direct stays strictly local; coupled sends weaker delayed neighbor ripples. */
    float mid_imp[GW_VISCOUS_BANDS] = {0};
    mid_imp[16] = 0.90f;
    float u16 = gw_wave_band_u(16);
    float u_nb = u16 + 0.12f;

    gw_viscous s = {0};
    float direct_peak = 0.0f, nb_peak = 0.0f;
    int direct_peak_f = 0, nb_peak_f = 0;
    int fwhm_direct_200 = 0;
    for (int f = 0; f < 90; ++f) {
        gw_viscous_step(&s, 1.0 / 60.0, (f < 6) ? mid_imp : NULL);
        float d = gw_viscous_sample_direct(&s, u16);
        float cn = fabsf(gw_viscous_sample_coupled(&s, u_nb));
        CHECK(gw_viscous_sample_direct(&s, 0.10f) == 0.0f);
        CHECK(gw_viscous_sample_direct(&s, 0.90f) == 0.0f);
        CHECK(gw_viscous_sample_direct(&s, u_nb) == 0.0f);
        CHECK(gw_viscous_sample_channels(&s, u_nb, 1.0f, 0.0f) == 0.0f);
        if (d > direct_peak) {
            direct_peak = d;
            direct_peak_f = f;
        }
        if (cn > nb_peak) {
            nb_peak = cn;
            nb_peak_f = f;
        }
        if (f == 11) {
            for (int m = 0; m < 190; ++m) {
                float um = ((float)m + 0.5f) / 190.0f;
                if (fabsf(gw_viscous_sample_direct(&s, um)) >= 0.5f * fabsf(d)) {
                    ++fwhm_direct_200;
                }
            }
        }
    }
    CHECK(direct_peak > 0.08f);
    CHECK(fwhm_direct_200 >= 4 && fwhm_direct_200 <= 10);
    CHECK(nb_peak > 0.01f && nb_peak < 0.5f * direct_peak);
    CHECK(nb_peak_f >= direct_peak_f + 6);

    /* Spread control monotonically increases neighbor propagation reach; spread=0 disables propagation. */
    const float spreads[] = {0.0f, 0.5f, 1.0f, 2.0f};
    float nb_peaks[4] = {0};
    for (size_t k = 0; k < 4; ++k) {
        gw_viscous sp = {0};
        for (int f = 0; f < 90; ++f) {
            gw_viscous_step_spread(&sp, 1.0 / 60.0, (f < 6) ? mid_imp : NULL, spreads[k]);
            float cn = fabsf(gw_viscous_sample_coupled(&sp, u_nb));
            if (cn > nb_peaks[k]) {
                nb_peaks[k] = cn;
            }
        }
        step_for_hz(&sp, 6.0, 60, NULL);
        CHECK(gw_viscous_rest(&sp));
    }
    CHECK(nb_peaks[0] == 0.0f);
    CHECK(nb_peaks[1] > 0.0f && nb_peaks[2] > nb_peaks[1] && nb_peaks[3] > nb_peaks[2]);

    /* Independent 30/60/144/240 Hz framerate invariance on BOTH direct and coupled channels. */
    const int rates[] = {30, 60, 144, 240};
    gw_viscous ref = {0};
    step_for_hz(&ref, 0.5, 240, mid_imp);
    for (size_t r = 0; r < 4; ++r) {
        gw_viscous cur = {0};
        step_for_hz(&cur, 0.5, rates[r], mid_imp);
        for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
            float u = (float)i / (float)(GW_VISCOUS_NODES - 1);
            CHECK(fabsf(gw_viscous_sample_direct(&cur, u) - gw_viscous_sample_direct(&ref, u)) < 1.0e-5f);
            CHECK(fabsf(gw_viscous_sample_coupled(&cur, u) - gw_viscous_sample_coupled(&ref, u)) < 1.0e-5f);
        }
    }

    printf("[PASS] log_frequency_and_dual_channels (direct=%.3f@f%d fwhm=%d/190 nb=%.4f@f%d lag=%dms spread=[%.4f,%.4f,%.4f,%.4f])\n",
           (double)direct_peak, direct_peak_f, fwhm_direct_200, (double)nb_peak, nb_peak_f,
           (nb_peak_f - direct_peak_f) * 1000 / 60, (double)nb_peaks[0], (double)nb_peaks[1], (double)nb_peaks[2],
           (double)nb_peaks[3]);
}

int main(void) {
    test_zero_init_and_guards();
    test_impulse_travel_and_decay();
    test_steady_spectrum();
    test_beat_transient_responsiveness();
    test_noisy_spectrum_smoothness();
    test_playback_pause_and_seek_flush();
    test_framerate_independence();
    test_dynamic_beat_framerates();
    test_stress_bounds_and_determinism();
    test_log_db_music_responsiveness();
    test_constant_spectrum_no_oscillation();
    test_log_frequency_and_dual_channels();
    printf("ALL TESTS PASSED\n");
    return 0;
}
