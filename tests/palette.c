#include <ushpar/palette.h>

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fprintf(stderr, "palette test failed at line %d: %s\n", __LINE__, #cond);                                  \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

typedef struct lab3 {
    float l;
    float a;
    float b;
} lab3;

static float lin_luma(const float c[3]) {
    return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
}

static lab3 lin_to_oklab(const float c[3]) {
    float l = 0.4122214708f * c[0] + 0.5363325363f * c[1] + 0.0514459929f * c[2];
    float m = 0.2119034982f * c[0] + 0.6806995451f * c[1] + 0.1073969566f * c[2];
    float s = 0.0883024619f * c[0] + 0.2817188376f * c[1] + 0.6299787005f * c[2];
    float l_ = cbrtf(fmaxf(l, 0.0f));
    float m_ = cbrtf(fmaxf(m, 0.0f));
    float s_ = cbrtf(fmaxf(s, 0.0f));
    return (lab3){
        .l = 0.2104542553f * l_ + 0.7936177850f * m_ - 0.0040720468f * s_,
        .a = 1.9779984951f * l_ - 2.4285922050f * m_ + 0.4505937099f * s_,
        .b = 0.0259040371f * l_ + 0.7827717662f * m_ - 0.8086757660f * s_,
    };
}

static float lab_chroma(const float c[3]) {
    lab3 x = lin_to_oklab(c);
    return sqrtf(x.a * x.a + x.b * x.b);
}

static float lab_dist(const float c0[3], const float c1[3]) {
    lab3 a = lin_to_oklab(c0);
    lab3 b = lin_to_oklab(c1);
    float dl = a.l - b.l;
    float da = a.a - b.a;
    float db = a.b - b.b;
    return sqrtf(dl * dl + da * da + db * db);
}

static float palette_dist(const usp_palette *a, const usp_palette *b) {
    float d0 = lab_dist(a->dusk, b->dusk);
    float d1 = lab_dist(a->warm, b->warm);
    float d2 = lab_dist(a->cool, b->cool);
    float d3 = lab_dist(a->glint, b->glint);
    float m = d0 > d1 ? d0 : d1;
    if (d2 > m) {
        m = d2;
    }
    if (d3 > m) {
        m = d3;
    }
    return m;
}

static bool palette_exact_equal(const usp_palette *a, const usp_palette *b) {
    for (int i = 0; i < 3; i++) {
        if (a->dusk[i] != b->dusk[i] || a->warm[i] != b->warm[i] || a->cool[i] != b->cool[i] ||
            a->glint[i] != b->glint[i]) {
            return false;
        }
    }
    return a->chroma == b->chroma && a->warmth == b->warmth && a->luminance == b->luminance &&
           a->coverage == b->coverage && a->monochrome == b->monochrome;
}

static float tonemap_display(float lin) {
    float c = lin < 0.0f ? 0.0f : lin;
    float s = c < 0.65f ? c : 0.65f + 0.35f * (1.0f - expf(-(c - 0.65f) / 0.35f));
    return sqrtf(s < 0.0f ? 0.0f : s);
}

static void check_palette_invariants(const usp_palette *p) {
    const float *roles[4] = {p->dusk, p->warm, p->cool, p->glint};
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 3; c++) {
            CHECK(isfinite(roles[r][c]));
            CHECK(roles[r][c] >= 0.0f && roles[r][c] <= 1.0f);
        }
    }
    CHECK(isfinite(p->chroma) && p->chroma >= 0.0f && p->chroma <= 1.0f);
    CHECK(isfinite(p->warmth) && p->warmth >= -1.0f && p->warmth <= 1.0f);
    CHECK(isfinite(p->luminance) && p->luminance >= 0.0f && p->luminance <= 1.0f);
    CHECK(isfinite(p->coverage) && p->coverage >= 0.0f && p->coverage <= 1.0f);

    float yd = lin_luma(p->dusk);
    float yc = lin_luma(p->cool);
    float yw = lin_luma(p->warm);
    float yg = lin_luma(p->glint);
    CHECK(yd >= 0.012f && yd <= 0.055f);
    CHECK(yc >= 0.12f);
    CHECK(yw >= 0.20f);
    CHECK(yg >= 0.65f);

    lab3 ld = lin_to_oklab(p->dusk);
    lab3 lc = lin_to_oklab(p->cool);
    lab3 lw = lin_to_oklab(p->warm);
    lab3 lg = lin_to_oklab(p->glint);
    CHECK(lw.l - ld.l >= 0.30f);
    CHECK(lc.l - ld.l >= 0.25f);
    CHECK(lg.l - (lw.l > lc.l ? lw.l : lc.l) >= 0.08f);

    /* Dimmed-state visibility and readability floor under 0.35x light gain. */
    float dim_dusk = tonemap_display(yd * 0.26f * 0.35f);
    float dim_warm = tonemap_display(yw * 0.35f);
    float dim_cool = tonemap_display(yc * 0.35f);
    CHECK(dim_dusk >= 0.030f);
    CHECK(dim_warm - dim_dusk >= 0.20f);
    CHECK(dim_cool - dim_dusk >= 0.14f);
}

