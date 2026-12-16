#include "carousel.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "scene.h"

static void check(bool passed, const char *condition, int line) {
    if (!passed) {
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, line, condition);
        exit(EXIT_FAILURE);
    }
}

#define CHECK(condition) check((condition), #condition, __LINE__)

typedef struct rig {
    gw_frame f;
    gw_input in;
    gw_layout l;
    gw_carousel c;
    int width, height;
    bool reduced;
} rig;

static void draw(rig *r, double dt) {
    gw_layout_build(&r->l, &r->f, r->width, r->height, GW_GROOVE, r->reduced);
    r->l.carousel = true;
    gw_carousel_apply(&r->c, &r->l, &r->f, &r->in, dt, r->reduced);
    gw_input_validate(&r->in, &r->l, &r->f);
}

static rig player(int w, int h, int count) {
    rig r = {
        .f =
            {
                .count = count,
                .epoch = 1,
                .connected = true,
                .can_move = true,
            },
        .width = w,
        .height = h,
    };
    for (int i = 0; i < count; ++i) {
        r.f.tracks[i].id[0] = (char)('a' + i);
    }
    gw_input_reset(&r.in);
    draw(&r, 0);
    return r;
}

static SDL_Event wheel(const rig *r, float y) {
    return (SDL_Event){.wheel = {
                           .type = SDL_EVENT_MOUSE_WHEEL,
                           .y = y,
                           .mouse_x = (r->l.footer.x + 1) / 2,
                           .mouse_y = (r->l.footer.y + 1) / 1.5f,
                       }};
}

static bool offer(rig *r, SDL_Event e) {
    return gw_carousel_wheel(&r->c, &r->l, &r->f, &e, 2, 1.5f);
}

