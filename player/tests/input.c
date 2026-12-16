#include "glasswave.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check(bool passed, const char *condition, int line) {
    if (!passed) {
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, line, condition);
        exit(EXIT_FAILURE);
    }
}

#define CHECK(condition) check((condition), #condition, __LINE__)

enum { STYLE, SEEK, VOLUME, LIKE, TOGGLE, FIRST, LAST = FIRST + GW_NEXT - 1 };

typedef struct fixture {
    gw_frame frame;
    gw_layout layout;
    gw_input in;
    gw_intent out;
} fixture;

static gw_control control(gw_action action, float x, float y, float w, float h) {
    return (gw_control){
        .action = action,
        .rect = {.x = x, .y = y, .w = w, .h = h},
        .enabled = true,
    };
}

static void setup(fixture *t) {
    *t = (fixture){
        .frame =
            {
                .count = GW_TRACKS,
                .epoch = 3,
                .revision = 7,
                .elapsed = 25,
                .duration = 100,
                .volume = .5f,
                .connected = true,
                .playing = true,
                .can_move = true,
                .can_seek = true,
                .can_volume = true,
            },
        .layout =
            {
                .width = 600,
                .height = 240,
                .scale = 1,
                .n = LAST + 1,
                .visible = GW_NEXT,
                .track = {.x = 100, .y = 125, .w = 400, .h = 3},
                .volume = {.x = 300, .y = 20, .w = 200, .h = 3},
            },
    };
    gw_control *c = t->layout.control;
    c[STYLE] = control(GW_SWITCH, 0, 0, 100, 40);
    c[SEEK] = control(GW_SEEK, 0, 50, 600, 90);
    c[VOLUME] = control(GW_VOLUME, 290, 0, 220, 40);
    c[LIKE] = control(GW_LIKE, 100, 0, 50, 40);
    c[TOGGLE] = control(GW_TOGGLE, 260, 140, 80, 40);
    t->frame.tracks[0].id[0] = 'a';
    for (int i = 0; i < GW_NEXT; ++i) {
        c[FIRST + i] = control(GW_PLAY, 50 + 100 * (float)i, 180, 100, 60);
        c[FIRST + i].slot = i + 1;
        t->frame.tracks[i + 1].id[0] = (char)('b' + i);
    }
    gw_input_reset(&t->in);
}

static bool send_event(fixture *t, SDL_Event e, gw_action expected) {
    t->out = (gw_intent){.action = GW_EXIT, .slot = 9, .target = 7, .value = 1};
    bool changed = gw_input_event(&t->in, &t->layout, &t->frame, &e, 2, 3, &t->out);
    CHECK(t->out.action == expected);
    if (expected != GW_NONE) {
        CHECK(changed);
    }
    return changed;
}

static SDL_Event button(SDL_EventType type, float x, float y) {
    return (SDL_Event){.button = {.type = type, .which = 12, .button = SDL_BUTTON_LEFT, .x = x / 2, .y = y / 3}};
}

static void press(fixture *t, float x, float y) {
    send_event(t, button(SDL_EVENT_MOUSE_BUTTON_DOWN, x, y), GW_NONE);
}

static void release(fixture *t, float x, float y, gw_action expected) {
    send_event(t, button(SDL_EVENT_MOUSE_BUTTON_UP, x, y), expected);
    CHECK(t->in.held == -1 && t->in.target == -1 && !t->in.drag);
}

static void move(fixture *t, float x, float y) {
    SDL_Event e = {.motion = {.type = SDL_EVENT_MOUSE_MOTION, .which = 12, .x = x / 2, .y = y / 3}};
    send_event(t, e, GW_NONE);
}

static void key(fixture *t, SDL_Keycode code, SDL_Keymod mod, gw_action expected) {
    SDL_Event e = {.key = {.type = SDL_EVENT_KEY_DOWN, .key = code, .mod = mod}};
    send_event(t, e, expected);
}

static void check_value(double actual, double expected) {
    CHECK(fabs(actual - expected) < 1.e-6);
}

