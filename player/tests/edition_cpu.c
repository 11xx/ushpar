#define _POSIX_C_SOURCE 200809L

#include "edition_cpu.h"

#include <math.h>
#include <png.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void fail_check(const char *expr, const char *file, int line) {
    fprintf(stderr, "FAIL %s:%d: %s\n", file, line, expr);
    exit(1);
}

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fail_check(#cond, __FILE__, __LINE__);                                                                     \
        }                                                                                                              \
    } while (0)

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec * 1e-6;
}

static void set_v4(gw_uniforms *u, int idx, float a, float b, float c, float d) {
    u->params[idx][0] = a;
    u->params[idx][1] = b;
    u->params[idx][2] = c;
    u->params[idx][3] = d;
}

static bool write_png(const char *path, int w, int h, const uint8_t *rgba) {
    FILE *fp = fopen(path, "wb");
    if (fp == NULL) {
        return false;
    }
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (png == NULL) {
        fclose(fp);
        return false;
    }
    png_infop info = png_create_info_struct(png);
    if (info == NULL) {
        png_destroy_write_struct(&png, NULL);
        fclose(fp);
        return false;
    }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_write_struct(&png, &info);
        fclose(fp);
        return false;
    }
    png_init_io(png, fp);
    png_set_IHDR(png, info, (png_uint_32)w, (png_uint_32)h, 8, PNG_COLOR_TYPE_RGBA, PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png, info);
    for (int y = 0; y < h; ++y) {
        png_const_bytep row = rgba + (size_t)y * (size_t)w * 4u;
        png_write_row(png, row);
    }
    png_write_end(png, NULL);
    png_destroy_write_struct(&png, &info);
    fclose(fp);
    return true;
}

/* Synthetic sunset-over-clouds artwork in slot 0 matching the warm/violet test palette. */
static void fill_sunset_atlas(uint8_t *atlas) {
    memset(atlas, 0, (size_t)GW_ART_W * (size_t)GW_ART_H * 4u);
    for (int y = 0; y < GW_ART_SIDE; ++y) {
        float v = (float)y / (float)(GW_ART_SIDE - 1);
        uint8_t *dst = atlas + (size_t)y * (size_t)GW_ART_W * 4u;
        for (int x = 0; x < GW_ART_SIDE; ++x) {
            float u = (float)x / (float)(GW_ART_SIDE - 1);
            float dx = u - 0.68f;
            float dy = v - 0.36f;
            float sun = 1.0f / (1.0f + (dx * dx + dy * dy) * 38.0f);
            float ridge = 0.54f - 0.14f * expf(-((u - 0.45f) * 5.2f) * ((u - 0.45f) * 5.2f)) -
                          0.09f * expf(-((u - 0.64f) * 6.5f) * ((u - 0.64f) * 6.5f));
            float r = 74.0f + 145.0f * (1.0f - v) + 195.0f * sun;
            float g = 56.0f + 88.0f * (1.0f - v) + 185.0f * sun;
            float b = 122.0f + 62.0f * (1.0f - v) + 125.0f * sun;
            if (v > ridge && v < 0.78f) {
                r = 46.0f + 40.0f * (u - 0.2f) + 60.0f * sun;
                g = 36.0f + 26.0f * (1.0f - v) + 35.0f * sun;
                b = 88.0f + 42.0f * (1.0f - u);
            } else if (v >= 0.78f) {
                float c = 0.5f + 0.5f * sinf(u * 14.0f + v * 9.0f);
                r = 165.0f + 75.0f * c;
                g = 112.0f + 62.0f * c;
                b = 148.0f + 54.0f * c;
            }
            dst[x * 4 + 0] = (uint8_t)(r > 255.0f ? 255.0f : (r < 0.0f ? 0.0f : r));
            dst[x * 4 + 1] = (uint8_t)(g > 255.0f ? 255.0f : (g < 0.0f ? 0.0f : g));
            dst[x * 4 + 2] = (uint8_t)(b > 255.0f ? 255.0f : (b < 0.0f ? 0.0f : b));
            dst[x * 4 + 3] = 255u;
        }
    }
}

