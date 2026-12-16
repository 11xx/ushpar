#include "art.h"
#include "sleeve_v2.h"

#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    TEST_TILE_BYTES = GW_ART_SIDE * GW_ART_SIDE * 4,
    TEST_ATLAS_BYTES = GW_ART_W * GW_ART_H * 4,
    TEST_SETTLE_TIMEOUT_MS = 10000,
};

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                            \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

static void set_track_id(gw_track *t, const char *id) {
    memset(t->id, 0, sizeof(t->id));
    size_t n = strlen(id);
    if (n >= sizeof(t->id)) {
        n = sizeof(t->id) - 1;
    }
    memcpy(t->id, id, n);
}

static void make_sleeve_track(gw_track *t, const char *id, uint64_t seed, int family) {
    memset(t, 0, sizeof(*t));
    set_track_id(t, id);
    t->seed = seed;
    t->family = family;
    t->image_revision = 0;
    t->rgba = NULL;
    t->width = 0;
    t->height = 0;
}

static void make_real_track(gw_track *t, const char *id, uint64_t seed, int family, uint64_t img_rev,
                            const uint8_t *rgba, int w, int h) {
    memset(t, 0, sizeof(*t));
    set_track_id(t, id);
    t->seed = seed;
    t->family = family;
    t->image_revision = img_rev;
    t->rgba = rgba;
    t->width = w;
    t->height = h;
}

static void check_all_opaque(const uint8_t *atlas) {
    for (int i = 0; i < GW_ART_W * GW_ART_H; i++) {
        CHECK(atlas[(size_t)i * 4u + 3u] == 255);
    }
}

static const uint8_t *atlas_pixel_at(const uint8_t *atlas, int slot, int x, int y) {
    int tx = (slot % 3) * GW_ART_SIDE + x;
    int ty = (slot / 3) * GW_ART_SIDE + y;
    return atlas + ((size_t)ty * (size_t)GW_ART_W + (size_t)tx) * 4u;
}

static void extract_slot(const uint8_t *atlas, int slot, uint8_t *tile_out) {
    int tile_x = (slot % 3) * GW_ART_SIDE;
    int tile_y = (slot / 3) * GW_ART_SIDE;
    size_t row_bytes = (size_t)GW_ART_SIDE * 4u;
    for (int y = 0; y < GW_ART_SIDE; y++) {
        const uint8_t *src = atlas + ((size_t)(tile_y + y) * (size_t)GW_ART_W + (size_t)tile_x) * 4u;
        memcpy(tile_out + (size_t)y * row_bytes, src, row_bytes);
    }
}

static void settle_async(gw_art *art, const gw_frame *frame) {
    uint64_t start = SDL_GetTicks();
    while (gw_art_pending(art)) {
        CHECK(SDL_GetTicks() - start < (uint64_t)TEST_SETTLE_TIMEOUT_MS);
        SDL_Delay(2);
        CHECK(gw_art_update(art, frame));
    }
    CHECK(!gw_art_pending(art));
}

static void fill_solid(uint8_t *buf, int w, int h, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    for (int i = 0; i < w * h; i++) {
        buf[(size_t)i * 4u + 0u] = r;
        buf[(size_t)i * 4u + 1u] = g;
        buf[(size_t)i * 4u + 2u] = b;
        buf[(size_t)i * 4u + 3u] = a;
    }
}

static void test_null_and_empty(void) {
    gw_art_close(NULL);
    CHECK(gw_art_pixels(NULL) == NULL);
    CHECK(gw_art_revision(NULL) == 0);
    CHECK(!gw_art_pending(NULL));

    gw_frame empty;
    memset(&empty, 0, sizeof(empty));
    CHECK(!gw_art_update(NULL, &empty));

    for (int mode = 0; mode < 2; mode++) {
        gw_art *art = gw_art_open(mode == 0);
        CHECK(art != NULL);
        CHECK(!gw_art_update(art, NULL));
        CHECK(gw_art_pixels(art) != NULL);
        CHECK(gw_art_revision(art) >= 1);
        CHECK(!gw_art_pending(art));
        check_all_opaque(gw_art_pixels(art));

        uint64_t rev0 = gw_art_revision(art);
        CHECK(gw_art_update(art, &empty));
        CHECK(!gw_art_pending(art));
        CHECK(gw_art_revision(art) == rev0);
        for (int i = 0; i < 5; i++) {
            empty.elapsed += 0.25;
            CHECK(gw_art_update(art, &empty));
            CHECK(gw_art_revision(art) == rev0);
            CHECK(!gw_art_pending(art));
        }
        gw_art_close(art);
    }
}

