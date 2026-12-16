#include <ushpar/gesture.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const double TEST_PI = 3.14159265358979323846;
static const double TEST_TAU = 6.28318530717958647692;

static void check(bool cond, const char *expr, const char *file, int line) {
    if (!cond) {
        fprintf(stderr, "FAIL %s:%d: %s\n", file, line, expr);
        exit(1);
    }
}

#define CHECK(expr) check((expr), #expr, __FILE__, __LINE__)
#define CHECK_NEAR(a, b, eps) CHECK(fabs((a) - (b)) <= (eps))

static usp_gesture_target make_target(void) {
    return (usp_gesture_target){
        .id = 1,
        .epoch = 10,
        .seek_epoch = 3,
        .area =
            {
                .center_x = 300.0,
                .center_y = 300.0,
                .inner_radius = 0.0,
                .outer_radius = 150.0,
            },
        .viewport_width = 1280.0,
        .viewport_height = 720.0,
        .min_value = 0.0,
        .max_value = 240.0,
        .host_value = 60.0,
        .host_rate = 0.0,
        .enabled = true,
        .has_ownership = true,
        .can_scrub = true,
    };
}

static usp_gesture_event make_ptr(usp_gesture_event_kind kind, usp_gesture_pointer_kind pkind, uint64_t id,
                                  const usp_gesture_target *t, double angle, double radius, double time_sec,
                                  uint32_t mods) {
    return (usp_gesture_event){
        .kind = kind,
        .pointer_kind = pkind,
        .pointer_id = id,
        .x = t->area.center_x + radius * cos(angle),
        .y = t->area.center_y + radius * sin(angle),
        .time_sec = time_sec,
        .modifiers = mods,
    };
}

static void test_spring_closed_form_hz_invariance(void) {
    static const double ratios[] = {0.55, 1.0, 1.75};
    static const double hz_list[] = {30.0, 60.0, 120.0, 240.0};
    for (size_t r = 0; r < sizeof ratios / sizeof *ratios; ++r) {
        usp_spring_config cfg = usp_spring_default_config();
        cfg.angular_freq = 18.0;
        cfg.damping_ratio = ratios[r];

        usp_spring ref;
        usp_spring_reset(&ref, 0.0);
        usp_spring_set_target(&ref, 1.0, false);
        usp_spring_impulse(&ref, 2.5, false);
        usp_spring_sample exact = usp_spring_eval(&ref, &cfg, 0.25, false);

        for (size_t h = 0; h < sizeof hz_list / sizeof *hz_list; ++h) {
            usp_spring s = ref;
            int steps = (int)llround(0.25 * hz_list[h]);
            double dt = 0.25 / (double)steps;
            for (int i = 0; i < steps; ++i) {
                (void)usp_spring_step(&s, &cfg, dt, false);
            }
            CHECK_NEAR(s.value, exact.value, 1e-11);
            CHECK_NEAR(s.velocity, exact.velocity, 1e-10);
        }

        usp_spring vrr = ref;
        static const double dts[] = {0.011, 0.037, 0.004, 0.063, 0.019, 0.041, 0.075};
        for (size_t i = 0; i < sizeof dts / sizeof *dts; ++i) {
            (void)usp_spring_step(&vrr, &cfg, dts[i], false);
        }
        CHECK_NEAR(vrr.value, exact.value, 1e-11);
        CHECK_NEAR(vrr.velocity, exact.velocity, 1e-10);

        bool moving = usp_spring_step(&vrr, &cfg, 10.0, false);
        CHECK(!moving);
        CHECK(vrr.settled);
        CHECK_NEAR(vrr.value, 1.0, 0.0);
        CHECK_NEAR(vrr.velocity, 0.0, 0.0);
    }

    usp_spring rm;
    usp_spring_reset(&rm, 0.0);
    usp_spring_set_target(&rm, 4.2, true);
    CHECK(rm.settled);
    CHECK_NEAR(rm.value, 4.2, 0.0);
    usp_spring_impulse(&rm, 5.0, true);
    CHECK(rm.settled);
    CHECK_NEAR(rm.velocity, 0.0, 0.0);

    CHECK(!usp_spring_config_valid(NULL));
    usp_spring_config bad = usp_spring_default_config();
    bad.angular_freq = -1.0;
    CHECK(!usp_spring_config_valid(&bad));
    bad.angular_freq = NAN;
    CHECK(!usp_spring_config_valid(&bad));
}