/* High-contrast quadrant cover in slot 0 to verify exact label rotation in Groove. */
static void fill_quadrant_atlas(uint8_t *atlas) {
    memset(atlas, 0, (size_t)GW_ART_W * (size_t)GW_ART_H * 4u);
    for (int y = 0; y < GW_ART_SIDE; ++y) {
        uint8_t *dst = atlas + (size_t)y * (size_t)GW_ART_W * 4u;
        for (int x = 0; x < GW_ART_SIDE; ++x) {
            bool right = x >= GW_ART_SIDE / 2;
            bool bottom = y >= GW_ART_SIDE / 2;
            uint8_t r = (!right && !bottom) ? 245u : (right && bottom ? 240u : 20u);
            uint8_t g = (right && !bottom) ? 235u : (right && bottom ? 210u : 24u);
            uint8_t b = (!right && bottom) ? 245u : 28u;
            dst[x * 4 + 0] = r;
            dst[x * 4 + 1] = g;
            dst[x * 4 + 2] = b;
            dst[x * 4 + 3] = 255u;
        }
    }
}

static gw_uniforms make_aurora_uniforms(int w, int h) {
    gw_uniforms u = {0};
    bool portrait = w < h;
    float side = portrait ? (float)w * 0.54f : (float)h * 0.42f;
    float ax = 0.5f * ((float)w - side);
    float ay = (portrait ? 0.16f : 0.14f) * (float)h;
    set_v4(&u, GW_SIZE, (float)w, (float)h, (float)h / 941.0f, 1.25f);
    set_v4(&u, GW_STATE, 0.42f, 0.8f, 1.0f, 3.0f);
    set_v4(&u, GW_MAIN_ART, ax, ay, side, side);
    set_v4(&u, GW_FOOTER_BOX, 0.0f, (float)h * 0.78f, (float)w, (float)h * 0.22f);
    set_v4(&u, GW_FLAGS, 6.0f, 1.0f, 0.0f, 1.0f);
    set_v4(&u, 128, 1.05f, 1.10f, 1.15f, 1.10f);
    set_v4(&u, 129, 0.015f, 0.010f, 0.042f, 1.0f);
    set_v4(&u, 130, 0.96f, 0.44f, 0.18f, 1.0f);
    set_v4(&u, 131, 0.44f, 0.15f, 0.86f, 1.0f);
    set_v4(&u, 132, 1.00f, 0.86f, 0.72f, 1.0f);
    set_v4(&u, 133, 0.12f, 0.55f, 14.2f, 1.15f);
    set_v4(&u, 134, -0.78f, 1.15f, 1.02f, 1.10f);
    set_v4(&u, 135, ax, ay, side, side);
    return u;
}

static gw_uniforms make_groove_uniforms(int w, int h, float bx, float by, float side) {
    gw_uniforms u = {0};
    set_v4(&u, GW_SIZE, (float)w, (float)h, (float)h / 941.0f, 0.0f);
    set_v4(&u, GW_STATE, 0.36f, 0.75f, 1.0f, 2.0f);
    set_v4(&u, GW_MAIN_ART, bx, by, side, side);
    set_v4(&u, GW_FLAGS, 6.0f, 1.0f, 0.0f, 1.0f);
    set_v4(&u, 120, 0.65f, 3.49066f, 0.0f, 0.68f);
    set_v4(&u, 121, 1.0f, 1.15f, 1.05f, 0.85f);
    set_v4(&u, 122, 1.0f, 0.48f, 0.14f, 1.0f);
    set_v4(&u, 123, 0.20f, 0.55f, 1.0f, 1.0f);
    set_v4(&u, 124, -0.68f, 0.76f, 1.0f, 1.0f);
    set_v4(&u, 125, 0.62f, 0.54f, 0.48f, 0.41f);
    set_v4(&u, 126, 0.35f, 0.29f, 0.24f, 0.18f);
    set_v4(&u, 127, 0.84f, 0.72f, 0.0f, 0.0f);
    return u;
}