static void sliders(void) {
    fixture t;
    setup(&t);
    CHECK(t.in.hover == -1 && t.in.held == -1 && t.in.focus == -1 && t.in.target == -1);
    press(&t, 100, 60);
    CHECK(t.in.held == SEEK && t.in.drag && !t.in.keyboard && t.in.preview == 0);
    move(&t, 300, 98);
    check_value(t.in.preview, .5);
    t.frame.elapsed += 1;
    t.frame.playing = false;
    t.frame.duration = 200;
    CHECK(!gw_input_validate(&t.in, &t.layout, &t.frame));
    send_event(&t, (SDL_Event){.type = SDL_EVENT_WINDOW_MOUSE_LEAVE}, GW_NONE);
    CHECK(t.in.held == SEEK && t.in.hover == -1);
    move(&t, -800, 300);
    check_value(t.in.preview, 0);
    release(&t, 525, 240, GW_SEEK);
    check_value(t.out.value, 1);
    release(&t, 320, 120, GW_NONE);
    press(&t, 225, 126);
    release(&t, 225, 126, GW_SEEK);
    check_value(t.out.value, .3125);
    press(&t, 450, 12);
    CHECK(t.in.held == VOLUME && t.in.drag);
    check_value(t.in.preview, .75);
    move(&t, 390, 35);
    check_value(t.in.preview, .45);
    release(&t, 297, 12, GW_VOLUME);
    check_value(t.out.value, 0);
    t.layout.volume.w = 0;
    press(&t, 325, 20);
    CHECK(t.in.held == -1);
    release(&t, 325, 20, GW_NONE);
}

static void buttons(void) {
    fixture t;
    setup(&t);
    move(&t, 140, 15);
    CHECK(t.in.hover == -1);
    press(&t, 140, 15);
    t.frame.can_like = true;
    release(&t, 140, 15, GW_NONE);
    press(&t, 140, 15);
    release(&t, 140, 15, GW_LIKE);
    press(&t, 300, 150);
    CHECK(t.in.held == TOGGLE && !t.in.drag);
    release(&t, 140, 15, GW_NONE);
    press(&t, 300, 150);
    release(&t, 300, 150, GW_TOGGLE);
    press(&t, 50, 20);
    release(&t, 50, 20, GW_SWITCH);
    check_value(t.out.value, -1);
    press(&t, 85, 20);
    release(&t, 85, 20, GW_SWITCH);
    check_value(t.out.value, -1);
    press(&t, 100, 200);
    move(&t, 103, 202);
    CHECK(!t.in.drag && t.in.held == FIRST);
    release(&t, 103, 202, GW_PLAY);
    CHECK(t.out.slot == 1);
    press(&t, 100, 200);
    move(&t, 200, 200);
    CHECK(t.in.drag && t.in.target == FIRST + 1);
    move(&t, 140, 12);
    CHECK(t.in.drag && t.in.target == -1);
    release(&t, 140, 12, GW_NONE);
    press(&t, 100, 200);
    move(&t, 200, 200);
    release(&t, 100, 200, GW_NONE);
    press(&t, 500, 200);
    release(&t, 100, 200, GW_MOVE);
    CHECK(t.out.slot == 5 && t.out.target == 1);
    t.frame.can_move = false;
    press(&t, 100, 200);
    move(&t, 200, 200);
    CHECK(!t.in.drag);
    release(&t, 100, 200, GW_NONE);
    press(&t, 100, 200);
    release(&t, 100, 200, GW_PLAY);
}