static void fill_solid(uint8_t *buf, int w, int h, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    for (int i = 0; i < w * h; i++) {
        buf[i * 4 + 0] = r;
        buf[i * 4 + 1] = g;
        buf[i * 4 + 2] = b;
        buf[i * 4 + 3] = a;
    }
}

static void fill_split_h(uint8_t *buf, int w, int h, const uint8_t left[4], const uint8_t right[4]) {
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const uint8_t *c = x < w / 2 ? left : right;
            size_t idx = ((size_t)y * (size_t)w + (size_t)x) * 4u;
            buf[idx + 0] = c[0];
            buf[idx + 1] = c[1];
            buf[idx + 2] = c[2];
            buf[idx + 3] = c[3];
        }
    }
}

static void test_invalid_inputs(void) {
    uint8_t px[16] = {120, 80, 200, 255, 120, 80, 200, 255, 120, 80, 200, 255, 120, 80, 200, 255};
    usp_palette sentinel = {
        .dusk = {0.11f, 0.22f, 0.33f},
        .warm = {0.44f, 0.55f, 0.66f},
        .cool = {0.77f, 0.88f, 0.99f},
        .glint = {0.12f, 0.34f, 0.56f},
        .chroma = 0.78f,
        .warmth = -0.25f,
        .luminance = 0.50f,
        .coverage = 0.90f,
        .monochrome = true,
    };
    usp_palette out = sentinel;

    CHECK(!usp_palette_from_rgba(NULL, 2, 2, 0, &out));
    CHECK(palette_exact_equal(&out, &sentinel));

    CHECK(!usp_palette_from_rgba(px, 2, 2, 0, NULL));
    CHECK(!usp_palette_from_rgba(px, 0, 2, 0, &out));
    CHECK(palette_exact_equal(&out, &sentinel));

    CHECK(!usp_palette_from_rgba(px, 2, 0, 0, &out));
    CHECK(!usp_palette_from_rgba(px, -4, 2, 0, &out));
    CHECK(!usp_palette_from_rgba(px, 2, -1, 0, &out));
    CHECK(!usp_palette_from_rgba(px, 2, 2, 7, &out));
    CHECK(!usp_palette_from_rgba(px, 2, 2, 1, &out));
    CHECK(!usp_palette_from_rgba(px, 2, 4, SIZE_MAX / 2u, &out));
    CHECK(palette_exact_equal(&out, &sentinel));
}