static void test_config_validation_and_rebind(void) {
    usp_gesture g = {0};
    CHECK(usp_gesture_init(&g, NULL));

    usp_gesture_config bad = usp_gesture_default_config();
    bad.seconds_per_turn = 0.0;
    CHECK(!usp_gesture_config_valid(&bad));
    CHECK(!usp_gesture_set_config(&g, &bad));
    CHECK_NEAR(g.config.seconds_per_turn, 30.0, 1e-12);

    bad = usp_gesture_default_config();
    bad.fine_min_scale = 1.5;
    CHECK(!usp_gesture_set_config(&g, &bad));

    bad = usp_gesture_default_config();
    bad.detent_strength = 1.2;
    CHECK(!usp_gesture_set_config(&g, &bad));

    bad = usp_gesture_default_config();
    bad.coast_friction = INFINITY;
    CHECK(!usp_gesture_set_config(&g, &bad));

    usp_gesture_target t1 = make_target();
    usp_gesture_target t2 = make_target();
    t2.id = 42;
    t2.epoch = 99;
    t2.min_value = -180.0;
    t2.max_value = 180.0;
    t2.host_value = 0.0;
    t2.area.inner_radius = 40.0;

    usp_gesture_intent intent = {0};
    usp_gesture_event d1 =
        make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 1, &t1, 0.0, 100.0, 1.0, 0);
    usp_gesture_event u1 =
        make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 1, &t1, 0.0, 100.0, 1.05, 0);
    CHECK(!usp_gesture_reduce(&g, &t1, &d1, false, &intent));
    CHECK(usp_gesture_reduce(&g, &t1, &u1, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_ACTIVATE && intent.target_id == 1 && intent.target_epoch == 10);

    usp_gesture_event d2_inner =
        make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 1, &t2, 0.0, 20.0, 2.0, 0);
    CHECK(!usp_gesture_reduce(&g, &t2, &d2_inner, false, &intent));
    CHECK(!usp_gesture_sample_at(&g, 2.0, false).active);

    usp_gesture_event d2 =
        make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 1, &t2, 0.0, 100.0, 2.1, 0);
    usp_gesture_event u2 =
        make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 1, &t2, 0.0, 100.0, 2.15, 0);
    CHECK(!usp_gesture_reduce(&g, &t2, &d2, false, &intent));
    CHECK(usp_gesture_reduce(&g, &t2, &u2, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_ACTIVATE && intent.target_id == 42 && intent.target_epoch == 99);
}

static void test_circular_capture_and_click_vs_drag(void) {
    usp_gesture g;
    usp_gesture_config cfg = usp_gesture_default_config();
    cfg.tap_max_duration_sec = 0.40;
    cfg.kinetic_enabled = false;
    CHECK(usp_gesture_init(&g, &cfg));

    usp_gesture_target t = make_target();
    usp_gesture_intent intent = {0};

    usp_gesture_event outside =
        make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.0, 155.0, 0.1, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &outside, false, &intent));
    CHECK(usp_gesture_sample_at(&g, 0.1, false).phase == USP_GESTURE_IDLE);

    usp_gesture_event d_tap =
        make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.0, 100.0, 1.0, 0);
    usp_gesture_event m_tap =
        make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.02, 101.0, 1.05, 0);
    usp_gesture_event u_tap =
        make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.02, 101.0, 1.10, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &d_tap, false, &intent));
    CHECK(!usp_gesture_reduce(&g, &t, &m_tap, false, &intent));
    CHECK(usp_gesture_sample_at(&g, 1.05, false).phase == USP_GESTURE_ARMED);
    CHECK(usp_gesture_reduce(&g, &t, &u_tap, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_ACTIVATE);

    usp_gesture_event d_long =
        make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.0, 100.0, 2.0, 0);
    usp_gesture_event u_long =
        make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.0, 100.0, 2.6, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &d_long, false, &intent));
    CHECK(!usp_gesture_reduce(&g, &t, &u_long, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_NONE);

    usp_gesture_event d_rim =
        make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.0, 149.0, 3.0, 0);
    usp_gesture_event u_out =
        make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.0, 152.0, 3.05, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &d_rim, false, &intent));
    CHECK(!usp_gesture_reduce(&g, &t, &u_out, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_NONE);

    usp_gesture_event d_back =
        make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.0, 100.0, 4.0, 0);
    usp_gesture_event m_far =
        make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.5, 100.0, 4.05, 0);
    usp_gesture_event m_back =
        make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.0, 100.0, 4.10, 0);
    usp_gesture_event u_back =
        make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.0, 100.0, 4.15, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &d_back, false, &intent));
    CHECK(!usp_gesture_reduce(&g, &t, &m_far, false, &intent));
    CHECK(!usp_gesture_reduce(&g, &t, &m_back, false, &intent));
    CHECK(usp_gesture_reduce(&g, &t, &u_back, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
    CHECK_NEAR(intent.value, 60.0, 1e-9);

    usp_gesture_event d_center =
        make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.0, 0.0, 5.0, 0);
    usp_gesture_event m_dead =
        make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, TEST_PI, 3.0, 5.02, 0);
    usp_gesture_event m_out =
        make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.0, 40.0, 5.04, 0);
    usp_gesture_event m_rot =
        make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.5, 40.0, 5.06, 0);
    usp_gesture_event u_rot =
        make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.5, 40.0, 5.08, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &d_center, false, &intent));
    CHECK(!usp_gesture_reduce(&g, &t, &m_dead, false, &intent));
    CHECK(!usp_gesture_reduce(&g, &t, &m_out, false, &intent));
    CHECK(!usp_gesture_reduce(&g, &t, &m_rot, false, &intent));
    CHECK(usp_gesture_reduce(&g, &t, &u_rot, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
    CHECK_NEAR(intent.value, 60.0 + 0.5 * (30.0 / TEST_TAU), 1e-9);

    t.can_scrub = false;
    usp_gesture_event d_ns =
        make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.0, 100.0, 6.0, 0);
    usp_gesture_event m_ns =
        make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, 1.0, 100.0, 6.05, 0);
    usp_gesture_event u_ns =
        make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 1, &t, 1.0, 100.0, 6.10, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &d_ns, false, &intent));
    CHECK(!usp_gesture_reduce(&g, &t, &m_ns, false, &intent));
    CHECK(usp_gesture_sample_at(&g, 6.05, false).phase == USP_GESTURE_ARMED);
    CHECK(usp_gesture_reduce(&g, &t, &u_ns, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_ACTIVATE);
}