static void press_ownership(void) {
    fixture t;
    setup(&t);
    press(&t, 200, 200);
    SDL_Event stray = button(SDL_EVENT_MOUSE_BUTTON_UP, 300, 200);
    stray.button.which = 999;
    CHECK(!send_event(&t, stray, GW_NONE));
    stray.button.which = 12;
    stray.button.button = SDL_BUTTON_RIGHT;
    CHECK(!send_event(&t, stray, GW_NONE));
    press(&t, 300, 150);
    key(&t, SDLK_SPACE, 0, GW_NONE);
    key(&t, SDLK_RIGHT, 0, GW_NONE);
    send_event(&t, (SDL_Event){.wheel = {.type = SDL_EVENT_MOUSE_WHEEL, .y = 1}}, GW_NONE);
    CHECK(t.in.held == FIRST + 1 && !t.in.drag);
    move(&t, 500, 200);
    CHECK(t.in.target == LAST);
    release(&t, 500, 200, GW_MOVE);
    CHECK(t.out.slot == 2 && t.out.target == 5);
    press(&t, 300, 60);
    key(&t, SDLK_ESCAPE, 0, GW_NONE);
    release(&t, 500, 60, GW_NONE);
    key(&t, SDLK_ESCAPE, 0, GW_EXIT);
    press(&t, 300, 60);
    key(&t, SDLK_TAB, 0, GW_NONE);
    CHECK(t.in.focus == VOLUME && t.in.keyboard);
    release(&t, 340, 60, GW_NONE);
    CHECK(t.in.keyboard && t.in.focus == VOLUME && t.in.hover == -1);
    press(&t, 200, 200);
    ++t.frame.revision;
    key(&t, SDLK_SPACE, 0, GW_NONE);
    release(&t, 200, 200, GW_NONE);
    press(&t, 200, 200);
    SDL_Event removed = {.mdevice = {.type = SDL_EVENT_MOUSE_REMOVED, .which = 12}};
    CHECK(send_event(&t, removed, GW_NONE));
    release(&t, 200, 200, GW_NONE);
    press(&t, 200, 200);
    key(&t, SDLK_F11, 0, GW_EXIT);
    release(&t, 200, 200, GW_NONE);
    SDL_EventType cancel[] = {
        SDL_EVENT_WINDOW_FOCUS_LOST, SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED, SDL_EVENT_WINDOW_RESIZED,
        SDL_EVENT_WINDOW_HIDDEN,     SDL_EVENT_WINDOW_MINIMIZED,          SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED,
    };
    for (size_t i = 0; i < sizeof cancel / sizeof *cancel; ++i) {
        press(&t, 200, 200);
        move(&t, 300, 200);
        CHECK(send_event(&t, (SDL_Event){.type = cancel[i]}, GW_NONE));
        release(&t, 300, 200, GW_NONE);
        CHECK(t.in.hover == -1);
    }
}

static void stale_drags(void) {
    fixture t;
    for (int i = 0; i < 15; ++i) {
        setup(&t);
        press(&t, 100, 200);
        move(&t, 300, 200);
        CHECK(t.in.held == FIRST && t.in.target == FIRST + 2);
        switch (i) {
        case 0:
            ++t.frame.epoch;
            break;
        case 1:
            ++t.frame.revision;
            break;
        case 2:
            t.frame.tracks[0].id[0] = 'x';
            break;
        case 3:
            t.frame.tracks[1].id[0] = 'x';
            break;
        case 4:
            t.frame.tracks[3].id[0] = 'x';
            break;
        case 5:
            t.frame.tracks[5].id[0] = 'x';
            break;
        case 6:
            t.frame.count = 2;
            break;
        case 7:
            --t.layout.visible;
            break;
        case 8:
            t.layout.control[FIRST + 2].enabled = false;
            break;
        case 9:
            t.layout.control[FIRST].action = GW_TOGGLE;
            break;
        case 10:
            t.frame.can_move = false;
            break;
        case 11:
            ++t.layout.width;
            break;
        case 12:
            ++t.layout.control[FIRST + 2].rect.x;
            break;
        case 13:
            t.layout.control[FIRST].slot = 3;
            break;
        case 14:
            t.frame.connected = false;
            break;
        }
        CHECK(gw_input_validate(&t.in, &t.layout, &t.frame));
        CHECK(t.in.held == -1 && !t.in.drag);
        release(&t, 300, 200, GW_NONE);
    }
}