static void test_alpha_empty_and_stride(void) {
    enum { SIDE = 64 };
    uint8_t a[SIDE * SIDE * 4];
    uint8_t b[SIDE * SIDE * 4];

    /* Fully transparent images with different hidden RGB yield the exact default palette. */
    fill_solid(a, SIDE, SIDE, 255, 20, 10, 0);
    fill_solid(b, SIDE, SIDE, 10, 240, 180, 0);
    usp_palette pa = {0};
    usp_palette pb = {0};
    usp_palette def = usp_palette_default();
    check_palette_invariants(&def);

    CHECK(usp_palette_from_rgba(a, SIDE, SIDE, 0, &pa));
    CHECK(usp_palette_from_rgba(b, SIDE, SIDE, 0, &pb));
    CHECK(palette_exact_equal(&pa, &pb));
    CHECK(palette_exact_equal(&pa, &def));
    CHECK(pa.coverage == 0.0f && pa.monochrome);

    /* Transparent pixels with bright green garbage must not pollute a centered crimson emblem. */
    fill_solid(a, SIDE, SIDE, 0, 255, 0, 0);
    fill_solid(b, SIDE, SIDE, 0, 0, 0, 0);
    for (int y = 20; y < 44; y++) {
        for (int x = 20; x < 44; x++) {
            size_t idx = ((size_t)y * SIDE + (size_t)x) * 4u;
            a[idx + 0] = 210;
            a[idx + 1] = 42;
            a[idx + 2] = 56;
            a[idx + 3] = 255;
            b[idx + 0] = 210;
            b[idx + 1] = 42;
            b[idx + 2] = 56;
            b[idx + 3] = 255;
        }
    }
    CHECK(usp_palette_from_rgba(a, SIDE, SIDE, 0, &pa));
    CHECK(usp_palette_from_rgba(b, SIDE, SIDE, 0, &pb));
    CHECK(palette_exact_equal(&pa, &pb));
    CHECK(!pa.monochrome && pa.coverage > 0.10f && pa.coverage < 0.25f);
    CHECK(pa.warm[0] > pa.warm[1] * 2.0f);

    /* Semitransparent uniform cover reports partial coverage and valid palette. */
    fill_solid(a, SIDE, SIDE, 40, 160, 210, 128);
    CHECK(usp_palette_from_rgba(a, SIDE, SIDE, 0, &pa));
    check_palette_invariants(&pa);
    CHECK(!pa.monochrome && fabsf(pa.coverage - 128.0f / 255.0f) < 0.02f);

    /* Padded stride with garbage tail bytes matches tightly packed output bit-for-bit. */
    enum { PAD = 37, STRIDE = SIDE * 4 + PAD };
    uint8_t padded[SIDE * STRIDE];
    memset(padded, 0xEE, sizeof(padded));
    for (int y = 0; y < SIDE; y++) {
        memcpy(padded + (size_t)y * STRIDE, b + (size_t)y * SIDE * 4u, SIDE * 4u);
    }
    usp_palette p_explicit = {0};
    usp_palette p_padded = {0};
    CHECK(usp_palette_from_rgba(b, SIDE, SIDE, SIDE * 4u, &p_explicit));
    CHECK(usp_palette_from_rgba(padded, SIDE, SIDE, STRIDE, &p_padded));
    CHECK(palette_exact_equal(&pb, &p_explicit));
    CHECK(palette_exact_equal(&pb, &p_padded));
}

static void test_narrow_and_extreme_dimensions(void) {
    /* 1x1 pixel images. */
    const uint8_t px_gold[4] = {235, 175, 45, 255};
    const uint8_t px_zero[4] = {90, 200, 10, 0};
    usp_palette p1 = {0};
    usp_palette p0 = {0};
    CHECK(usp_palette_from_rgba(px_gold, 1, 1, 0, &p1));
    check_palette_invariants(&p1);
    CHECK(!p1.monochrome && p1.coverage == 1.0f);
    CHECK(usp_palette_from_rgba(px_zero, 1, 1, 0, &p0));
    CHECK(p0.coverage == 0.0f && p0.monochrome);

    /* Very narrow 1x4096 strip with distinct color in the lower half verifies full-span sampling. */
    enum { LONG_DIM = 4096 };
    uint8_t *strip = calloc(LONG_DIM, 4u);
    CHECK(strip != NULL);
    for (int i = 0; i < LONG_DIM; i++) {
        if (i < LONG_DIM / 2) {
            strip[i * 4 + 0] = 36;
            strip[i * 4 + 1] = 28;
            strip[i * 4 + 2] = 74;
        } else {
            strip[i * 4 + 0] = 242;
            strip[i * 4 + 1] = 132;
            strip[i * 4 + 2] = 48;
        }
        strip[i * 4 + 3] = 255;
    }

    usp_palette ptall = {0};
    usp_palette pwide = {0};
    CHECK(usp_palette_from_rgba(strip, 1, LONG_DIM, 0, &ptall));
    CHECK(usp_palette_from_rgba(strip, LONG_DIM, 1, 0, &pwide));
    check_palette_invariants(&ptall);
    check_palette_invariants(&pwide);
    CHECK(palette_exact_equal(&ptall, &pwide));
    CHECK(!ptall.monochrome);
    CHECK(ptall.warm[0] > ptall.warm[2] * 2.0f);
    CHECK(ptall.cool[2] > ptall.cool[1] * 1.5f);

    /* 2x2048 and 2048x2 strips. */
    usp_palette p2a = {0};
    usp_palette p2b = {0};
    CHECK(usp_palette_from_rgba(strip, 2, LONG_DIM / 2, 0, &p2a));
    CHECK(usp_palette_from_rgba(strip, LONG_DIM / 2, 2, 0, &p2b));
    check_palette_invariants(&p2a);
    check_palette_invariants(&p2b);
    free(strip);
}

