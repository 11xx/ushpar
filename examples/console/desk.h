#ifndef DESK_H
#define DESK_H

#include <ushpar/surface.h>

enum {
    DESK_MIN_WIDTH = 360,
    DESK_BREAKPOINT = 780,
    DESK_MIN_HEIGHT = 712,
    DESK_MAX_EXTENT = 4096,
    DESK_CAPACITY = 18,
    DESK_DEVICES = 3,
    DESK_SWITCHES = 3,
};

typedef enum desk_action {
    DESK_RESET = 1,
    DESK_CHANNEL,
    DESK_SOURCE,
    DESK_SINK,
    DESK_GAIN,
    DESK_VOLUME,
    DESK_CAPTURE,
    DESK_PLAYBACK,
} desk_action;

typedef struct desk_device {
    int level;
    bool settings[DESK_SWITCHES];
} desk_device;

typedef struct desk_state {
    unsigned channel, selected[2];
    desk_device devices[2][DESK_DEVICES];
} desk_state;

void desk_load(usp_program *out);

desk_state desk_defaults(void);
bool desk_apply(desk_state *state, usp_command command);
bool desk_layout(usp_surface *s, const usp_program *program, const desk_state *state, int width, int height);

#endif
