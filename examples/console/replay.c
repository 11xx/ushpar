#include "desk.h"

static usp_program sound_desk;

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef DESK_PNG
#include <png.h>

#include "paint.h"
#endif

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "Sound desk:%d: %s\n", __LINE__, #condition);                                              \
            exit(EXIT_FAILURE);                                                                                        \
        }                                                                                                              \
    } while (0)

typedef struct replay {
    desk_state state;
    usp_surface *s;
    int width;
#ifdef DESK_PNG
    desk_paint *paint;
#endif
} replay;

static void layout(replay *r) {
    CHECK(desk_layout(r->s, &sound_desk, &r->state, r->width, DESK_MIN_HEIGHT));
}

static const usp_node *find(replay *r, desk_action action, unsigned occurrence) {
    for (size_t i = 0; i < usp_surface_count(r->s); ++i) {
        const usp_node *n = usp_surface_at(r->s, i);
        if (n->action == action && n->occurrence == occurrence) {
            return n;
        }
    }
    return NULL;
}

static void verify_controls(replay *r, unsigned expected) {
    unsigned count = 0;
    for (size_t i = 0; i < usp_surface_count(r->s); ++i) {
        const usp_node *n = usp_surface_at(r->s, i);
        if (n->role == USP_LABEL) {
            continue;
        }
        ++count;
        usp_rect b = n->rect;
        CHECK(b.width >= 44 && b.height >= 44 && n->clip.width == b.width && n->clip.height == b.height);
        CHECK(usp_surface_pick(r->s, b.x + 1, b.y + 1) == n);
        CHECK(usp_surface_pick(r->s, b.x + b.width - 1, b.y + b.height - 1) == n);
        uint64_t token = n->token;
        CHECK(usp_surface_tab(r->s, false)->token == token);
    }
    CHECK(count == expected);
}

static void pointer(replay *r, desk_action action, unsigned occurrence, double fraction) {
    const usp_node *n = find(r, action, occurrence);
    CHECK(n);
    usp_rect b = n->rect;
    double y = b.y + b.height / 2;
    CHECK(!usp_surface_pointer(r->s, USP_DOWN, 7, b.x + 1, y).effect);
    CHECK(!usp_surface_pointer(r->s, USP_MOVE, 7, b.x + fraction * b.width, y).effect);
    usp_command c = usp_surface_pointer(r->s, USP_UP, 7, b.x + fraction * b.width, y);
    CHECK(c.action == action && c.occurrence == occurrence && desk_apply(&r->state, c));
    layout(r);
}

static void invoke(replay *r, desk_action action, unsigned occurrence, usp_request request) {
    const usp_node *n = find(r, action, occurrence);
    CHECK(n && desk_apply(&r->state, usp_surface_invoke(r->s, n->token, request)));
    layout(r);
}

#ifdef DESK_PNG
static uint64_t snapshot(replay *r, const char *path) {
    const uint8_t *pixels = desk_pixels(r->paint, r->s, r->width, DESK_MIN_HEIGHT);
    CHECK(pixels);
    size_t size = (size_t)r->width * DESK_MIN_HEIGHT * 4;
    uint64_t hash = usp_hash(pixels, size);
    layout(r);
    pixels = desk_pixels(r->paint, r->s, r->width, DESK_MIN_HEIGHT);
    CHECK(pixels && hash == usp_hash(pixels, size));
    png_image image = {
        .version = PNG_IMAGE_VERSION,
        .width = (png_uint_32)r->width,
        .height = DESK_MIN_HEIGHT,
        .format = PNG_FORMAT_RGBA,
    };
    CHECK(png_image_write_to_file(&image, path, 0, pixels, 0, NULL));
    png_image_free(&image);
    return hash;
}
#endif

static void interactions(replay *r) {
    verify_controls(r, 15);
    usp_command stale = usp_surface_invoke(r->s, find(r, DESK_GAIN, 0)->token, USP_INCREASE);
    pointer(r, DESK_SOURCE, 1, .5);
    CHECK(!desk_apply(&r->state, stale));
    CHECK(find(r, DESK_GAIN, 0)->value == 43);
    pointer(r, DESK_GAIN, 0, .46);
    invoke(r, DESK_GAIN, 0, USP_DECREASE);
    CHECK(find(r, DESK_GAIN, 0)->value == 45);
    invoke(r, DESK_SOURCE, 0, USP_ACTIVATE);
    CHECK(find(r, DESK_GAIN, 0)->value == 64);
    invoke(r, DESK_SOURCE, 1, USP_ACTIVATE);
    CHECK(find(r, DESK_GAIN, 0)->value == 45);
    pointer(r, DESK_CAPTURE, 0, .5);
    const usp_node *gain = find(r, DESK_GAIN, 0);
    CHECK(gain->disabled && !usp_surface_invoke(r->s, gain->token, USP_INCREASE).effect);
    pointer(r, DESK_SINK, 2, .5);
    invoke(r, DESK_VOLUME, 0, USP_MAXIMUM);
    CHECK(find(r, DESK_VOLUME, 0)->value == 100);
    invoke(r, DESK_PLAYBACK, 2, USP_ACTIVATE);
    CHECK(find(r, DESK_VOLUME, 0)->value == 80);
    pointer(r, DESK_VOLUME, 0, .5);
    CHECK(find(r, DESK_VOLUME, 0)->value == 40);
}

int main(int argc, char **argv) {
    desk_load(&sound_desk);
    replay r = {.state = desk_defaults(), .s = usp_surface_open(DESK_CAPACITY), .width = 940};
    CHECK(r.s);
    layout(&r);
#ifdef DESK_PNG
    CHECK(argc == 4);
    r.paint = desk_paint_open();
    CHECK(r.paint);
    uint64_t wide = snapshot(&r, argv[1]);
#else
    (void)argv;
    CHECK(argc == 1);
#endif
    interactions(&r);
#ifdef DESK_PNG
    CHECK(snapshot(&r, argv[2]) != wide);
#endif
    const usp_node *volume = find(&r, DESK_VOLUME, 0);
    CHECK(!usp_surface_pointer(r.s, USP_DOWN, 9, volume->rect.x + 20, volume->rect.y + 20).effect);
    r.width = DESK_MIN_WIDTH;
    layout(&r);
    CHECK(!find(&r, DESK_VOLUME, 0) && !usp_surface_pointer(r.s, USP_UP, 9, 120, 420).effect);
    pointer(&r, DESK_RESET, 0, .5);
    CHECK(find(&r, DESK_GAIN, 0)->value == 64);
    CHECK(!usp_surface_tab(r.s, true)->disabled);
    verify_controls(&r, 10);
    invoke(&r, DESK_CHANNEL, 1, USP_ACTIVATE);
    CHECK(find(&r, DESK_VOLUME, 0)->value == 72 && !find(&r, DESK_GAIN, 0));
    pointer(&r, DESK_PLAYBACK, 0, .5);
    CHECK(find(&r, DESK_VOLUME, 0)->disabled);
#ifdef DESK_PNG
    snapshot(&r, argv[3]);
    desk_paint_close(r.paint);
#endif
    pointer(&r, DESK_RESET, 0, .5);
    CHECK(find(&r, DESK_VOLUME, 0)->value == 72 && !find(&r, DESK_VOLUME, 0)->disabled);
    usp_surface_close(r.s);
    printf("Sound desk replay passed (%zu byte working buffer)\n", sizeof sound_desk);
    return 0;
}
