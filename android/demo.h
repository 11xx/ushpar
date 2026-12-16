#ifndef GW_ANDROID_DEMO_H
#define GW_ANDROID_DEMO_H

#include "platter.h"
#include "profile.h"
#include <ushpar/palette.h>
#include <ushpar/quality.h>

typedef struct demo {
    gw_frame frame;
    gw_layout layout;
    gw_input input;
    gw_style style;
    gw_viscous spring;
    gw_platter platter;
    gw_platter_sample vinyl;
    usp_quality quality;
    bool likes[GW_TRACKS];
    bool motion_off, reduced;
    double now, clock, wake;
    float studio_light;
    int remaining;
} demo;

enum { DEMO_TRANSPORT_SIZE = 9 + 2 * GW_TRACKS, DEMO_STATE_SIZE = DEMO_TRANSPORT_SIZE + 1 };

void demo_init(demo *d);
void demo_save(const demo *d, double state[DEMO_STATE_SIZE]);
bool demo_restore(demo *d, const double state[DEMO_STATE_SIZE]);
void demo_touch_layout(gw_layout *l, float density);
void demo_layout(demo *d, int w, int h, float density, bool system_reduced);
gw_action demo_touch(demo *d, const SDL_Event *event);
gw_action demo_apply(demo *d, gw_intent intent);
bool demo_step(demo *d, double dt);
void demo_capture(const demo *d, const usp_palette *palette, gw_uniforms *u);

#endif
