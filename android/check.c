#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "art.h"
#include "demo.h"
#include "gw_program.h"
#include "offscreen.h"

static gw_box find(const demo *d, gw_action action) {
    for (int i = 0; i < d->layout.n; i++) {
        if (d->layout.control[i].action == action) {
            return d->layout.control[i].rect;
        }
    }
    abort();
}

static gw_action pointer(demo *d, int event, int id, gw_box box, float fraction) {
    SDL_Event e = {.type = event};
    float x = box.x + fraction * box.w;
    float y = box.y + .5f * box.h;
    if (event == SDL_EVENT_MOUSE_MOTION) {
        e.motion.x = x;
        e.motion.y = y;
        e.motion.which = (SDL_MouseID)id;
    } else {
        e.button.button = SDL_BUTTON_LEFT;
        e.button.which = (SDL_MouseID)id;
        e.button.x = x;
        e.button.y = y;
    }
    return demo_touch(d, &e);
}

static void controls(int width, int height, float density, gw_style style) {
    demo d;
    demo_init(&d);
    d.style = style;
    demo_layout(&d, width, height, density, false);
    gw_layout *l = &d.layout;
    assert(l->visible > 1);
    for (int i = 0; i < l->n; i++) {
        const gw_control *c = l->control + i;
        gw_box b = c->rect;
        if (c->action == GW_ADJUST) {
            assert(style == GW_GROOVE && c->enabled && !strcmp(c->name, "Studio light"));
            gw_uniforms scene;
            demo_capture(&d, NULL, &scene);
            gw_box wheel = {.x = scene.params[149][0], .y = scene.params[149][1]};
            pointer(&d, SDL_EVENT_MOUSE_BUTTON_DOWN, 1, wheel, 0);
            assert(d.input.held == i && !d.vinyl.active);
            pointer(&d, SDL_EVENT_MOUSE_BUTTON_UP, 1, wheel, 0);
            assert(d.input.held == -1 && !d.vinyl.active && d.frame.playing);
        }
        assert(b.w >= 47.99f * density && b.h >= 47.99f * density);
        for (int j = 0; j < i; j++) {
            gw_box a = l->control[j].rect;
            assert(a.x + a.w <= b.x + .001f || a.y + a.h <= b.y + .001f || b.x + b.w <= a.x + .001f ||
                   b.y + b.h <= a.y + .001f);
        }
        assert(b.x >= -.001f && b.y >= -.001f && b.x + b.w <= (float)width + .001f &&
               b.y + b.h <= (float)height + .001f);
        pointer(&d, SDL_EVENT_MOUSE_BUTTON_DOWN, 1, b, .5f);
        assert(d.input.held == i);
        demo_touch(&d, &(SDL_Event){.type = SDL_EVENT_WINDOW_FOCUS_LOST});
        assert(d.input.held == -1);
    }
    for (int i = 0; i < 2; i++) {
        gw_action action = i ? GW_VOLUME : GW_SEEK;
        gw_box rail = i ? l->volume : l->track;
        pointer(&d, SDL_EVENT_MOUSE_BUTTON_DOWN, 1, rail, .3f);
        pointer(&d, SDL_EVENT_MOUSE_MOTION, 1, rail, .75f);
        assert(fabs(d.input.preview - .75) < .001);
        assert(pointer(&d, SDL_EVENT_MOUSE_BUTTON_UP, 2, rail, .8f) == GW_NONE);
        assert(pointer(&d, SDL_EVENT_MOUSE_BUTTON_UP, 1, rail, .8f) == action);
        assert(fabs((i ? d.frame.volume : d.frame.elapsed / d.frame.duration) - .8) < .001);
    }
    pointer(&d, SDL_EVENT_MOUSE_BUTTON_DOWN, 1, l->cards[0], .5f);
    pointer(&d, SDL_EVENT_MOUSE_MOTION, 1, l->cards[1], .5f);
    assert(d.input.drag && d.input.target >= 0);
    gw_uniforms uniforms;
    usp_palette palette = usp_palette_default();
    demo_capture(&d, &palette, &uniforms);
    assert(uniforms.params[GW_DRAG][2] == 1 && uniforms.params[GW_DRAG][3] == 2);
    assert(pointer(&d, SDL_EVENT_MOUSE_BUTTON_UP, 1, l->cards[1], .5f) == GW_MOVE);
    assert(d.frame.tracks[1].family == 3 && d.frame.tracks[2].family == 2);
    pointer(&d, SDL_EVENT_MOUSE_BUTTON_DOWN, 1, l->cards[0], .5f);
    demo_apply(&d, (gw_intent){.action = GW_FORWARD});
    assert(pointer(&d, SDL_EVENT_MOUSE_BUTTON_UP, 1, l->cards[0], .5f) == GW_NONE);
    assert(d.frame.tracks[0].family == 3);
    gw_box dial = find(&d, GW_TOGGLE);
    pointer(&d, SDL_EVENT_MOUSE_BUTTON_DOWN, 1, dial, .5f);
    demo_layout(&d, width + 1, height, density, false);
    assert(pointer(&d, SDL_EVENT_MOUSE_BUTTON_UP, 1, dial, .5f) == GW_NONE);
    assert(d.frame.playing);
}

