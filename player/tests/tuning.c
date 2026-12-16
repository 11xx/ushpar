#include "tuning.h"
#include "gw_snapshot.h"
#include "gw_source.h"
#include <ushpar/compiler.h>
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

static void optics_labels_and_focus(gw_view *v, gw_frame *f, bool cpu) {
    static const char src[] = "ushpar 1 player optics_check\n"
                              "title OpticsCheck\n"
                              "version 1\n"
                              "require transport\n"
                              "site scene glasswave\n"
                              "  param motion 0 0 2\n"
                              "  param light_yaw -25 -180 180\n"
                              "  param light_elev 40 2 88\n"
                              "  param highlight_gain 1.2 0 2\n"
                              "  param env_parallax 0.6 0 1\n"
                              "  param art_present 1 0 1\n"
                              "  bind key = warm\n"
                              "  bind fill = cool\n"
                              "site water pool\n"
                              "  param surface_mode 1 0 1\n"
                              "  param waterline 0.44 0.1 0.9\n"
                              "  param depth 1.3 0.05 4\n"
                              "  param meniscus 1.1 0 2\n"
                              "  param caustic_min 0.48 0 1\n"
                              "  param caustic_max 0.72 0 1\n"
                              "  param caustic_gain 1.3 0 2\n"
                              "site wave fins\n"
                              "site lens crystal\n"
                              "  param ior 1.50 1 1.8\n"
                              "  param dispersion 0.9 0 2\n"
                              "  param env_reflect 1.1 0 2\n"
                              "site play sphere\n"
                              "site cover print\n"
                              "site volume bead\n"
                              "site title text\n"
                              "site byline text\n"
                              "site timeline ruler\n"
                              "site queue strip\n"
                              "site backdrop haze\n"
                              "site transport controls\n";
    size_t sig_count = 0;
    const usp_signal *sigs = gw_signals(&sig_count);
    usp_error err = {0};
    gw_program *prog = malloc(sizeof *prog);
    CHECK(prog);
    CHECK(usp_compile(src, sizeof src - 1, sigs, sig_count, prog, NULL, &err) && gw_validate(prog, NULL, &err));
    gw_freeze(v, false);
    CHECK(gw_activate(v, prog, &err));

    /* Render silent waterline frame with real labels; verify authored flag & sharp label contrast. */
    gw_frame f_sil = *f;
    memset(f_sil.bands, 0, sizeof f_sil.bands);
    frame(v, &f_sil, 3.0, before);
    gw_snapshot snap;
    CHECK(gw_last_snapshot(v, &snap));
    CHECK(snap.uniforms->params[GW_ENV_LIGHT][3] == 1.0f);
    CHECK(fabsf(snap.uniforms->params[GW_WATER_SURFACE][0] - 1.0f) < 1e-4f);
    CHECK(fabsf(snap.uniforms->params[GW_WATER_CAUSTIC][0] - 0.48f) < 1e-4f);
    CHECK(fabsf(snap.uniforms->params[GW_WATER_CAUSTIC][1] - 0.72f) < 1e-4f);

    /* Title text inside hero box must remain high-contrast and legible against dark backdrop. */
    gw_box hero = gw_controls(v)->hero;
    int min_lum = 255, max_lum = 0;
    for (int y = (int)hero.y; y < (int)(hero.y + hero.h) && y < H; ++y) {
        for (int x = (int)hero.x; x < (int)(hero.x + hero.w) && x < W; ++x) {
            if (x < 0 || y < 0) {
                continue;
            }
            const uint8_t *p = before + ((size_t)y * (size_t)W + (size_t)x) * 4u;
            int lum = (int)(0.2126 * p[0] + 0.7152 * p[1] + 0.0722 * p[2]);
            if (lum < min_lum) {
                min_lum = lum;
            }
            if (lum > max_lum) {
                max_lum = lum;
            }
        }
    }
    CHECK(min_lum < 55 && max_lum > 180 && (max_lum - min_lum) > 130);

    /* Zero beat-driven lamp flash in waterline optics mode (sky above fins stays steady under percussion). */
    gw_frame f_perc = f_sil;
    for (int b = 0; b < GW_BANDS; ++b) {
        f_perc.bands[b] = 0.90f;
    }
    for (int step = 0; step < 6; ++step) {
        frame(v, &f_perc, 3.0 + (step + 1) / 60.0, after);
    }
    int sky_end = (int)fmaxf(1.0f, floorf(gw_controls(v)->wave.y) - 2.0f);
    gw_box art = gw_controls(v)->artwork;
    int max_sky_diff = 0;
    for (int y = 0; y < sky_end; ++y) {
        for (int x = 0; x < W; ++x) {
            if (x >= (int)art.x - 4 && x <= (int)(art.x + art.w) + 4) {
                continue;
            }
            size_t off = ((size_t)y * (size_t)W + (size_t)x) * 4u;
            for (int ch = 0; ch < 3; ++ch) {
                int d = abs((int)before[off + ch] - (int)after[off + ch]);
                if (d > max_sky_diff) {
                    max_sky_diff = d;
                }
            }
        }
    }
    CHECK(max_sky_diff <= (cpu ? 0 : 1));

    /* Keyboard focus outline renders crisply without disturbing hero title text. */
    SDL_Event tab = {.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_TAB}};
    gw_intent intent;
    CHECK(gw_event(v, &f_sil, &tab, &intent));
    frame(v, &f_sil, 3.5, layer);
    gw_snapshot snap_foc;
    CHECK(gw_last_snapshot(v, &snap_foc));
    const float *fb = snap_foc.uniforms->params[GW_FOCUS];
    CHECK(fb[2] > 4.0f && fb[3] > 4.0f);
    int f_peak = 0;
    for (int y = (int)fmaxf(0, fb[1] - 4); y < (int)fminf((float)H, fb[1] + fb[3] + 4); ++y) {
        for (int x = (int)fmaxf(0, fb[0] - 4); x < (int)fminf((float)W, fb[0] + fb[2] + 4); ++x) {
            size_t off = ((size_t)y * (size_t)W + (size_t)x) * 4u;
            int d = (int)layer[off] - (int)before[off];
            if (d > f_peak) {
                f_peak = d;
            }
        }
    }
    CHECK(f_peak > 60);

    /* Abstract dome fallback (art_present=0) remains crisp and restores legacy authored=0 on built-in design. */
    int ap = usp_find_param(prog, usp_find_site(prog, "scene"), "art_present");
    CHECK(ap >= 0);
    prog->params[ap].value = 0.0;
    CHECK(gw_activate(v, prog, &err));
    frame(v, &f_sil, 3.6, after);
    CHECK(gw_last_snapshot(v, &snap) && snap.uniforms->params[GW_ENV_HORIZON][3] == 0.0f);

    CHECK(gw_activate(v, gw_builtin(GW_GLASS), &err));
    frame(v, &f_sil, 3.7, after);
    CHECK(gw_last_snapshot(v, &snap) && snap.uniforms->params[GW_ENV_LIGHT][3] == 0.0f);
    free(prog);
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
    optics_labels_and_focus(v, &f, cpu);
    gw_close(v);
    SDL_Quit();
    printf("Material edits, freeze, clean capture and occurrence pins passed (%s)\n", cpu ? "software" : "Vulkan");
}
