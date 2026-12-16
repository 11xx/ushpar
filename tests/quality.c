#include <ushpar/quality.h>

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures = 0;

static void check(bool cond, const char *expr, const char *test_name, int line) {
    if (!cond) {
        fprintf(stderr, "FAIL %s:%d: %s\n", test_name, line, expr);
        g_failures++;
    }
}

#define EXPECT(cond) check((cond), #cond, __func__, __LINE__)

static usp_quality_scene active_scene(void) {
    usp_quality_scene s = {
        .hidden = false,
        .reduced_motion = false,
        .playing = true,
        .ambient = true,
        .dirty = false,
        .low_power = false,
        .thermal = USP_QUALITY_THERMAL_NOMINAL,
        .refresh_hz = 0.0,
    };
    return s;
}

static uint32_t next_u32(uint32_t *state) {
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static double unit_signed(uint32_t *state) {
    return ((double)(next_u32(state) & 0xFFFFu) / 32767.5) - 1.0;
}

static void feed_frames(usp_quality *q, double *clock_ms, const usp_quality_scene *scene, int count, double gap_ms,
                        double work_ms, usp_quality_timing timing, uint32_t flags) {
    for (int i = 0; i < count; i++) {
        usp_quality_decision dec = usp_quality_plan(q, *clock_ms, scene);
        if (dec.render) {
            *clock_ms += gap_ms;
            usp_quality_sample s = {
                .timestamp_ms = *clock_ms,
                .frame_gap_ms = 0.0,
                .work_ms = work_ms,
                .timing = timing,
                .flags = flags,
            };
            usp_quality_record(q, &s);
        } else {
            *clock_ms += gap_ms;
        }
    }
}

static void test_scales_names_and_sanitization(void) {
    EXPECT(usp_quality_scale(USP_QUALITY_HALF) == 0.5f);
    EXPECT(usp_quality_scale(USP_QUALITY_THREE_QUARTER) == 0.75f);
    EXPECT(usp_quality_scale(USP_QUALITY_FULL) == 1.0f);
    EXPECT(usp_quality_scale((usp_quality_tier)-5) == 0.5f);
    EXPECT(usp_quality_scale((usp_quality_tier)99) == 1.0f);

    EXPECT(strcmp(usp_quality_tier_name(USP_QUALITY_HALF), "half") == 0);
    EXPECT(strcmp(usp_quality_tier_name(USP_QUALITY_THREE_QUARTER), "three_quarter") == 0);
    EXPECT(strcmp(usp_quality_tier_name(USP_QUALITY_FULL), "full") == 0);

    usp_quality_init(NULL, NULL);
    usp_quality_reset(NULL);
    usp_quality_set_refresh_hz(NULL, 120.0);
    usp_quality_set_bounds(NULL, USP_QUALITY_HALF, USP_QUALITY_FULL);
    usp_quality_set_forced(NULL, true, USP_QUALITY_HALF);
    usp_quality_note_discontinuity(NULL);
    usp_quality_record(NULL, NULL);
    EXPECT(usp_quality_current_tier(NULL) == USP_QUALITY_FULL);
    EXPECT(usp_quality_snapshot(NULL).frames_planned == 0);

    usp_quality_decision null_dec = usp_quality_plan(NULL, (double)NAN, NULL);
    EXPECT(null_dec.optical_scale == 1.0f);
    EXPECT(isfinite(null_dec.frame_budget_ms));

    usp_quality_config bad = usp_quality_config_default();
    bad.refresh_hz = -10.0;
    bad.jitter_margin_ms = (double)NAN;
    bad.floor = USP_QUALITY_FULL;
    bad.ceiling = USP_QUALITY_HALF;
    bad.gpu_drop_ratio = 0.80;
    bad.gpu_restore_ratio = 0.95;

    usp_quality q;
    usp_quality_init(&q, &bad);
    usp_quality_decision dec = usp_quality_plan(&q, (double)INFINITY, NULL);
    EXPECT(fabs(dec.frame_budget_ms - (1000.0 / 60.0)) < 0.01);
    EXPECT(dec.effective_floor == USP_QUALITY_FULL);
    EXPECT(dec.effective_ceiling == USP_QUALITY_FULL);
    EXPECT(dec.tier == USP_QUALITY_FULL);
    EXPECT(isfinite(dec.wait_ms));
}

static void test_budgets_and_bounds(void) {
    const double rates[] = {60.0, 120.0, 240.0};
    for (size_t i = 0; i < sizeof rates / sizeof *rates; i++) {
        usp_quality_config cfg = usp_quality_config_default();
        cfg.refresh_hz = rates[i];
        usp_quality q;
        usp_quality_init(&q, &cfg);
        usp_quality_scene s = active_scene();
        usp_quality_decision dec = usp_quality_plan(&q, 0.0, &s);
        EXPECT(fabs(dec.frame_budget_ms - (1000.0 / rates[i])) < 0.001);
    }

    usp_quality_config cfg = usp_quality_config_default();
    cfg.floor = USP_QUALITY_THREE_QUARTER;
    cfg.ceiling = USP_QUALITY_FULL;
    usp_quality q;
    usp_quality_init(&q, &cfg);
    usp_quality_scene s = active_scene();
    double t = 0.0;
    feed_frames(&q, &t, &s, 200, 16.667, 16.0, USP_QUALITY_TIMING_GPU, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_THREE_QUARTER);

    usp_quality_set_bounds(&q, USP_QUALITY_HALF, USP_QUALITY_HALF);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_HALF);
    usp_quality_set_bounds(&q, USP_QUALITY_THREE_QUARTER, USP_QUALITY_FULL);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_THREE_QUARTER);
}

