#include "scene.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static int checks;
static int wrong;

static void size(int w, int h, gw_style style, int count, bool like) {
    gw_frame f = {.connected = true,
                  .playing = true,
                  .can_move = true,
                  .can_volume = true,
                  .can_seek = true,
                  .can_like = like,
                  .duration = 50,
                  .elapsed = 45,
                  .epoch = 10,
                  .revision = 2,
                  .count = count};
    for (int i = 0; i < count; ++i) {
        f.tracks[i].id[0] = (char)('a' + i);
    }
    gw_input in;
    gw_input_reset(&in);
    gw_intent out;
    gw_layout l;
    gw_layout_build(&l, &f, w, h, style, false);
    for (int i = 0; i < l.n; ++i) {
        const gw_control *c = &l.control[i];
        SDL_Event down = {.button = {.type = SDL_EVENT_MOUSE_BUTTON_DOWN,
                                     .button = SDL_BUTTON_LEFT,
                                     .x = c->rect.x + .5f * c->rect.w,
                                     .y = c->rect.y + .5f * c->rect.h}};
        SDL_Event up = down;
        up.type = SDL_EVENT_MOUSE_BUTTON_UP;
        gw_input_event(&in, &l, &f, &down, 1, 1, &out);
        assert(out.action == GW_NONE);
        gw_input_event(&in, &l, &f, &up, 1, 1, &out);
        ++checks;
        if (out.action != (c->enabled ? c->action : GW_NONE) || out.slot != c->slot ||
            (c->enabled && (c->action == GW_SEEK || c->action == GW_VOLUME) && fabs(out.value - .5) > 1.e-5)) {
            if (wrong++ < 10) {
                fprintf(stderr, "%dx%d style %d count %d like %d ctl %d %s expected %d(%d), got %d(%d) value %g\n", w,
                        h, style, count, like, i, c->name, c->action, c->slot, out.action, out.slot, out.value);
            }
        }
    }
    gw_input_reset(&in);
    for (int i = 0; i < l.n; ++i) {
        if (!l.control[i].enabled) {
            continue;
        }
        SDL_Event tab = {.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_TAB}};
        gw_input_event(&in, &l, &f, &tab, 1, 1, &out);
        ++checks;
        if (in.focus != i) {
            if (wrong++ < 10) {
                fprintf(stderr, "%dx%d style %d count %d like %d expected focus %d, got %d\n", w, h, style, count, like,
                        i, in.focus);
            }
        }
    }
    if (l.visible >= 2) {
        gw_input_reset(&in);
        SDL_Event down = {.button = {.type = SDL_EVENT_MOUSE_BUTTON_DOWN,
                                     .button = SDL_BUTTON_LEFT,
                                     .x = l.covers[0].x + .5f * l.covers[0].w,
                                     .y = l.covers[0].y + .5f * l.covers[0].h}};
        gw_input_event(&in, &l, &f, &down, 1, 1, &out);
        int j = l.visible - 1;
        SDL_Event up = {.button = {.type = SDL_EVENT_MOUSE_BUTTON_UP,
                                   .button = SDL_BUTTON_LEFT,
                                   .x = l.covers[j].x + .5f * l.covers[j].w,
                                   .y = l.covers[j].y + .5f * l.covers[j].h}};
        gw_input_event(&in, &l, &f, &up, 1, 1, &out);
        ++checks;
        if (out.action != GW_MOVE || out.slot != 1 || out.target != j + 1) {
            if (wrong++ < 10) {
                fprintf(stderr, "%dx%d style %d count %d expected move 1 to %d got %d %d %d\n", w, h, style, count,
                        j + 1, out.action, out.slot, out.target);
            }
        }
    }
}

int main(void) {
    const int dims[][2] = {{320, 568},   {412, 915},   {768, 1024},  {1280, 720},  {1920, 1080},
                           {1280, 1024}, {1024, 1024}, {3840, 2160}, {3440, 1440}, {1440, 3200},
                           {800, 480},   {300, 300},   {600, 550},   {1200, 920}};
    for (size_t i = 0; i < sizeof dims / sizeof dims[0]; ++i) {
        for (int s = 0; s < GW_STYLES; ++s) {
            for (int c = 0; c <= GW_TRACKS; ++c) {
                size(dims[i][0], dims[i][1], (gw_style)s, c, true);
                size(dims[i][0], dims[i][1], (gw_style)s, c, false);
            }
        }
    }
    printf("layout checks=%d wrong=%d\n", checks, wrong);
    return wrong > 0;
}