static double mean_abs_diff(const uint8_t *a, const uint8_t *b, size_t n_px) {
    uint64_t sum = 0u;
    for (size_t i = 0; i < n_px; ++i) {
        for (size_t c = 0; c < 3u; ++c) {
            int d = (int)a[i * 4u + c] - (int)b[i * 4u + c];
            sum += (uint64_t)(d < 0 ? -d : d);
        }
    }
    return (double)sum / (double)(n_px * 3u);
}

static void check_all_opaque(const uint8_t *buf, int w, int h) {
    size_t n = (size_t)w * (size_t)h;
    for (size_t i = 0; i < n; ++i) {
        CHECK(buf[i * 4u + 3u] == 255u);
    }
}

static void test_safety_and_dimensions(const uint8_t *atlas) {
    gw_uniforms u = {0};
    uint8_t tiny[64];
    gw_soft_aurora(0, 10, &u, tiny);
    gw_soft_aurora(10, 0, &u, tiny);
    gw_soft_aurora(4, 4, NULL, tiny);
    gw_soft_aurora(4, 4, &u, NULL);
    gw_soft_groove(0, 10, &u, atlas, tiny);
    gw_soft_groove(4, 4, NULL, atlas, tiny);
    gw_soft_groove(4, 4, &u, atlas, NULL);

    /* Non-finite values must not produce crashes or non-opaque alpha. */
    gw_uniforms bad = {0};
    for (int i = 0; i < GW_PARAMS; ++i) {
        for (int j = 0; j < 4; ++j) {
            bad.params[i][j] = (i & 1) ? NAN : INFINITY;
        }
    }
    set_v4(&bad, GW_MAIN_ART, 2.0f, 2.0f, 28.0f, 28.0f);
    uint8_t buf32[32 * 32 * 4];
    memset(buf32, 0x11, sizeof(buf32));
    gw_soft_aurora(32, 32, &bad, buf32);
    check_all_opaque(buf32, 32, 32);
    gw_soft_groove(32, 32, &bad, NULL, buf32);
    check_all_opaque(buf32, 32, 32);

    /* Dimension sweep from 1x1 through portrait and 4K. */
    const int dims[][2] = {
        {1, 1}, {2, 2}, {7, 13}, {31, 19}, {32, 32}, {65, 63}, {360, 640}, {3840, 2160},
    };
    for (size_t k = 0; k < sizeof(dims) / sizeof(dims[0]); ++k) {
        int dw = dims[k][0];
        int dh = dims[k][1];
        uint8_t *img = malloc((size_t)dw * (size_t)dh * 4u);
        CHECK(img != NULL);
        gw_uniforms ua = make_aurora_uniforms(dw, dh);
        gw_soft_aurora(dw, dh, &ua, img);
        check_all_opaque(img, dw, dh);

        float side = (float)(dw < dh ? dw : dh);
        gw_uniforms ug = make_groove_uniforms(dw, dh, 0.0f, 0.0f, side);
        gw_soft_groove(dw, dh, &ug, atlas, img);
        check_all_opaque(img, dw, dh);
        free(img);
    }

    /* Backdrop scale ratio (0.5x pass) runs cleanly without bounds issues. */
    uint8_t *half = malloc(320u * 180u * 4u);
    CHECK(half != NULL);
    gw_uniforms us = make_aurora_uniforms(640, 360);
    set_v4(&us, GW_BACKDROP_SCALE, 2.0f, 2.0f, 0.0f, 0.0f);
    gw_soft_aurora(320, 180, &us, half);
    check_all_opaque(half, 320, 180);
    free(half);
}