static void test_gpu_overload_and_slow_restore(void) {
    usp_quality_config cfg = usp_quality_config_default();
    cfg.refresh_hz = 60.0;
    usp_quality q;
    usp_quality_init(&q, &cfg);
    usp_quality_scene s = active_scene();
    double t = 0.0;
    const double dt = 1000.0 / 60.0;

    feed_frames(&q, &t, &s, 30, dt, 10.0, USP_QUALITY_TIMING_GPU, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_FULL);

    /* Sustained 96% GPU load drops FULL -> THREE_QUARTER within ~1.2s. */
    feed_frames(&q, &t, &s, 55, dt, 16.0, USP_QUALITY_TIMING_GPU, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_THREE_QUARTER);

    /* Continuing overload drops THREE_QUARTER -> HALF. */
    feed_frames(&q, &t, &s, 60, dt, 15.8, USP_QUALITY_TIMING_GPU, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_HALF);

    /* Deadband load (65% at HALF) stays stable, neither dropping nor restoring. */
    feed_frames(&q, &t, &s, 600, dt, 10.8, USP_QUALITY_TIMING_GPU, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_HALF);

    /* Clear headroom (38%) must NOT restore prematurely before restore_hold_ms. */
    feed_frames(&q, &t, &s, 180, dt, 6.3, USP_QUALITY_TIMING_GPU, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_HALF);

    /* After full 5s hold, restores one tier only: HALF -> THREE_QUARTER. */
    feed_frames(&q, &t, &s, 160, dt, 6.3, USP_QUALITY_TIMING_GPU, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_THREE_QUARTER);

    /* Needs another slow hold before THREE_QUARTER -> FULL. */
    feed_frames(&q, &t, &s, 180, dt, 6.3, USP_QUALITY_TIMING_GPU, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_THREE_QUARTER);
    feed_frames(&q, &t, &s, 180, dt, 6.3, USP_QUALITY_TIMING_GPU, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_FULL);

    usp_quality_stats st = usp_quality_snapshot(&q);
    EXPECT(st.drops == 2);
    EXPECT(st.restores == 2);
}