static void keyboard(void) {
    fixture t;
    setup(&t);
    key(&t, SDLK_RETURN, 0, GW_NONE);
    key(&t, SDLK_TAB, 0, GW_NONE);
    CHECK(t.in.keyboard && t.in.focus == STYLE);
    key(&t, SDLK_RETURN, 0, GW_SWITCH);
    check_value(t.out.value, -1);
    key(&t, SDLK_TAB, 0, GW_NONE);
    CHECK(t.in.focus == SEEK);
    key(&t, SDLK_KP_ENTER, 0, GW_SEEK);
    check_value(t.out.value, .3);
    key(&t, SDLK_RETURN, SDL_KMOD_SHIFT, GW_SEEK);
    check_value(t.out.value, .2);
    key(&t, SDLK_TAB, 0, GW_NONE);
    CHECK(t.in.focus == VOLUME);
    key(&t, SDLK_RETURN, 0, GW_VOLUME);
    check_value(t.out.value, .55);
    key(&t, SDLK_RETURN, SDL_KMOD_SHIFT, GW_VOLUME);
    check_value(t.out.value, .45);
    key(&t, SDLK_TAB, 0, GW_NONE);
    CHECK(t.in.focus == TOGGLE);
    key(&t, SDLK_RETURN, 0, GW_TOGGLE);
    key(&t, SDLK_LEFT, SDL_KMOD_SHIFT, GW_NONE);
    key(&t, SDLK_LEFT, 0, GW_SEEK);
    check_value(t.out.value, .2);
    t.frame.elapsed = 99;
    key(&t, SDLK_RIGHT, 0, GW_SEEK);
    check_value(t.out.value, 1);
    key(&t, SDLK_UP, 0, GW_VOLUME);
    check_value(t.out.value, .55);
    key(&t, SDLK_DOWN, 0, GW_VOLUME);
    check_value(t.out.value, .45);
    key(&t, SDLK_F11, 0, GW_EXIT);
    key(&t, SDLK_Q, 0, GW_QUEUE);
    key(&t, SDLK_P, 0, GW_PREVIOUS);
    key(&t, SDLK_N, 0, GW_FORWARD);
    key(&t, SDLK_M, 0, GW_MOTION);
    key(&t, SDLK_SPACE, 0, GW_TOGGLE);
    key(&t, SDLK_SPACE, SDL_KMOD_CTRL, GW_NONE);
    key(&t, SDLK_1, 0, GW_SWITCH);
    check_value(t.out.value, GW_GLASS);
    key(&t, SDLK_2, 0, GW_SWITCH);
    check_value(t.out.value, GW_SLEEVE);
    key(&t, SDLK_3, 0, GW_SWITCH);
    check_value(t.out.value, GW_GROOVE);
    key(&t, SDLK_4, 0, GW_SWITCH);
    check_value(t.out.value, GW_AURORA);
    key(&t, SDLK_V, 0, GW_SWITCH);
    check_value(t.out.value, GW_STYLES);
    SDL_Event repeat = {.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_SPACE, .repeat = true}};
    send_event(&t, repeat, GW_NONE);
    repeat.key.key = SDLK_RIGHT;
    send_event(&t, repeat, GW_SEEK);
    SDL_Event wheel = {.wheel = {.type = SDL_EVENT_MOUSE_WHEEL, .y = .5f, .direction = SDL_MOUSEWHEEL_FLIPPED}};
    send_event(&t, wheel, GW_VOLUME);
    check_value(t.out.value, .475);
    t.layout.n = 0;
    wheel.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
    send_event(&t, wheel, GW_VOLUME);
    check_value(t.out.value, .525);
    key(&t, SDLK_TAB, 0, GW_NONE);
    CHECK(t.in.focus == -1);
}