static void test_seam_and_multiple_rotations(void) {
    usp_gesture g;
    usp_gesture_config cfg = usp_gesture_default_config();
    cfg.seconds_per_turn = 20.0;
    cfg.kinetic_enabled = false;
    CHECK(usp_gesture_init(&g, &cfg));

    usp_gesture_target t = make_target();
    t.host_value = 100.0;
    usp_gesture_intent intent = {0};

    double start_angle = TEST_PI - 0.15;
    usp_gesture_event ev =
        make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 1, &t, start_angle, 100.0, 0.0, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));

    int steps = 140;
    double total_cw = 3.5 * TEST_TAU;
    for (int i = 1; i <= steps; ++i) {
        double a = start_angle + total_cw * ((double)i / (double)steps);
        ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, a, 100.0, 0.01 * i, 0);
        CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    }
    usp_gesture_sample s = usp_gesture_sample_at(&g, 0.01 * steps, false);
    CHECK_NEAR(s.raw_angle_rad, total_cw, 1e-9);
    CHECK_NEAR(s.scrub_angle_rad, total_cw, 1e-9);
    CHECK_NEAR(s.preview_value, 100.0 + 3.5 * 20.0, 1e-9);

    ev = make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 1, &t, start_angle + total_cw, 100.0,
                  0.01 * (steps + 1), 0);
    CHECK(usp_gesture_reduce(&g, &t, &ev, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
    CHECK_NEAR(intent.value, 170.0, 1e-9);
    CHECK_NEAR(intent.delta, 70.0, 1e-9);

    t.host_value = 170.0;
    double start_ccw = -TEST_PI + 0.12;
    ev = make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 2, &t, start_ccw, 100.0, 5.0, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    double total_ccw = -2.25 * TEST_TAU;
    for (int i = 1; i <= 90; ++i) {
        double a = start_ccw + total_ccw * ((double)i / 90.0);
        ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 2, &t, a, 100.0, 5.0 + 0.01 * i, 0);
        CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    }
    ev = make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 2, &t, start_ccw + total_ccw, 100.0, 6.0, 0);
    CHECK(usp_gesture_reduce(&g, &t, &ev, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
    CHECK_NEAR(intent.value, 170.0 - 2.25 * 20.0, 1e-9);
}

static void test_radial_and_shift_gearing(void) {
    usp_gesture g;
    usp_gesture_config cfg = usp_gesture_default_config();
    cfg.seconds_per_turn = 30.0;
    cfg.fine_min_scale = 0.20;
    cfg.shift_gear_scale = 0.25;
    cfg.kinetic_enabled = false;
    CHECK(usp_gesture_init(&g, &cfg));

    usp_gesture_target t = make_target();
    t.host_value = 100.0;
    usp_gesture_intent intent = {0};

    usp_gesture_event ev =
        make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.0, 120.0, 0.0, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));

    ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, 1.0, 120.0, 0.05, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    usp_gesture_sample s1 = usp_gesture_sample_at(&g, 0.05, false);
    CHECK_NEAR(s1.gear_scale, 1.0, 1e-12);
    CHECK_NEAR(s1.scrub_angle_rad, 1.0, 1e-12);

    ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, 1.0, 300.0, 0.06, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    usp_gesture_sample s_slide = usp_gesture_sample_at(&g, 0.06, false);
    CHECK_NEAR(s_slide.scrub_angle_rad, 1.0, 1e-12);
    CHECK_NEAR(s_slide.gear_scale, 0.5, 1e-12);

    ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, 2.0, 300.0, 0.10, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    usp_gesture_sample s2 = usp_gesture_sample_at(&g, 0.10, false);
    CHECK_NEAR(s2.scrub_angle_rad, 1.5, 1e-12);

    ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, 2.0, 300.0, 0.11,
                  USP_GESTURE_MOD_SHIFT);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    usp_gesture_sample s_shift = usp_gesture_sample_at(&g, 0.11, false);
    CHECK_NEAR(s_shift.scrub_angle_rad, 1.5, 1e-12);
    CHECK_NEAR(s_shift.gear_scale, 0.125, 1e-12);

    ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, 3.0, 300.0, 0.15,
                  USP_GESTURE_MOD_SHIFT);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    usp_gesture_sample s3 = usp_gesture_sample_at(&g, 0.15, false);
    CHECK_NEAR(s3.scrub_angle_rad, 1.625, 1e-12);

    ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, 4.0, 1500.0, 0.20, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    usp_gesture_sample s4 = usp_gesture_sample_at(&g, 0.20, false);
    CHECK_NEAR(s4.gear_scale, 0.20, 1e-12);
    CHECK_NEAR(s4.scrub_angle_rad, 1.825, 1e-12);

    ev = make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 1, &t, 4.0, 1500.0, 0.25, 0);
    CHECK(usp_gesture_reduce(&g, &t, &ev, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
    CHECK_NEAR(intent.value, 100.0 + 1.825 * (30.0 / TEST_TAU), 1e-9);
}

static void test_sticky_detents(void) {
    usp_gesture g;
    usp_gesture_config cfg = usp_gesture_default_config();
    cfg.seconds_per_turn = 100.0;
    cfg.detent_step = 10.0;
    cfg.detent_offset = 0.0;
    cfg.detent_strength = 0.6;
    cfg.kinetic_enabled = false;
    CHECK(usp_gesture_init(&g, &cfg));

    usp_gesture_target t = make_target();
    t.min_value = 0.0;
    t.max_value = 53.7;
    t.host_value = 0.0;
    usp_gesture_intent intent = {0};

    usp_gesture_event ev =
        make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.0, 100.0, 0.0, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));

    double prev = -1.0;
    bool saw_sticky_30 = false;
    for (int i = 1; i <= 560; ++i) {
        double target_raw = 0.1 * (double)i;
        double a = target_raw * (TEST_TAU / cfg.seconds_per_turn);
        ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, a, 100.0, 0.005 * i, 0);
        CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
        usp_gesture_sample s = usp_gesture_sample_at(&g, 0.005 * i, false);
        CHECK(s.preview_value >= prev - 1e-12);
        prev = s.preview_value;
        if (fabs(target_raw - 30.0) <= 0.8) {
            CHECK(s.detent_active);
            CHECK_NEAR(s.preview_value, 30.0, 1e-12);
            CHECK_NEAR(s.detent_value, 30.0, 1e-12);
            saw_sticky_30 = true;
        }
    }
    CHECK(saw_sticky_30);
    CHECK_NEAR(prev, 53.7, 1e-12);

    ev = make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 1, &t, 56.0 * (TEST_TAU / 100.0), 100.0, 3.0,
                  0);
    CHECK(usp_gesture_reduce(&g, &t, &ev, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
    CHECK_NEAR(intent.value, 53.7, 1e-12);
}

static void test_kinetic_coast_and_single_intent(void) {
    usp_gesture g;
    usp_gesture_config cfg = usp_gesture_default_config();
    cfg.seconds_per_turn = 30.0;
    cfg.coast_friction = 6.0;
    cfg.coast_max_duration_sec = 0.65;
    CHECK(usp_gesture_init(&g, &cfg));

    usp_gesture_target t = make_target();
    t.host_value = 60.0;
    usp_gesture_intent intent = {0};

    usp_gesture_event ev =
        make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.0, 100.0, 1.0, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));

    double omega = 10.0;
    for (int i = 1; i <= 10; ++i) {
        double time_s = 1.0 + 0.01 * i;
        ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, omega * 0.01 * i, 100.0, time_s,
                      0);
        CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    }

    ev = make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 1, &t, omega * 0.10, 100.0, 1.10, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_NONE);

    usp_gesture_sample s0 = usp_gesture_sample_at(&g, 1.10, false);
    CHECK(s0.phase == USP_GESTURE_COASTING && s0.coasting && s0.previewing);
    CHECK_NEAR(s0.angular_velocity_rad_s, omega, 1e-6);

    usp_gesture_sample smid = usp_gesture_sample_at(&g, 1.25, false);
    double expected_disp = (omega / 6.0) * (1.0 - exp(-6.0 * 0.15));
    CHECK_NEAR(smid.scrub_angle_rad, 1.0 + expected_disp, 1e-6);
    CHECK_NEAR(smid.angular_velocity_rad_s, omega * exp(-6.0 * 0.15), 1e-6);

    int commits = 0;
    double commit_val = 0.0;
    double final_sample_before = 0.0;
    for (int i = 1; i <= 100; ++i) {
        double now = 1.10 + 0.01 * i;
        if (g.phase == USP_GESTURE_COASTING) {
            final_sample_before = usp_gesture_sample_at(&g, now, false).preview_value;
        }
        if (usp_gesture_advance(&g, &t, now, false, &intent)) {
            CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
            commits++;
            commit_val = intent.value;
            CHECK(now - 1.10 <= cfg.coast_max_duration_sec + 0.015);
            t.host_value = commit_val;
        }
    }
    CHECK(commits == 1);
    CHECK_NEAR(commit_val, final_sample_before, 1e-12);
    CHECK(commit_val > 60.0 + 30.0 / TEST_TAU);

    CHECK(!usp_gesture_advance(&g, &t, 5.0, false, &intent));
    CHECK(!usp_gesture_needs_frame(&g));
}

