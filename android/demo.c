#include "demo.h"

#include <assert.h>
#include <math.h>
#include <string.h>

#include "gw_program.h"
#include "scene_data.h"

static const char light_id[] = "studio_light";

void demo_init(demo *d) {
    const gw_program *groove = gw_builtin(GW_GROOVE);
    int angle = usp_find_param(groove, usp_find_site(groove, light_id), "angle");
    *d = (demo){
        .frame = gw_demo_sample(98.0 / 272.0, 0, false, false),
        .style = GW_GLASS,
        .likes = {true},
        .wake = 100,
        .studio_light = angle >= 0 ? (float)groove->params[angle].value : .5f,
        .remaining = GW_TRACKS,
    };
    usp_quality_config config = usp_quality_config_default();
    config.initial_tier = USP_QUALITY_HALF;
    config.refresh_hz = 60;
    config.low_power_max_hz = 30;
    config.reduced_playing_hz = 1;
    usp_quality_init(&d->quality, &config);
    gw_input_reset(&d->input);
}

enum {
    DESIGN,
    ELAPSED,
    VOLUME,
    PLAYING,
    SHUFFLE,
    REPEAT,
    REDUCE,
    REMAINING,
    CLOCK,
    ORDER,
    LIKES = ORDER + GW_TRACKS,
    STUDIO_LIGHT = LIKES + GW_TRACKS,
};
static_assert(STUDIO_LIGHT + 1 == DEMO_STATE_SIZE, "saved state length");

void demo_save(const demo *d, double state[DEMO_STATE_SIZE]) {
    const gw_frame *f = &d->frame;
    state[DESIGN] = d->style;
    state[ELAPSED] = f->elapsed;
    state[VOLUME] = f->volume;
    state[PLAYING] = f->playing;
    state[SHUFFLE] = f->shuffle;
    state[REPEAT] = f->repeat;
    state[REDUCE] = d->motion_off;
    state[REMAINING] = d->remaining;
    state[CLOCK] = d->clock;
    state[STUDIO_LIGHT] = d->studio_light;
    for (int i = 0; i < GW_TRACKS; i++) {
        state[ORDER + i] = f->tracks[i].family - 1;
        state[LIKES + i] = d->likes[i];
    }
}

static bool integer(double x, int a, int b) {
    return x >= a && x <= b && x == floor(x);
}

bool demo_restore(demo *d, const double state[DEMO_STATE_SIZE]) {
    demo next;
    demo_init(&next);
    gw_frame *f = &next.frame;
    if (!integer(state[DESIGN], 0, GW_STYLES - 1) || !(state[ELAPSED] >= 0 && state[ELAPSED] <= f->duration) ||
        !(state[VOLUME] >= 0 && state[VOLUME] <= 1) || !integer(state[REPEAT], 0, 2) ||
        !integer(state[PLAYING], 0, 1) || !integer(state[SHUFFLE], 0, 1) || !integer(state[REDUCE], 0, 1) ||
        !integer(state[REMAINING], 1, GW_TRACKS) || !(state[CLOCK] >= 0 && state[CLOCK] <= 1e9) ||
        !(state[STUDIO_LIGHT] >= 0 && state[STUDIO_LIGHT] <= 1)) {
        return false;
    }
    bool seen[GW_TRACKS] = {0};
    gw_frame source = *f;
    for (int i = 0; i < GW_TRACKS; i++) {
        if (!integer(state[ORDER + i], 0, GW_TRACKS - 1) || !integer(state[LIKES + i], 0, 1)) {
            return false;
        }
        int slot = (int)state[ORDER + i];
        if (seen[slot]) {
            return false;
        }
        seen[slot] = true;
        f->tracks[i] = source.tracks[slot];
        next.likes[i] = state[LIKES + i] != 0;
    }
    f->liked = next.likes[f->tracks[0].family - 1];
    f->elapsed = state[ELAPSED];
    f->volume = (float)state[VOLUME];
    f->playing = state[PLAYING] != 0;
    f->shuffle = state[SHUFFLE] != 0;
    f->repeat = (int)state[REPEAT];
    next.motion_off = state[REDUCE] != 0;
    next.style = (gw_style)state[DESIGN];
    next.remaining = (int)state[REMAINING];
    next.clock = state[CLOCK];
    next.studio_light = (float)state[STUDIO_LIGHT];
    *d = next;
    return true;
}

static void advance(demo *d, int slot) {
    gw_frame *f = &d->frame;
    gw_frame source = *f;
    for (int i = 0; i < GW_TRACKS; i++) {
        f->tracks[i] = source.tracks[(slot + i) % GW_TRACKS];
    }
    f->revision++;
    f->liked = d->likes[f->tracks[0].family - 1];
    f->elapsed = 0;
    d->remaining = slot < d->remaining ? d->remaining - slot : GW_TRACKS;
    gw_viscous_reset(&d->spring);
}