static void test_submit_vs_cadence_vs_gpu_distinction(void) {
    usp_quality_scene s = active_scene();
    const double dt = 1000.0 / 60.0;

    /* VSync-blocking submit time (~16.5ms) with clean 60Hz gaps is NOT overload. */
    usp_quality q_vsync;
    usp_quality_init(&q_vsync, NULL);
    double t = 0.0;
    feed_frames(&q_vsync, &t, &s, 600, dt, 16.5, USP_QUALITY_TIMING_SUBMIT, 0);
    EXPECT(usp_quality_current_tier(&q_vsync) == USP_QUALITY_FULL);
    EXPECT(usp_quality_snapshot(&q_vsync).drops == 0);

    /* Async tiny submit (1.5ms) with sustained VSync slip (33.3ms gaps) IS overload. */
    feed_frames(&q_vsync, &t, &s, 24, 2.0 * dt, 1.5, USP_QUALITY_TIMING_SUBMIT, 0);
    EXPECT(usp_quality_current_tier(&q_vsync) == USP_QUALITY_THREE_QUARTER);

    /* Tiny async submit WITHOUT frame-gap evidence must NEVER trigger promotion. */
    for (int i = 0; i < 600; i++) {
        usp_quality_sample no_gap = {
            .timestamp_ms = 0.0,
            .frame_gap_ms = 0.0,
            .work_ms = 1.0,
            .timing = USP_QUALITY_TIMING_SUBMIT,
            .flags = 0,
        };
        usp_quality_record(&q_vsync, &no_gap);
    }
    EXPECT(usp_quality_current_tier(&q_vsync) == USP_QUALITY_THREE_QUARTER);

    /* Clean cadence restores slowly under TIMING_SUBMIT. */
    t += dt;
    feed_frames(&q_vsync, &t, &s, 400, dt, 16.4, USP_QUALITY_TIMING_SUBMIT, 0);
    EXPECT(usp_quality_current_tier(&q_vsync) == USP_QUALITY_FULL);

    /* Over-budget submit time (22ms) drops even with nominal gaps. */
    usp_quality q_sub;
    usp_quality_init(&q_sub, NULL);
    t = 0.0;
    feed_frames(&q_sub, &t, &s, 20, dt, 10.0, USP_QUALITY_TIMING_SUBMIT, 0);
    feed_frames(&q_sub, &t, &s, 50, dt, 22.0, USP_QUALITY_TIMING_SUBMIT, 0);
    EXPECT(usp_quality_current_tier(&q_sub) == USP_QUALITY_THREE_QUARTER);

    /* Pure CADENCE mode (ignores work_ms) drops on alternating 1x/2x VSync slips. */
    usp_quality q_cad;
    usp_quality_init(&q_cad, NULL);
    t = 0.0;
    feed_frames(&q_cad, &t, &s, 20, dt, 0.0, USP_QUALITY_TIMING_CADENCE, 0);
    for (int i = 0; i < 32; i++) {
        double gap = (i % 2 == 0) ? dt : (2.0 * dt);
        feed_frames(&q_cad, &t, &s, 1, gap, 0.0, USP_QUALITY_TIMING_CADENCE, 0);
    }
    EXPECT(usp_quality_current_tier(&q_cad) == USP_QUALITY_THREE_QUARTER);
}

static void test_jitter_resilience_multi_refresh(void) {
    struct {
        double hz;
        double jitter_ms;
        int frames;
    } cases[] = {
        {60.0, 2.0, 3600},
        {120.0, 1.1, 7200},
        {240.0, 0.9, 14400},
    };
    usp_quality_scene s = active_scene();

    for (size_t c = 0; c < sizeof cases / sizeof *cases; c++) {
        usp_quality_config cfg = usp_quality_config_default();
        cfg.refresh_hz = cases[c].hz;
        usp_quality q;
        usp_quality_init(&q, &cfg);
        double budget = 1000.0 / cases[c].hz;
        double t = 0.0;
        uint32_t rng = 0x12345678u + (uint32_t)c * 997u;

        for (int i = 0; i < cases[c].frames; i++) {
            double j = unit_signed(&rng) * cases[c].jitter_ms;
            double gap = budget + j;
            /* Inject an occasional single-frame compositor hiccup every ~2 seconds. */
            int period = (int)(cases[c].hz * 2.0);
            if (i > 20 && (i % period) == 0) {
                gap = budget * 2.0;
            }
            feed_frames(&q, &t, &s, 1, gap, 0.0, USP_QUALITY_TIMING_CADENCE, 0);
        }
        EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_FULL);
        EXPECT(usp_quality_snapshot(&q).drops == 0);
    }
}