static void test_sync_async_exact_bytes_and_steady(void) {
    gw_art *sync = gw_art_open(true);
    gw_art *async = gw_art_open(false);
    CHECK(sync != NULL && async != NULL);

    gw_frame frame;
    memset(&frame, 0, sizeof(frame));
    frame.count = GW_TRACKS;
    /* Slot 0 uses AUTO (0); slots 1..5 use explicit families 1..5. */
    make_sleeve_track(&frame.tracks[0], "trk-auto", UINT64_C(0x1111222233334444), SLEEVE_V2_AUTO);
    make_sleeve_track(&frame.tracks[1], "trk-sunset", UINT64_C(0x2222333344445555), SLEEVE_V2_SUNSET);
    make_sleeve_track(&frame.tracks[2], "trk-nocturne", UINT64_C(0x3333444455556666), SLEEVE_V2_NOCTURNE);
    make_sleeve_track(&frame.tracks[3], "trk-surf", UINT64_C(0x4444555566667777), SLEEVE_V2_SURF);
    make_sleeve_track(&frame.tracks[4], "trk-print", UINT64_C(0x5555666677778888), SLEEVE_V2_PRINT);
    make_sleeve_track(&frame.tracks[5], "trk-alpine", UINT64_C(0x6666777788889999), SLEEVE_V2_ALPINE);

    uint64_t sync_rev0 = gw_art_revision(sync);
    CHECK(gw_art_update(sync, &frame));
    CHECK(!gw_art_pending(sync));
    CHECK(gw_art_revision(sync) == sync_rev0 + 1);
    check_all_opaque(gw_art_pixels(sync));

    /* Verify every slot matches direct sleeve_v2_generate + sleeve_v2_render bytes. */
    uint8_t *expected_tile = (uint8_t *)malloc((size_t)TEST_TILE_BYTES);
    uint8_t *actual_tile = (uint8_t *)malloc((size_t)TEST_TILE_BYTES);
    CHECK(expected_tile != NULL && actual_tile != NULL);
    for (int s = 0; s < GW_TRACKS; s++) {
        sleeve_v2_cover cov;
        CHECK(sleeve_v2_generate(frame.tracks[s].seed, frame.tracks[s].family, &cov) == 0);
        CHECK(sleeve_v2_render(&cov, GW_ART_SIDE, GW_ART_SIDE, expected_tile, (ptrdiff_t)GW_ART_SIDE * 4) == 0);
        extract_slot(gw_art_pixels(sync), s, actual_tile);
        CHECK(memcmp(expected_tile, actual_tile, (size_t)TEST_TILE_BYTES) == 0);
    }

    /* Async starts with quick placeholder, then settles to exact sync bytes. */
    uint64_t async_rev0 = gw_art_revision(async);
    uint64_t t0 = SDL_GetTicks();
    CHECK(gw_art_update(async, &frame));
    uint64_t dt = SDL_GetTicks() - t0;
    CHECK(dt < 100);
    CHECK(gw_art_pending(async));
    CHECK(gw_art_revision(async) == async_rev0 + 1);
    check_all_opaque(gw_art_pixels(async));

    settle_async(async, &frame);
    uint64_t settled_rev = gw_art_revision(async);
    CHECK(settled_rev > async_rev0 + 1);
    CHECK(memcmp(gw_art_pixels(sync), gw_art_pixels(async), (size_t)TEST_ATLAS_BYTES) == 0);

    /* Steady frames with changing playback telemetry must not change revision or pending. */
    for (int i = 0; i < 25; i++) {
        frame.elapsed += 0.016;
        frame.playing = (i % 2) == 0;
        frame.volume = 0.5f + 0.01f * (float)i;
        frame.bands[i % GW_BANDS] = 0.75f;
        CHECK(gw_art_update(sync, &frame));
        CHECK(gw_art_update(async, &frame));
        CHECK(!gw_art_pending(sync));
        CHECK(!gw_art_pending(async));
        CHECK(gw_art_revision(sync) == sync_rev0 + 1);
        CHECK(gw_art_revision(async) == settled_rev);
    }

    /* Also verify explicit family 6 (SLEEVE_V2_BLOOM) and out-of-range family fallback to AUTO. */
    make_sleeve_track(&frame.tracks[0], "trk-bloom", UINT64_C(0x777788889999aaaa), SLEEVE_V2_BLOOM);
    make_sleeve_track(&frame.tracks[1], "trk-oob", UINT64_C(0x88889999aaaabbbb), 99);
    CHECK(gw_art_update(sync, &frame));
    CHECK(gw_art_update(async, &frame));
    settle_async(async, &frame);
    CHECK(memcmp(gw_art_pixels(sync), gw_art_pixels(async), (size_t)TEST_ATLAS_BYTES) == 0);

    sleeve_v2_cover cov_bloom;
    CHECK(sleeve_v2_generate(frame.tracks[0].seed, SLEEVE_V2_BLOOM, &cov_bloom) == 0);
    CHECK(sleeve_v2_render(&cov_bloom, GW_ART_SIDE, GW_ART_SIDE, expected_tile, (ptrdiff_t)GW_ART_SIDE * 4) == 0);
    extract_slot(gw_art_pixels(async), 0, actual_tile);
    CHECK(memcmp(expected_tile, actual_tile, (size_t)TEST_TILE_BYTES) == 0);

    free(expected_tile);
    free(actual_tile);
    gw_art_close(sync);
    gw_art_close(async);
}