static void test_coast_bounds_catch_and_detent(void) {
    usp_gesture g;
    usp_gesture_config cfg = usp_gesture_default_config();
    cfg.seconds_per_turn = 30.0;
    cfg.coast_friction = 6.0;
    cfg.coast_max_duration_sec = 0.65;
    CHECK(usp_gesture_init(&g, &cfg));

    usp_gesture_target t = make_target();
    usp_gesture_intent intent = {0};

    t.host_value = 60.0;
    usp_gesture_event ev =
        make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 2, &t, 0.0, 100.0, 10.0, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    for (int i = 1; i <= 10; ++i) {
        ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 2, &t, 10.0 * 0.01 * i, 100.0,
                      10.0 + 0.01 * i, 0);
        CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    }
    ev = make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 2, &t, 1.0, 100.0, 10.25, 0);
    CHECK(usp_gesture_reduce(&g, &t, &ev, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);

    usp_gesture_reset(&g);
    t.host_value = 235.0;
    ev = make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 3, &t, 0.0, 100.0, 20.0, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    for (int i = 1; i <= 6; ++i) {
        ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 3, &t, 12.0 * 0.01 * i, 100.0,
                      20.0 + 0.01 * i, 0);
        CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    }
    ev = make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 3, &t, 0.72, 100.0, 20.06, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    CHECK(usp_gesture_advance(&g, &t, 20.80, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
    CHECK_NEAR(intent.value, 240.0, 1e-12);

    usp_gesture_reset(&g);
    t.host_value = 5.0;
    ev = make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 6, &t, 0.0, 100.0, 25.0, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    for (int i = 1; i <= 6; ++i) {
        ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 6, &t, -12.0 * 0.01 * i, 100.0,
                      25.0 + 0.01 * i, 0);
        CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    }
    ev = make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 6, &t, -0.72, 100.0, 25.06, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    CHECK(usp_gesture_advance(&g, &t, 25.80, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
    CHECK_NEAR(intent.value, 0.0, 1e-12);

    usp_gesture_reset(&g);
    t.host_value = 60.0;
    ev = make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 4, &t, 0.0, 100.0, 30.0, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    for (int i = 1; i <= 8; ++i) {
        ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 4, &t, 10.0 * 0.01 * i, 100.0,
                      30.0 + 0.01 * i, 0);
        CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    }
    ev = make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 4, &t, 0.8, 100.0, 30.08, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    double caught_val = usp_gesture_sample_at(&g, 30.18, false).preview_value;
    ev = make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 5, &t, 0.0, 100.0, 30.18, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    ev = make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 5, &t, 0.0, 100.0, 30.20, 0);
    CHECK(usp_gesture_reduce(&g, &t, &ev, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
    CHECK_NEAR(intent.value, caught_val, 1e-12);

    cfg.detent_step = 10.0;
    cfg.detent_strength = 0.8;
    CHECK(usp_gesture_init(&g, &cfg));
    t.host_value = 60.0;
    ev = make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 7, &t, 0.0, 100.0, 40.0, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    for (int i = 1; i <= 8; ++i) {
        ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 7, &t, 9.0 * 0.01 * i, 100.0,
                      40.0 + 0.01 * i, 0);
        CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    }
    ev = make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 7, &t, 0.72, 100.0, 40.08, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    CHECK(usp_gesture_advance(&g, &t, 41.0, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
    CHECK_NEAR(intent.value, 70.0, 1e-12);
}

static void test_reduced_motion_immediate(void) {
    usp_gesture g;
    CHECK(usp_gesture_init(&g, NULL));
    usp_gesture_target t = make_target();
    usp_gesture_intent intent = {0};

    usp_gesture_event ev =
        make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.0, 100.0, 1.0, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, true, &intent));
    for (int i = 1; i <= 8; ++i) {
        ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, 12.0 * 0.01 * i, 100.0,
                      1.0 + 0.01 * i, 0);
        CHECK(!usp_gesture_reduce(&g, &t, &ev, true, &intent));
    }
    usp_gesture_sample s_drag = usp_gesture_sample_at(&g, 1.08, true);
    CHECK_NEAR(s_drag.lift, 1.0, 0.0);
    CHECK_NEAR(s_drag.press, 1.0, 0.0);

    ev = make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.96, 100.0, 1.08, 0);
    CHECK(usp_gesture_reduce(&g, &t, &ev, true, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
    CHECK(!usp_gesture_needs_frame(&g));
    usp_gesture_sample s_idle = usp_gesture_sample_at(&g, 1.08, true);
    CHECK_NEAR(s_idle.lift, 0.0, 0.0);
    CHECK_NEAR(s_idle.press, 0.0, 0.0);

    usp_gesture_reset(&g);
    ev = make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 2, &t, 0.0, 100.0, 2.0, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    for (int i = 1; i <= 8; ++i) {
        ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 2, &t, 12.0 * 0.01 * i, 100.0,
                      2.0 + 0.01 * i, 0);
        CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    }
    ev = make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 2, &t, 0.96, 100.0, 2.08, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    CHECK(g.phase == USP_GESTURE_COASTING);
    double expected_now = usp_gesture_sample_at(&g, 2.18, true).preview_value;
    CHECK(usp_gesture_advance(&g, &t, 2.18, true, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
    CHECK_NEAR(intent.value, expected_now, 1e-12);
    CHECK(!usp_gesture_needs_frame(&g));
}

static void test_variable_hz_and_sample_time_separation(void) {
    static const double rates[] = {30.0, 60.0, 120.0, 240.0};
    double results[4] = {0};
    double omega = 8.0;
    double drag_dur = 0.20;

    for (size_t r = 0; r < 4; ++r) {
        usp_gesture g;
        CHECK(usp_gesture_init(&g, NULL));
        usp_gesture_target t = make_target();
        usp_gesture_intent intent = {0};

        usp_gesture_event ev =
            make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.0, 100.0, 0.0, 0);
        CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));

        int n = (int)llround(drag_dur * rates[r]);
        for (int i = 1; i <= n; ++i) {
            double ts = drag_dur * ((double)i / (double)n);
            ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, omega * ts, 100.0, ts, 0);
            CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
        }
        ev = make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 1, &t, omega * drag_dur, 100.0, drag_dur,
                      0);
        CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
        CHECK(g.phase == USP_GESTURE_COASTING);

        usp_gesture snapshot = g;
        usp_gesture_sample mid_a = usp_gesture_sample_at(&g, drag_dur + 0.073, false);
        usp_gesture_sample mid_b = usp_gesture_sample_at(&g, drag_dur + 0.191, false);
        CHECK(memcmp(&snapshot, &g, sizeof g) == 0);
        CHECK(mid_b.preview_value > mid_a.preview_value);

        int commits = 0;
        double ts = drag_dur;
        while (ts < 2.0) {
            ts += 1.0 / rates[r];
            if (usp_gesture_advance(&g, &t, ts, false, &intent)) {
                CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
                results[r] = intent.value;
                commits++;
            }
        }
        CHECK(commits == 1);
    }

    for (size_t r = 1; r < 4; ++r) {
        CHECK_NEAR(results[r], results[0], 1e-9);
    }

    usp_gesture vrr;
    CHECK(usp_gesture_init(&vrr, NULL));
    usp_gesture_target t = make_target();
    usp_gesture_intent intent = {0};
    usp_gesture_event ev =
        make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.0, 100.0, 0.0, 0);
    CHECK(!usp_gesture_reduce(&vrr, &t, &ev, false, &intent));
    static const double move_ts[] = {0.011, 0.043, 0.052, 0.089, 0.115, 0.132, 0.171, 0.188, 0.200};
    for (size_t i = 0; i < sizeof move_ts / sizeof *move_ts; ++i) {
        ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, omega * move_ts[i], 100.0,
                      move_ts[i], 0);
        CHECK(!usp_gesture_reduce(&vrr, &t, &ev, false, &intent));
    }
    ev = make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 1, &t, omega * drag_dur, 100.0, drag_dur, 0);
    CHECK(!usp_gesture_reduce(&vrr, &t, &ev, false, &intent));
    static const double adv_ts[] = {0.207, 0.249, 0.312, 0.511, 0.720, 0.990};
    int vrr_commits = 0;
    double vrr_val = 0.0;
    for (size_t i = 0; i < sizeof adv_ts / sizeof *adv_ts; ++i) {
        if (usp_gesture_advance(&vrr, &t, adv_ts[i], false, &intent)) {
            CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
            vrr_val = intent.value;
            vrr_commits++;
        }
    }
    CHECK(vrr_commits == 1);
    CHECK_NEAR(vrr_val, results[0], 1e-9);
}