static void test_prolonged_crossover_vsync_backoff(void) {
    usp_quality_config cfg = usp_quality_config_default();
    cfg.refresh_hz = 60.0;
    usp_quality q;
    usp_quality_init(&q, &cfg);
    usp_quality_scene s = active_scene();
    const double dt = 1000.0 / 60.0;
    double t = 0.0;
    int frames_at_tq = 0;
    int total_frames = 0;

    /* 180s prolonged crossover: FULL slips to 33.3ms, THREE_QUARTER hits 16.67ms. */
    while (t < 180000.0) {
        usp_quality_decision dec = usp_quality_plan(&q, t, &s);
        double gap = (dec.tier == USP_QUALITY_FULL) ? (2.0 * dt) : dt;
        t += gap;
        usp_quality_sample sample = {
            .timestamp_ms = t,
            .frame_gap_ms = 0.0,
            .work_ms = 0.0,
            .timing = USP_QUALITY_TIMING_CADENCE,
            .flags = 0,
        };
        usp_quality_record(&q, &sample);
        if (dec.tier == USP_QUALITY_THREE_QUARTER) {
            frames_at_tq++;
        }
        total_frames++;
    }

    usp_quality_stats st = usp_quality_snapshot(&q);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_THREE_QUARTER);
    EXPECT(st.drops >= 2 && st.drops <= 6);
    EXPECT(st.next_backoff_level >= 2);
    EXPECT((double)frames_at_tq / (double)total_frames > 0.90);

    /* Once workload genuinely eases, FULL survives and backoff heals back to 0. */
    double end_heal = t + 85000.0;
    while (t < end_heal) {
        (void)usp_quality_plan(&q, t, &s);
        t += dt;
        usp_quality_sample sample = {
            .timestamp_ms = t,
            .frame_gap_ms = 0.0,
            .work_ms = 0.0,
            .timing = USP_QUALITY_TIMING_CADENCE,
            .flags = 0,
        };
        usp_quality_record(&q, &sample);
    }
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_FULL);
    EXPECT(usp_quality_snapshot(&q).next_backoff_level == 0);
}

static void test_prolonged_crossover_gpu_boundary(void) {
    usp_quality_config cfg = usp_quality_config_default();
    cfg.refresh_hz = 60.0;
    usp_quality q;
    usp_quality_init(&q, &cfg);
    usp_quality_scene s = active_scene();
    const double dt = 1000.0 / 60.0;
    double t = 0.0;

    /* Adversarial GPU crossover: FULL=15.6ms (94%), THREE_QUARTER=8.4ms (50%). */
    while (t < 120000.0) {
        usp_quality_decision dec = usp_quality_plan(&q, t, &s);
        double work = (dec.tier == USP_QUALITY_FULL) ? 15.6 : 8.4;
        t += dt;
        usp_quality_sample sample = {
            .timestamp_ms = t,
            .frame_gap_ms = 0.0,
            .work_ms = work,
            .timing = USP_QUALITY_TIMING_GPU,
            .flags = 0,
        };
        usp_quality_record(&q, &sample);
    }

    usp_quality_stats st = usp_quality_snapshot(&q);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_THREE_QUARTER);
    EXPECT(st.drops >= 2 && st.drops <= 5);
    EXPECT(st.next_backoff_level >= 2);
}