static void test_monochrome_and_dark_covers(void) {
    enum { SIDE = 96 };
    uint8_t *buf = calloc((size_t)SIDE * SIDE, 4u);
    CHECK(buf != NULL);

    usp_palette p_black = {0};
    usp_palette p_mid = {0};
    usp_palette p_white = {0};
    usp_palette p_dark_plum = {0};

    fill_solid(buf, SIDE, SIDE, 0, 0, 0, 255);
    CHECK(usp_palette_from_rgba(buf, SIDE, SIDE, 0, &p_black));

    fill_solid(buf, SIDE, SIDE, 128, 128, 128, 255);
    CHECK(usp_palette_from_rgba(buf, SIDE, SIDE, 0, &p_mid));

    fill_solid(buf, SIDE, SIDE, 250, 250, 250, 255);
    CHECK(usp_palette_from_rgba(buf, SIDE, SIDE, 0, &p_white));

    const usp_palette *monos[3] = {&p_black, &p_mid, &p_white};
    for (int i = 0; i < 3; i++) {
        check_palette_invariants(monos[i]);
        CHECK(monos[i]->monochrome);
        CHECK(lab_chroma(monos[i]->dusk) <= 0.022f);
        CHECK(lab_chroma(monos[i]->cool) <= 0.022f);
        CHECK(lab_chroma(monos[i]->warm) <= 0.022f);
        CHECK(lab_chroma(monos[i]->glint) <= 0.022f);
        CHECK(lin_luma(monos[i]->dusk) < lin_luma(monos[i]->cool));
        CHECK(lin_luma(monos[i]->cool) < lin_luma(monos[i]->warm));
        CHECK(lin_luma(monos[i]->warm) < lin_luma(monos[i]->glint));
    }
    CHECK(lin_luma(p_white.dusk) > lin_luma(p_black.dusk));
    CHECK(lin_luma(p_white.warm) > lin_luma(p_black.warm));

    /* Near-black chromatic cover stays visible and preserves its plum/violet hue. */
    fill_solid(buf, SIDE, SIDE, 12, 3, 24, 255);
    CHECK(usp_palette_from_rgba(buf, SIDE, SIDE, 0, &p_dark_plum));
    check_palette_invariants(&p_dark_plum);
    CHECK(!p_dark_plum.monochrome);
    CHECK(p_dark_plum.cool[2] > p_dark_plum.cool[1] * 2.0f);
    CHECK(palette_dist(&p_dark_plum, &p_black) >= 0.09f);

    free(buf);
}