static void test_groove_hero_isolation(const uint8_t *atlas) {
    const int w = 256, h = 256;
    uint8_t *buf = malloc((size_t)w * (size_t)h * 4u);
    CHECK(buf != NULL);
    for (int i = 0; i < w * h; ++i) {
        buf[i * 4 + 0] = 0x5Au;
        buf[i * 4 + 1] = 0xA5u;
        buf[i * 4 + 2] = 0x3Cu;
        buf[i * 4 + 3] = 0x77u;
    }
    gw_uniforms u = make_groove_uniforms(w, h, 40.0f, 36.0f, 160.0f);
    gw_soft_groove(w, h, &u, atlas, buf);

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const uint8_t *p = buf + ((size_t)y * (size_t)w + (size_t)x) * 4u;
            bool inside = x >= 40 && x < 200 && y >= 36 && y < 196;
            if (inside) {
                CHECK(p[3] == 255u);
            } else {
                CHECK(p[0] == 0x5Au && p[1] == 0xA5u && p[2] == 0x3Cu && p[3] == 0x77u);
            }
        }
    }
    free(buf);
}

static void test_aurora_captions(void) {
    enum { W = 512, H = 288 };
    uint8_t *a = malloc(W * H * 4);
    uint8_t *b = malloc(W * H * 4);
    CHECK(a && b);
    gw_uniforms u = make_aurora_uniforms(W, H);
    set_v4(&u, 134, 0, 0, 0, 0);
    set_v4(&u, 128, 0, 0, 0, 0);
    gw_soft_aurora(W, H, &u, a);
    /* Authored zero must survive even when every effect is switched off. */
    u.params[133][2] += 3;
    u.params[134][0] += 1.8f;
    gw_soft_aurora(W, H, &u, b);
    CHECK(!memcmp(a, b, W * H * 4));
    set_v4(&u, 128, 1, 1, 1, 0);
    set_v4(&u, 138, 64, 75, 96, 26);
    gw_soft_aurora(W, H, &u, a);
    u.params[138][0] = W - 160;
    gw_soft_aurora(W, H, &u, b);
    int left = 0, right = 0;
    for (int x = 90; x < 134; x++) {
        for (int y = 81; y < 95; y++) {
            int i = (W * y + x) * 4, j = (W * y + W - x) * 4;
            left += b[i] - a[i];
            right += a[j] - b[j];
        }
    }
    CHECK(left > 4000 && right > 4000);
    CHECK(!memcmp(a + W * 235 * 4, b + W * 235 * 4, W * (H - 235) * 4));
    free(b);
    free(a);
}

static void test_aurora_reactivity(void) {
    const int w = 320, h = 180;
    size_t n = (size_t)w * (size_t)h;
    uint8_t *base = malloc(n * 4u);
    uint8_t *alt = malloc(n * 4u);
    CHECK(base != NULL && alt != NULL);

    gw_uniforms u0 = make_aurora_uniforms(w, h);
    gw_soft_aurora(w, h, &u0, base);

    /* Verify material, color, phase, drive, depth, and orbit parameters react visibly. */
    gw_uniforms u = u0;
    u.params[128][0] = 1.9f;
    gw_soft_aurora(w, h, &u, alt);
    CHECK(mean_abs_diff(base, alt, n) > 1.5);

    u = u0;
    u.params[128][1] = 1.9f;
    gw_soft_aurora(w, h, &u, alt);
    CHECK(mean_abs_diff(base, alt, n) > 1.0);

    u = u0;
    u.params[128][2] = 0.25f;
    gw_soft_aurora(w, h, &u, alt);
    CHECK(mean_abs_diff(base, alt, n) > 8.0);

    u = u0;
    u.params[128][3] = 0.0f;
    gw_soft_aurora(w, h, &u, alt);
    CHECK(mean_abs_diff(base, alt, n) > 0.15);

    u = u0;
    set_v4(&u, 130, 0.10f, 0.90f, 0.55f, 1.0f);
    gw_soft_aurora(w, h, &u, alt);
    CHECK(mean_abs_diff(base, alt, n) > 6.0);

    u = u0;
    u.params[133][0] = -0.45f;
    gw_soft_aurora(w, h, &u, alt);
    CHECK(mean_abs_diff(base, alt, n) > 2.5);

    u = u0;
    u.params[133][2] = 86395.0f;
    gw_soft_aurora(w, h, &u, alt);
    check_all_opaque(alt, w, h);
    CHECK(mean_abs_diff(base, alt, n) > 2.0);

    u = u0;
    u.params[134][0] += 1.6f;
    gw_soft_aurora(w, h, &u, alt);
    CHECK(mean_abs_diff(base, alt, n) > 0.4);

    /* Reduced motion freezes phase animation identically. */
    gw_uniforms ur1 = u0;
    ur1.params[GW_FLAGS][2] = 1.0f;
    ur1.params[133][2] = 10.0f;
    gw_uniforms ur2 = ur1;
    ur2.params[133][2] = 5000.0f;
    gw_soft_aurora(w, h, &ur1, base);
    gw_soft_aurora(w, h, &ur2, alt);
    CHECK(memcmp(base, alt, n * 4u) == 0);

    free(base);
    free(alt);
}