static void focus_queue(void) {
    fixture t;
    setup(&t);
    key(&t, SDLK_TAB, SDL_KMOD_SHIFT, GW_NONE);
    CHECK(t.in.focus == LAST);
    key(&t, SDLK_TAB, 0, GW_NONE);
    CHECK(t.in.focus == STYLE);
    key(&t, SDLK_TAB, SDL_KMOD_SHIFT, GW_NONE);
    key(&t, SDLK_RETURN, 0, GW_PLAY);
    CHECK(t.out.slot == 5);
    key(&t, SDLK_RIGHT, SDL_KMOD_SHIFT, GW_NONE);
    key(&t, SDLK_LEFT, SDL_KMOD_SHIFT, GW_MOVE);
    CHECK(t.out.slot == 5 && t.out.target == 4);
    ++t.frame.revision;
    t.frame.tracks[5].id[0] = 'e';
    t.frame.tracks[4].id[0] = 'f';
    CHECK(gw_input_validate(&t.in, &t.layout, &t.frame));
    CHECK(t.in.focus == LAST - 1 && t.in.keyboard);
    key(&t, SDLK_RETURN, 0, GW_PLAY);
    CHECK(t.out.slot == 4);
    t.frame.can_move = false;
    key(&t, SDLK_LEFT, SDL_KMOD_SHIFT, GW_NONE);
    t.frame.can_move = true;
    t.layout.visible = 3;
    key(&t, SDLK_RETURN, 0, GW_NONE);
    CHECK(t.in.focus == -1);
    key(&t, SDLK_TAB, SDL_KMOD_SHIFT, GW_NONE);
    CHECK(t.in.focus == FIRST + 2);
    ++t.frame.epoch;
    key(&t, SDLK_RETURN, 0, GW_NONE);
    CHECK(t.in.focus == -1);
}

static void rejected(void) {
    fixture t;
    setup(&t);
    press(&t, 150, 60);
    t.frame.tracks[0].id[0] = 'x';
    release(&t, 150, 60, GW_NONE);
    press(&t, 150, 60);
    ++t.layout.track.x;
    release(&t, 150, 60, GW_NONE);
    press(&t, 150, 60);
    t.frame.duration = 0;
    release(&t, 150, 60, GW_NONE);
    key(&t, SDLK_LEFT, 0, GW_NONE);
    t.frame.duration = NAN;
    key(&t, SDLK_RIGHT, 0, GW_NONE);
    t.frame.duration = 1;
    t.frame.elapsed = NAN;
    key(&t, SDLK_LEFT, 0, GW_NONE);
    t.frame.can_volume = false;
    key(&t, SDLK_UP, 0, GW_NONE);
    t.layout.control[TOGGLE].enabled = false;
    key(&t, SDLK_SPACE, 0, GW_NONE);
    t.frame.tracks[1].id[0] = 'c';
    press(&t, 100, 200);
    release(&t, 100, 200, GW_NONE);
    memset(t.frame.tracks[1].id, 'k', sizeof t.frame.tracks[1].id);
    press(&t, 100, 200);
    release(&t, 100, 200, GW_NONE);
    t.frame.connected = false;
    key(&t, SDLK_P, 0, GW_NONE);
    key(&t, SDLK_V, 0, GW_SWITCH);
    t.layout.visible = GW_NEXT + 1;
    key(&t, SDLK_TAB, 0, GW_NONE);
    CHECK(t.in.focus == -1);
    t.layout.visible = GW_NEXT;
    t.layout.n = GW_MAX_CONTROLS + 1;
    key(&t, SDLK_TAB, 0, GW_NONE);
    CHECK(t.in.focus == -1);
}

enum { LEFT_KNOB = LAST + 1, RIGHT_KNOB, LEFT_SLOT = 0, RIGHT_SLOT = 47 };

static void setup_knobs(fixture *t) {
    setup(t);
    gw_layout *l = &t->layout;
    l->n = RIGHT_KNOB + 1;
    l->control[LEFT_KNOB] = control(GW_ADJUST, 80, 70, 40, 40);
    l->control[RIGHT_KNOB] = control(GW_ADJUST, 180, 70, 40, 40);
    l->control[LEFT_KNOB].slot = LEFT_SLOT;
    l->control[RIGHT_KNOB].slot = RIGHT_SLOT;
    memcpy(l->adjustment_ids[LEFT_SLOT], "tint", sizeof "tint");
    memcpy(l->adjustment_ids[RIGHT_SLOT], "focus", sizeof "focus");
    l->adjustments[LEFT_SLOT] = .25f;
    l->adjustments[RIGHT_SLOT] = .5f;
}

static void apply_knob(fixture *t, int slot, double expected) {
    CHECK(t->out.action == GW_ADJUST && t->out.slot == slot);
    check_value(t->out.value, expected);
    t->layout.adjustments[slot] = (float)t->out.value;
}