static void move(gw_frame *f, int src, int dst) {
    gw_track track = f->tracks[src];
    int direction = src < dst ? 1 : -1;
    for (int i = src; i != dst; i += direction) {
        f->tracks[i] = f->tracks[i + direction];
    }
    f->tracks[dst] = track;
    f->revision++;
}

static bool upcoming(int slot) {
    return slot > 0 && slot < GW_TRACKS;
}

static bool studio_control(const demo *d, int slot) {
    const gw_layout *l = &d->layout;
    return d->style == GW_GROOVE && slot >= 0 && slot < USP_SITES && !strcmp(l->adjustment_ids[slot], light_id);
}

gw_action demo_apply(demo *d, gw_intent intent) {
    gw_frame *f = &d->frame;
    double value = intent.value;
    if (!isfinite(value)) {
        return GW_NONE;
    }
    switch (intent.action) {
    case GW_ADJUST:
        if (!studio_control(d, intent.slot) || value < 0 || value > 1) {
            return GW_NONE;
        }
        d->studio_light = (float)value;
        d->layout.adjustments[intent.slot] = d->studio_light;
        break;
    case GW_NONE:
    case GW_EXIT:
    case GW_QUEUE:
        break;
    case GW_SWITCH:
        if (integer(value, 0, GW_STYLES - 1)) {
            d->style = (gw_style)value;
            d->platter = (gw_platter){0};
            d->vinyl = (gw_platter_sample){0};
            gw_input_reset(&d->input);
            gw_viscous_reset(&d->spring);
        }
        break;
    case GW_MOTION:
        d->motion_off = !d->motion_off;
        break;
    case GW_VOLUME:
        f->volume = (float)fmax(0, fmin(1, value));
        break;
    case GW_SEEK:
        f->revision++;
        f->elapsed = fmax(0, fmin(1, value)) * f->duration;
        gw_viscous_reset(&d->spring);
        break;
    case GW_LIKE:
        f->liked = !f->liked;
        d->likes[f->tracks[0].family - 1] = f->liked;
        break;
    case GW_SHUFFLE:
        f->shuffle = !f->shuffle;
        if (f->shuffle) {
            move(f, 3, 1);
            move(f, 5, 2);
        } else {
            for (int i = 1; i < GW_TRACKS; i++) {
                int family = (f->tracks[0].family - 1 + i) % GW_TRACKS + 1;
                for (int j = i; j < GW_TRACKS; j++) {
                    if (f->tracks[j].family == family) {
                        move(f, j, i);
                        break;
                    }
                }
            }
        }
        d->remaining = GW_TRACKS;
        break;
    case GW_PREVIOUS:
        advance(d, GW_TRACKS - 1);
        break;
    case GW_TOGGLE:
        f->playing = !f->playing;
        if (f->playing && f->elapsed >= f->duration) {
            advance(d, 1);
        }
        d->wake = 0;
        break;
    case GW_FORWARD:
        advance(d, 1);
        break;
    case GW_REPEAT:
        f->repeat = (f->repeat + 1) % 3;
        break;
    case GW_PLAY:
        if (!upcoming(intent.slot)) {
            return GW_NONE;
        }
        advance(d, intent.slot);
        f->playing = true;
        break;
    case GW_MOVE:
        if (!upcoming(intent.slot) || !upcoming(intent.target) || intent.slot == intent.target) {
            return GW_NONE;
        }
        move(f, intent.slot, intent.target);
        break;
    }
    return intent.action;
}

static double platter_setting(const char *name, double fallback) {
    const gw_program *p = gw_builtin(GW_GROOVE);
    int param = usp_find_param(p, usp_find_site(p, "cover"), name);
    return param < 0 ? fallback : p->params[param].value;
}

static void sample_platter(demo *d, bool poll) {
    if (d->style != GW_GROOVE) {
        return;
    }
    gw_intent intent = {0};
    d->vinyl = gw_platter_step(&d->platter, &d->layout, &d->frame, d->now, d->reduced, poll ? &intent : NULL);
    if (intent.action == GW_SEEK) {
        demo_apply(d, intent);
    }
}

