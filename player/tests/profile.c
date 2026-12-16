#include "profile.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            fprintf(stderr, "profile.c:%d: %s\n", __LINE__, #x);                                                       \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

static void state(gw_uniforms *out, double time, const gw_viscous *wave, bool reduced) {
    const gw_frame frame = {.count = 1, .connected = true, .playing = true, .elapsed = 21, .duration = 180};
    const gw_input idle = {.held = -1, .focus = -1, .hover = -1};
    gw_layout layout;
    gw_layout_build(&layout, &frame, 1672, 941, GW_GLASS, reduced);
    gw_uniforms_build(out, &layout, &frame, &idle, GW_GLASS, reduced, time, wave);
}

static float pose_difference(const gw_uniforms *a, const gw_uniforms *b) {
    float peak = 0;
    for (int k = 0; k < GW_LAYERS; k++) {
        for (int i = 0; i < GW_FINS; i++) {
            for (int c = 0; c < 4; c++) {
                float d = fabsf(a->fins[k][i][c] - b->fins[k][i][c]);
                CHECK(isfinite(d));
                peak = fmaxf(peak, d);
            }
        }
    }
    return peak;
}

int main(void) {
    gw_uniforms base, responding, quiet;
    gw_viscous wave = {0};
    const double sample_time = 33.5;
    state(&base, sample_time, NULL, false);
    float prev = 0;
    for (int j = GW_MODES; j < GW_MODES + 48; ++j) {
        const float *m = base.params[j];
        float k = hypotf(m[0], m[1]);
        CHECK(k > prev && isfinite(m[2]) && m[3] > 0);
        prev = k;
    }
    gw_viscous_impulse(&wave, .5f, 1.f);
    for (int i = 0; i < 10; i++) {
        gw_viscous_step(&wave, 1. / 60., NULL);
    }
    state(&responding, sample_time, &wave, false);
    /* Music may translate and lean each mount. Changes to light, size, the
     * optical table, hit geometry or transport must come from other inputs. */
    CHECK(!memcmp(base.params, responding.params, sizeof base.params));
    float peak = pose_difference(&base, &responding);
    CHECK(peak > 1.f && peak < 33.f);
    for (int k = 0; k < GW_LAYERS; k++) {
        for (int i = 0; i < GW_FINS; i++) {
            CHECK(base.fins[k][i][1] == responding.fins[k][i][1]);
            CHECK(base.fins[k][i][2] == responding.fins[k][i][2]);
        }
    }
    state(&responding, sample_time, &wave, true);
    state(&quiet, 0, NULL, true);
    CHECK(!memcmp(&responding, &quiet, sizeof quiet));
    for (int i = 0; i < 360; i++) {
        gw_viscous_step(&wave, 1. / 60., NULL);
    }
    state(&responding, sample_time, &wave, false);
    CHECK(!memcmp(&responding, &base, sizeof base));

    /* Sample both sides of the primary oscillator's phase boundary, the
     * long backdrop wrap and a late point in a continuous session. */
    double clocks[] = {0, SDL_PI_D / .08, 100 * SDL_PI_D / .08, 1e9};
    float step = 0;
    for (size_t i = 0; i < sizeof clocks / sizeof clocks[0]; i++) {
        state(&base, clocks[i] - 1. / 120., NULL, false);
        state(&responding, clocks[i] + 1. / 120., NULL, false);
        float delta = pose_difference(&base, &responding);
        CHECK(delta > .005f && delta < .55f);
        step = fmaxf(delta, step);
    }
    printf("Rigid fin response %.3f px, exact rest, maximum ambient change at phase boundaries %.3f px/frame\n", peak,
           step);
    return 0;
}