static void keyboard_knobs(void) {
    fixture t;
    setup_knobs(&t);
    key(&t, SDLK_TAB, SDL_KMOD_SHIFT, GW_NONE);
    CHECK(t.in.focus == RIGHT_KNOB);
    key(&t, SDLK_RIGHT, 0, GW_ADJUST);
    apply_knob(&t, RIGHT_SLOT, .55);
    key(&t, SDLK_LEFT, SDL_KMOD_SHIFT, GW_ADJUST);
    apply_knob(&t, RIGHT_SLOT, .545);
    SDL_Event repeat = {.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_UP, .repeat = true, .mod = SDL_KMOD_SHIFT}};
    send_event(&t, repeat, GW_ADJUST);
    apply_knob(&t, RIGHT_SLOT, .55);
    key(&t, SDLK_DOWN, 0, GW_ADJUST);
    apply_knob(&t, RIGHT_SLOT, .5);
    key(&t, SDLK_HOME, 0, GW_ADJUST);
    apply_knob(&t, RIGHT_SLOT, 0);
    key(&t, SDLK_DOWN, 0, GW_NONE);
    key(&t, SDLK_END, 0, GW_ADJUST);
    apply_knob(&t, RIGHT_SLOT, 1);
    key(&t, SDLK_RIGHT, 0, GW_NONE);
    key(&t, SDLK_SPACE, 0, GW_NONE);
    key(&t, SDLK_RETURN, 0, GW_NONE);
    key(&t, SDLK_KP_ENTER, 0, GW_NONE);
    key(&t, SDLK_TAB, SDL_KMOD_SHIFT, GW_NONE);
    CHECK(t.in.focus == LEFT_KNOB);
    key(&t, SDLK_RIGHT, 0, GW_ADJUST);
    apply_knob(&t, LEFT_SLOT, .3);
    key(&t, SDLK_TAB, 0, GW_NONE);
    CHECK(t.in.focus == RIGHT_KNOB);
    gw_control tmp = t.layout.control[LEFT_KNOB];
    t.layout.control[LEFT_KNOB] = t.layout.control[RIGHT_KNOB];
    t.layout.control[RIGHT_KNOB] = tmp;
    key(&t, SDLK_LEFT, 0, GW_ADJUST);
    apply_knob(&t, RIGHT_SLOT, .95);
    CHECK(t.in.focus == LEFT_KNOB);
    t.layout.adjustment_ids[RIGHT_SLOT][0] = 'x';
    CHECK(gw_input_validate(&t.in, &t.layout, &t.frame));
    CHECK(t.in.focus == -1);
    repeat.key.mod = SDL_KMOD_NONE;
    repeat.key.key = SDLK_LEFT;
    send_event(&t, repeat, GW_NONE);
    key(&t, SDLK_LEFT, 0, GW_SEEK);
    send_event(&t, repeat, GW_SEEK);
    key(&t, SDLK_TAB, SDL_KMOD_SHIFT, GW_NONE);
    t.layout.control[RIGHT_KNOB].enabled = false;
    key(&t, SDLK_UP, 0, GW_NONE);
    CHECK(t.in.focus == -1);
}