static void test_groove_reactivity(const uint8_t *atlas, const uint8_t *quad_atlas) {
    const int w = 256, h = 256;
    size_t n = (size_t)w * (size_t)h;
    uint8_t *base = malloc(n * 4u);
    uint8_t *alt = malloc(n * 4u);
    CHECK(base != NULL && alt != NULL);

    gw_uniforms u0 = make_groove_uniforms(w, h, 0.0f, 0.0f, 256.0f);
    gw_soft_groove(w, h, &u0, quad_atlas, base);

    /* Platter rotation must rotate center-print label sampled from atlas slot 0. */
    gw_uniforms u = u0;
    u.params[120][0] = 2.2f;
    gw_soft_groove(w, h, &u, quad_atlas, alt);
    CHECK(mean_abs_diff(base, alt, n) > 2.0);

    /* Needle lift swings tonearm cleanly. */
    u = u0;
    u.params[120][2] = 1.0f;
    gw_soft_groove(w, h, &u, atlas, alt);
    gw_soft_groove(w, h, &u0, atlas, base);
    CHECK(mean_abs_diff(base, alt, n) > 1.2);

    /* Light yaw rotates anisotropic vinyl sheen. */
    u = u0;
    u.params[124][0] = 1.2f;
    gw_soft_groove(w, h, &u, atlas, alt);
    CHECK(mean_abs_diff(base, alt, n) > 2.5);

    /* Material controls: brushed relief, groove definition, lamp gain, wear. */
    u = u0;
    u.params[121][2] = 0.2f;
    gw_soft_groove(w, h, &u, atlas, alt);
    CHECK(mean_abs_diff(base, alt, n) > 4.0);

    /* VU meter reacts directly to params[127].xy. */
    u = u0;
    set_v4(&u, 127, 0.0f, 0.0f, 0.0f, 0.0f);
    gw_soft_groove(w, h, &u, atlas, alt);
    CHECK(mean_abs_diff(base, alt, n) > 0.3);

    /* Null atlas fallback renders clean procedural label without crashing. */
    gw_soft_groove(w, h, &u0, NULL, alt);
    check_all_opaque(alt, w, h);
    CHECK(mean_abs_diff(base, alt, n) > 0.5);

    free(base);
    free(alt);
}