static void test_startup_hidden_and_idle(void) {
    usp_quality_config cfg = usp_quality_config_default();
    cfg.refresh_hz = 60.0;
    usp_quality q;
    usp_quality_init(&q, &cfg);
    usp_quality_scene s = active_scene();
    const double dt = 1000.0 / 60.0;
    double t = 0.0;

    /* 1. Startup spikes absorbed by warmup. */
    const double startup_gaps[] = {140.0, 95.0, 70.0, 50.0, 42.0, 36.0, 28.0, 24.0};
    for (size_t i = 0; i < sizeof startup_gaps / sizeof *startup_gaps; i++) {
        feed_frames(&q, &t, &s, 1, startup_gaps[i], startup_gaps[i], USP_QUALITY_TIMING_GPU, 0);
    }
    feed_frames(&q, &t, &s, 60, dt, 9.0, USP_QUALITY_TIMING_GPU, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_FULL);

    /* 2. Hidden window: zero render/ambient work; long wake gap ignored. */
    usp_quality_scene hidden = s;
    hidden.hidden = true;
    for (int i = 0; i < 10; i++) {
        usp_quality_decision dec = usp_quality_plan(&q, t, &hidden);
        EXPECT(!dec.render);
        EXPECT(!dec.ambient);
        EXPECT(dec.wait_for_event);
        t += 1500.0;
    }
    feed_frames(&q, &t, &s, 60, dt, 9.0, USP_QUALITY_TIMING_CADENCE, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_FULL);

    /* 3. Intentional idle (static paused scene) -> event wait -> dirty wake. */
    usp_quality_scene idle = {
        .hidden = false,
        .reduced_motion = false,
        .playing = false,
        .ambient = false,
        .dirty = false,
        .low_power = false,
        .thermal = USP_QUALITY_THERMAL_NOMINAL,
        .refresh_hz = 0.0,
    };
    usp_quality_decision idle_dec = usp_quality_plan(&q, t, &idle);
    EXPECT(!idle_dec.render);
    EXPECT(!idle_dec.ambient);
    EXPECT(idle_dec.wait_for_event);
    t += 20000.0;
    idle.dirty = true;
    usp_quality_decision wake_dec = usp_quality_plan(&q, t, &idle);
    EXPECT(wake_dec.render);
    EXPECT(!wake_dec.ambient);
    EXPECT(wake_dec.wait_for_event);
    t += 10.0;
    usp_quality_sample wake_s = {
        .timestamp_ms = t, .frame_gap_ms = 0.0, .work_ms = 9.0, .timing = USP_QUALITY_TIMING_CADENCE, .flags = 0};
    usp_quality_record(&q, &wake_s);
    t += 10000.0;
    feed_frames(&q, &t, &s, 60, dt, 9.0, USP_QUALITY_TIMING_CADENCE, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_FULL);
    EXPECT(usp_quality_snapshot(&q).drops == 0);
}

static void test_reduced_motion_and_stalls(void) {
    usp_quality_config cfg = usp_quality_config_default();
    cfg.refresh_hz = 60.0;
    usp_quality q;
    usp_quality_init(&q, &cfg);
    usp_quality_scene s = active_scene();
    const double dt = 1000.0 / 60.0;
    double t = 0.0;

    feed_frames(&q, &t, &s, 20, dt, 9.0, USP_QUALITY_TIMING_CADENCE, 0);

    /* Reduced motion: skips ambient, paces at 15Hz without dropping on 60Hz display. */
    usp_quality_scene reduced = s;
    reduced.reduced_motion = true;
    int rendered_reduced = 0;
    int skipped_reduced = 0;
    for (int i = 0; i < 1800; i++) {
        usp_quality_decision dec = usp_quality_plan(&q, t, &reduced);
        EXPECT(!dec.ambient);
        if (dec.render) {
            rendered_reduced++;
            usp_quality_sample rs = {
                .timestamp_ms = t + 4.0,
                .frame_gap_ms = 0.0,
                .work_ms = 4.0,
                .timing = USP_QUALITY_TIMING_CADENCE,
                .flags = 0,
            };
            usp_quality_record(&q, &rs);
        } else {
            skipped_reduced++;
            EXPECT(dec.wait_ms > 0.0);
        }
        t += dt;
    }
    EXPECT(rendered_reduced > 400 && rendered_reduced < 500);
    EXPECT(skipped_reduced > 1200);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_FULL);

    /* Returning from reduced motion to full 60Hz absorbs the 66.7ms transition gap. */
    feed_frames(&q, &t, &s, 60, dt, 9.0, USP_QUALITY_TIMING_CADENCE, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_FULL);

    /* Periodic unflagged 2-frame editor stalls and unflagged debugger pauses. */
    for (int cycle = 0; cycle < 15; cycle++) {
        feed_frames(&q, &t, &s, 1, 130.0, 120.0, USP_QUALITY_TIMING_CADENCE, 0);
        feed_frames(&q, &t, &s, 1, 95.0, 90.0, USP_QUALITY_TIMING_CADENCE, 0);
        feed_frames(&q, &t, &s, 180, dt, 9.0, USP_QUALITY_TIMING_CADENCE, 0);
    }
    feed_frames(&q, &t, &s, 1, 3500.0, 9.0, USP_QUALITY_TIMING_CADENCE, 0);
    feed_frames(&q, &t, &s, 30, dt, 9.0, USP_QUALITY_TIMING_CADENCE, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_FULL);

    /* Flagged editor stalls & discontinuity bursts. */
    feed_frames(&q, &t, &s, 10, 150.0, 140.0, USP_QUALITY_TIMING_GPU, USP_QUALITY_SAMPLE_STALL);
    usp_quality_note_discontinuity(&q);
    feed_frames(&q, &t, &s, 4, 80.0, 75.0, USP_QUALITY_TIMING_GPU, 0);
    feed_frames(&q, &t, &s, 30, dt, 9.0, USP_QUALITY_TIMING_GPU, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_FULL);
    EXPECT(usp_quality_snapshot(&q).drops == 0);

    /* Contrast: severe continuous 3 fps meltdown (333ms every frame) DOES drop. */
    feed_frames(&q, &t, &s, 25, 333.0, 0.0, USP_QUALITY_TIMING_CADENCE, 0);
    EXPECT(usp_quality_current_tier(&q) < USP_QUALITY_FULL);
}

