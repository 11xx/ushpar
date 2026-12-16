#include "gw_snapshot.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "timeline:%d %s (%s)\n", __LINE__, #condition, SDL_GetError());                            \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

enum { W = 144, H = 90, BYTES = W * H * 4 };

static double signal_value(const gw_view *v, const char *name) {
    int index = gw_signal_index(name);
    const usp_values *values = gw_evaluated(v);
    CHECK(values && index >= 0);
    return values->inputs[index].scalar;
}

static float draw(gw_view *v, const gw_frame *f, double now, uint8_t *pixels) {
    CHECK(gw_draw(v, f, W, H, now, pixels));
    gw_snapshot s;
    CHECK(gw_last_snapshot(v, &s) && s.clock == gw_time(v));
    CHECK(signal_value(v, "elapsed") == f->elapsed);
    return s.uniforms->params[133][0];
}

static void inspect(gw_style style) {
    gw_view *v = gw_open(NULL, style, false, true);
    CHECK(v && gw_motion_history(v, true));
    gw_frame f = {.count = 1, .duration = 120, .connected = true, .playing = true, .can_seek = true};
    uint8_t early[BYTES], late[BYTES], pixels[BYTES];
    float drive = 0, last = 0;
    double power = 0, time = 0;
    for (int i = 0; i <= 23; ++i) {
        f.bands[11] = i < 8 ? .8f : .1f;
        last = draw(v, &f, i / 30., i == 6 ? early : late);
        if (i == 6) {
            drive = last;
            power = signal_value(v, "power");
            time = gw_time(v);
        }
    }
    CHECK(drive != 0 && power > 0 && memcmp(early, late, BYTES));
    double end = gw_time(v);
    gw_freeze(v, true);
    f.bands[11] = 0;
    CHECK(gw_motion_history(v, true));
    draw(v, &f, 1, pixels);
    CHECK(!memcmp(pixels, late, BYTES));
    for (int i = 0; i < 2; ++i) {
        gw_set_time(v, time);
        CHECK(gw_frozen(v) && !gw_capture(v, pixels, W, H));
        CHECK(draw(v, &f, 2 + i, pixels) == drive && signal_value(v, "power") == power);
        CHECK(!memcmp(pixels, early, BYTES));
        CHECK(gw_capture(v, pixels, W, H) && !memcmp(pixels, early, BYTES));
        gw_set_time(v, end);
        draw(v, &f, 2.1 + i, pixels);
        CHECK(!memcmp(pixels, late, BYTES));
    }
    CHECK(gw_compare(v, gw_builtin(style)));
    draw(v, &f, 3.12, pixels);
    CHECK(gw_capture(v, pixels, W, H) && !memcmp(pixels, late, BYTES));
    CHECK(gw_compare(v, NULL) && gw_frozen(v));
    gw_set_time(v, end + 5);
    f.elapsed = .1;
    CHECK(draw(v, &f, 3.15, pixels) == last);
    gw_set_time(v, .3 - .1);
    CHECK(draw(v, &f, 3.16, pixels) == drive);
    gw_intent intent = {.action = GW_SEEK};
    CHECK(!gw_advance(v, &f, &intent) && intent.action == GW_NONE);
    gw_freeze(v, false);
    CHECK(!gw_frozen(v) && draw(v, &f, 3.2, pixels) == 0 && signal_value(v, "power") == 0);
    gw_close(v);
}

static void initial_clock(void) {
    gw_frame f = {.count = 1, .duration = 120, .connected = true, .playing = true};
    for (int record = 0; record < 2; ++record) {
        gw_view *v = gw_open(NULL, GW_AURORA, false, true);
        CHECK(v && gw_motion_history(v, record != 0));
        gw_set_time(v, 5);
        draw(v, &f, 100, NULL);
        CHECK(gw_time(v) == 5 && signal_value(v, "clock") == 5);
        gw_freeze(v, false);
        draw(v, &f, 100.25, NULL);
        CHECK(gw_time(v) == 5.25);
        gw_close(v);
    }
}

static void discontinuities(void) {
    gw_view *v = gw_open(NULL, GW_GLASS, false, true);
    gw_frame f = {.count = 1, .duration = 120, .connected = true, .playing = true, .bands = {[11] = .8f}};
    CHECK(v);
    draw(v, &f, 0, NULL);
    float drive = draw(v, &f, .1, NULL);
    gw_set_time(v, 0);
    CHECK(drive != 0 && draw(v, &f, .2, NULL) == drive);
    CHECK(gw_motion_history(v, true));
    for (int i = 0; i < 4; ++i) {
        gw_freeze(v, false);
        CHECK(draw(v, &f, .3 + .3 * i, NULL) != 0);
        double time = gw_time(v);
        gw_freeze(v, true);
        if (i == 0) {
            ++f.epoch;
        } else if (i == 1) {
            f.elapsed += 30;
        } else if (i == 2) {
            gw_select(v, GW_GLASS, true);
            gw_select(v, GW_GLASS, false);
        } else {
            CHECK(gw_motion_history(v, false) && gw_motion_history(v, true));
        }
        CHECK(draw(v, &f, .4 + .3 * i, NULL) == 0 && signal_value(v, "power") == 0);
        gw_set_time(v, time);
        CHECK(draw(v, &f, .5 + .3 * i, NULL) == 0);
    }
    gw_close(v);
}

int main(void) {
    CHECK(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE));
    CHECK(SDL_Init(SDL_INIT_VIDEO));
    CHECK(!gw_motion_history(NULL, true));
    initial_clock();
    inspect(GW_GLASS);
    inspect(GW_AURORA);
    discontinuities();
    SDL_Quit();
    puts("Wave rewind, capture, live resume and discontinuities passed");
}