static void run_benchmarks(const uint8_t *atlas) {
    const int w = 1920, h = 1080;
    uint8_t *buf = malloc((size_t)w * (size_t)h * 4u);
    CHECK(buf != NULL);

    gw_uniforms ua = make_aurora_uniforms(w, h);
    gw_uniforms ug = make_groove_uniforms(w, h, 146.0f, 134.0f, 632.0f);

    /* Warmup */
    for (int i = 0; i < 4; ++i) {
        gw_soft_aurora(w, h, &ua, buf);
        gw_soft_groove(w, h, &ug, atlas, buf);
    }

    const int iters = 40;
    double a_min = 1e9, a_sum = 0.0;
    for (int i = 0; i < iters; ++i) {
        ua.params[133][2] = 10.0f + (float)i * 0.05f;
        double t0 = now_ms();
        gw_soft_aurora(w, h, &ua, buf);
        double dt = now_ms() - t0;
        a_sum += dt;
        if (dt < a_min) {
            a_min = dt;
        }
    }

    double g_min = 1e9, g_sum = 0.0;
    for (int i = 0; i < iters; ++i) {
        ug.params[120][0] = (float)i * 0.11f;
        double t0 = now_ms();
        gw_soft_groove(w, h, &ug, atlas, buf);
        double dt = now_ms() - t0;
        g_sum += dt;
        if (dt < g_min) {
            g_min = dt;
        }
    }

    printf("BENCH 1080p gw_soft_aurora: avg=%.3f ms min=%.3f ms\n", a_sum / (double)iters, a_min);
    printf("BENCH 1080p gw_soft_groove (632x632 hero): avg=%.3f ms min=%.3f ms\n", g_sum / (double)iters, g_min);
    free(buf);
}

static void composite_hero_preview(int w, int h, float ax, float ay, float side, const uint8_t *atlas, uint8_t *out) {
    int ix0 = (int)ax;
    int iy0 = (int)ay;
    int ix1 = (int)(ax + side);
    int iy1 = (int)(ay + side);
    float rad = side * 0.045f;
    float cx = ax + 0.5f * side;
    float cy = ay + 0.5f * side;
    float half = 0.5f * side;
    for (int y = iy0; y < iy1 && y < h; ++y) {
        if (y < 0) {
            continue;
        }
        float v = ((float)y + 0.5f - ay) / side;
        int sy = (int)(v * (float)(GW_ART_SIDE - 1));
        if (sy < 0) {
            sy = 0;
        }
        if (sy >= GW_ART_SIDE) {
            sy = GW_ART_SIDE - 1;
        }
        for (int x = ix0; x < ix1 && x < w; ++x) {
            if (x < 0) {
                continue;
            }
            float qx = fabsf((float)x + 0.5f - cx) - (half - rad);
            float qy = fabsf((float)y + 0.5f - cy) - (half - rad);
            float sdf = (qx > 0.0f && qy > 0.0f ? hypotf(qx, qy) : (qx > qy ? qx : qy)) - rad;
            if (sdf > 0.5f) {
                continue;
            }
            float u = ((float)x + 0.5f - ax) / side;
            int sx = (int)(u * (float)(GW_ART_SIDE - 1));
            if (sx < 0) {
                sx = 0;
            }
            if (sx >= GW_ART_SIDE) {
                sx = GW_ART_SIDE - 1;
            }
            const uint8_t *src = atlas + ((size_t)sy * (size_t)GW_ART_W + (size_t)sx) * 4u;
            uint8_t *dst = out + ((size_t)y * (size_t)w + (size_t)x) * 4u;
            bool rim = sdf > -1.4f;
            dst[0] = rim ? 225u : src[0];
            dst[1] = rim ? 205u : src[1];
            dst[2] = rim ? 215u : src[2];
            dst[3] = 255u;
        }
    }
}

