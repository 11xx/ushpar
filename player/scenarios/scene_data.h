#ifndef GW_DEMO_SCENE_DATA_H
#define GW_DEMO_SCENE_DATA_H

#include "glasswave.h"
#include <math.h>
#include <stdio.h>

/* Deterministic sample tracklist and 32-band pulse for the desktop study and Vulkan probes. */
static inline gw_frame gw_demo_sample(double position, int slot, bool paused, bool empty) {
    static const char *const titles[GW_TRACKS] = {"Undertow",    "Slow Burn",   "Blue Current",
                                                  "Phase Shift", "First Light", "Wild Iris"};
    static const char *const artists[GW_TRACKS] = {"Sora Imai", "Alma Ellis", "Isola",
                                                   "Forma",     "Elin Moss",  "Lena Vale"};
    static const char *const albums[GW_TRACKS] = {"Still Water", "Quiet Signs",      "Obsidian",
                                                  "Offset",      "Through the Pass", "Inflorescence"};
    gw_frame f = {.count = empty ? 0 : GW_TRACKS,
                  .playing = !paused && !empty,
                  .connected = true,
                  .volume = 0.72f,
                  .liked = true,
                  .can_like = !empty,
                  .can_move = true,
                  .can_seek = !empty,
                  .can_volume = true,
                  .revision = 1,
                  .epoch = 1,
                  .elapsed = position * 272.0,
                  .duration = empty ? 0.0 : 272.0};
    for (int i = 0; i < f.count; i++) {
        gw_track *t = &f.tracks[i];
        int j = (i + slot) % GW_TRACKS;
        snprintf(t->id, sizeof t->id, "occurrence-%d", j);
        snprintf(t->title, sizeof t->title, "%s", titles[j]);
        snprintf(t->artist, sizeof t->artist, "%s", artists[j]);
        snprintf(t->album, sizeof t->album, "%s", albums[j]);
        t->family = j + 1;
    }
    return f;
}

static inline void gw_demo_pulse(gw_frame *f, double now) {
    double u = now * 1.8;
    for (int k = 0; k < GW_BANDS; k++) {
        double x = (k + 0.5) / GW_BANDS, phase = u + 0.42 * x;
        double wave = (x - (0.5 + 0.39 * sin(floor(phase) * 1.74))) * 6.0;
        f->bands[k] = (float)(0.87 * exp(-wave * wave - 7.0 * (phase - floor(phase))));
    }
}

static inline gw_input gw_demo_idle_input(void) {
    return (gw_input){.hover = -1, .focus = -1, .held = -1, .target = -1};
}
#endif