static void playback(void) {
    demo d;
    demo_init(&d);
    demo_layout(&d, 360, 720, 1, false);
    demo_step(&d, .05);
    assert(d.clock > 0 && !gw_viscous_rest(&d.spring));
    demo_layout(&d, 360, 720, 1, true);
    gw_box motion = find(&d, GW_MOTION);
    pointer(&d, SDL_EVENT_MOUSE_BUTTON_DOWN, 1, motion, .5f);
    assert(pointer(&d, SDL_EVENT_MOUSE_BUTTON_UP, 1, motion, .5f) == GW_NONE);
    assert(d.reduced && !d.motion_off);
    double time = d.clock;
    demo_step(&d, 1);
    assert(time == d.clock && gw_viscous_rest(&d.spring));
    demo_apply(&d, (gw_intent){.action = GW_LIKE});
    demo_apply(&d, (gw_intent){.action = GW_FORWARD});
    demo_apply(&d, (gw_intent){.action = GW_PREVIOUS});
    assert(!d.frame.liked);
    demo_apply(&d, (gw_intent){.action = GW_SHUFFLE});
    assert(d.frame.tracks[1].family == 4);
    demo_apply(&d, (gw_intent){.action = GW_TOGGLE});
    double elapsed = d.frame.elapsed;
    demo_step(&d, 1);
    assert(!d.frame.playing && elapsed == d.frame.elapsed);
    demo_apply(&d, (gw_intent){.action = GW_PLAY, .slot = 2});
    assert(d.frame.playing && d.frame.tracks[0].family == 6);
    double saved[DEMO_STATE_SIZE], copy[DEMO_STATE_SIZE];
    demo_save(&d, saved);
    demo restored;
    assert(demo_restore(&restored, saved));
    demo_save(&restored, copy);
    for (int i = 0; i < DEMO_STATE_SIZE; i++) {
        assert(saved[i] == copy[i]);
        copy[i] = NAN;
        assert(!demo_restore(&restored, copy));
        copy[i] = saved[i];
    }
    demo_init(&d);
    for (int i = 0; i < GW_TRACKS; i++) {
        demo_apply(&d, (gw_intent){.action = GW_SEEK, .value = 1});
        assert(demo_step(&d, .01));
    }
    assert(!d.frame.playing && d.frame.tracks[0].family == GW_TRACKS);
    demo_apply(&d, (gw_intent){.action = GW_TOGGLE});
    assert(d.frame.playing && d.frame.tracks[0].family == 1);
}

static gw_action turn(demo *d, int type, double turns, double dt) {
    demo_step(d, dt);
    gw_box art = d->layout.artwork;
    double angle = turns * 2 * SDL_PI_D;
    gw_box point = {
        .x = art.x + art.w * (float)(.485 + .34 * cos(angle)),
        .y = art.y + art.h * (float)(.512 + .34 * sin(angle)),
    };
    return pointer(d, type, 0, point, 0);
}

static void platter(void) {
    demo d;
    demo_init(&d);
    d.style = GW_GROOVE;
    demo_layout(&d, 360, 720, 1, false);
    turn(&d, SDL_EVENT_MOUSE_BUTTON_DOWN, 0, .01);
    assert(d.vinyl.active);
    assert(turn(&d, SDL_EVENT_MOUSE_BUTTON_UP, 0, .04) == GW_TOGGLE && !d.frame.playing);
    double start = d.frame.elapsed;
    turn(&d, SDL_EVENT_MOUSE_BUTTON_DOWN, 0, .05);
    turn(&d, SDL_EVENT_MOUSE_MOTION, .25, .09);
    assert(d.vinyl.preview && fabs(d.vinyl.elapsed - start - 1.25) < .001 && start == d.frame.elapsed);
    demo_touch(&d, &(SDL_Event){.type = SDL_EVENT_WINDOW_FOCUS_LOST});
    assert(!d.vinyl.active && d.frame.elapsed == start);
    turn(&d, SDL_EVENT_MOUSE_BUTTON_DOWN, .25, .01);
    turn(&d, SDL_EVENT_MOUSE_MOTION, .30, .025);
    turn(&d, SDL_EVENT_MOUSE_MOTION, .35, .025);
    assert(turn(&d, SDL_EVENT_MOUSE_BUTTON_UP, .35, .002) == GW_NONE && d.vinyl.active);
    for (int i = 0; i < 60; i++) {
        demo_step(&d, 1.0 / 30);
    }
    assert(!d.vinyl.active && d.frame.elapsed > start + .5);
    demo_layout(&d, 360, 720, 1, true);
    start = d.frame.elapsed;
    turn(&d, SDL_EVENT_MOUSE_BUTTON_DOWN, .25, .01);
    turn(&d, SDL_EVENT_MOUSE_MOTION, 0, .05);
    assert(d.vinyl.preview && d.vinyl.angle == 0);
    assert(turn(&d, SDL_EVENT_MOUSE_BUTTON_UP, 0, .01) == GW_SEEK);
    assert(!d.vinyl.active && fabs(d.frame.elapsed - start + 1.25) < .001);
    turn(&d, SDL_EVENT_MOUSE_BUTTON_DOWN, .25, .01);
    turn(&d, SDL_EVENT_MOUSE_MOTION, .5, .05);
    demo_layout(&d, 720, 360, 1, true);
    assert(!d.vinyl.active);
}