static void test_warm_cool_bimodal_and_subtle_art(void) {
    enum { SIDE = 128 };
    uint8_t *buf = calloc((size_t)SIDE * SIDE, 4u);
    CHECK(buf != NULL);

    /* Warm crimson cover: warm is crimson, cool is twilight violet (not fixed cyan). */
    usp_palette p_crimson = {0};
    fill_solid(buf, SIDE, SIDE, 185, 28, 38, 255);
    CHECK(usp_palette_from_rgba(buf, SIDE, SIDE, 0, &p_crimson));
    check_palette_invariants(&p_crimson);
    CHECK(!p_crimson.monochrome && p_crimson.warmth > 0.4f);
    CHECK(p_crimson.warm[0] > p_crimson.warm[1] * 2.5f);
    CHECK(p_crimson.cool[2] > p_crimson.cool[1] * 2.0f);
    CHECK(lab_dist(p_crimson.warm, p_crimson.cool) >= 0.20f);

    /* Cool cobalt ocean cover: cool is cobalt blue, warm is rose-coral (not fixed amber). */
    usp_palette p_cobalt = {0};
    fill_solid(buf, SIDE, SIDE, 28, 72, 205, 255);
    CHECK(usp_palette_from_rgba(buf, SIDE, SIDE, 0, &p_cobalt));
    check_palette_invariants(&p_cobalt);
    CHECK(!p_cobalt.monochrome && p_cobalt.warmth < -0.4f);
    CHECK(p_cobalt.cool[2] > p_cobalt.cool[0] * 3.0f);
    CHECK(p_cobalt.warm[2] > 0.20f);
    CHECK(lab_dist(p_cobalt.warm, p_cobalt.cool) >= 0.20f);

    /* Emerald forest cover: cool is green, warm is golden-amber-olive. */
    usp_palette p_emerald = {0};
    fill_solid(buf, SIDE, SIDE, 28, 128, 64, 255);
    CHECK(usp_palette_from_rgba(buf, SIDE, SIDE, 0, &p_emerald));
    check_palette_invariants(&p_emerald);
    CHECK(!p_emerald.monochrome);
    CHECK(p_emerald.cool[1] > p_emerald.cool[0] * 2.0f && p_emerald.cool[1] > p_emerald.cool[2] * 2.0f);
    CHECK(p_emerald.warm[0] > p_emerald.warm[2] * 3.0f);

    /* Bimodal sunset + twilight violet cover preserves both cover hues. */
    usp_palette p_sunset = {0};
    const uint8_t violet[4] = {74, 46, 138, 255};
    const uint8_t sunset[4] = {244, 136, 56, 255};
    fill_split_h(buf, SIDE, SIDE, violet, sunset);
    CHECK(usp_palette_from_rgba(buf, SIDE, SIDE, 0, &p_sunset));
    check_palette_invariants(&p_sunset);
    CHECK(p_sunset.warm[0] > p_sunset.warm[1] && p_sunset.warm[1] > p_sunset.warm[2]);
    CHECK(p_sunset.cool[2] > p_sunset.cool[0] && p_sunset.cool[0] > p_sunset.cool[1]);
    CHECK(lab_dist(p_sunset.warm, p_sunset.cool) >= 0.22f);

    /* Bimodal synthwave cyan + hot magenta preserves both cover hues. */
    usp_palette p_synth = {0};
    const uint8_t cyan[4] = {20, 198, 224, 255};
    const uint8_t magenta[4] = {232, 48, 152, 255};
    fill_split_h(buf, SIDE, SIDE, cyan, magenta);
    CHECK(usp_palette_from_rgba(buf, SIDE, SIDE, 0, &p_synth));
    check_palette_invariants(&p_synth);
    CHECK(p_synth.cool[2] > p_synth.cool[0] * 2.0f && p_synth.cool[1] > p_synth.cool[0] * 2.0f);
    CHECK(p_synth.warm[0] > p_synth.warm[1] * 2.0f && p_synth.warm[2] > p_synth.warm[1]);

    /* Four subtle low-chroma covers each yield unique, non-monochrome palettes. */
    const uint8_t subtle_rgb[4][3] = {
        {152, 164, 155}, /* sage */
        {158, 146, 130}, /* sepia */
        {234, 218, 222}, /* blush */
        {118, 128, 144}, /* slate */
    };
    usp_palette subtle[4];
    for (int i = 0; i < 4; i++) {
        fill_solid(buf, SIDE, SIDE, subtle_rgb[i][0], subtle_rgb[i][1], subtle_rgb[i][2], 255);
        CHECK(usp_palette_from_rgba(buf, SIDE, SIDE, 0, &subtle[i]));
        check_palette_invariants(&subtle[i]);
        CHECK(!subtle[i].monochrome);
    }
    for (int i = 0; i < 4; i++) {
        for (int j = i + 1; j < 4; j++) {
            CHECK(palette_dist(&subtle[i], &subtle[j]) >= 0.05f);
        }
    }
    CHECK(subtle[1].warmth > 0.2f && subtle[2].warmth > 0.2f);
    CHECK(subtle[0].warmth < 0.0f && subtle[3].warmth < -0.2f);

    /* Determinism check: re-running after unrelated covers produces exact equality. */
    usp_palette p_crimson_again = {0};
    fill_solid(buf, SIDE, SIDE, 185, 28, 38, 255);
    CHECK(usp_palette_from_rgba(buf, SIDE, SIDE, 0, &p_crimson_again));
    CHECK(palette_exact_equal(&p_crimson, &p_crimson_again));

    free(buf);
}

int main(void) {
    test_invalid_inputs();
    test_alpha_empty_and_stride();
    test_narrow_and_extreme_dimensions();
    test_monochrome_and_dark_covers();
    test_warm_cool_bimodal_and_subtle_art();
    puts("palette tests passed");
    return 0;
}