static void drag_knobs(void) {
    fixture t;
    setup_knobs(&t);
    press(&t, 181, 71);
    CHECK(t.in.held == SEEK);
    key(&t, SDLK_ESCAPE, 0, GW_NONE);
    press(&t, 200, 90);
    CHECK(t.in.held == RIGHT_KNOB && !t.in.drag);
    release(&t, 200, 90, GW_NONE);
    press(&t, 200, 90);
    key(&t, SDLK_UP, 0, GW_NONE);
    SDL_Event e = {.motion = {.type = SDL_EVENT_MOUSE_MOTION, .which = 12, .x = 120, .y = 30}};
    send_event(&t, e, GW_ADJUST);
    apply_knob(&t, RIGHT_SLOT, .75);
    CHECK(t.in.drag);
    SDL_SetModState(SDL_KMOD_SHIFT);
    e.motion.y = 10;
    send_event(&t, e, GW_ADJUST);
    apply_knob(&t, RIGHT_SLOT, .7875);
    SDL_SetModState(SDL_KMOD_NONE);
    move(&t, 240, 30);
    release(&t, 320, 30, GW_ADJUST);
    apply_knob(&t, RIGHT_SLOT, 1);
    t.frame.connected = false;
    press(&t, 100, 90);
    ++t.frame.revision;
    release(&t, 100, 170, GW_ADJUST);
    apply_knob(&t, LEFT_SLOT, 0);
    press(&t, 200, 90);
    key(&t, SDLK_ESCAPE, 0, GW_NONE);
    release(&t, 80, 90, GW_NONE);
    press(&t, 200, 90);
    t.layout.control[RIGHT_KNOB].rect.y++;
    release(&t, 80, 90, GW_NONE);
    press(&t, 200, 90);
    t.layout.adjustment_ids[RIGHT_SLOT][1] = 'x';
    release(&t, 80, 90, GW_NONE);
    CHECK(t.in.focus == -1);
    press(&t, 200, 90);
    t.layout.control[RIGHT_KNOB].slot = -1;
    release(&t, 80, 90, GW_NONE);
    CHECK(t.in.focus == -1);
}

static void wheel_knobs(void) {
    fixture t;
    setup_knobs(&t);
    SDL_Event e = {.wheel = {.type = SDL_EVENT_MOUSE_WHEEL, .mouse_x = 100, .mouse_y = 30, .y = 2}};
    send_event(&t, e, GW_ADJUST);
    apply_knob(&t, RIGHT_SLOT, .6);
    e.wheel.direction = SDL_MOUSEWHEEL_FLIPPED;
    SDL_SetModState(SDL_KMOD_SHIFT);
    send_event(&t, e, GW_ADJUST);
    apply_knob(&t, RIGHT_SLOT, .59);
    SDL_SetModState(SDL_KMOD_NONE);
    t.layout.control[RIGHT_KNOB].enabled = false;
    send_event(&t, e, GW_NONE);
    t.layout.control[RIGHT_KNOB].enabled = true;
    t.layout.control[RIGHT_KNOB].slot = RIGHT_SLOT + 1;
    send_event(&t, e, GW_NONE);
    t.layout.control[RIGHT_KNOB].slot = RIGHT_SLOT;
    t.layout.adjustments[RIGHT_SLOT] = NAN;
    send_event(&t, e, GW_NONE);
    t.layout.adjustments[RIGHT_SLOT] = .5f;
    memset(t.layout.adjustment_ids[RIGHT_SLOT], 'x', sizeof t.layout.adjustment_ids[RIGHT_SLOT]);
    send_event(&t, e, GW_NONE);
    e.wheel.mouse_x = 150;
    send_event(&t, e, GW_VOLUME);
    check_value(t.out.value, .4);
}

static SDL_Event finger(SDL_EventType type, float x, float y) {
    return (SDL_Event){.tfinger = {
                           .type = type,
                           .touchID = UINT64_C(0x100000001),
                           .fingerID = UINT64_C(0x100000002),
                           .x = x / 600,
                           .y = y / 240,
                       }};
}

