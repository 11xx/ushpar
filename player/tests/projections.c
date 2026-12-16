#include "gw_snapshot.h"
#include "../scenarios/scene_data.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr)                                                                                                    \
    do {                                                                                                               \
        if (!(expr)) {                                                                                                 \
            fprintf(stderr, "projections:%d %s (%s)\n", __LINE__, #expr, SDL_GetError());                              \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

enum { TICKS = 8, BYTES = 208 * 120 * 4 };
static const gw_viewport a = {.placement = GW_INSET, .width = 208, .height = 120, .scale = 1, .visible = true};
static const gw_viewport b = {.placement = GW_DOCK, .width = 96, .height = 152, .scale = 1, .visible = true};
static uint8_t expected[2][TICKS][BYTES], pixels[BYTES];
static gw_viscous waves[TICKS];
static usp_palette palettes[TICKS];
static gw_sample trace[TICKS];
static gw_frame frames[TICKS];

static gw_frame track(void) {
    gw_frame f = gw_demo_sample(.25, 0, false, false);
    f.count = 1;
    f.tracks[0].width = f.tracks[0].height = 1;
    f.tracks[0].image_revision = 1;
    return f;
}

static gw_view *attach(gw_scene *s, gw_viewport p, gw_style style) {
    gw_view *v = gw_project(s, NULL, style, false, NULL);
    CHECK(v && gw_place(v, p) && !gw_submitted(v) && !gw_presented_generation(v));
    CHECK(!strcmp(gw_driver(v), "cpu"));
    return v;
}

static void tick(gw_scene *s, int i) {
    gw_frame f = track();
    gw_tick t = {.sequence = i + 1, .now_sec = i / 30., .owner = 42};
    f.elapsed += t.now_sec;
    f.bands[6] = .15f + i * .1f;
    f.bands[17] = .9f;
    uint8_t color[] = {i < 4 ? 24 : 186, 98, 208, 255};
    f.tracks[0].rgba = color;
    f.tracks[0].image_revision += i >= 4;
    CHECK(gw_scene_tick(s, t, &f));
    memset(color, 0, sizeof color);
    f.tracks[0].id[0] = 'X';
    CHECK(!gw_scene_tick(s, t, &f));
    if (i) {
        --t.sequence;
        CHECK(!gw_scene_tick(s, t, &f));
    }
    SDL_ClearError();
}

static void compare(gw_scene *s, int i, bool record) {
    gw_sample m;
    CHECK(gw_scene_sample(s, &m));
    CHECK(m.tick.sequence == (uint64_t)i + 1 && m.tick.owner == 42);
    CHECK(m.solver_steps == m.tick.sequence && m.history_count == m.tick.sequence);
    CHECK(m.frame->tracks[0].rgba == NULL && !strcmp(m.frame->tracks[0].id, "occurrence-0"));
    if (record) {
        trace[i] = m;
        waves[i] = *m.wave;
        palettes[i] = *m.palette;
        frames[i] = *m.frame;
        printf("tick=%d clock=%.6f elapsed=%.6f steps=%" PRIu64 " history=%zu art=%" PRIu64 " wave=%.7f angle=%.6f\n",
               i + 1, m.clock, m.frame->elapsed, m.solver_steps, m.history_count, m.art_revision,
               gw_viscous_sample(m.wave, .55f), m.angle);
    }
    CHECK(m.clock == trace[i].clock && m.art_revision == trace[i].art_revision);
    CHECK(m.angle == trace[i].angle && m.velocity == trace[i].velocity && m.lift == trace[i].lift);
    CHECK(!memcmp(m.wave, &waves[i], sizeof waves[i]));
    CHECK(!memcmp(m.palette, &palettes[i], sizeof palettes[i]));
    CHECK(m.frame->elapsed == frames[i].elapsed && !memcmp(m.frame->bands, frames[i].bands, sizeof frames[i].bands));
}

static void draw(gw_view *v, int index, int i, bool record) {
    gw_viewport p = index ? b : a;
    uint64_t n = gw_presented_generation(v);
    CHECK(gw_present(v, pixels) && gw_submitted(v) && gw_presented_generation(v) == n + 1);
    CHECK(gw_shown(v) && !gw_shown(v)->tracks[0].rgba);
    CHECK(gw_shown_tick(v) && gw_shown_tick(v)->sequence == (uint64_t)i + 1);
    gw_snapshot snap;
    CHECK(gw_last_snapshot(v, &snap) && snap.art_revision == trace[i].art_revision);
    CHECK(snap.clock == trace[i].clock && snap.atlas[0] == (i < 4 ? 24 : 186));
    if (index) {
        CHECK(snap.uniforms->params[120][0] == (float)trace[i].angle);
    }
    size_t bytes = (size_t)p.width * p.height * 4;
    if (record) {
        memcpy(expected[index][i], pixels, bytes);
    }
    CHECK(!memcmp(pixels, expected[index][i], bytes));
}

static void control(int index) {
    gw_scene *s = gw_scene_open(true);
    gw_view *v = attach(s, index ? b : a, index ? GW_GROOVE : GW_GLASS);
    CHECK(gw_motion_history(v, true));
    gw_view *solo = gw_open(NULL, index ? GW_GROOVE : GW_GLASS, false, true);
    gw_viewport p = index ? b : a;
    CHECK(solo && gw_motion_history(solo, true));
    for (int i = 0; i < TICKS; i++) {
        tick(s, i);
        compare(s, i, !index);
        draw(v, index, i, true);
        gw_frame f = frames[i];
        uint8_t color[] = {i < 4 ? 24 : 186, 98, 208, 255};
        f.tracks[0].rgba = color;
        CHECK(gw_draw(solo, &f, p.width, p.height, i / 30., pixels));
        CHECK(!memcmp(pixels, expected[index][i], (size_t)p.width * p.height * 4));
        compare(s, i, false);
    }
    gw_close(solo);
    gw_close(v);
    gw_scene_close(s);
}

static void order(const char *sequence) {
    gw_scene *s = gw_scene_open(true);
    gw_view *views[] = {attach(s, a, GW_GLASS), attach(s, b, GW_GROOVE)};
    CHECK(gw_motion_history(views[0], true) && gw_motion_history(views[1], true));
    for (int i = 0; i < TICKS; ++i) {
        gw_viewport pa = a, pb = b;
        pa.visible = i != 6;
        pb.visible = i != 5;
        CHECK(gw_place(views[0], pa) && gw_place(views[1], pb));
        tick(s, i);
        compare(s, i, false);
        for (const char *c = sequence; *c; ++c) {
            int j = *c != 'A';
            if ((!j && !pa.visible) || (j && (!pb.visible || i == 2))) {
                continue;
            }
            if (*c == '-') {
                gw_view *v = views[1];
                uint64_t n = gw_presented_generation(v);
                gw_layout previous = *gw_controls(v);
                CHECK(gw_stage(v, pixels) && !gw_shown(v));
                CHECK(!gw_scene_tick(s, (gw_tick){.sequence = 100}, &frames[i]));
                CHECK(gw_finish(v, false) && !gw_finish(v, true));
                gw_snapshot snap;
                gw_target hit;
                CHECK(!gw_submitted(v) && gw_art_waiting(v) && !gw_last_snapshot(v, &snap));
                CHECK(!gw_pick(v, 0, 0, &hit) && !gw_capture(v, pixels, b.width, b.height));
                CHECK(n == gw_presented_generation(v) && !memcmp(&previous, gw_controls(v), sizeof previous));
                CHECK(gw_submitted(views[0]) == pa.visible);
                SDL_ClearError();
            } else {
                draw(views[j], j, i, false);
            }
            compare(s, i, false);
        }
    }
    int first = sequence[0] == 'A';
    gw_close(views[first]);
    CHECK(gw_scene_demand(s));
    draw(views[!first], !first, TICKS - 1, false);
    gw_scene_close(s);
    gw_close(views[!first]);
    printf("%s matched single views\n", sequence);
}

static gw_intent event(gw_view *v, SDL_Event e) {
    gw_intent out;
    gw_event(v, NULL, &e, &out);
    return out;
}

static SDL_Event press(gw_view *v, bool touch) {
    gw_box r = gw_controls(v)->track;
    float x = r.x + .72f * r.w, y = r.y + .5f * r.h;
    SDL_Event e = {.button = {.type = SDL_EVENT_MOUSE_BUTTON_DOWN, .button = SDL_BUTTON_LEFT, .x = x, .y = y}};
    if (touch) {
        e = (SDL_Event){.tfinger = {.type = SDL_EVENT_FINGER_DOWN,
                                    .touchID = 8,
                                    .fingerID = 9,
                                    .x = x / gw_controls(v)->width,
                                    .y = y / gw_controls(v)->height}};
    }
    CHECK(event(v, e).action == GW_NONE && gw_selection(v)->held_action == GW_SEEK);
    e.type = touch ? SDL_EVENT_FINGER_UP : SDL_EVENT_MOUSE_BUTTON_UP;
    return e;
}

static void authority(void) {
    gw_scene *s = gw_scene_open(true);
    gw_view *v = attach(s, a, GW_GLASS), *other = attach(s, b, GW_GLASS);
    gw_frame f = track();
    uint8_t color[] = {32, 68, 123, 255};
    f.tracks[0].rgba = color;
    gw_tick t = {.sequence = 1, .now_sec = 5};
    CHECK(gw_motion_history(v, true));
    CHECK(gw_scene_tick(s, t, &f) && gw_present(v, NULL) && gw_present(other, NULL));
    gw_frame invalid = f;
    invalid.count = 2;
    invalid.tracks[1] = invalid.tracks[0];
    CHECK(!gw_scene_tick(s, (gw_tick){.sequence = 2}, &invalid));
    invalid.count = 1;
    invalid.tracks[0].id[0] = 0;
    CHECK(!gw_scene_tick(s, (gw_tick){.sequence = 2}, &invalid));
    CHECK(gw_shown_tick(v)->sequence == 1 && gw_shown_tick(other)->sequence == 1);
    SDL_ClearError();
    SDL_Event tab = {.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_TAB}};
    event(v, tab);
    gw_action action = gw_selection(v)->focus_action;
    CHECK(action != GW_NONE && gw_transfer_focus(v, other));
    CHECK(gw_selection(v)->focus < 0 && gw_selection(other)->focus_action == action);
    gw_viewport p = a;
    for (int i = 0; i < 8; i++) {
        SDL_Event release = press(v, i % 2);
        CHECK(gw_present(v, pixels) && gw_present(other, NULL));
        gw_snapshot x, y;
        CHECK(gw_last_snapshot(v, &x) && gw_last_snapshot(other, &y));
        CHECK(x.uniforms->params[GW_STATE][0] > .7f && y.uniforms->params[GW_STATE][0] == .25f);
        switch (i) {
        case 0:
            ++t.seek_generation;
            break;
        case 1:
            ++f.revision;
            break;
        case 2:
            ++f.epoch;
            color[0] = 55;
            break;
        case 3:
            strcpy(f.tracks[0].id, "different");
            break;
        case 4:
            ++t.owner;
            color[0] = 98;
            break;
        case 5:
            ++p.route;
            break;
        case 6:
            p.scale = 2;
            break;
        case 7:
            p.placement = GW_FOCUS_VIEW;
            break;
        }
        CHECK(gw_place(v, p));
        ++t.sequence;
        CHECK(gw_scene_tick(s, t, &f));
        CHECK(!gw_submitted(v) && gw_selection(v)->held < 0);
        CHECK(event(v, release).action == GW_NONE);
        CHECK(gw_present(v, NULL) && event(v, release).action == GW_NONE);
        CHECK(gw_last_snapshot(v, &x) && x.atlas[0] == color[0]);
        gw_sample m;
        CHECK(gw_scene_sample(s, &m) && m.tick.now_sec == 5);
        if (i == 0 || (i >= 2 && i <= 4)) {
            CHECK(m.history_count == 1 && gw_viscous_rest(m.wave));
        }
        p.scale = 1;
        CHECK(gw_place(v, p) && gw_present(v, NULL));
    }
    SDL_Event up = press(v, false);
    CHECK(event(v, up).action == GW_SEEK && event(v, up).action == GW_NONE);
    up = press(v, true);
    f.can_seek = false;
    ++t.sequence;
    CHECK(gw_scene_tick(s, t, &f) && event(v, up).action == GW_NONE);
    ++t.sequence;
    f.can_seek = true;
    CHECK(gw_scene_tick(s, t, &f) && gw_present(v, NULL) && gw_present(other, NULL));
    up = press(v, true);
    gw_close(v);
    CHECK(event(other, up).action == GW_NONE && gw_present(other, NULL));
    gw_close(other);
    gw_scene_close(s);
}

static void platter(void) {
    gw_scene *s = gw_scene_open(true);
    gw_view *v = attach(s, a, GW_GROOVE), *peer = attach(s, b, GW_GROOVE);
    gw_frame f = track();
    gw_tick t = {0};
    CHECK(gw_scene_tick(s, t, &f) && gw_present(v, NULL) && gw_present(peer, NULL));
    gw_box cover = gw_controls(v)->artwork;
    const double times[] = {0, .025, .05, .052};
    for (int i = 0; i < 4; i++) {
        t.sequence++;
        t.now_sec = times[i];
        CHECK(gw_scene_tick(s, t, &f));
        double angle = (.25 + .05 * (i < 3 ? i : 2)) * 2 * SDL_PI_D;
        float x = cover.x + cover.w * (.485 + .32 * cos(angle)), y = cover.y + cover.h * (.512 + .32 * sin(angle));
        SDL_Event e = {.button = {.type = i ? SDL_EVENT_MOUSE_BUTTON_UP : SDL_EVENT_MOUSE_BUTTON_DOWN,
                                  .button = SDL_BUTTON_LEFT,
                                  .x = x,
                                  .y = y}};
        if (i == 1 || i == 2) {
            e = (SDL_Event){.motion = {.type = SDL_EVENT_MOUSE_MOTION, .x = x, .y = y}};
        }
        CHECK(event(v, e).action == GW_NONE);
    }
    CHECK(gw_present(v, NULL) && gw_present(peer, NULL));
    gw_snapshot x, y;
    CHECK(gw_last_snapshot(v, &x) && gw_last_snapshot(peer, &y));
    CHECK(x.uniforms->params[GW_STATE][0] > .25f && y.uniforms->params[GW_STATE][0] == .25f);
    ++t.sequence;
    t.now_sec = 1.2;
    f.elapsed += 1.2;
    CHECK(gw_scene_tick(s, t, &f));
    gw_intent out;
    CHECK(!gw_advance(peer, NULL, &out) && gw_advance(v, NULL, &out) && out.action == GW_SEEK);
    CHECK(!gw_advance(v, NULL, &out) && out.action == GW_NONE);
    gw_close(peer);
    gw_close(v);
    gw_scene_close(s);
}

/* Isolated host with one renewable one-second analyzer lease. */
typedef struct host {
    int polls, until;
} host;
static bool observe(host *h, gw_scene *s, int ms) {
    if (gw_scene_demand(s)) {
        ++h->polls;
        h->until = ms + 1000;
    }
    return ms < h->until;
}

static void demand(void) {
    gw_scene *s = gw_scene_open(true);
    gw_view *v = attach(s, a, GW_GLASS), *other = attach(s, b, GW_AURORA);
    gw_set_time(v, 7);
    gw_freeze(other, true);
    tick(s, 0);
    CHECK(!gw_scene_demand(s) && gw_present(v, NULL) && gw_time(v) == 7);
    gw_freeze(v, false);
    gw_freeze(other, false);
    tick(s, 1);
    CHECK(gw_present(v, NULL) && gw_time(v) == 1. / 30.);
    host h = {0};
    CHECK(observe(&h, s, 0) && h.polls == 1);
    CHECK(gw_place(v, (gw_viewport){0}) && observe(&h, s, 100) && h.polls == 2);
    gw_select(other, GW_AURORA, true);
    CHECK(!gw_scene_demand(s));
    gw_select(other, GW_AURORA, false);
    CHECK(gw_place(other, (gw_viewport){0}) && !gw_scene_demand(s));
    CHECK(observe(&h, s, 1099) && !observe(&h, s, 1100) && h.polls == 2);
    printf("analysis polls=%d last=100ms expiry=%dms active=0\n", h.polls, h.until);
    gw_frame f = track();
    f.playing = false;
    CHECK(gw_place(v, a) && gw_scene_tick(s, (gw_tick){.sequence = 3}, &f) && !gw_scene_demand(s));
    gw_select(v, GW_GLASS, true);
    CHECK(gw_present(v, NULL) && !gw_animating(v) && !gw_art_waiting(v));
    gw_box box = gw_controls(v)->control[0].rect;
    SDL_Event motion = {.motion = {.type = SDL_EVENT_MOUSE_MOTION, .x = box.x + box.w * .4f, .y = box.y + box.h * .5f}};
    gw_intent out;
    CHECK(gw_event(v, NULL, &motion, &out));
    CHECK(gw_present(v, NULL));
    uint64_t generation = gw_presented_generation(v);
    for (int i = 0; i < 360; i++) {
        motion.motion.x = box.x + box.w * (.4f + (i % 30) * .01f);
        CHECK(!gw_event(v, NULL, &motion, &out) && out.action == GW_NONE);
    }
    CHECK(gw_presented_generation(v) == generation);
    gw_close(v);
    gw_close(other);
    gw_scene_close(s);
}

static void artwork(void) {
    gw_scene *s = gw_scene_open(false);
    gw_view *v = attach(s, a, GW_GLASS), *other = attach(s, b, GW_GLASS);
    gw_frame f = track();
    f.tracks[0].image_revision = 0;
    gw_tick t = {0};
    CHECK(gw_scene_tick(s, t, &f) && gw_art_waiting(v));
    gw_snapshot x, y;
    CHECK(gw_present(v, NULL) && gw_last_snapshot(v, &x));
    uint64_t start = SDL_GetTicks();
    gw_sample sample;
    do {
        SDL_Delay(10);
        CHECK(SDL_GetTicks() - start < 10000);
        CHECK(gw_present(other, NULL) && gw_last_snapshot(other, &y) && x.art_revision == y.art_revision &&
              x.atlas == y.atlas);
        ++t.sequence;
        CHECK(gw_scene_tick(s, t, &f) && gw_scene_sample(s, &sample));
    } while (sample.art_revision == x.art_revision);
    CHECK(gw_art_waiting(v) && gw_art_waiting(other));
    CHECK(!gw_last_snapshot(other, &y) && !gw_capture(other, pixels, b.width, b.height));
    CHECK(gw_present(other, NULL) && gw_last_snapshot(other, &y) && y.art_revision > x.art_revision);
    CHECK(gw_present(v, NULL) && gw_last_snapshot(v, &x) && x.art_revision == y.art_revision);
    CHECK(!gw_art_waiting(v) && !gw_art_waiting(other));
    gw_close(v);
    gw_close(other);
    gw_scene_close(s);
}

static void inspect(void) {
    gw_scene *s = gw_scene_open(true);
    gw_view *v = attach(s, a, GW_GLASS), *other = attach(s, b, GW_GLASS);
    CHECK(gw_motion_history(v, true) && gw_motion_history(other, true));
    gw_uniforms early = {0};
    gw_snapshot snap;
    for (int i = 0; i < 4; i++) {
        tick(s, i);
        draw(v, 0, i, false);
        if (i == 1) {
            CHECK(gw_last_snapshot(v, &snap));
            early = *snap.uniforms;
        }
    }
    gw_set_time(v, trace[1].clock);
    CHECK(gw_present(v, pixels) && gw_last_snapshot(v, &snap));
    CHECK(!memcmp(early.fins, snap.uniforms->fins, sizeof early.fins));
    CHECK(gw_shown(v)->elapsed == frames[3].elapsed);
    CHECK(gw_scene_demand(s));
    for (int i = 4; i < TICKS; i++) {
        tick(s, i);
        CHECK(gw_present(other, NULL) && gw_present(v, NULL));
        CHECK(gw_time(v) == trace[1].clock && gw_time(other) == trace[i].clock);
        compare(s, i, false);
    }
    gw_freeze(v, false);
    CHECK(gw_motion_history(v, false));
    draw(v, 0, TICKS - 1, false);
    compare(s, TICKS - 1, false);
    gw_layout old = *gw_controls(other);
    uint64_t generation = gw_presented_generation(other);
    CHECK(gw_place(other, a) && gw_stage(other, pixels));
    CHECK(gw_finish(other, false) && !memcmp(&old, gw_controls(other), sizeof old));
    CHECK(gw_presented_generation(other) == generation && !gw_shown_tick(other));
    CHECK(gw_stage(other, pixels) && gw_finish(other, true));
    CHECK(gw_controls(other)->width == a.width && gw_presented_generation(other) == generation + 1);
    CHECK(!memcmp(pixels, expected[0][TICKS - 1], BYTES));
    gw_close(v);
    gw_close(other);
    gw_scene_close(s);
}

int main(void) {
    CHECK(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE) && SDL_Init(SDL_INIT_VIDEO));
    control(0);
    control(1);
    order("AB");
    order("BA");
    order("AAB");
    order("A-B");
    authority();
    platter();
    demand();
    artwork();
    inspect();
    SDL_Quit();
    puts("Projection clocks, pixels, gestures, artwork, demand and idle checks passed");
}