static void test_reorder_and_duplicates(void) {
    gw_art *sync = gw_art_open(true);
    gw_art *async = gw_art_open(false);
    CHECK(sync != NULL && async != NULL);

    gw_frame f1;
    memset(&f1, 0, sizeof(f1));
    f1.count = GW_TRACKS;
    for (int s = 0; s < GW_TRACKS; s++) {
        char id[32];
        snprintf(id, sizeof(id), "reorder-%d", s);
        make_sleeve_track(&f1.tracks[s], id, UINT64_C(0xabc000) + (uint64_t)s * 97u, 1 + (s % 6));
    }
    CHECK(gw_art_update(sync, &f1));
    CHECK(gw_art_update(async, &f1));
    settle_async(async, &f1);
    CHECK(memcmp(gw_art_pixels(sync), gw_art_pixels(async), (size_t)TEST_ATLAS_BYTES) == 0);

    /* Reorder all 6 slots: must reuse cache entries immediately with zero pending! */
    gw_frame f2 = f1;
    const int perm[GW_TRACKS] = {3, 5, 0, 4, 1, 2};
    for (int s = 0; s < GW_TRACKS; s++) {
        f2.tracks[s] = f1.tracks[perm[s]];
    }
    uint64_t rev_before = gw_art_revision(async);
    CHECK(gw_art_update(sync, &f2));
    CHECK(gw_art_update(async, &f2));
    CHECK(!gw_art_pending(async));
    CHECK(gw_art_revision(async) == rev_before + 1);
    CHECK(memcmp(gw_art_pixels(sync), gw_art_pixels(async), (size_t)TEST_ATLAS_BYTES) == 0);

    /* Duplicate uncached track appearing in multiple slots simultaneously. */
    gw_frame f3;
    memset(&f3, 0, sizeof(f3));
    f3.count = 4;
    make_sleeve_track(&f3.tracks[0], "dup-track", UINT64_C(0xdeadbeef), SLEEVE_V2_SURF);
    make_sleeve_track(&f3.tracks[1], "dup-other", UINT64_C(0xcafebabe), SLEEVE_V2_PRINT);
    make_sleeve_track(&f3.tracks[2], "dup-track", UINT64_C(0xdeadbeef), SLEEVE_V2_SURF);
    make_sleeve_track(&f3.tracks[3], "dup-track", UINT64_C(0xdeadbeef), SLEEVE_V2_SURF);
    CHECK(gw_art_update(sync, &f3));
    CHECK(gw_art_update(async, &f3));
    settle_async(async, &f3);
    CHECK(memcmp(gw_art_pixels(sync), gw_art_pixels(async), (size_t)TEST_ATLAS_BYTES) == 0);

    /* Shrink count to 2: slots 2..5 must become dark opaque and match sync. */
    gw_frame f4 = f3;
    f4.count = 2;
    uint64_t rev_shrink = gw_art_revision(async);
    CHECK(gw_art_update(sync, &f4));
    CHECK(gw_art_update(async, &f4));
    CHECK(!gw_art_pending(async));
    CHECK(gw_art_revision(async) == rev_shrink + 1);
    CHECK(memcmp(gw_art_pixels(sync), gw_art_pixels(async), (size_t)TEST_ATLAS_BYTES) == 0);
    check_all_opaque(gw_art_pixels(async));

    gw_art_close(sync);
    gw_art_close(async);
}

