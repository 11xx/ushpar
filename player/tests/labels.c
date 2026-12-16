#include "labels.h"
#include "scene.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr)                                                                                                    \
    do {                                                                                                               \
        if (!(expr)) {                                                                                                 \
            fprintf(stderr, "labels:%d %s\n", __LINE__, #expr);                                                        \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)
static void check(int w, int h, gw_style style) {
    gw_labels *live = gw_labels_open(), *full = gw_labels_open();
    gw_frame f = {.count = GW_TRACKS,
                  .connected = true,
                  .can_volume = true,
                  .can_like = true,
                  .duration = 103233,
                  .volume = .75f,
                  .playing = true};
    gw_input input = {.held = -1, .focus = -1, .hover = -1};
    gw_layout l;
    gw_layout_build(&l, &f, w, h, style, false);
    for (int i = 0; i < GW_TRACKS; i++) {
        snprintf(f.tracks[i].title, sizeof f.tracks[i].title,
                 "九月の雨 • An improbably long label № %d with multiple scripts", i);
        snprintf(f.tracks[i].artist, sizeof f.tracks[i].artist, "අහස • 星");
    }
    size_t bytes = (size_t)w * h * 4;
    int sec[] = {0, 1, 2, 59, 60, 600, 3599, 3600, 97002};
    float volume[] = {1, .27f, 0, .639f, .987f};
    int ticks = (int)(sizeof sec / sizeof sec[0]);
    int n = ticks + (int)(sizeof volume / sizeof volume[0]);
    CHECK(live && full);
    for (int i = 0; i < n; i++) {
        if (i < ticks) {
            f.elapsed = sec[i];
        } else {
            f.volume = volume[i - ticks];
        }
        uint64_t rev = gw_labels_revision(live);
        CHECK(gw_labels_draw(live, &l, &f, &input, style, false));
        if (i < ticks) {
            CHECK(gw_labels_revision(live) == rev + 1);
        } else {
            CHECK(gw_labels_revision(live) == rev);
        }
        rev = gw_labels_revision(live);
        CHECK(gw_labels_draw(live, &l, &f, &input, style, false) && gw_labels_revision(live) == rev);
        const SDL_Rect *changed = gw_labels_dirty(live);
        if (i && i < ticks) {
            CHECK(changed && (int64_t)changed->w * changed->h * 20 < w * h);
        }
        f.playing = false;
        CHECK(gw_labels_draw(full, &l, &f, &input, style, false));
        f.playing = true;
        CHECK(gw_labels_draw(full, &l, &f, &input, style, false));
        CHECK(!gw_labels_dirty(full));
        const uint8_t *a = gw_labels_pixels(live), *b = gw_labels_pixels(full);
        if (memcmp(a, b, bytes)) {
            for (size_t p = 0; p < bytes; p++) {
                if (a[p] != b[p]) {
                    fprintf(stderr, "mismatch %dx%d style=%d step=%d at %zu,%zu: %u vs %u\n", w, h, style, i, p / 4 % w,
                            p / 4 / w, a[p], b[p]);
                    exit(1);
                }
            }
        }
    }
    gw_labels_close(live);
    gw_labels_close(full);
}
int main(void) {
    const int dims[][2] = {{1672, 941}, {1280, 720}, {959, 661},   {1055, 888}, {1201, 728},
                           {861, 610},  {640, 360},  {1080, 2400}, {377, 801},  {2560, 1440}};
    for (size_t i = 0; i < sizeof dims / sizeof dims[0]; i++) {
        for (int s = GW_GLASS; s < GW_STYLES; s++) {
            check(dims[i][0], dims[i][1], (gw_style)s);
        }
    }
    puts("Timestamp patches and immutable labels during volume drags match full rendering at ten viewport sizes.");
}