static void studio_light(void) {
    demo d;
    demo_init(&d);
    d.style = GW_GROOVE;
    demo_layout(&d, 360, 720, 1, false);
    gw_box knob = find(&d, GW_ADJUST);
    int slot = usp_find_site(gw_builtin(GW_GROOVE), "studio_light");
    assert(slot >= 0 && d.studio_light == .5f && d.layout.adjustments[slot] == .5f);
    double elapsed = d.frame.elapsed;
    pointer(&d, SDL_EVENT_MOUSE_BUTTON_DOWN, 8, knob, .5f);
    assert(d.input.held_action == GW_ADJUST && !d.vinyl.active);
    assert(pointer(&d, SDL_EVENT_MOUSE_MOTION, 3, knob, 1) == GW_NONE);
    assert(d.studio_light == .5f);
    assert(pointer(&d, SDL_EVENT_MOUSE_MOTION, 8, knob, 1) == GW_ADJUST);
    assert(d.studio_light > .5f && d.studio_light == d.layout.adjustments[slot]);
    gw_uniforms u;
    demo_capture(&d, NULL, &u);
    assert(u.params[149][3] == d.studio_light);
    double yaw = (d.studio_light - .5) * 300 * SDL_PI_D / 180;
    assert(fabs(u.params[124][0] - yaw) < .00001);
    assert(pointer(&d, SDL_EVENT_MOUSE_BUTTON_UP, 8, knob, 3) == GW_ADJUST);
    assert(d.studio_light == 1 && d.input.held == -1 && !d.vinyl.active);
    assert(d.frame.playing && d.frame.elapsed == elapsed);
    assert(demo_apply(&d, (gw_intent){.action = GW_ADJUST, .slot = -1, .value = .2}) == GW_NONE);
    assert(demo_apply(&d, (gw_intent){.action = GW_ADJUST, .slot = USP_SITES, .value = .2}) == GW_NONE);
    assert(demo_apply(&d, (gw_intent){.action = GW_ADJUST, .slot = slot, .value = 2}) == GW_NONE);
    assert(d.studio_light == 1);
    pointer(&d, SDL_EVENT_MOUSE_BUTTON_DOWN, 8, knob, .5f);
    demo_layout(&d, 720, 360, 1, true);
    assert(d.input.held == -1 && d.layout.adjustments[slot] == 1);
    assert(pointer(&d, SDL_EVENT_MOUSE_BUTTON_UP, 8, knob, 0) == GW_NONE);
    assert(demo_apply(&d, (gw_intent){.action = GW_ADJUST, .slot = slot, .value = .25}) == GW_ADJUST);
    demo_capture(&d, NULL, &u);
    assert(d.reduced && u.params[149][3] == .25f && u.params[124][0] < -1);
    assert(demo_apply(&d, (gw_intent){.action = GW_SWITCH, .value = GW_GLASS}) == GW_SWITCH);
    demo_layout(&d, 720, 360, 1, true);
    assert(demo_apply(&d, (gw_intent){.action = GW_ADJUST, .slot = slot, .value = .75}) == GW_NONE);
    double state[DEMO_STATE_SIZE];
    demo_save(&d, state);
    demo restored;
    assert(demo_restore(&restored, state));
    demo_apply(&restored, (gw_intent){.action = GW_SWITCH, .value = GW_GROOVE});
    demo_layout(&restored, 360, 720, 1, false);
    assert(restored.layout.adjustments[slot] == .25f);
}