static void test_variable_refresh_and_switching(void) {
    usp_quality_config cfg = usp_quality_config_default();
    cfg.refresh_hz = 120.0;
    usp_quality q;
    usp_quality_init(&q, &cfg);
    usp_quality_scene s = active_scene();
    double t = 0.0;

    /* VRR mild fluctuation around 120Hz (7.7..9.0ms) stays at FULL. */
    uint32_t rng = 0xCAFEBABEu;
    for (int i = 0; i < 600; i++) {
        double gap = 8.333 + unit_signed(&rng) * 0.65;
        feed_frames(&q, &t, &s, 1, gap, 0.0, USP_QUALITY_TIMING_CADENCE, 0);
    }
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_FULL);

    /* VRR smooth slip to 10.8ms (~92Hz on 120Hz target) drops FULL -> THREE_QUARTER. */
    feed_frames(&q, &t, &s, 90, 10.8, 0.0, USP_QUALITY_TIMING_CADENCE, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_THREE_QUARTER);

    /* Switch to 240Hz where 6.0ms GPU work is 144% of budget -> drops to HALF. */
    s.refresh_hz = 240.0;
    feed_frames(&q, &t, &s, 200, 1000.0 / 240.0, 6.0, USP_QUALITY_TIMING_GPU, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_HALF);

    /* Switch to 60Hz: 6.0ms is now 36% of 16.67ms budget -> restores HALF -> 0.75 -> FULL. */
    s.refresh_hz = 60.0;
    feed_frames(&q, &t, &s, 360, 1000.0 / 60.0, 6.0, USP_QUALITY_TIMING_GPU, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_THREE_QUARTER);
    feed_frames(&q, &t, &s, 360, 1000.0 / 60.0, 6.0, USP_QUALITY_TIMING_GPU, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_FULL);
}