static void test_alpha_crop_and_borrowed_pointers(void) {
    gw_art *sync = gw_art_open(true);
    gw_art *async = gw_art_open(false);
    CHECK(sync != NULL && async != NULL);

    /* Slot 0: Landscape 512x256: left 128 red, center 256 green, right 128 blue -> center crop pure green. */
    uint8_t *land = (uint8_t *)malloc(512u * 256u * 4u);
    CHECK(land != NULL);
    for (int y = 0; y < 256; y++) {
        for (int x = 0; x < 512; x++) {
            uint8_t *p = land + ((size_t)y * 512u + (size_t)x) * 4u;
            if (x < 128) {
                p[0] = 250;
                p[1] = 10;
                p[2] = 10;
            } else if (x < 384) {
                p[0] = 20;
                p[1] = 210;
                p[2] = 40;
            } else {
                p[0] = 10;
                p[1] = 20;
                p[2] = 240;
            }
            p[3] = 255;
        }
    }

    /* Slot 1: Portrait 256x512: top 128 red, center 256 blue, bottom 128 yellow -> center crop pure blue. */
    uint8_t *port = (uint8_t *)malloc(256u * 512u * 4u);
    CHECK(port != NULL);
    for (int y = 0; y < 512; y++) {
        for (int x = 0; x < 256; x++) {
            uint8_t *p = port + ((size_t)y * 256u + (size_t)x) * 4u;
            if (y < 128) {
                p[0] = 240;
                p[1] = 20;
                p[2] = 20;
            } else if (y < 384) {
                p[0] = 30;
                p[1] = 60;
                p[2] = 230;
            } else {
                p[0] = 240;
                p[1] = 240;
                p[2] = 20;
            }
            p[3] = 255;
        }
    }

    /* Slot 2: Large downscale 1024x768 -> center 768x768, alpha=0 white -> dark opaque. */
    uint8_t *transp = (uint8_t *)malloc(1024u * 768u * 4u);
    CHECK(transp != NULL);
    fill_solid(transp, 1024, 768, 255, 255, 255, 0);

    /* Slot 3: Semi-transparent image (1:1 path), straight (200, 100, 50, 128) premultiplied onto dark. */
    uint8_t *semi = (uint8_t *)malloc((size_t)TEST_TILE_BYTES);
    CHECK(semi != NULL);
    fill_solid(semi, GW_ART_SIDE, GW_ART_SIDE, 200, 100, 50, 128);

    /* Slot 4: Semi-transparent upscale 64x64 with straight (200, 100, 50, 128). */
    uint8_t *semi_small = (uint8_t *)malloc(64u * 64u * 4u);
    CHECK(semi_small != NULL);
    fill_solid(semi_small, 64, 64, 200, 100, 50, 128);

    /* Slot 5: Semi-transparent downscale 768x768 with straight (200, 100, 50, 128). */
    uint8_t *semi_big = (uint8_t *)malloc(768u * 768u * 4u);
    CHECK(semi_big != NULL);
    fill_solid(semi_big, 768, 768, 200, 100, 50, 128);

    gw_frame f;
    memset(&f, 0, sizeof(f));
    f.count = GW_TRACKS;
    make_real_track(&f.tracks[0], "crop-land", 1, 0, 1, land, 512, 256);
    make_real_track(&f.tracks[1], "crop-port", 2, 0, 1, port, 256, 512);
    make_real_track(&f.tracks[2], "alpha-zero", 3, 0, 1, transp, 1024, 768);
    make_real_track(&f.tracks[3], "alpha-1to1", 4, 0, 1, semi, GW_ART_SIDE, GW_ART_SIDE);
    make_real_track(&f.tracks[4], "alpha-up", 5, 0, 1, semi_small, 64, 64);
    make_real_track(&f.tracks[5], "alpha-down", 6, 0, 1, semi_big, 768, 768);

    CHECK(gw_art_update(sync, &f));
    CHECK(gw_art_update(async, &f));
    CHECK(!gw_art_pending(sync));
    CHECK(!gw_art_pending(async));
    CHECK(memcmp(gw_art_pixels(sync), gw_art_pixels(async), (size_t)TEST_ATLAS_BYTES) == 0);
    check_all_opaque(gw_art_pixels(async));

    /* Immediately poison and free all borrowed source buffers to verify zero retention. */
    memset(land, 0xff, 512u * 256u * 4u);
    memset(port, 0xff, 256u * 512u * 4u);
    memset(transp, 0xff, 1024u * 768u * 4u);
    memset(semi, 0xff, (size_t)TEST_TILE_BYTES);
    memset(semi_small, 0xff, 64u * 64u * 4u);
    memset(semi_big, 0xff, 768u * 768u * 4u);
    free(land);
    free(port);
    free(transp);
    free(semi);
    free(semi_small);
    free(semi_big);

    const uint8_t *px = gw_art_pixels(async);
    /* Verify landscape crop produced pure green (20, 210, 40, 255) everywhere in slot 0. */
    for (int y = 0; y < GW_ART_SIDE; y += 31) {
        for (int x = 0; x < GW_ART_SIDE; x += 31) {
            const uint8_t *p = atlas_pixel_at(px, 0, x, y);
            CHECK(p[0] == 20 && p[1] == 210 && p[2] == 40 && p[3] == 255);
        }
    }
    /* Verify portrait crop produced pure blue (30, 60, 230, 255) everywhere in slot 1. */
    for (int y = 0; y < GW_ART_SIDE; y += 31) {
        for (int x = 0; x < GW_ART_SIDE; x += 31) {
            const uint8_t *p = atlas_pixel_at(px, 1, x, y);
            CHECK(p[0] == 30 && p[1] == 60 && p[2] == 230 && p[3] == 255);
        }
    }
    /* Verify alpha=0 white composited onto dark backdrop (< 24 each channel, alpha 255). */
    const uint8_t *p2 = atlas_pixel_at(px, 2, 192, 192);
    CHECK(p2[0] < 24 && p2[1] < 24 && p2[2] < 24 && p2[3] == 255);

    /* Verify alpha=128 matches across 1:1, upscale, and downscale paths and is premultiplied onto dark. */
    const uint8_t *p3 = atlas_pixel_at(px, 3, 192, 192);
    const uint8_t *p4 = atlas_pixel_at(px, 4, 192, 192);
    const uint8_t *p5 = atlas_pixel_at(px, 5, 192, 192);
    CHECK(p3[0] > 95 && p3[0] < 115 && p3[1] > 48 && p3[1] < 64 && p3[2] > 24 && p3[2] < 40 && p3[3] == 255);
    CHECK(memcmp(p3, p4, 4) == 0);
    CHECK(memcmp(p3, p5, 4) == 0);

    /* Follow-up frame with NULL pointers and unchanged image_revision keeps cached real art without crashing. */
    uint64_t rev_cached = gw_art_revision(async);
    for (int s = 0; s < GW_TRACKS; s++) {
        f.tracks[s].rgba = NULL;
        f.tracks[s].width = 0;
        f.tracks[s].height = 0;
    }
    CHECK(gw_art_update(async, &f));
    CHECK(!gw_art_pending(async));
    CHECK(gw_art_revision(async) == rev_cached);
    CHECK(memcmp(gw_art_pixels(sync), gw_art_pixels(async), (size_t)TEST_ATLAS_BYTES) == 0);

    gw_art_close(sync);
    gw_art_close(async);
}

