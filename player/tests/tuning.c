#include "tuning.h"
#include "gw_snapshot.h"
#include <math.h>
#include "../scenarios/scene_data.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr)                                                                                                    \
    do {                                                                                                               \
        if (!(expr)) {                                                                                                 \
            fprintf(stderr, "tuning:%d %s (%s)\n", __LINE__, #expr, SDL_GetError());                                   \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)
enum { W = 800, H = 450, BYTES = W * H * 4 };
static uint8_t before[BYTES], after[BYTES], layer[BYTES];
static gw_target pick(gw_view *v, gw_box b, gw_kind kind) {
    gw_target t;
    CHECK(gw_pick(v, b.x + b.w * .5f, b.y + b.h * .5f, &t));
    CHECK(t.kind == kind);
    return t;
}
static void frame(gw_view *v, gw_frame *f, double time, uint8_t *dest) {
    CHECK(gw_draw(v, f, W, H, time, dest));
}
static void mounted_light(gw_view *v, gw_frame *f) {
    gw_select(v, GW_GROOVE, true);
    frame(v, f, 2.1, before);
    const gw_layout *l = gw_controls(v);
    gw_target dial;
    CHECK(gw_site_target(v, "studio_light", &dial));
    CHECK(!strcmp(gw_target_site(&dial), "studio_light"));
    const float cx = dial.box.x + dial.box.w / 2;
    const float cy = dial.box.y + dial.box.h / 2;
    CHECK(fabsf(cx - l->artwork.x - .106f * l->artwork.w) < .01f);
    CHECK(fabsf(cy - l->artwork.y - .894f * l->artwork.h) < .01f);
    gw_snapshot previous;
    CHECK(gw_last_snapshot(v, &previous) && fabsf(previous.uniforms->params[124][0]) < .0001f);
    SDL_Event wheel = {.wheel = {.type = SDL_EVENT_MOUSE_WHEEL, .mouse_x = cx, .mouse_y = cy, .y = 4.f}};
    gw_intent command;
    CHECK(gw_event(v, f, &wheel, &command) && command.action == GW_NONE);
    CHECK(!gw_last_snapshot(v, &previous));
    frame(v, f, 2.2, after);
    CHECK(memcmp(before, after, BYTES));
    CHECK(gw_last_snapshot(v, &previous));
    CHECK(fabsf(previous.uniforms->params[124][0] - (float)(SDL_PI_D / 3)) < .0001f);
    gw_program *turned = malloc(sizeof *turned);
    CHECK(turned);
    *turned = *gw_active(v);
    int cover = usp_find_site(turned, "cover");
    int turn = usp_find_param(turned, cover, "turn");
    CHECK(turn >= 0);
    turned->params[turn].value = 90;
    CHECK(gw_activate(v, turned, NULL));
    free(turned);
    frame(v, f, 2.3, after);
    gw_target next;
    CHECK(gw_resolve(v, dial.id, &next));
    CHECK(fabsf(next.box.y + next.box.h / 2 - l->artwork.y - .106f * l->artwork.h) < .01f);
    gw_target picked = pick(v, next.box, GW_BEAD);
    CHECK(picked.id == dial.id);
    CHECK(gw_last_snapshot(v, &previous));
    CHECK(fabsf(previous.uniforms->params[124][0] - (float)(SDL_PI_D / 3)) < .0001f);
}

static void deck_trim(gw_view *v, gw_frame *f) {
    gw_program *p = malloc(sizeof *p);
    CHECK(p);
    *p = *gw_builtin(GW_GROOVE);
    int cover = usp_find_site(p, "cover");
    int edge = usp_find_param(p, cover, "edge");
    CHECK(edge >= 0);
    gw_freeze(v, true);
    for (int i = 0; i < 3; ++i) {
        p->params[edge].value = i == 1 ? 2 : 0;
        CHECK(gw_activate(v, p, NULL));
        frame(v, f, 2.4, i == 0 ? before : i == 1 ? after : layer);
    }
    CHECK(!memcmp(before, layer, BYTES));
    gw_box box = gw_controls(v)->artwork;
    size_t changed = 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            size_t offset = (size_t)(y * W + x) * 4;
            if (memcmp(before + offset, after + offset, 4)) {
                CHECK(x >= box.x - 1 && x < box.x + box.w + 1);
                CHECK(y >= box.y - 1 && y < box.y + box.h + 1);
                ++changed;
            }
        }
    }
    CHECK(changed > 100);
    int bead = usp_find_param(p, usp_find_site(p, "volume"), "edge");
    CHECK(bead >= 0);
    p->params[bead].value = 0;
    CHECK(gw_activate(v, p, NULL));
    frame(v, f, 2.4, after);
    box = gw_controls(v)->volume;
    changed = 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            size_t offset = (size_t)(y * W + x) * 4;
            if (memcmp(before + offset, after + offset, 4)) {
                CHECK(x >= box.x - 24 && x < box.x + box.w + 24);
                CHECK(y >= box.y - 24 && y < box.y + box.h + 24);
                ++changed;
            }
        }
    }
    CHECK(changed > 5);
    free(p);
}

