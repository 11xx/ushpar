#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ushpar/compiler.h>

#include "gw_program.h"

static void check(bool ok, const char *what, int line) {
    if (!ok) {
        fprintf(stderr, "occlusion:%d %s\n", line, what);
        exit(EXIT_FAILURE);
    }
}

#define CHECK(expr) check(!!(expr), #expr, __LINE__)

enum { WIDTH = 640, HEIGHT = 360 };

typedef struct fixture {
    gw_view *view;
    gw_frame frame;
    uint8_t *rgba;
    double time;
} fixture;

static void draw(fixture *f) {
    f->time += .016;
    CHECK(gw_draw(f->view, &f->frame, WIDTH, HEIGHT, f->time, f->rgba));
    CHECK(!gw_fault(f->view));
}

static void stack(fixture *f, float x, float y) {
    char source[16384];
    FILE *file = fopen("../examples/loupe.ush", "rb");
    CHECK(file);
    size_t n = fread(source, 1, sizeof source, file);
    CHECK(n && feof(file) && !fclose(file));
    const char *names[] = {"lower", "upper"};
    for (size_t i = 0; i < 2; i++) {
        int len =
            snprintf(source + n, sizeof source - n,
                     "\nsite %s knob\n  param angle .4 0 1\n  bind cx = %.4f\n  bind cy = %.4f\n  bind size = 70\n",
                     names[i], x, y);
        CHECK(len > 0 && (size_t)len < sizeof source - n);
        n += (size_t)len;
    }
    size_t count;
    const usp_signal *specs = gw_signals(&count);
    gw_program *p = malloc(sizeof *p);
    CHECK(p && usp_compile(source, n, specs, count, p, NULL, NULL));
    CHECK(gw_activate(f->view, p, NULL));
    free(p);
    gw_cancel_input(f->view);
    CHECK(gw_adjust(f->view, "upper", .4));
    draw(f);
}

static gw_intent event(fixture *f, SDL_Event e) {
    gw_intent out;
    gw_event(f->view, &f->frame, &e, &out);
    return out;
}

static gw_action wheel(fixture *f, float x, float y) {
    return event(f, (SDL_Event){.wheel = {.type = SDL_EVENT_MOUSE_WHEEL, .mouse_x = x, .mouse_y = y, .y = 1}}).action;
}

static void expect(fixture *f, float x, float y, const char *site, gw_action action) {
    gw_target hit;
    CHECK(gw_pick(f->view, x, y, &hit));
    CHECK(!strcmp(gw_target_site(&hit), site));
    SDL_Event e = {.button = {.type = SDL_EVENT_MOUSE_BUTTON_DOWN, .button = SDL_BUTTON_LEFT, .x = x, .y = y}};
    CHECK(event(f, e).action == GW_NONE);
    const gw_input *in = gw_selection(f->view);
    CHECK(in->held_action == action);
    if (action == GW_ADJUST) {
        CHECK(!strcmp(in->focus_id, site));
    }
    e.type = SDL_EVENT_MOUSE_BUTTON_UP;
    CHECK(event(f, e).action == (action == GW_ADJUST ? GW_NONE : action));
}

static void angle(fixture *f, float value) {
    const gw_layout *l = gw_controls(f->view);
    const gw_program *p = gw_active(f->view);
    int upper = usp_find_site(p, "upper");
    int lower = usp_find_site(p, "lower");
    CHECK(upper >= 0 && lower >= 0);
    CHECK(fabsf(l->adjustments[upper] - value) < .00001f);
    CHECK(fabsf(l->adjustments[lower] - .4f) < .00001f);
}

static void play(fixture *f) {
    gw_box b = gw_controls(f->view)->dial;
    float x = b.x + b.w / 2, y = b.y + b.h / 2;
    stack(f, x, y);
    gw_target pin;
    CHECK(gw_site_target(f->view, "upper", &pin));
    expect(f, x, y, "play", GW_TOGGLE);
    CHECK(wheel(f, x, y) == GW_VOLUME);
    angle(f, .4f);
    f->frame.connected = false;
    draw(f);
    expect(f, x, y, "play", GW_NONE);
    CHECK(wheel(f, x, y) == GW_NONE);
    angle(f, .4f);
    f->frame.connected = true;
    draw(f);
    /* An exposed knob remains reachable inside the corners of the orb's touch box. */
    float px = x + b.w * .44f, py = y + b.h * .44f;
    expect(f, px, py, "upper", GW_ADJUST);
    CHECK(wheel(f, px, py) == GW_NONE);
    angle(f, .45f);
    draw(f);
    CHECK(gw_resolve(f->view, pin.id, &pin) && !strcmp(gw_target_site(&pin), "upper"));
    gw_cancel_input(f->view);
    event(f, (SDL_Event){.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_TAB, .mod = SDL_KMOD_SHIFT}});
    CHECK(!strcmp(gw_selection(f->view)->focus_id, "upper"));
    CHECK(event(f, (SDL_Event){.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_UP}}).action == GW_NONE);
    angle(f, .5f);
}