static void test_thermal_low_power_and_forced_tier(void) {
    usp_quality_config cfg = usp_quality_config_default();
    cfg.refresh_hz = 120.0;
    cfg.low_power_max_hz = 60.0;
    usp_quality q;
    usp_quality_init(&q, &cfg);
    usp_quality_scene s = active_scene();
    const double dt120 = 1000.0 / 120.0;
    double t = 0.0;

    /* THERMAL_SERIOUS immediately caps FULL -> THREE_QUARTER. */
    s.thermal = USP_QUALITY_THERMAL_SERIOUS;
    usp_quality_decision dec = usp_quality_plan(&q, t, &s);
    EXPECT(dec.tier == USP_QUALITY_THREE_QUARTER);
    EXPECT(dec.optical_scale == 0.75f);
    EXPECT(dec.reason == USP_QUALITY_REASON_THERMAL);

    /* THERMAL_CRITICAL immediately caps -> HALF. */
    s.thermal = USP_QUALITY_THERMAL_CRITICAL;
    dec = usp_quality_plan(&q, t, &s);
    EXPECT(dec.tier == USP_QUALITY_HALF);
    EXPECT(dec.optical_scale == 0.5f);

    /* THERMAL_FAIR suppresses upward promotion despite ample headroom. */
    s.thermal = USP_QUALITY_THERMAL_FAIR;
    feed_frames(&q, &t, &s, 1000, dt120, 2.0, USP_QUALITY_TIMING_GPU, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_HALF);

    /* Flickering SERIOUS <-> NOMINAL does not snap up on a single NOMINAL frame. */
    for (int i = 0; i < 40; i++) {
        s.thermal = (i % 2 == 0) ? USP_QUALITY_THERMAL_NOMINAL : USP_QUALITY_THERMAL_SERIOUS;
        feed_frames(&q, &t, &s, 5, dt120, 2.0, USP_QUALITY_TIMING_GPU, 0);
    }
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_HALF);

    /* Sustained NOMINAL restores HALF -> THREE_QUARTER -> FULL. */
    s.thermal = USP_QUALITY_THERMAL_NOMINAL;
    feed_frames(&q, &t, &s, 750, dt120, 2.0, USP_QUALITY_TIMING_GPU, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_THREE_QUARTER);
    feed_frames(&q, &t, &s, 750, dt120, 2.0, USP_QUALITY_TIMING_GPU, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_FULL);

    /* Low-power applies ceiling and optional Hz cap (120Hz -> 60Hz). */
    s.low_power = true;
    dec = usp_quality_plan(&q, t, &s);
    EXPECT(dec.tier == USP_QUALITY_THREE_QUARTER);
    EXPECT(dec.reason == USP_QUALITY_REASON_LOW_POWER);
    EXPECT(fabs(dec.frame_budget_ms - (1000.0 / 60.0)) < 0.01);

    /* Forced tier overrides thermal, low-power, bounds, and overload. */
    s.thermal = USP_QUALITY_THERMAL_CRITICAL;
    usp_quality_set_forced(&q, true, USP_QUALITY_FULL);
    dec = usp_quality_plan(&q, t, &s);
    EXPECT(dec.tier == USP_QUALITY_FULL);
    EXPECT(dec.optical_scale == 1.0f);
    EXPECT(dec.reason == USP_QUALITY_REASON_FORCED);
    feed_frames(&q, &t, &s, 120, 40.0, 35.0, USP_QUALITY_TIMING_GPU, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_FULL);

    /* Hidden still skips all work even when tier is forced. */
    s.hidden = true;
    dec = usp_quality_plan(&q, t, &s);
    EXPECT(!dec.render);
    EXPECT(!dec.ambient);
    EXPECT(dec.tier == USP_QUALITY_FULL);

    /* Clearing forced tier immediately respects active thermal/low-power bounds. */
    s.hidden = false;
    usp_quality_set_forced(&q, false, USP_QUALITY_FULL);
    dec = usp_quality_plan(&q, t, &s);
    EXPECT(dec.tier == USP_QUALITY_HALF);
}

static void test_unknown_feedback_and_mixed_modes(void) {
    usp_quality q;
    usp_quality_init(&q, NULL);
    usp_quality_scene s = active_scene();
    const double dt = 1000.0 / 60.0;
    double t = 0.0;

    /* Pure UNKNOWN stream never panics, drops, or promotes. */
    feed_frames(&q, &t, &s, 600, 45.0, (double)NAN, USP_QUALITY_TIMING_UNKNOWN, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_FULL);
    usp_quality_stats st = usp_quality_snapshot(&q);
    EXPECT(st.drops == 0);
    EXPECT(st.restores == 0);
    EXPECT(st.samples_ignored == st.samples_recorded);

    /* Policy ceilings still apply even with unknown timing feedback. */
    s.thermal = USP_QUALITY_THERMAL_SERIOUS;
    usp_quality_decision dec = usp_quality_plan(&q, t, &s);
    EXPECT(dec.tier == USP_QUALITY_THREE_QUARTER);

    /* Relaxing thermal while feedback stays UNKNOWN holds THREE_QUARTER safely. */
    s.thermal = USP_QUALITY_THERMAL_NOMINAL;
    feed_frames(&q, &t, &s, 600, dt, 0.0, USP_QUALITY_TIMING_UNKNOWN, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_THREE_QUARTER);

    /* Mid-stream switch from partial GPU overload into UNKNOWN freezes adaptation. */
    usp_quality_reset(&q);
    t = 0.0;
    feed_frames(&q, &t, &s, 15, dt, 8.0, USP_QUALITY_TIMING_GPU, 0);
    feed_frames(&q, &t, &s, 15, dt, 16.2, USP_QUALITY_TIMING_GPU, 0);
    feed_frames(&q, &t, &s, 300, 40.0, 35.0, USP_QUALITY_TIMING_UNKNOWN, 0);
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_FULL);
}