int main(int argc, char **argv) {
    bool cpu = argc == 1;
    (void)argv;
    CHECK(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "offscreen", SDL_HINT_OVERRIDE));
    CHECK(SDL_Init(SDL_INIT_VIDEO));
    gw_view *v = gw_open(NULL, GW_GLASS, false, cpu);
    CHECK(v && (cpu || strcmp(gw_driver(v), "vulkan") == 0));
    gw_frame f = gw_demo_sample(.38, 0, true, false);
    gw_material m = GW_DEFAULT_MATERIAL;
    gw_target t;
    CHECK(!gw_pick(v, 1, 1, &t) && !gw_capture(v, before, W, H));
    frame(v, &f, 1, before);
    const gw_layout *l = gw_controls(v);
    gw_target orb = pick(v, l->dial, GW_ORB);
    gw_target sleeve = pick(v, l->covers[0], GW_COVER);
    pick(v, l->volume, GW_BEAD);
    CHECK(gw_pick(v, l->track.x + .38f * l->track.w, l->line, &t) && t.kind == GW_CRYSTAL);
    CHECK(gw_pick(v, 4, l->dial.y, &t) && t.kind == GW_WATER);
    gw_tune(v, &m, true);
    frame(v, &f, 1.2, after);
    CHECK(!memcmp(before, after, BYTES));
    memset(layer, 255, sizeof layer);
    gw_overlay(v, layer, W, H, 1);
    frame(v, &f, 1.3, after);
    CHECK(!memcmp(layer, after, BYTES));
    CHECK(!gw_capture(v, after, W - 1, H) && gw_capture(v, after, W, H));
    CHECK(!memcmp(before, after, BYTES));
    frame(v, &f, 1.4, after);
    CHECK(!memcmp(before, after, BYTES));
    m.water = 0;
    gw_tune(v, &m, true);
    frame(v, &f, 1.6, after);
    CHECK(memcmp(before, after, BYTES));
    CHECK(!memcmp(before, after, (size_t)W * 4 * H / 5));
    gw_tune(v, NULL, true);
    frame(v, &f, 1.7, after);
    CHECK(!memcmp(before, after, BYTES));
    /* An editor can take input between press and first draw, or between
     * press and release. Neither ordering may fire the transport. */
    SDL_Event e = {.button = {.type = SDL_EVENT_MOUSE_BUTTON_DOWN,
                              .button = SDL_BUTTON_LEFT,
                              .x = orb.box.x + .5f * orb.box.w,
                              .y = orb.box.y + .5f * orb.box.h}};
    gw_intent intent;
    CHECK(gw_event(v, &f, &e, &intent) && intent.action == GW_NONE);
    gw_cancel_input(v);
    frame(v, &f, 1.71, after);
    CHECK(!memcmp(before, after, BYTES));
    CHECK(gw_event(v, &f, &e, &intent) && intent.action == GW_NONE);
    frame(v, &f, 1.75, after);
    CHECK(memcmp(before, after, BYTES));
    gw_cancel_input(v);
    e.type = SDL_EVENT_MOUSE_BUTTON_UP;
    (void)gw_event(v, &f, &e, &intent);
    CHECK(intent.action == GW_NONE);
    frame(v, &f, 1.78, after);
    CHECK(!memcmp(before, after, BYTES));
    gw_track a = f.tracks[1];
    f.tracks[1] = f.tracks[2];
    f.tracks[2] = a;
    frame(v, &f, 1.8, after);
    CHECK(gw_resolve(v, sleeve.id, &t) && t.box.x == l->cards[1].x);
    f.count = 2;
    frame(v, &f, 1.9, after);
    CHECK(!gw_resolve(v, sleeve.id, &t));
    CHECK(gw_resolve(v, orb.id, &t));
    gw_select(v, GW_SLEEVE, false);
    frame(v, &f, 2, after);
    CHECK(gw_pick(v, 4, l->dial.y, &t) && t.kind != GW_WATER);
    mounted_light(v, &f);
    deck_trim(v, &f);
    gw_close(v);
    SDL_Quit();
    printf("Material edits, freeze, clean capture and occurrence pins passed (%s)\n", cpu ? "software" : "Vulkan");
}
