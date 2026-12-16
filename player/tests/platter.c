#include "platter.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "scene.h"

static void check(bool passed, const char *condition, int line) {
    if (!passed) {
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, line, condition);
        exit(EXIT_FAILURE);
    }
}

#define CHECK(condition) check((condition), #condition, __LINE__)

typedef struct rig {
    gw_frame frame;
    gw_layout layout;
    gw_platter platter;
    gw_intent out;
    bool reduced;
} rig;

static rig player(bool portrait) {
    rig r = {
        .frame =
            {
                .tracks = {{.id = "track"}, {.id = "other"}},
                .count = 2,
                .epoch = 1,
                .revision = 9,
                .duration = 180,
                .elapsed = 60,
                .connected = true,
                .can_seek = true,
            },
    };
    gw_layout_build(&r.layout, &r.frame, portrait ? 720 : 1600, portrait ? 1280 : 900, GW_GROOVE, false);
    return r;
}

static void near(double actual, double expected) {
    CHECK(isfinite(actual) && fabs(actual - expected) < .00001);
}

static gw_platter_sample draw(rig *r, double now) {
    return gw_platter_step(&r->platter, &r->layout, &r->frame, now, r->reduced, NULL);
}

static gw_platter_sample poll(rig *r, double now) {
    return gw_platter_step(&r->platter, &r->layout, &r->frame, now, r->reduced, &r->out);
}

static bool offer(rig *r, SDL_Event event, double now) {
    return gw_platter_event(&r->platter, &r->layout, &r->frame, &event, 2, 1.5f, now, r->reduced, &r->out);
}

static SDL_Event contact(const rig *r, SDL_EventType kind, double revolutions, double radius) {
    gw_box box = r->layout.artwork;
    bool rotated = r->layout.cover_turn == 90;
    double x = box.x + box.w * ((rotated ? .488 : .485) + radius * .42 * cos(revolutions * 2 * SDL_PI_D));
    double y = box.y + box.h * ((rotated ? .485 : .512) + radius * .42 * sin(revolutions * 2 * SDL_PI_D));
    if (kind == SDL_EVENT_MOUSE_MOTION) {
        return (SDL_Event){.motion = {.type = kind, .which = 5, .x = (float)(x / 2), .y = (float)(y / 1.5)}};
    }
    if (kind == SDL_EVENT_MOUSE_BUTTON_DOWN || kind == SDL_EVENT_MOUSE_BUTTON_UP) {
        return (SDL_Event){.button = {
                               .type = kind,
                               .which = 5,
                               .button = SDL_BUTTON_LEFT,
                               .x = (float)(x / 2),
                               .y = (float)(y / 1.5),
                           }};
    }
    return (SDL_Event){.tfinger = {
                           .type = kind,
                           .touchID = 2,
                           .fingerID = 5,
                           .x = (float)(x / r->layout.width),
                           .y = (float)(y / r->layout.height),
                       }};
}

static void mouse(rig *r, SDL_EventType kind, double rev, double now) {
    CHECK(offer(r, contact(r, kind, rev, .8), now));
}

static void click_and_drag(void) {
    rig r = player(false);
    r.layout.cover_turn = 90;
    gw_platter_tune(&r.platter, 45, 12, 7);
    double start = draw(&r, 0).angle;
    CHECK(!offer(&r, contact(&r, SDL_EVENT_MOUSE_BUTTON_DOWN, 0, 1.01), 0));
    mouse(&r, SDL_EVENT_MOUSE_BUTTON_DOWN, .46, .01);
    CHECK(gw_platter_captured(&r.platter) && !draw(&r, .015).preview);
    near(draw(&r, .02).angle, start);
    mouse(&r, SDL_EVENT_MOUSE_BUTTON_UP, .46, .03);
    CHECK(r.out.action == GW_TOGGLE && !gw_platter_captured(&r.platter));
    mouse(&r, SDL_EVENT_MOUSE_BUTTON_DOWN, .46, .1);
    mouse(&r, SDL_EVENT_MOUSE_MOTION, .71, .2);
    gw_platter_sample s = draw(&r, .21);
    CHECK(s.preview && s.active && r.out.action == GW_NONE);
    near(s.elapsed, 63);
    near(remainder(s.angle - start, 2 * SDL_PI_D), SDL_PI_D / 2);
    SDL_SetModState(SDL_KMOD_LSHIFT);
    mouse(&r, SDL_EVENT_MOUSE_MOTION, .96, .25);
    SDL_SetModState(SDL_KMOD_NONE);
    near(draw(&r, .26).elapsed, 63.75);
    CHECK(offer(&r, contact(&r, SDL_EVENT_MOUSE_MOTION, 1.21, 2), .3));
    near(draw(&r, .32).elapsed, 65.25);
    CHECK(offer(&r, contact(&r, SDL_EVENT_MOUSE_BUTTON_UP, 1.21, 2), .5));
    CHECK(r.out.action == GW_SEEK && !gw_platter_captured(&r.platter));
    near(r.out.value * r.frame.duration, 65.25);
    CHECK(!poll(&r, 1).active && r.out.action == GW_NONE);
    near(r.frame.elapsed, 60);
}