static void render(bool vulkan) {
    enum { WIDTH = 256, HEIGHT = 528, PIXELS = WIDTH * HEIGHT };
    demo d;
    demo_init(&d);
    gw_uniforms uniforms;
    gw_art *art = gw_art_open(true);
    assert(art);
    uint8_t *rgba = malloc(PIXELS * 4);
    assert(rgba);
    demo_gpu *gpu = vulkan ? demo_gpu_open(WIDTH, HEIGHT, NULL) : NULL;
    assert(!vulkan || gpu);
    for (int i = 0; i < GW_STYLES; i++) {
        d.style = (gw_style)i;
        const gw_program *p = gw_builtin(d.style);
        assert(gw_validate(p, NULL, NULL) && gw_program_style(p) == d.style);
        demo_layout(&d, WIDTH, HEIGHT, .7f, false);
        demo_step(&d, .1);
        assert(gw_art_update(art, &d.frame));
        usp_palette palette;
        assert(usp_palette_from_rgba(gw_art_pixels(art), GW_ART_SIDE, GW_ART_SIDE, GW_ART_W * 4, &palette));
        demo_capture(&d, &palette, &uniforms);
        assert(uniforms.params[GW_STATE][3] == (float)i);
        assert(!strcmp(d.layout.design, p->manifest.title));
        for (int channel = 0; channel < 3; channel++) {
            assert(uniforms.params[130][channel] == palette.warm[channel]);
        }
        if (gpu) {
            assert(demo_gpu_draw(gpu, &uniforms, gw_art_pixels(art), gw_art_revision(art), rgba));
        } else {
            assert(gw_software(WIDTH, HEIGHT, &uniforms, NULL, gw_art_pixels(art), rgba));
        }
        uint64_t sum = 0;
        for (size_t j = 0; j < PIXELS * 4; j += 4) {
            assert(rgba[j + 3] == 255);
            sum += (unsigned)rgba[j] + rgba[j + 1] + rgba[j + 2];
        }
        assert(sum > PIXELS * 10 && sum < PIXELS * 740);
        printf("%s design %d RGB sum %llu\n", gpu ? "Vulkan" : "CPU", i, (unsigned long long)sum);
        if (i == 1) {
            demo_apply(&d, (gw_intent){.action = GW_FORWARD});
        }
    }
    demo_gpu_close(gpu);
    free(rgba);
    gw_art_close(art);
}

static void present(void) {
    demo d;
    demo_init(&d);
    gw_uniforms uniforms;
    gw_art *art = gw_art_open(true);
    assert(art);
    demo_gpu *gpu = demo_gpu_open_surface(256, 528, NULL, NULL);
    assert(gpu && !demo_gpu_present(gpu));
    assert(!demo_gpu_resize_surface(gpu, 0, 100));
    for (int i = 0; i < GW_STYLES; i++) {
        d.style = (gw_style)i;
        int w = i < 2 ? 256 : 528;
        int h = i < 2 ? 528 : 256;
        if (i == 2) {
            assert(demo_gpu_resize_surface(gpu, (uint32_t)w, (uint32_t)h));
        }
        demo_layout(&d, w, h, .7f, false);
        demo_apply(&d, (gw_intent){.action = GW_FORWARD});
        assert(gw_art_update(art, &d.frame));
        usp_palette palette = usp_palette_default();
        for (int j = 0; j < 5; j++) {
            demo_step(&d, .1);
            demo_capture(&d, &palette, &uniforms);
            assert(demo_gpu_draw(gpu, &uniforms, gw_art_pixels(art), gw_art_revision(art), NULL));
            // Exercise cancellation before redraw, resize and release.
            if (j != 1 && j != 4) {
                assert(demo_gpu_present(gpu));
                assert(!demo_gpu_present(gpu));
            }
        }
    }
    demo_gpu_close(gpu);
    gw_art_close(art);
    puts("Headless swapchain checks passed");
}

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "--present")) {
        present();
        return 0;
    }
    for (int i = 0; i < GW_STYLES; i++) {
        gw_style style = (gw_style)i;
        controls(320, 320, 1, style);
        controls(320, 512, 1, style);
        controls(360, 640, 1, style);
        controls(420, 360, 1, style);
        controls(720, 320, 1, style);
        controls(1024, 800, 1, style);
        controls(1200, 1920, 2, style);
        controls(1080, 2201, 2.625f, style);
        controls(2264, 943, 2.625f, style);
        controls(640, 320, 1, style);
        controls(560, 530, 1, style);
        controls(840, 576, 1, style);
    }
    playback();
    platter();
    studio_light();
    render(argc == 2 && !strcmp(argv[1], "--vulkan"));
    puts("Android player checks passed");
    return 0;
}