static void export_visuals(const char *dir, const uint8_t *atlas) {
    char path[512];

    /* 1. Aurora 1080p raw and composed with hero art */
    uint8_t *img = malloc(1920u * 1080u * 4u);
    CHECK(img != NULL);
    gw_uniforms ua = make_aurora_uniforms(1920, 1080);
    gw_soft_aurora(1920, 1080, &ua, img);
    snprintf(path, sizeof(path), "%s/aurora_1080p.png", dir);
    CHECK(write_png(path, 1920, 1080, img));
    composite_hero_preview(1920, 1080, ua.params[GW_MAIN_ART][0], ua.params[GW_MAIN_ART][1], ua.params[GW_MAIN_ART][2],
                           atlas, img);
    snprintf(path, sizeof(path), "%s/aurora_1080p_composed.png", dir);
    CHECK(write_png(path, 1920, 1080, img));

    /* 2. Aurora portrait 1080x1920 */
    gw_uniforms uap = make_aurora_uniforms(1080, 1920);
    gw_soft_aurora(1080, 1920, &uap, img);
    snprintf(path, sizeof(path), "%s/aurora_portrait.png", dir);
    CHECK(write_png(path, 1080, 1920, img));

    /* 3. Aurora alternate palette (emerald/cyan/indigo) 1280x720 */
    gw_uniforms uac = make_aurora_uniforms(1280, 720);
    set_v4(&uac, 129, 0.006f, 0.020f, 0.036f, 1.0f);
    set_v4(&uac, 130, 0.14f, 0.88f, 0.72f, 1.0f);
    set_v4(&uac, 131, 0.12f, 0.36f, 0.94f, 1.0f);
    set_v4(&uac, 132, 0.80f, 0.98f, 0.94f, 1.0f);
    uac.params[134][0] = 0.45f;
    gw_soft_aurora(1280, 720, &uac, img);
    snprintf(path, sizeof(path), "%s/aurora_cyan_720p.png", dir);
    CHECK(write_png(path, 1280, 720, img));

    /* 4. Groove 640x640 hero closeup (playing + active cyan/amber VU) */
    gw_uniforms ug = make_groove_uniforms(640, 640, 0.0f, 0.0f, 640.0f);
    gw_soft_groove(640, 640, &ug, atlas, img);
    snprintf(path, sizeof(path), "%s/groove_hero_playing.png", dir);
    CHECK(write_png(path, 640, 640, img));

    /* 5. Groove 640x640 lifted tonearm + rotated platter + warm/cool shift */
    gw_uniforms ugl = ug;
    ugl.params[120][0] = 2.35f;
    ugl.params[120][2] = 1.0f;
    ugl.params[GW_STATE][2] = 0.0f;
    ugl.params[120][1] = 0.0f;
    set_v4(&ugl, 127, 0.22f, 0.18f, 0.0f, 0.0f);
    gw_soft_groove(640, 640, &ugl, atlas, img);
    snprintf(path, sizeof(path), "%s/groove_hero_lifted.png", dir);
    CHECK(write_png(path, 640, 640, img));

    /* 6. Groove desktop 1080p frame showing strict hero square placement */
    for (int i = 0; i < 1920 * 1080; ++i) {
        img[i * 4 + 0] = 16u;
        img[i * 4 + 1] = 14u;
        img[i * 4 + 2] = 16u;
        img[i * 4 + 3] = 255u;
    }
    gw_uniforms ugd = make_groove_uniforms(1920, 1080, 146.0f, 134.0f, 632.0f);
    gw_soft_groove(1920, 1080, &ugd, atlas, img);
    snprintf(path, sizeof(path), "%s/groove_desktop_1080p.png", dir);
    CHECK(write_png(path, 1920, 1080, img));

    free(img);
}

int main(int argc, char **argv) {
    const char *png_dir = NULL;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--png-dir") == 0 && i + 1 < argc) {
            png_dir = argv[++i];
        }
    }

    uint8_t *atlas = malloc((size_t)GW_ART_W * (size_t)GW_ART_H * 4u);
    uint8_t *quad = malloc((size_t)GW_ART_W * (size_t)GW_ART_H * 4u);
    CHECK(atlas != NULL && quad != NULL);
    fill_sunset_atlas(atlas);
    fill_quadrant_atlas(quad);

    test_safety_and_dimensions(atlas);
    test_groove_hero_isolation(atlas);
    test_aurora_captions();
    test_aurora_reactivity();
    test_groove_reactivity(atlas, quad);
    run_benchmarks(atlas);

    if (png_dir != NULL) {
        export_visuals(png_dir, atlas);
        printf("PNGs exported to %s\n", png_dir);
    }

    free(atlas);
    free(quad);
    printf("edition_cpu tests PASSED\n");
    return 0;
}