static void transport(fixture *f) {
    const gw_layout *l = gw_controls(f->view);
    gw_target previous;
    CHECK(gw_site_target(f->view, "transport", &previous));
    gw_box b = previous.box;
    float x = b.x + b.w / 2, y = b.y + b.h / 2;
    stack(f, x, y);
    expect(f, x, y, "transport", GW_PREVIOUS);
    CHECK(b.w / 2 > 21 * l->scale);
    expect(f, x + 21 * l->scale, y, "upper", GW_ADJUST);
}

static void footer(fixture *f) {
    const gw_layout *l = gw_controls(f->view);
    CHECK(l->carousel && l->visible >= 3);
    float x = l->footer.x + 50, y = l->footer.y + l->footer.h / 2;
    stack(f, x, y);
    CHECK(x < l->cards[0].x);
    float before = l->cards[0].x;
    expect(f, x, y, "upper", GW_ADJUST);
    CHECK(wheel(f, x, y) == GW_NONE);
    draw(f);
    angle(f, .45f);
    CHECK(before == l->cards[0].x);
    CHECK(wheel(f, WIDTH / 2, y) == GW_NONE);
    draw(f);
    CHECK(before != l->cards[0].x);
    gw_box b = l->covers[0];
    x = b.x + b.w / 2;
    y = b.y + b.h / 2;
    stack(f, x, y);
    expect(f, x, y, "queue", GW_PLAY);
}

static void platter(fixture *f) {
    gw_box b = gw_controls(f->view)->artwork;
    float x = b.x + b.w * .79f, y = b.y + b.h * .5f;
    stack(f, x, y);
    expect(f, x, y, "upper", GW_ADJUST);
    SDL_Event e = {
        .tfinger = {.type = SDL_EVENT_FINGER_DOWN, .touchID = 1, .fingerID = 2, .x = x / WIDTH, .y = y / HEIGHT}};
    CHECK(event(f, e).action == GW_NONE);
    CHECK(gw_selection(f->view)->held_action == GW_ADJUST);
    e.type = SDL_EVENT_FINGER_UP;
    e.tfinger.x += 10.f / WIDTH;
    CHECK(event(f, e).action == GW_NONE);
    angle(f, .4f + 10 / (160 * gw_controls(f->view)->scale));
}

static void rails(fixture *f) {
    const gw_layout *l = gw_controls(f->view);
    gw_box b = l->volume;
    float x = b.x + f->frame.volume * b.w, y = b.y + b.h / 2;
    stack(f, x, y);
    /* The host can publish a new value between display and the press. */
    f->frame.volume = 1;
    expect(f, x, y + 7 * l->scale, "volume", GW_VOLUME);
    draw(f);
    expect(f, x, y + 7 * l->scale, "upper", GW_ADJUST);
    b = l->track;
    x = b.x + b.w / 2;
    y = b.y + b.h / 2;
    stack(f, x, y);
    expect(f, x, y, "timeline", GW_SEEK);
    expect(f, x, y + 15 * l->scale, "upper", GW_ADJUST);
}

int main(void) {
    CHECK(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE));
    CHECK(SDL_Init(SDL_INIT_VIDEO));
    fixture f = {
        .view = gw_open(NULL, GW_GROOVE, true, true),
        .rgba = malloc(WIDTH * HEIGHT * 4),
        .frame =
            {
                .count = 4,
                .tracks = {{.id = "a"}, {.id = "b"}, {.id = "c"}, {.id = "d"}},
                .connected = true,
                .duration = 120,
                .elapsed = 30,
                .can_seek = true,
                .can_volume = true,
                .volume = .5f,
            },
    };
    CHECK(f.view && f.rgba);
    stack(&f, 100, 120);
    play(&f);
    transport(&f);
    footer(&f);
    platter(&f);
    rails(&f);
    gw_close(f.view);
    free(f.rgba);
    SDL_Quit();
    puts("Player input and pin picking agree on overlapping controls");
}