static void touch(void) {
    rig r = player(true);
    r.reduced = true;
    CHECK(offer(&r, contact(&r, SDL_EVENT_FINGER_DOWN, 0, .6), .1));
    CHECK(!gw_platter_captured(&r.platter));
    SDL_Event stray = contact(&r, SDL_EVENT_FINGER_UP, .1, .6);
    ++stray.tfinger.touchID;
    CHECK(offer(&r, stray, .11));
    mouse(&r, SDL_EVENT_MOUSE_BUTTON_UP, .8, .12);
    CHECK(r.out.action == GW_NONE && draw(&r, .13).active);
    CHECK(offer(&r, contact(&r, SDL_EVENT_FINGER_MOTION, -.25, .6), .14));
    gw_platter_sample s = draw(&r, .15);
    near(s.elapsed, 58.75);
    near(s.angle, 0);
    near(s.velocity, 0);
    near(s.lift, .32);
    CHECK(offer(&r, contact(&r, SDL_EVENT_FINGER_UP, -.5, .6), .16));
    CHECK(r.out.action == GW_SEEK && !gw_platter_needs_frame(&r.platter));
    near(r.out.value * r.frame.duration, 57.5);
    CHECK(offer(&r, contact(&r, SDL_EVENT_FINGER_DOWN, .1, .9), .2));
    CHECK(offer(&r, contact(&r, SDL_EVENT_FINGER_CANCELED, .1, .9), .3));
    CHECK(!draw(&r, .31).active && r.out.action == GW_NONE);
}

static void flick(rig *r) {
    mouse(r, SDL_EVENT_MOUSE_BUTTON_DOWN, .25, 0);
    mouse(r, SDL_EVENT_MOUSE_MOTION, .30, .025);
    mouse(r, SDL_EVENT_MOUSE_MOTION, .35, .050);
    mouse(r, SDL_EVENT_MOUSE_BUTTON_UP, .35, .052);
    CHECK(r->out.action == GW_NONE && !gw_platter_captured(&r->platter));
    CHECK(gw_platter_needs_frame(&r->platter));
    CHECK(draw(r, .09).elapsed > 60.5);
}

static double coast(int hz, double friction) {
    rig r = player(false);
    gw_platter_tune(&r.platter, 33.333, 5, friction);
    flick(&r);
    for (int i = 1; i <= hz; ++i) {
        CHECK(draw(&r, .09 + (double)i / hz).preview);
    }
    double preview = draw(&r, 1.1).elapsed;
    CHECK(!poll(&r, 1.11).active && r.out.action == GW_SEEK);
    near(r.out.value * r.frame.duration, preview);
    poll(&r, 1.12);
    CHECK(r.out.action == GW_NONE);
    return preview;
}

static void regrab(void) {
    rig r = player(true);
    flick(&r);
    gw_platter_sample lifted = draw(&r, .12);
    mouse(&r, SDL_EVENT_MOUSE_BUTTON_DOWN, -.1, .12);
    gw_platter_sample caught = draw(&r, .15);
    near(caught.angle, lifted.angle);
    near(caught.elapsed, lifted.elapsed);
    mouse(&r, SDL_EVENT_MOUSE_BUTTON_UP, -.1, .2);
    CHECK(r.out.action == GW_SEEK);
    near(r.out.value * r.frame.duration, caught.elapsed);
    CHECK(!poll(&r, 1).active && r.out.action == GW_NONE);
}