static void fingers(void) {
    fixture t;
    setup_knobs(&t);
    SDL_Event synthetic = button(SDL_EVENT_MOUSE_BUTTON_DOWN, 200, 90);
    synthetic.button.which = SDL_TOUCH_MOUSEID;
    CHECK(!send_event(&t, synthetic, GW_NONE));
    SDL_Event stray = finger(SDL_EVENT_FINGER_DOWN, 100, 90);
    stray.tfinger.touchID = SDL_MOUSE_TOUCHID;
    CHECK(!send_event(&t, stray, GW_NONE));
    send_event(&t, finger(SDL_EVENT_FINGER_DOWN, 200, 90), GW_NONE);
    CHECK(t.in.held == RIGHT_KNOB);
    send_event(&t, finger(SDL_EVENT_FINGER_DOWN, 100, 90), GW_NONE);
    move(&t, 500, 30);
    stray = finger(SDL_EVENT_FINGER_UP, 100, 90);
    stray.tfinger.fingerID = 2;
    CHECK(!send_event(&t, stray, GW_NONE));
    stray = finger(SDL_EVENT_FINGER_CANCELED, 100, 90);
    stray.tfinger.touchID = 1;
    CHECK(!send_event(&t, stray, GW_NONE));
    send_event(&t, finger(SDL_EVENT_FINGER_MOTION, 200, 50), GW_ADJUST);
    apply_knob(&t, RIGHT_SLOT, .75);
    synthetic.button.type = SDL_EVENT_MOUSE_BUTTON_UP;
    CHECK(!send_event(&t, synthetic, GW_NONE));
    send_event(&t, finger(SDL_EVENT_FINGER_CANCELED, 80, 30), GW_NONE);
    CHECK(t.in.held == -1 && t.in.hover == -1);
    send_event(&t, finger(SDL_EVENT_FINGER_UP, 80, 30), GW_NONE);
    send_event(&t, finger(SDL_EVENT_FINGER_DOWN, 200, 90), GW_NONE);
    send_event(&t, finger(SDL_EVENT_FINGER_UP, 160, 90), GW_ADJUST);
    apply_knob(&t, RIGHT_SLOT, .5);
    CHECK(t.in.held == -1 && t.in.hover == -1);
    send_event(&t, finger(SDL_EVENT_FINGER_DOWN, 200, 90), GW_NONE);
    t.layout.control[RIGHT_KNOB].enabled = false;
    CHECK(gw_input_validate(&t.in, &t.layout, &t.frame));
    CHECK(t.in.held == -1 && t.in.hover == -1);
    send_event(&t, finger(SDL_EVENT_FINGER_DOWN, 300, 90), GW_NONE);
    send_event(&t, finger(SDL_EVENT_FINGER_UP, 400, 90), GW_SEEK);
    check_value(t.out.value, .75);
    send_event(&t, finger(SDL_EVENT_FINGER_DOWN, 100, 210), GW_NONE);
    send_event(&t, finger(SDL_EVENT_FINGER_UP, 300, 210), GW_MOVE);
    CHECK(t.out.slot == 1 && t.out.target == 3);
    send_event(&t, finger(SDL_EVENT_FINGER_DOWN, 300, 150), GW_NONE);
    send_event(&t, finger(SDL_EVENT_FINGER_UP, 300, 150), GW_TOGGLE);
    CHECK(t.in.held == -1 && t.in.hover == -1);
}

static void hover_damage(void) {
    fixture t;
    setup(&t);
    t.frame.can_like = true;
    SDL_Event motion = {.motion = {.type = SDL_EVENT_MOUSE_MOTION, .which = 12, .x = 12, .y = 7}};
    CHECK(send_event(&t, motion, GW_NONE) && t.in.hover == STYLE);
    motion.motion.x = 20;
    CHECK(!send_event(&t, motion, GW_NONE) && t.in.x == 40);
    motion.motion.x = 60;
    CHECK(send_event(&t, motion, GW_NONE) && t.in.hover == LIKE);
    motion.motion.x = 65;
    CHECK(!send_event(&t, motion, GW_NONE));
    motion.motion.x = 100;
    CHECK(send_event(&t, motion, GW_NONE) && t.in.hover < 0);
    motion.motion.x = 110;
    CHECK(!send_event(&t, motion, GW_NONE));
    const int tracked[] = {TOGGLE, VOLUME, SEEK, FIRST};
    for (size_t i = 0; i < sizeof tracked / sizeof *tracked; i++) {
        gw_box r = t.layout.control[tracked[i]].rect;
        motion.motion.x = (r.x + r.w * .5f) / 2;
        motion.motion.y = (r.y + r.h * .5f) / 3;
        CHECK(send_event(&t, motion, GW_NONE) && t.in.hover == tracked[i]);
        motion.motion.x += 1;
        CHECK(send_event(&t, motion, GW_NONE));
        CHECK(!send_event(&t, motion, GW_NONE));
    }
}

int main(void) {
    hover_damage();
    keyboard_knobs();
    drag_knobs();
    wheel_knobs();
    fingers();
    sliders();
    buttons();
    press_ownership();
    stale_drags();
    keyboard();
    focus_queue();
    rejected();
    puts("Glasswave input checks passed");
    return 0;
}
