#include "desk.h"

#include <string.h>

desk_state desk_defaults(void) {
    return (desk_state){
        .selected = {0, 1},
        .devices =
            {
                {
                    {.level = 64, .settings = {false, true, true}},
                    {.level = 43, .settings = {false, false, true}},
                    {.level = 58, .settings = {false, true, false}},
                },
                {
                    {.level = 38, .settings = {false, false, false}},
                    {.level = 72, .settings = {false, false, true}},
                    {.level = 48, .settings = {false, true, false}},
                },
            },
    };
}

static int limit(const desk_device *device, unsigned side) {
    return side && device->settings[2] ? 80 : 100;
}

bool desk_apply(desk_state *state, usp_command cmd) {
    unsigned side = cmd.action == DESK_SINK || cmd.action == DESK_VOLUME || cmd.action == DESK_PLAYBACK;
    unsigned device = state->selected[side];
    desk_device *d = &state->devices[side][device];
    switch ((desk_action)cmd.action) {
    case DESK_RESET: {
        if (cmd.effect != USP_ACTIVATED) {
            return false;
        }
        unsigned channel = state->channel;
        *state = desk_defaults();
        state->channel = channel;
        return true;
    }
    case DESK_CHANNEL:
        if (cmd.effect != USP_SELECTED || cmd.occurrence >= 2) {
            return false;
        }
        state->channel = (unsigned)cmd.occurrence;
        return true;
    case DESK_SOURCE:
    case DESK_SINK:
        if (cmd.effect != USP_SELECTED || cmd.occurrence >= DESK_DEVICES) {
            return false;
        }
        state->selected[side] = (unsigned)cmd.occurrence;
        return true;
    case DESK_GAIN:
    case DESK_VOLUME:
        if (cmd.effect != USP_VALUE_SET || cmd.owner != device || d->settings[0] || cmd.value < 0 ||
            cmd.value > limit(d, side)) {
            return false;
        }
        d->level = cmd.value;
        return true;
    case DESK_CAPTURE:
    case DESK_PLAYBACK:
        if (cmd.effect != USP_TOGGLED || cmd.owner != device || cmd.occurrence >= DESK_SWITCHES) {
            return false;
        }
        d->settings[cmd.occurrence] = cmd.selected;
        if (d->level > limit(d, side)) {
            d->level = limit(d, side);
        }
        return true;
    }
    return false;
}

static usp_control control(const char *site, const char *label, usp_role role, uint32_t action, unsigned position) {
    return (usp_control){
        .site = site,
        .role = role,
        .label = label,
        .length = strlen(label),
        .action = action,
        .ordinal = position,
        .occurrence = position,
    };
}

static bool group(usp_surface *s, const desk_state *state, unsigned side) {
    static const char *const names[2][DESK_DEVICES] = {
        {"Desk microphone", "Headset mic", "Laptop array"},
        {"Studio speakers", "Headphones", "Display audio"},
    };
    static const char *const settings[2][DESK_SWITCHES] = {
        {"Mute microphone", "Noise reduction", "Echo cancellation"},
        {"Mute output", "Mono audio", "Limit volume to 80%"},
    };
    unsigned device = state->selected[side];
    const desk_device *d = &state->devices[side][device];
    const char *name = side ? "output" : "input";
    const char *heading =
        side ? (d->settings[0] ? "Output muted" : "Output") : (d->settings[0] ? "Input muted" : "Input");
    if (!usp_surface_group(s, control(name, heading, USP_LABEL, 0, 0))) {
        return false;
    }
    for (unsigned i = 0; i < DESK_DEVICES; ++i) {
        usp_control option =
            control(side ? "sink" : "source", names[side][i], USP_OPTION, side ? DESK_SINK : DESK_SOURCE, i);
        option.selected = device == i;
        if (!usp_surface_add(s, option)) {
            return false;
        }
    }
    const char *level = side ? (d->settings[2] ? "Volume (80% max)" : "Volume") : "Gain";
    usp_control slider = control(side ? "volume" : "gain", level, USP_SLIDER, side ? DESK_VOLUME : DESK_GAIN, 0);
    slider.owner = device;
    slider.maximum = limit(d, side);
    slider.value = d->level;
    slider.disabled = d->settings[0];
    if (!usp_surface_add(s, slider)) {
        return false;
    }
    for (unsigned i = 0; i < DESK_SWITCHES; ++i) {
        usp_control toggle = control(side ? "playback" : "capture", settings[side][i], USP_SWITCH,
                                     side ? DESK_PLAYBACK : DESK_CAPTURE, i);
        toggle.owner = device;
        toggle.selected = d->settings[i];
        if (!usp_surface_add(s, toggle)) {
            return false;
        }
    }
    return usp_surface_pop(s);
}

bool desk_layout(usp_surface *s, const usp_program *p, const desk_state *state, int width, int height) {
    if (width < DESK_MIN_WIDTH || height < DESK_MIN_HEIGHT || width > DESK_MAX_EXTENT || height > DESK_MAX_EXTENT) {
        return false;
    }
    bool narrow = width < DESK_BREAKPOINT;
    double w = width > 1160 ? 1160 : width;
    double h = narrow ? DESK_MIN_HEIGHT : 652;
    const usp_expr_value signals[] = {
        {.type = USP_EXPR_SCALAR, .scalar = w},
        {.type = USP_EXPR_BOOL, .boolean = narrow},
        {.type = USP_EXPR_BOOL, .boolean = state->devices[0][state->selected[0]].settings[0]},
        {.type = USP_EXPR_BOOL, .boolean = state->devices[1][state->selected[1]].settings[0]},
    };
    usp_values values;
    usp_rect root = {.x = (width - w) / 2, .y = (height - h) / 2, .width = w, .height = h};
    if (p->signal_count != sizeof signals / sizeof *signals || !usp_evaluate(p, NULL, signals, &values, NULL) ||
        !usp_surface_begin(s, p, &values, width, height) || !usp_surface_push(s, root, 1) ||
        !usp_surface_add(s, control("title", p->manifest.title, USP_LABEL, 0, 0)) ||
        !usp_surface_add(s, control("reset", "Reset", USP_BUTTON, DESK_RESET, 0))) {
        return false;
    }
    if (narrow) {
        for (unsigned i = 0; i < 2; ++i) {
            usp_control tab = control("channel", i ? "Output" : "Input", USP_OPTION, DESK_CHANNEL, i);
            tab.selected = state->channel == i;
            if (!usp_surface_add(s, tab)) {
                return false;
            }
        }
        if (!group(s, state, state->channel)) {
            return false;
        }
    } else if (!group(s, state, 0) || !group(s, state, 1)) {
        return false;
    }
    return usp_surface_pop(s) && usp_surface_commit(s);
}