static bool same(gw_box a, gw_box b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static void check_geometry(const rig *r) {
    const gw_layout *l = &r->l;
    float last = l->footer.x;
    gw_uniforms u = {0};
    gw_carousel_uniforms(&r->c, &u);
    CHECK(u.params[162][0] == 1);
    for (int i = 0; i < l->visible; ++i) {
        gw_box card = l->cards[i];
        gw_box cover = l->covers[i];
        CHECK(card.x >= last - .001f && card.w > 80 * l->scale);
        CHECK(card.x + card.w <= l->footer.x + l->footer.w + .001f);
        last = card.x + card.w;
        CHECK(cover.w > 0 && cover.h > 0 && cover.x >= card.x && cover.x + cover.w <= last);
        CHECK(cover.y >= card.y && cover.y + cover.h <= card.y + card.h - 30 * l->scale);
        CHECK(fabsf(cover.x + .5f * cover.w - (card.x + .5f * card.w)) < .001f);
        float *p = u.params[157 + i];
        CHECK(fabsf(p[0]) <= .84f && p[0] * p[2] >= 0);
        CHECK(p[1] >= 0 && p[1] <= 1 && p[3] >= 0 && p[3] <= 1);
        CHECK(fabsf(cover.w / cover.h - cosf(p[0])) < 1e-5f);
        if (p[2] == 0) {
            CHECK(p[0] == 0 && p[1] == 0 && p[3] == 1);
            CHECK(fabsf(cover.x + .5f * cover.w - .5f * l->width) < .001f);
        }
        int matches = 0;
        for (int j = 0; j < l->n; ++j) {
            const gw_control *control = &l->control[j];
            if (control->action == GW_PLAY && control->slot == i + 1) {
                CHECK(same(control->rect, card));
                ++matches;
            }
        }
        CHECK(matches == 1);
    }
}

static void sweep(void) {
    const int sizes[][2] = {{320, 640}, {716, 1130}, {1080, 2160}, {1260, 941}, {1600, 900}, {3440, 1440}};
    for (size_t k = 0; k < sizeof sizes / sizeof *sizes; ++k) {
        for (int count = 0; count <= GW_TRACKS; ++count) {
            rig r = player(sizes[k][0], sizes[k][1], count);
            check_geometry(&r);
            for (int sign = -1; sign <= 1; sign += 2) {
                CHECK(offer(&r, wheel(&r, 10 * (float)sign)));
                for (int i = 0; i < 120; ++i) {
                    double previous = r.c.cursor.value;
                    draw(&r, 1. / 120);
                    CHECK((previous - r.c.cursor.value) * sign >= 0);
                    check_geometry(&r);
                }
                CHECK(!gw_carousel_moving(&r.c));
                if (r.l.visible > 0) {
                    int focused = sign > 0 ? 0 : r.l.visible - 1;
                    CHECK(r.c.cursor.value == focused);
                    for (int i = 0; i < r.l.visible; ++i) {
                        CHECK(i == focused || r.l.covers[i].h < r.l.covers[focused].h);
                    }
                }
            }
        }
    }
}

static void motion(void) {
    rig r = player(1600, 900, 6);
    SDL_Event e = wheel(&r, -1);
    e.wheel.mouse_y = 1;
    CHECK(!offer(&r, e));
    e = wheel(&r, NAN);
    CHECK(offer(&r, e) && !gw_carousel_moving(&r.c));
    for (int i = 0; i < 100; ++i) {
        CHECK(offer(&r, wheel(&r, .01f)));
    }
    CHECK(r.c.cursor.target == 1);
    CHECK(offer(&r, wheel(&r, -1)));
    e = wheel(&r, .25f);
    e.wheel.direction = SDL_MOUSEWHEEL_FLIPPED;
    for (int i = 0; i < 4; ++i) {
        CHECK(offer(&r, e));
    }
    CHECK(r.c.cursor.target == 3 && r.c.cursor.value == 2);
    draw(&r, 10);
    CHECK(r.c.cursor.value < 2.1 && r.c.cursor.velocity > 0);
    usp_spring spring = r.c.cursor;
    for (int i = 0; i < 100; ++i) {
        CHECK(offer(&r, wheel(&r, -1000)));
    }
    CHECK(r.c.cursor.target == 4 && r.c.cursor.velocity == spring.velocity && r.c.cursor.value == spring.value);
    e = wheel(&r, -.1f);
    e.wheel.x = -1;
    CHECK(offer(&r, e));
    CHECK(r.c.cursor.target == 3);
    rig half_frames = r;
    draw(&r, 1. / 60);
    draw(&half_frames, 1. / 120);
    draw(&half_frames, 1. / 120);
    CHECK(fabs(r.c.cursor.value - half_frames.c.cursor.value) < 1e-10);
    CHECK(fabs(r.c.cursor.velocity - half_frames.c.cursor.velocity) < 1e-10);
    spring = r.c.cursor;
    CHECK(offer(&r, wheel(&r, 2)));
    CHECK(r.c.cursor.target == 1 && r.c.cursor.velocity == spring.velocity && r.c.cursor.value == spring.value);
    draw(&r, .001);
    CHECK(r.c.cursor.value > spring.value && r.c.cursor.velocity < spring.velocity);
    CHECK(offer(&r, wheel(&r, -2)));
    r.reduced = true;
    draw(&r, 0);
    CHECK(r.c.cursor.value == 3 && r.c.cursor.velocity == 0 && !gw_carousel_moving(&r.c));
    memmove(&r.f.tracks[2], &r.f.tracks[1], 4 * sizeof r.f.tracks[0]);
    r.f.tracks[1].id[0] = 'z';
    ++r.f.revision;
    r.reduced = false;
    draw(&r, 0);
    CHECK(r.c.cursor.value == 4 && !strcmp(r.c.anchor, "e"));
    ++r.f.epoch;
    draw(&r, 0);
    CHECK(r.c.cursor.value == 2);
}

static gw_intent send(rig *r, SDL_Event e) {
    gw_intent out;
    CHECK(gw_input_event(&r->in, &r->l, &r->f, &e, 1, 1, &out));
    return out;
}

static SDL_Event button(gw_box b, SDL_EventType type) {
    return (SDL_Event){.button = {
                           .type = type,
                           .button = SDL_BUTTON_LEFT,
                           .x = b.x + .5f * b.w,
                           .y = b.y + .5f * b.h,
                       }};
}

static void frozen(const gw_layout *before, rig *r) {
    draw(r, .25);
    CHECK(!gw_carousel_moving(&r->c));
    for (int i = 0; i < r->l.visible; ++i) {
        CHECK(same(before->cards[i], r->l.cards[i]));
        CHECK(same(before->covers[i], r->l.covers[i]));
    }
}

static void interaction(void) {
    rig r = player(1600, 900, 6);
    CHECK(offer(&r, wheel(&r, -1)));
    draw(&r, .025);
    CHECK(gw_carousel_moving(&r.c));
    gw_layout before = r.l;
    gw_box source = before.covers[0];
    gw_box target = before.covers[4];
    CHECK(send(&r, button(source, SDL_EVENT_MOUSE_BUTTON_DOWN)).action == GW_NONE);
    frozen(&before, &r);
    gw_intent out = send(&r, button(source, SDL_EVENT_MOUSE_BUTTON_UP));
    CHECK(out.action == GW_PLAY && out.slot == 1);
    CHECK(send(&r, button(source, SDL_EVENT_MOUSE_BUTTON_DOWN)).action == GW_NONE);
    SDL_Event move = {.motion = {
                          .type = SDL_EVENT_MOUSE_MOTION,
                          .x = target.x + .5f * target.w,
                          .y = target.y + .5f * target.h,
                      }};
    CHECK(send(&r, move).action == GW_NONE && r.in.drag);
    frozen(&before, &r);
    out = send(&r, button(target, SDL_EVENT_MOUSE_BUTTON_UP));
    CHECK(out.action == GW_MOVE && out.slot == 1 && out.target == 5);
    SDL_Event tab = {.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_TAB}};
    CHECK(send(&r, tab).action == GW_NONE);
    draw(&r, .02);
    CHECK(r.c.cursor.target == 1 && gw_carousel_moving(&r.c));
    before = r.l;
    SDL_Event shift = {.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_RIGHT, .mod = SDL_KMOD_SHIFT}};
    out = send(&r, shift);
    CHECK(out.action == GW_MOVE && out.slot == 2 && out.target == 3);
    r.f.queue_pending = true;
    frozen(&before, &r);
    r.f.queue_pending = false;
    gw_track first = r.f.tracks[2];
    r.f.tracks[2] = r.f.tracks[3];
    r.f.tracks[3] = first;
    ++r.f.revision;
    draw(&r, .02);
    CHECK(r.in.focus_slot == 3 && r.c.cursor.target == 2);
    CHECK(send(&r, button(r.l.covers[0], SDL_EVENT_MOUSE_BUTTON_DOWN)).action == GW_NONE);
    CHECK(r.in.held >= 0);
    ++r.f.revision;
    draw(&r, .02);
    CHECK(r.in.held == -1);
    SDL_Event release = button(r.l.covers[0], SDL_EVENT_MOUSE_BUTTON_UP);
    gw_input_event(&r.in, &r.l, &r.f, &release, 1, 1, &out);
    CHECK(out.action == GW_NONE);
}

int main(void) {
    sweep();
    motion();
    interaction();
    puts("carousel geometry, continuity, identity, held input and reorder passed");
    return 0;
}