static void moving_track(void) {
    rig r = player(false);
    r.frame.playing = true;
    mouse(&r, SDL_EVENT_MOUSE_BUTTON_DOWN, -.2, 0);
    double angle = draw(&r, 0).angle;
    r.frame.elapsed += .2;
    near(draw(&r, .2).angle, angle);
    mouse(&r, SDL_EVENT_MOUSE_MOTION, .05, .2);
    near(draw(&r, .2).elapsed, 61.45);
    r.frame.elapsed += .3;
    gw_platter_sample held = draw(&r, .5);
    near(held.elapsed, 61.45);
    near(held.velocity, 0);
    CHECK(held.lift > 0 && held.lift < .36);
    mouse(&r, SDL_EVENT_MOUSE_BUTTON_UP, .05, .5);
    CHECK(r.out.action == GW_SEEK);
    near(r.out.value * r.frame.duration, held.elapsed);
    r.frame.elapsed = held.elapsed;
    near(draw(&r, .5).angle, held.angle);
    CHECK(draw(&r, .6).velocity > 0);

    r.reduced = true;
    r.frame.elapsed = .1;
    mouse(&r, SDL_EVENT_MOUSE_BUTTON_DOWN, 0, 1);
    mouse(&r, SDL_EVENT_MOUSE_BUTTON_UP, -.25, 1.1);
    CHECK(r.out.action == GW_SEEK && r.out.value == 0);
}

static void cancel(void) {
    rig initial = player(false);
    flick(&initial);
    for (int i = 0; i < 12; ++i) {
        rig r = initial;
        switch (i) {
        case 0:
            ++r.frame.epoch;
            break;
        case 1:
            ++r.frame.revision;
            break;
        case 2:
            r.frame.elapsed += 2;
            break;
        case 3:
            r.frame.tracks[0].id[0] = 'X';
            break;
        case 4:
            r.frame.tracks[1] = r.frame.tracks[0];
            break;
        case 5:
            r.frame.can_seek = false;
            break;
        case 6:
            r.frame.connected = false;
            break;
        case 7:
            r.frame.duration = NAN;
            break;
        case 8:
            r.layout.width += 1;
            break;
        case 9:
            r.layout.cover_turn = 90;
            break;
        case 10:
            gw_platter_tune(&r.platter, 45, 1, 3);
            break;
        case 11:
            CHECK(!offer(&r, (SDL_Event){.type = SDL_EVENT_WINDOW_FOCUS_LOST}, .1));
            break;
        }
        CHECK(!draw(&r, 1).active);
        CHECK(!poll(&r, 1.01).active && r.out.action == GW_NONE);
    }
    CHECK(draw(&initial, 1).preview);
    ++initial.frame.epoch;
    CHECK(!poll(&initial, 1).active && initial.out.action == GW_NONE);
    rig r = player(false);
    mouse(&r, SDL_EVENT_MOUSE_BUTTON_DOWN, 0, 0);
    mouse(&r, SDL_EVENT_MOUSE_MOTION, .25, .1);
    ++r.frame.epoch;
    mouse(&r, SDL_EVENT_MOUSE_BUTTON_UP, .25, .11);
    CHECK(r.out.action == GW_NONE && !gw_platter_captured(&r.platter));
    mouse(&r, SDL_EVENT_MOUSE_BUTTON_DOWN, 0, .2);
    CHECK(offer(&r, (SDL_Event){.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_ESCAPE}}, .3));
    CHECK(!poll(&r, .31).active && r.out.action == GW_NONE);
}

static gw_platter_sample motor(int hz) {
    rig r = player(false);
    gw_platter_tune(&r.platter, 45, 5, 7);
    r.frame.playing = true;
    gw_platter_sample s = draw(&r, 0);
    near(s.velocity, SDL_PI_D * 1.5);
    near(s.lift, 0);
    r.frame.playing = false;
    draw(&r, 0);
    for (int i = 1; i <= hz / 5; ++i) {
        s = draw(&r, (double)i / hz);
    }
    CHECK(s.velocity > 0 && s.velocity < SDL_PI_D * 1.5 && s.lift > 0 && s.lift < 1);
    gw_platter_sample rest = draw(&r, 3);
    near(rest.lift, 1);
    near(rest.velocity, 0);
    CHECK(!gw_platter_needs_frame(&r.platter));
    r.frame.playing = true;
    draw(&r, 3);
    CHECK(draw(&r, 3.1).velocity > 0);
    r.reduced = true;
    CHECK(draw(&r, 5).angle == 0 && !gw_platter_needs_frame(&r.platter));
    return s;
}

int main(void) {
    click_and_drag();
    moving_track();
    regrab();
    touch();
    cancel();
    gw_platter_sample slow = motor(30);
    gw_platter_sample fast = motor(240);
    near(slow.angle, fast.angle);
    near(slow.velocity, fast.velocity);
    near(slow.lift, fast.lift);
    near(coast(30, 7), coast(240, 7));
    CHECK(coast(60, 3) > coast(60, 18));
    puts("Groove platter passed");
    return 0;
}