static void start_active_phase(usp_gesture *g, usp_gesture_target *t, bool coast) {
    CHECK(usp_gesture_init(g, NULL));
    *t = make_target();
    usp_gesture_intent intent = {0};
    usp_gesture_event ev =
        make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 1, t, 0.0, 100.0, 1.0, 0);
    CHECK(!usp_gesture_reduce(g, t, &ev, false, &intent));
    for (int i = 1; i <= 8; ++i) {
        ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, t, 10.0 * 0.01 * i, 100.0,
                      1.0 + 0.01 * i, 0);
        CHECK(!usp_gesture_reduce(g, t, &ev, false, &intent));
    }
    if (coast) {
        ev = make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 1, t, 0.8, 100.0, 1.08, 0);
        CHECK(!usp_gesture_reduce(g, t, &ev, false, &intent));
        CHECK(g->phase == USP_GESTURE_COASTING);
    } else {
        CHECK(g->phase == USP_GESTURE_DRAGGING);
    }
}

static void test_cancellations_and_loss_of_target(void) {
    for (int mode = 0; mode < 2; ++mode) {
        bool coast = mode == 1;
        usp_gesture g;
        usp_gesture_target t;
        usp_gesture_intent intent = {0};

        start_active_phase(&g, &t, coast);
        t.has_ownership = false;
        CHECK(usp_gesture_advance(&g, &t, 1.12, false, &intent));
        CHECK(intent.kind == USP_GESTURE_INTENT_CANCEL && intent.cancel_reason == USP_GESTURE_CANCEL_OWNERSHIP);
        CHECK(g.phase == USP_GESTURE_IDLE);

        start_active_phase(&g, &t, coast);
        t.enabled = false;
        CHECK(usp_gesture_advance(&g, &t, 1.12, false, &intent));
        CHECK(intent.kind == USP_GESTURE_INTENT_CANCEL && intent.cancel_reason == USP_GESTURE_CANCEL_TARGET_LOST);

        start_active_phase(&g, &t, coast);
        CHECK(usp_gesture_advance(&g, NULL, 1.12, false, &intent));
        CHECK(intent.kind == USP_GESTURE_INTENT_CANCEL && intent.cancel_reason == USP_GESTURE_CANCEL_TARGET_LOST);

        start_active_phase(&g, &t, coast);
        t.epoch++;
        CHECK(usp_gesture_advance(&g, &t, 1.12, false, &intent));
        CHECK(intent.kind == USP_GESTURE_INTENT_CANCEL && intent.cancel_reason == USP_GESTURE_CANCEL_EPOCH);

        start_active_phase(&g, &t, coast);
        t.seek_epoch++;
        CHECK(usp_gesture_advance(&g, &t, 1.12, false, &intent));
        CHECK(intent.kind == USP_GESTURE_INTENT_CANCEL && intent.cancel_reason == USP_GESTURE_CANCEL_SEEK);

        start_active_phase(&g, &t, coast);
        t.host_value += 12.0;
        CHECK(usp_gesture_advance(&g, &t, 1.12, false, &intent));
        CHECK(intent.kind == USP_GESTURE_INTENT_CANCEL && intent.cancel_reason == USP_GESTURE_CANCEL_SEEK);

        start_active_phase(&g, &t, coast);
        t.viewport_width = 1440.0;
        CHECK(usp_gesture_advance(&g, &t, 1.12, false, &intent));
        CHECK(intent.kind == USP_GESTURE_INTENT_CANCEL && intent.cancel_reason == USP_GESTURE_CANCEL_RESIZE);

        start_active_phase(&g, &t, coast);
        t.area.outer_radius = 160.0;
        CHECK(usp_gesture_advance(&g, &t, 1.12, false, &intent));
        CHECK(intent.kind == USP_GESTURE_INTENT_CANCEL && intent.cancel_reason == USP_GESTURE_CANCEL_RESIZE);

        start_active_phase(&g, &t, coast);
        t.max_value = 300.0;
        CHECK(usp_gesture_advance(&g, &t, 1.12, false, &intent));
        CHECK(intent.kind == USP_GESTURE_INTENT_CANCEL && intent.cancel_reason == USP_GESTURE_CANCEL_BOUNDS);

        start_active_phase(&g, &t, coast);
        CHECK(usp_gesture_cancel(&g, 1.12, false, &intent));
        CHECK(intent.kind == USP_GESTURE_INTENT_CANCEL && intent.cancel_reason == USP_GESTURE_CANCEL_EXPLICIT);
        CHECK(!usp_gesture_advance(&g, &t, 3.0, false, &intent));
    }

    usp_gesture g;
    usp_gesture_target t;
    usp_gesture_intent intent = {0};
    start_active_phase(&g, &t, false);

    usp_gesture_event other_cancel = {
        .kind = USP_GESTURE_EVENT_POINTER_CANCEL,
        .pointer_id = 99,
        .time_sec = 1.10,
    };
    CHECK(!usp_gesture_reduce(&g, &t, &other_cancel, false, &intent));
    CHECK(g.phase == USP_GESTURE_DRAGGING);

    usp_gesture_event other_up =
        make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 99, &t, 0.0, 100.0, 1.11, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &other_up, false, &intent));
    CHECK(g.phase == USP_GESTURE_DRAGGING);

    usp_gesture_event own_cancel = {
        .kind = USP_GESTURE_EVENT_POINTER_CANCEL,
        .pointer_id = 1,
        .time_sec = 1.12,
    };
    CHECK(usp_gesture_reduce(&g, &t, &own_cancel, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_CANCEL && intent.cancel_reason == USP_GESTURE_CANCEL_POINTER);

    start_active_phase(&g, &t, false);
    usp_gesture_event bad_nan = {
        .kind = USP_GESTURE_EVENT_POINTER_MOVE,
        .pointer_id = 1,
        .x = NAN,
        .y = 300.0,
        .time_sec = 1.12,
    };
    CHECK(usp_gesture_reduce(&g, &t, &bad_nan, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_CANCEL && intent.cancel_reason == USP_GESTURE_CANCEL_INVALID_INPUT);
}

static void test_dragging_while_music_runs_and_latency(void) {
    usp_gesture g;
    usp_gesture_config cfg = usp_gesture_default_config();
    cfg.seconds_per_turn = 30.0;
    CHECK(usp_gesture_init(&g, &cfg));

    usp_gesture_target t = make_target();
    t.host_value = 40.0;
    t.host_rate = 1.0;
    usp_gesture_intent intent = {0};

    usp_gesture_event ev =
        make_ptr(USP_GESTURE_EVENT_POINTER_DOWN, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.0, 100.0, 10.0, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));

    double now = 10.0;
    double angle = 0.0;
    for (int i = 1; i <= 120; ++i) {
        double dt = (i % 7 == 0) ? 0.045 : 0.015;
        now += dt;
        t.host_value = 40.0 + (now - 10.0);
        if (i % 10 == 5) {
            t.host_value -= 0.12;
        }
        angle += 0.025;
        double ev_time = (i % 13 == 0) ? (now - 0.008) : now;
        ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, angle, 100.0, ev_time, 0);
        CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
        CHECK(!usp_gesture_advance(&g, &t, now, false, &intent));
        if (i < 3) {
            CHECK(g.phase == USP_GESTURE_ARMED);
        } else {
            CHECK(g.phase == USP_GESTURE_DRAGGING);
        }
    }

    usp_gesture_sample s_drag = usp_gesture_sample_at(&g, now + 0.007, false);
    double expected_scrub_val = 40.045 + angle * (30.0 / TEST_TAU);
    CHECK(s_drag.previewing);
    CHECK_NEAR(s_drag.preview_value, expected_scrub_val, 1e-9);
    CHECK(t.host_value > 41.5);

    for (int i = 1; i <= 6; ++i) {
        now += 0.01;
        t.host_value = 40.0 + (now - 10.0);
        angle += 0.09;
        ev = make_ptr(USP_GESTURE_EVENT_POINTER_MOVE, USP_GESTURE_POINTER_MOUSE, 1, &t, angle, 100.0, now, 0);
        CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    }
    ev = make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 1, &t, angle, 100.0, now, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &ev, false, &intent));
    CHECK(g.phase == USP_GESTURE_COASTING);

    double expected_final = usp_gesture_sample_at(&g, now + 5.0, false).preview_value;
    now += 1.20;
    t.host_value = 40.0 + (now - 10.0);
    CHECK(usp_gesture_advance(&g, &t, now, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
    CHECK_NEAR(intent.value, expected_final, 1e-12);
}

static void test_touch_and_keyboard_parity(void) {
    usp_gesture g;
    usp_gesture_config cfg = usp_gesture_default_config();
    cfg.drag_distance_px = 6.0;
    cfg.touch_slop_scale = 1.5;
    cfg.drag_angle_rad = 0.2;
    cfg.key_step_units = 5.0;
    cfg.key_coarse_step_units = 15.0;
    cfg.shift_gear_scale = 0.25;
    CHECK(usp_gesture_init(&g, &cfg));

    usp_gesture_target t = make_target();
    t.host_value = 60.0;
    usp_gesture_intent intent = {0};

    usp_gesture_event td = {
        .kind = USP_GESTURE_EVENT_POINTER_DOWN,
        .pointer_kind = USP_GESTURE_POINTER_TOUCH,
        .pointer_id = 7,
        .x = 400.0,
        .y = 300.0,
        .time_sec = 1.0,
    };
    usp_gesture_event tm = td;
    tm.kind = USP_GESTURE_EVENT_POINTER_MOVE;
    tm.x = 407.5;
    tm.time_sec = 1.02;
    usp_gesture_event tu = tm;
    tu.kind = USP_GESTURE_EVENT_POINTER_UP;
    tu.time_sec = 1.04;
    CHECK(!usp_gesture_reduce(&g, &t, &td, false, &intent));
    CHECK(!usp_gesture_reduce(&g, &t, &tm, false, &intent));
    CHECK(g.phase == USP_GESTURE_ARMED);
    CHECK(usp_gesture_reduce(&g, &t, &tu, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_ACTIVATE);

    CHECK(usp_gesture_nudge(&g, &t, USP_GESTURE_NUDGE_STEP, 1.0, 0, 2.0, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
    CHECK_NEAR(intent.value, 65.0, 1e-12);
    CHECK_NEAR(intent.delta, 5.0, 1e-12);
    CHECK(usp_gesture_needs_frame(&g));
    t.host_value = intent.value;

    CHECK(usp_gesture_nudge(&g, &t, USP_GESTURE_NUDGE_STEP, 1.0, USP_GESTURE_MOD_SHIFT, 2.05, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
    CHECK_NEAR(intent.value, 66.25, 1e-12);
    t.host_value = intent.value;

    CHECK(usp_gesture_nudge(&g, &t, USP_GESTURE_NUDGE_COARSE, -1.0, 0, 2.10, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
    CHECK_NEAR(intent.value, 51.25, 1e-12);
    t.host_value = intent.value;

    CHECK(usp_gesture_nudge(&g, &t, USP_GESTURE_NUDGE_UNITS, -100.0, 0, 2.15, true, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
    CHECK_NEAR(intent.value, 0.0, 1e-12);
    CHECK(!usp_gesture_needs_frame(&g));

    CHECK(usp_gesture_activate(&g, &t, 2.20, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_ACTIVATE && intent.target_id == t.id);

    start_active_phase(&g, &t, true);
    double mid_coast = usp_gesture_sample_at(&g, 1.15, false).preview_value;
    CHECK(usp_gesture_nudge(&g, &t, USP_GESTURE_NUDGE_STEP, 1.0, 0, 1.15, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_COMMIT);
    CHECK_NEAR(intent.value, mid_coast + 5.0, 1e-9);
    CHECK(g.phase == USP_GESTURE_IDLE);
    CHECK(!usp_gesture_advance(&g, &t, 3.0, false, &intent));

    start_active_phase(&g, &t, false);
    CHECK(!usp_gesture_nudge(&g, &t, USP_GESTURE_NUDGE_STEP, 1.0, 0, 1.15, false, &intent));
    CHECK(g.phase == USP_GESTURE_DRAGGING);
}

static void test_zero_init_null_and_visual_continuity(void) {
    usp_gesture zero = {0};
    CHECK(!usp_gesture_needs_frame(&zero));
    CHECK(usp_gesture_sample_at(&zero, 1.0, false).phase == USP_GESTURE_IDLE);
    CHECK(usp_gesture_sample_at(NULL, 1.0, false).phase == USP_GESTURE_IDLE);
    CHECK(!usp_gesture_needs_frame(NULL));
    CHECK(!usp_gesture_reduce(NULL, NULL, NULL, false, NULL));
    CHECK(!usp_gesture_advance(NULL, NULL, 1.0, false, NULL));
    CHECK(!usp_gesture_cancel(NULL, 1.0, false, NULL));

    usp_gesture_target t = make_target();
    CHECK(usp_gesture_activate(&zero, &t, 1.0, false, NULL));

    usp_gesture g;
    start_active_phase(&g, &t, false);
    double drag_angle = usp_gesture_sample_at(&g, 1.08, false).visual_angle_rad;
    usp_gesture_event up =
        make_ptr(USP_GESTURE_EVENT_POINTER_UP, USP_GESTURE_POINTER_MOUSE, 1, &t, 0.8, 100.0, 1.08, 0);
    CHECK(!usp_gesture_reduce(&g, &t, &up, false, NULL));
    double coast_start_angle = usp_gesture_sample_at(&g, 1.08, false).visual_angle_rad;
    CHECK_NEAR(drag_angle, coast_start_angle, 1e-12);

    usp_gesture_intent intent = {0};
    double cancel_before = usp_gesture_sample_at(&g, 1.20, false).visual_angle_rad;
    CHECK(usp_gesture_cancel(&g, 1.20, false, &intent));
    CHECK(intent.kind == USP_GESTURE_INTENT_CANCEL);
    double cancel_after = usp_gesture_sample_at(&g, 1.20, false).visual_angle_rad;
    CHECK_NEAR(cancel_before, cancel_after, 1e-12);
    CHECK(usp_gesture_needs_frame(&g));
    CHECK(!usp_gesture_advance(&g, &t, 4.0, false, &intent));
    CHECK(!usp_gesture_needs_frame(&g));
    double host_angle = t.host_value * (TEST_TAU / 30.0);
    CHECK_NEAR(usp_gesture_sample_at(&g, 4.0, false).visual_angle_rad, host_angle, 1e-9);
}

int main(void) {
    test_spring_closed_form_hz_invariance();
    test_config_validation_and_rebind();
    test_circular_capture_and_click_vs_drag();
    test_seam_and_multiple_rotations();
    test_radial_and_shift_gearing();
    test_sticky_detents();
    test_kinetic_coast_and_single_intent();
    test_coast_bounds_catch_and_detent();
    test_reduced_motion_immediate();
    test_variable_hz_and_sample_time_separation();
    test_cancellations_and_loss_of_target();
    test_dragging_while_music_runs_and_latency();
    test_touch_and_keyboard_parity();
    test_zero_init_null_and_visual_continuity();
    puts("usp_gesture: all tests passed");
    return 0;
}