static void test_direct_record_and_edge_traces(void) {
    /* Feedback-only usage (no usp_quality_plan) with explicit frame_gap_ms. */
    usp_quality_config cfg = usp_quality_config_default();
    cfg.refresh_hz = 60.0;
    cfg.floor = USP_QUALITY_THREE_QUARTER;
    usp_quality q;
    usp_quality_init(&q, &cfg);
    const double dt = 1000.0 / 60.0;

    for (int i = 0; i < 60; i++) {
        usp_quality_sample sm = {
            .timestamp_ms = 0.0,
            .frame_gap_ms = 2.0 * dt,
            .work_ms = 0.0,
            .timing = USP_QUALITY_TIMING_CADENCE,
            .flags = 0,
        };
        usp_quality_record(&q, &sm);
    }
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_THREE_QUARTER);

    /* Floor invariant holds even under THERMAL_CRITICAL. */
    usp_quality_scene crit = active_scene();
    crit.thermal = USP_QUALITY_THERMAL_CRITICAL;
    usp_quality_decision dec = usp_quality_plan(&q, 1000.0, &crit);
    EXPECT(dec.effective_floor == USP_QUALITY_THREE_QUARTER);
    EXPECT(dec.effective_ceiling == USP_QUALITY_THREE_QUARTER);
    EXPECT(dec.tier == USP_QUALITY_THREE_QUARTER);

    /* Non-monotonic timestamps and GPU oscillating right below 90% cause zero drops. */
    usp_quality_set_bounds(&q, USP_QUALITY_HALF, USP_QUALITY_FULL);
    usp_quality_reset(&q);
    usp_quality_scene s = active_scene();
    double t = 1000.0;
    for (int i = 0; i < 1200; i++) {
        (void)usp_quality_plan(&q, t, &s);
        double ts = (i == 50) ? (t - 500.0) : (t + dt);
        t = (i == 50) ? t : ts;
        usp_quality_sample sm = {
            .timestamp_ms = ts,
            .frame_gap_ms = 0.0,
            .work_ms = (i % 2 == 0) ? 14.2 : 15.2,
            .timing = USP_QUALITY_TIMING_GPU,
            .flags = 0,
        };
        usp_quality_record(&q, &sm);
    }
    EXPECT(usp_quality_current_tier(&q) == USP_QUALITY_FULL);
    EXPECT(usp_quality_snapshot(&q).drops == 0);
}

int main(void) {
    test_scales_names_and_sanitization();
    test_budgets_and_bounds();
    test_gpu_overload_and_slow_restore();
    test_submit_vs_cadence_vs_gpu_distinction();
    test_jitter_resilience_multi_refresh();
    test_prolonged_crossover_vsync_backoff();
    test_prolonged_crossover_gpu_boundary();
    test_startup_hidden_and_idle();
    test_reduced_motion_and_stalls();
    test_variable_refresh_and_switching();
    test_thermal_low_power_and_forced_tier();
    test_unknown_feedback_and_mixed_modes();
    test_direct_record_and_edge_traces();

    if (g_failures != 0) {
        fprintf(stderr, "quality tests failed: %d\n", g_failures);
        return 1;
    }
    printf("quality tests passed\n");
    return 0;
}