static bool platter_touch(demo *d, const SDL_Event *event, gw_intent *out) {
    if (d->style != GW_GROOVE || d->input.held >= 0) {
        return false;
    }
    SDL_Event finger = *event;
    if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN || event->type == SDL_EVENT_MOUSE_BUTTON_UP ||
        event->type == SDL_EVENT_MOUSE_MOTION) {
        bool move = event->type == SDL_EVENT_MOUSE_MOTION;
        finger.type = move                                         ? SDL_EVENT_FINGER_MOTION
                      : event->type == SDL_EVENT_MOUSE_BUTTON_DOWN ? SDL_EVENT_FINGER_DOWN
                                                                   : SDL_EVENT_FINGER_UP;
        finger.tfinger.touchID = 1;
        finger.tfinger.fingerID = move ? event->motion.which : event->button.which;
        finger.tfinger.x = (move ? event->motion.x : event->button.x) / d->layout.width;
        finger.tfinger.y = (move ? event->motion.y : event->button.y) / d->layout.height;
    }
    bool consumed = gw_platter_event(&d->platter, &d->layout, &d->frame, &finger, 1, 1, d->now, d->reduced, out);
    sample_platter(d, false);
    return consumed;
}

gw_action demo_touch(demo *d, const SDL_Event *event) {
    gw_intent intent;
    if (platter_touch(d, event, &intent)) {
        return demo_apply(d, intent);
    }
    gw_input_event(&d->input, &d->layout, &d->frame, event, 1, 1, &intent);
    if (event->type == SDL_EVENT_MOUSE_BUTTON_UP) {
        d->input.hover = -1;
    }
    if (intent.action == GW_SWITCH) {
        return GW_SWITCH;
    }
    return demo_apply(d, intent);
}

bool demo_step(demo *d, double dt) {
    gw_frame *f = &d->frame;
    if (!(dt >= 0 && dt <= 60)) {
        return false;
    }
    d->now += dt;
    if (!f->playing) {
        sample_platter(d, true);
        return false;
    }
    bool updated = false;
    f->elapsed += dt;
    if (f->elapsed >= f->duration) {
        double tail = f->elapsed - f->duration;
        if (f->repeat == 0 && d->remaining == 1) {
            f->playing = false;
            f->elapsed = f->duration;
        } else {
            advance(d, f->repeat == 2 ? 0 : 1);
            f->elapsed = tail;
        }
        updated = true;
    }
    if (!d->reduced) {
        d->clock += dt;
        d->wake = fmin(100, d->wake + dt);
        gw_demo_pulse(f, f->elapsed);
        gw_viscous_step(&d->spring, fmin(.1, dt), f->bands);
    }
    sample_platter(d, true);
    return updated;
}

void demo_layout(demo *d, int w, int h, float density, bool system_reduced) {
    bool reduced = d->motion_off || system_reduced;
    if (reduced != d->reduced) {
        gw_viscous_reset(&d->spring);
        memset(d->frame.bands, 0, sizeof d->frame.bands);
    }
    d->reduced = reduced;
    usp_quality_note_discontinuity(&d->quality);
    gw_layout *l = &d->layout;
    gw_layout_program(l, &d->frame, w, h, d->style, reduced, gw_builtin(d->style));
    demo_touch_layout(l, density);
    for (int i = 0; i < l->n; i++) {
        gw_control *control = &l->control[i];
        if (control->action == GW_ADJUST) {
            control->enabled = studio_control(d, control->slot);
            if (control->enabled) {
                l->adjustments[control->slot] = d->studio_light;
            }
        } else if (system_reduced && control->action == GW_MOTION) {
            control->enabled = false;
        }
    }
    gw_input_validate(&d->input, l, &d->frame);
    if (d->style == GW_GROOVE) {
        gw_platter_tune(&d->platter, platter_setting("rpm", 33.333), platter_setting("gearing", 5),
                        platter_setting("friction", 7));
        sample_platter(d, false);
    }
}

void demo_capture(const demo *d, const usp_palette *palette, gw_uniforms *u) {
    const gw_input *in = &d->input;
    gw_frame display = d->frame;
    if (d->vinyl.preview) {
        display.elapsed = d->vinyl.elapsed;
    }
    const gw_program *program = gw_builtin(d->style);
    if (!gw_profile_adjusted(u, &d->layout, &display, in, d->style, d->reduced, d->clock, &d->spring, program,
                             palette)) {
        gw_profile_palette(u, &d->layout, &display, in, d->style, d->reduced, d->clock, &d->spring, program, palette);
    }
    if (d->style == GW_GROOVE) {
        u->params[120][0] = (float)d->vinyl.angle;
        u->params[120][1] = (float)d->vinyl.velocity;
        u->params[120][2] = (float)d->vinyl.lift;
    }
    u->params[GW_POINTER][0] = in->x;
    u->params[GW_POINTER][1] = in->y;
    u->params[GW_POINTER][3] = (float)in->held_action;
    u->params[GW_CONTACT][1] = in->held >= 0 ? 1 : 0;
    u->params[GW_CONTACT][2] = in->held_action == GW_TOGGLE ? 1 : 0;
    u->params[GW_CONTACT][3] = d->reduced ? 100 : (float)d->wake;
    u->params[GW_SLOTS][1] = in->held >= 0 ? (float)in->held_slot : -1;
}