static void test_rapid_replacement_and_stale_receipts(void) {
    gw_art *sync = gw_art_open(true);
    gw_art *async = gw_art_open(false);
    CHECK(sync != NULL && async != NULL);

    /* Part A: 60 rapid full-frame sleeve replacements while worker runs concurrently. */
    gw_frame f;
    for (int step = 0; step < 60; step++) {
        memset(&f, 0, sizeof(f));
        f.count = GW_TRACKS;
        for (int s = 0; s < GW_TRACKS; s++) {
            char id[64];
            snprintf(id, sizeof(id), "rapid-%d-%d", step, s);
            uint64_t seed = UINT64_C(0x100000) + (uint64_t)step * 31u + (uint64_t)s * 7u;
            int fam = (step + s) % SLEEVE_V2_FAMILIES;
            make_sleeve_track(&f.tracks[s], id, seed, fam);
        }
        CHECK(gw_art_update(async, &f));
        if ((step % 5) == 0) {
            SDL_Delay(1);
        }
    }

    /* Settle on the final frame and compare byte-for-byte with sync. */
    CHECK(gw_art_update(sync, &f));
    settle_async(async, &f);
    uint64_t settled_rev = gw_art_revision(async);
    CHECK(memcmp(gw_art_pixels(sync), gw_art_pixels(async), (size_t)TEST_ATLAS_BYTES) == 0);

    /* Wait extra time and poll again: no late stale receipt may alter atlas or revision. */
    SDL_Delay(40);
    for (int i = 0; i < 10; i++) {
        CHECK(gw_art_update(async, &f));
        CHECK(!gw_art_pending(async));
        CHECK(gw_art_revision(async) == settled_rev);
    }
    CHECK(memcmp(gw_art_pixels(sync), gw_art_pixels(async), (size_t)TEST_ATLAS_BYTES) == 0);

    /* Part B: Pending sleeve replaced ASAP by real art before worker completes. */
    gw_frame sleeve_f;
    memset(&sleeve_f, 0, sizeof(sleeve_f));
    sleeve_f.count = 1;
    make_sleeve_track(&sleeve_f.tracks[0], "swap-real", UINT64_C(0x9988776655443322), SLEEVE_V2_SUNSET);
    CHECK(gw_art_update(async, &sleeve_f));
    CHECK(gw_art_pending(async));

    uint8_t *red_img = (uint8_t *)malloc(64u * 64u * 4u);
    CHECK(red_img != NULL);
    fill_solid(red_img, 64, 64, 220, 30, 40, 255);

    gw_frame real_f = sleeve_f;
    make_real_track(&real_f.tracks[0], "swap-real", UINT64_C(0x9988776655443322), SLEEVE_V2_SUNSET, 1, red_img, 64, 64);
    CHECK(gw_art_update(sync, &real_f));
    CHECK(gw_art_update(async, &real_f));
    CHECK(!gw_art_pending(async));
    uint64_t real_rev = gw_art_revision(async);
    const uint8_t *p = atlas_pixel_at(gw_art_pixels(async), 0, 100, 100);
    CHECK(p[0] == 220 && p[1] == 30 && p[2] == 40 && p[3] == 255);

    /* Let any in-flight/cancelled sleeve job drain; real art must remain untouched. */
    SDL_Delay(50);
    for (int i = 0; i < 10; i++) {
        CHECK(gw_art_update(async, &real_f));
        CHECK(!gw_art_pending(async));
        CHECK(gw_art_revision(async) == real_rev);
    }
    CHECK(memcmp(gw_art_pixels(sync), gw_art_pixels(async), (size_t)TEST_ATLAS_BYTES) == 0);

    /* Part C: Identity isolation — same image_revision with different id, and same id with higher revision. */
    uint8_t *cyan_img = (uint8_t *)malloc(64u * 64u * 4u);
    uint8_t *gold_img = (uint8_t *)malloc(64u * 64u * 4u);
    CHECK(cyan_img != NULL && gold_img != NULL);
    fill_solid(cyan_img, 64, 64, 30, 210, 220, 255);
    fill_solid(gold_img, 64, 64, 235, 195, 45, 255);

    /* Different id, same image_revision = 1 -> must NOT reuse red_img. */
    make_real_track(&real_f.tracks[0], "swap-other-id", UINT64_C(0x9988776655443322), SLEEVE_V2_SUNSET, 1, cyan_img, 64,
                    64);
    CHECK(gw_art_update(async, &real_f));
    CHECK(gw_art_revision(async) == real_rev + 1);
    p = atlas_pixel_at(gw_art_pixels(async), 0, 100, 100);
    CHECK(p[0] == 30 && p[1] == 210 && p[2] == 220 && p[3] == 255);

    /* Same id, image_revision 1 -> 2 -> must update to gold_img. */
    make_real_track(&real_f.tracks[0], "swap-other-id", UINT64_C(0x9988776655443322), SLEEVE_V2_SUNSET, 2, gold_img, 64,
                    64);
    CHECK(gw_art_update(async, &real_f));
    CHECK(gw_art_revision(async) == real_rev + 2);
    p = atlas_pixel_at(gw_art_pixels(async), 0, 100, 100);
    CHECK(p[0] == 235 && p[1] == 195 && p[2] == 45 && p[3] == 255);

    /* Revert back to image_revision 0 (missing art) -> settles to exact Sleeve V2 sync bytes. */
    make_sleeve_track(&real_f.tracks[0], "swap-other-id", UINT64_C(0x9988776655443322), SLEEVE_V2_SUNSET);
    CHECK(gw_art_update(sync, &real_f));
    CHECK(gw_art_update(async, &real_f));
    settle_async(async, &real_f);
    CHECK(memcmp(gw_art_pixels(sync), gw_art_pixels(async), (size_t)TEST_ATLAS_BYTES) == 0);

    /* Part D: Cancel-and-return stress — request A, cancel to B mid-flight, immediately return to A. */
    gw_frame fa, fb;
    memset(&fa, 0, sizeof(fa));
    memset(&fb, 0, sizeof(fb));
    fa.count = 1;
    fb.count = 1;
    make_sleeve_track(&fa.tracks[0], "bounce-A", UINT64_C(0x123456789abcdef0), SLEEVE_V2_NOCTURNE);
    make_sleeve_track(&fb.tracks[0], "bounce-B", UINT64_C(0x0fedcba987654321), SLEEVE_V2_ALPINE);
    for (int round = 0; round < 10; round++) {
        char ida[32], idb[32];
        snprintf(ida, sizeof(ida), "bounce-A-%d", round);
        snprintf(idb, sizeof(idb), "bounce-B-%d", round);
        make_sleeve_track(&fa.tracks[0], ida, UINT64_C(0x55550000) + (uint64_t)round, SLEEVE_V2_NOCTURNE);
        make_sleeve_track(&fb.tracks[0], idb, UINT64_C(0xaaaa0000) + (uint64_t)round, SLEEVE_V2_ALPINE);
        CHECK(gw_art_update(async, &fa));
        SDL_Delay(1);
        CHECK(gw_art_update(async, &fb));
        SDL_Delay(1);
        CHECK(gw_art_update(async, &fa));
        CHECK(gw_art_update(sync, &fa));
        settle_async(async, &fa);
        CHECK(memcmp(gw_art_pixels(sync), gw_art_pixels(async), (size_t)TEST_ATLAS_BYTES) == 0);
    }

    free(red_img);
    free(cyan_img);
    free(gold_img);
    gw_art_close(sync);
    gw_art_close(async);
}

int main(void) {
    test_null_and_empty();
    test_sync_async_exact_bytes_and_steady();
    test_reorder_and_duplicates();
    test_alpha_crop_and_borrowed_pointers();
    test_rapid_replacement_and_stale_receipts();
    printf("all gw_art tests passed\n");
    return 0;
}
