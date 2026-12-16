#define _POSIX_C_SOURCE 200809L

#include "scene.h"

#include <math.h>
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

static void set_box(gw_uniforms *u, int idx, float x, float y, float w, float h) {
    u->params[idx][0] = x;
    u->params[idx][1] = y;
    u->params[idx][2] = w;
    u->params[idx][3] = h;
}

static bool has_ext_abi(void) {
    return (sizeof(((gw_uniforms *)0)->params) / sizeof(((gw_uniforms *)0)->params[0])) >= 69u;
}

static void set_ext(gw_uniforms *u, int idx, float a, float b, float c, float d) {
    size_t count = sizeof(u->params) / sizeof(u->params[0]);
    if (idx < 0 || (size_t)idx >= count) {
        return;
    }
    float v[4] = {a, b, c, d};
    memcpy(u->params[idx], v, sizeof(v));
}

static void fill_solid_atlas(uint8_t *atlas, const uint8_t colors[GW_TRACKS][3]) {
    for (int slot = 0; slot < GW_TRACKS; ++slot) {
        int col = slot % 3;
        int row = slot / 3;
        int x0 = col * GW_ART_SIDE;
        int y0 = row * GW_ART_SIDE;
        for (int y = 0; y < GW_ART_SIDE; ++y) {
            uint8_t *dst = atlas + ((size_t)(y0 + y) * (size_t)GW_ART_W + (size_t)x0) * 4u;
            for (int x = 0; x < GW_ART_SIDE; ++x) {
                dst[x * 4 + 0] = colors[slot][0];
                dst[x * 4 + 1] = colors[slot][1];
                dst[x * 4 + 2] = colors[slot][2];
                dst[x * 4 + 3] = 255u;
            }
        }
    }
}

/* Synthetic stylized covers (no external assets) for visual verification & benchmark. */
static void fill_artistic_atlas(uint8_t *atlas) {
    for (int slot = 0; slot < GW_TRACKS; ++slot) {
        int col = slot % 3;
        int row = slot / 3;
        int x0 = col * GW_ART_SIDE;
        int y0 = row * GW_ART_SIDE;
        for (int y = 0; y < GW_ART_SIDE; ++y) {
            float v = (float)y / (float)(GW_ART_SIDE - 1);
            uint8_t *dst = atlas + ((size_t)(y0 + y) * (size_t)GW_ART_W + (size_t)x0) * 4u;
            for (int x = 0; x < GW_ART_SIDE; ++x) {
                float u = (float)x / (float)(GW_ART_SIDE - 1);
                float r = 20.0f, g = 24.0f, b = 32.0f;
                if (slot == 0) {
                    /* Warm sunset disk over dark horizon */
                    float dx = u - 0.50f;
                    float dy = v - 0.44f;
                    float d = sqrtf(dx * dx + dy * dy);
                    r = 25.0f + 75.0f * (1.0f - v);
                    g = 14.0f + 26.0f * (1.0f - v);
                    b = 18.0f + 16.0f * (1.0f - v);
                    if (v > 0.68f) {
                        r *= 0.45f;
                        g *= 0.45f;
                        b *= 0.55f;
                    }
                    if (d < 0.28f && v < 0.70f) {
                        float k = 1.0f - d / 0.28f;
                        r = 238.0f + 17.0f * k;
                        g = 86.0f + 78.0f * k;
                        b = 18.0f + 18.0f * k;
                    }
                } else if (slot == 1) {
                    /* Monochrome portrait silhouette */
                    float d = hypotf(u - 0.52f, v - 0.42f);
                    float lum = 18.0f + 130.0f * fmaxf(0.0f, 1.0f - d * 2.1f);
                    r = lum;
                    g = lum * 0.98f;
                    b = lum * 0.96f;
                } else if (slot == 2) {
                    /* Deep ocean surf */
                    float wave = 0.5f + 0.5f * sinf(u * 12.0f + v * 7.0f);
                    r = 12.0f + 50.0f * wave * (1.0f - v);
                    g = 38.0f + 95.0f * wave;
                    b = 80.0f + 135.0f * (0.4f + 0.6f * wave);
                } else if (slot == 3) {
                    /* Constructivist crimson & obsidian circles on warm paper */
                    r = 228.0f;
                    g = 216.0f;
                    b = 192.0f;
                    if (hypotf(u - 0.38f, v - 0.40f) < 0.26f) {
                        r = 188.0f;
                        g = 34.0f;
                        b = 26.0f;
                    }
                    if (hypotf(u - 0.62f, v - 0.65f) < 0.24f) {
                        r = 24.0f;
                        g = 22.0f;
                        b = 24.0f;
                    }
                } else if (slot == 4) {
                    /* Alpine peak at dawn */
                    float ridge = 0.48f + 0.24f * fabsf(u - 0.52f) - 0.10f * sinf(u * 14.0f);
                    if (v < ridge) {
                        r = 32.0f + 85.0f * v;
                        g = 46.0f + 50.0f * v;
                        b = 88.0f + 40.0f * (1.0f - v);
                    } else {
                        r = u > 0.52f ? 218.0f : 56.0f;
                        g = u > 0.52f ? 112.0f : 68.0f;
                        b = u > 0.52f ? 62.0f : 96.0f;
                    }
                } else {
                    /* Crimson botanical bloom */
                    float a = atan2f(v - 0.5f, u - 0.5f);
                    float d = hypotf(u - 0.5f, v - 0.5f);
                    float petal = 0.26f + 0.12f * cosf(a * 5.0f);
                    if (d < petal) {
                        r = 160.0f + 70.0f * (1.0f - d / petal);
                        g = 28.0f + 35.0f * (1.0f - d / petal);
                        b = 26.0f;
                    } else {
                        r = 14.0f;
                        g = 12.0f;
                        b = 14.0f;
                    }
                }
                dst[x * 4 + 0] = (uint8_t)fminf(fmaxf(r, 0.0f), 255.0f);
                dst[x * 4 + 1] = (uint8_t)fminf(fmaxf(g, 0.0f), 255.0f);
                dst[x * 4 + 2] = (uint8_t)fminf(fmaxf(b, 0.0f), 255.0f);
                dst[x * 4 + 3] = 255u;
            }
        }
    }
}

static void fill_synthetic_fins(gw_uniforms *u, int w, int h, float wave_y, float wave_h, float phase) {
    float top_lim = wave_y - 0.48f * wave_h;
    float bot_lim = wave_y + 0.48f * wave_h;
    float sy = wave_h / 240.0f;
    float sx = (float)w / 1672.0f;

    for (int k = 0; k < GW_LAYERS; ++k) {
        float fk = (float)k;
        for (int j = 0; j < GW_FINS; ++j) {
            float fu = ((float)j + 0.5f) / (float)GW_FINS;
            float a =
                6.2831853f * (fu * 5.13f - 0.14f) + fk * 2.0944f + 0.63f * sinf(13.0f * fu + 0.7f * phase) + phase;
            float b = 6.2831853f * (fu * 2.34f + 0.22f) - 0.8f * phase;
            float amp = 0.52f + 0.48f * sinf(3.14159265f * fu) + 0.14f * cosf(20.0f * fu + phase);
            float y_raw = wave_y + sy * amp * (42.0f * sinf(a) + 24.0f * cosf(b + 0.8f * fk) + 9.0f * sinf(42.0f * fu));
            float c = 0.5f + 0.5f * cosf(a * 0.88f + 0.6f * b + 0.4f * fk);
            float hr_raw = sy * amp * (12.0f + 64.0f * c * c);
            float top_c = fmaxf(y_raw - hr_raw, top_lim);
            float bot_c = fminf(y_raw + hr_raw, bot_lim);
            float cy = 0.5f * (top_c + bot_c);
            float ry = fmaxf(0.5f * (bot_c - top_c), 4.0f * sy);
            float rx = fmaxf(2.4f * sx, 0.9f);
            float lean = 0.13f * sinf(19.0f * fu + 2.1f * fk + phase);
            if (cy < 0.0f) {
                cy = 0.0f;
            }
            if (cy > (float)h) {
                cy = (float)h;
            }
            u->fins[k][j][0] = cy;
            u->fins[k][j][1] = ry;
            u->fins[k][j][2] = rx;
            u->fins[k][j][3] = lean;
        }
    }
}

static void build_scene(gw_uniforms *u, int w, int h, gw_style style) {
    memset(u, 0, sizeof(*u));
    float fw = (float)w;
    float fh = (float)h;
    float scale = fminf(fw / 1672.0f, fh / 941.0f);
    if (scale < 0.25f) {
        scale = 0.25f;
    }

    u->params[GW_SIZE][0] = fw;
    u->params[GW_SIZE][1] = fh;
    u->params[GW_SIZE][2] = scale;
    u->params[GW_SIZE][3] = 0.65f;

    u->params[GW_STATE][0] = 0.34f;
    u->params[GW_STATE][1] = 0.72f;
    u->params[GW_STATE][2] = 1.0f;
    u->params[GW_STATE][3] = (float)style;
    u->params[GW_AVAILABLE][0] = 1.f;

    float wave_y = 0.385f * fh;
    float wave_h = 0.255f * fh;
    float lens_r = 0.106f * fh;
    float lens_x = (0.04f + 0.34f * 0.92f) * fw;

    set_box(u, GW_WAVE_BOX, 0.0f, wave_y - 0.5f * wave_h, fw, wave_h);
    set_box(u, GW_TRACK_BOX, 0.04f * fw, 0.540f * fh, 0.92f * fw, 0.024f * fh);

    if (style == GW_SLEEVE) {
        float art_s = fminf(0.46f * fh, 0.42f * fw);
        set_box(u, GW_MAIN_ART, 0.5f * (fw - art_s), 0.10f * fh, art_s, art_s);
        set_box(u, GW_TRACK_BOX, 0.14f * fw, 0.635f * fh, 0.72f * fw, 0.020f * fh);
        float orb_s = 0.115f * fh;
        set_box(u, GW_PLAY_BOX, 0.5f * (fw - orb_s), 0.685f * fh, orb_s, orb_s);
    } else {
        float art_s = 0.175f * fh;
        set_box(u, GW_MAIN_ART, 0.285f * fw, 0.075f * fh, art_s, art_s);
        float orb_s = 0.160f * fh;
        set_box(u, GW_PLAY_BOX, 0.5f * (fw - orb_s), 0.568f * fh, orb_s, orb_s);
    }

    set_box(u, GW_VOLUME_BOX, 0.80f * fw, 0.02f * fh, 0.15f * fw, 0.03f * fh);
    set_box(u, GW_FOOTER_BOX, 0.02f * fw, (style == GW_SLEEVE ? 0.81f : 0.76f) * fh, 0.96f * fw, 0.18f * fh);

    u->params[GW_INFO][0] = wave_y;
    u->params[GW_INFO][1] = lens_r;
    u->params[GW_INFO][2] = 5.0f;
    u->params[GW_INFO][3] = h > w ? 1.0f : 0.0f;

    float cover_s = fminf(0.138f * fh, 0.10f * fw);
    float margin_x = 0.025f * fw;
    float step_x = (fw - 2.0f * margin_x) / 5.0f;
    float cover_y = 0.825f * fh;
    for (int i = 0; i < GW_NEXT; ++i) {
        set_box(u, GW_COVERS + i, margin_x + (float)i * step_x, cover_y, cover_s, cover_s);
    }

    u->params[GW_FLAGS][0] = 6.0f;
    u->params[GW_FLAGS][1] = 1.0f;
    u->params[GW_FLAGS][2] = 0.0f;
    u->params[GW_FLAGS][3] = 1.0f;

    u->params[GW_LENS][0] = lens_x;
    u->params[GW_LENS][1] = wave_y;
    u->params[GW_LENS][2] = lens_r;
    u->params[GW_LENS][3] = 0.0f;

    u->params[GW_ACCENT][0] = 0.96f;
    u->params[GW_ACCENT][1] = 0.44f;
    u->params[GW_ACCENT][2] = 0.12f;
    u->params[GW_ACCENT][3] = 0.85f;

    set_ext(u, GW_SURFACE, 1.0f, 1.0f, 1.0f, 1.0f);
    set_ext(u, GW_MATERIAL, 1.0f, 1.0f, 1.0f, 1.0f);
    set_ext(u, GW_POINTER, 0.0f, 0.0f, 0.0f, 0.0f);
    set_ext(u, GW_CONTACT, 0.0f, 0.0f, 0.0f, 100.0f);
    set_ext(u, GW_SLOTS, 0.0f, 0.0f, 1.0f, 0.0f);

    fill_synthetic_fins(u, w, h, wave_y, wave_h, 0.0f);
}

static void fill_synthetic_overlay(uint8_t *overlay, int w, int h, const gw_uniforms *u) {
    memset(overlay, 0, (size_t)w * (size_t)h * 4u);
    /* Draw synthetic black pause bars inside GW_PLAY_BOX to mimic native overlay glyph */
    float px = u->params[GW_PLAY_BOX][0];
    float py = u->params[GW_PLAY_BOX][1];
    float pw = u->params[GW_PLAY_BOX][2];
    float ph = u->params[GW_PLAY_BOX][3];
    if (pw > 8.0f && ph > 8.0f) {
        float cx = px + 0.5f * pw;
        float cy = py + 0.5f * ph;
        float r = 0.5f * fminf(pw, ph);
        float bw = fmaxf(r * 0.15f, 2.0f);
        float bh = fmaxf(r * 0.56f, 4.0f);
        float sep = fmaxf(r * 0.19f, 2.0f);
        for (int side = -1; side <= 1; side += 2) {
            int x0 = (int)floorf(cx + (float)side * sep - 0.5f * bw);
            int x1 = (int)ceilf(cx + (float)side * sep + 0.5f * bw);
            int y0 = (int)floorf(cy - 0.5f * bh);
            int y1 = (int)ceilf(cy + 0.5f * bh);
            for (int y = y0; y < y1; ++y) {
                if (y < 0 || y >= h) {
                    continue;
                }
                for (int x = x0; x < x1; ++x) {
                    if (x < 0 || x >= w) {
                        continue;
                    }
                    uint8_t *p = overlay + ((size_t)y * (size_t)w + (size_t)x) * 4u;
                    p[0] = 8u;
                    p[1] = 6u;
                    p[2] = 4u;
                    p[3] = 245u;
                }
            }
        }
    }
    /* Subtle semi-transparent top bar indicator (premultiplied white) */
    int bar_h = h > 40 ? 4 : 1;
    int bar_y = h / 25;
    int bar_x0 = w / 3;
    int bar_x1 = (w * 2) / 3;
    for (int y = bar_y; y < bar_y + bar_h && y < h; ++y) {
        for (int x = bar_x0; x < bar_x1 && x < w; ++x) {
            uint8_t *p = overlay + ((size_t)y * (size_t)w + (size_t)x) * 4u;
            p[0] = 180u;
            p[1] = 175u;
            p[2] = 165u;
            p[3] = 200u;
        }
    }
}

static void check_all_opaque(const uint8_t *buf, int w, int h) {
    size_t n = (size_t)w * (size_t)h;
    for (size_t i = 0; i < n; ++i) {
        CHECK(buf[i * 4u + 3u] == 255u);
    }
}

static const uint8_t *px_at(const uint8_t *buf, int w, int x, int y) {
    return buf + ((size_t)y * (size_t)w + (size_t)x) * 4u;
}

static void write_ppm(const char *path, const uint8_t *rgba, int w, int h) {
    FILE *fp = fopen(path, "wb");
    CHECK(fp != NULL);
    fprintf(fp, "P6\n%d %d\n255\n", w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const uint8_t *p = px_at(rgba, w, x, y);
            uint8_t rgb[3] = {p[0], p[1], p[2]};
            CHECK(fwrite(rgb, 1, 3, fp) == 3);
        }
    }
    fclose(fp);
}

static void test_guards(void) {
    gw_uniforms u;
    memset(&u, 0, sizeof(u));
    uint8_t buf[64 * 64 * 4];
    memset(buf, 0xA5, sizeof(buf));

    CHECK(!gw_software(0, 16, &u, NULL, NULL, buf));
    CHECK(!gw_software(16, 0, &u, NULL, NULL, buf));
    CHECK(!gw_software(-4, 16, &u, NULL, NULL, buf));
    CHECK(!gw_software(16, -4, &u, NULL, NULL, buf));
    CHECK(!gw_software(16, 16, NULL, NULL, NULL, buf));
    CHECK(!gw_software(16, 16, &u, NULL, NULL, NULL));
    CHECK(buf[0] == 0xA5 && buf[1] == 0xA5);

    set_box(&u, GW_MAIN_ART, -5e34f, -3e34f, 1e35f, 7.4e34f);
    u.params[136][0] = -0.2f;
    for (int st = 0; st < GW_STYLES; ++st) {
        u.params[GW_STATE][3] = (float)st;
        CHECK(gw_software(64, 64, &u, NULL, NULL, buf));
        check_all_opaque(buf, 64, 64);
    }

    /* Non-finite uniform fields must not crash or fail */
    for (int i = 0; i < GW_PARAMS; ++i) {
        u.params[i][0] = NAN;
        u.params[i][1] = INFINITY;
        u.params[i][2] = -INFINITY;
        u.params[i][3] = NAN;
    }
    for (int k = 0; k < GW_LAYERS; ++k) {
        for (int j = 0; j < GW_FINS; ++j) {
            u.fins[k][j][0] = NAN;
            u.fins[k][j][1] = INFINITY;
            u.fins[k][j][2] = -INFINITY;
            u.fins[k][j][3] = NAN;
        }
    }
    CHECK(gw_software(64, 64, &u, NULL, NULL, buf));
    check_all_opaque(buf, 64, 64);
}

static void test_overlay_composite(void) {
    const int w = 64, h = 64;
    gw_uniforms u;
    build_scene(&u, w, h, GW_GLASS);
    uint8_t *base = malloc((size_t)w * (size_t)h * 4u);
    uint8_t *comp = malloc((size_t)w * (size_t)h * 4u);
    uint8_t *overlay = calloc((size_t)w * (size_t)h * 4u, 1u);
    CHECK(base && comp && overlay);

    CHECK(gw_software(w, h, &u, NULL, NULL, base));

    /* Pixel (5,5): transparent (0,0,0,0) -> unchanged */
    /* Pixel (10,10): opaque premul (200, 120, 40, 255) -> exact copy */
    uint8_t *p_op = overlay + ((size_t)10 * (size_t)w + 10u) * 4u;
    p_op[0] = 200u;
    p_op[1] = 120u;
    p_op[2] = 40u;
    p_op[3] = 255u;

    /* Pixel (20,20): 50% premul white (128, 128, 128, 128) */
    uint8_t *p_semi = overlay + ((size_t)20 * (size_t)w + 20u) * 4u;
    p_semi[0] = 128u;
    p_semi[1] = 128u;
    p_semi[2] = 128u;
    p_semi[3] = 128u;

    /* Pixel (30,30): additive premul (50, 30, 10, 0) */
    uint8_t *p_add = overlay + ((size_t)30 * (size_t)w + 30u) * 4u;
    p_add[0] = 50u;
    p_add[1] = 30u;
    p_add[2] = 10u;
    p_add[3] = 0u;

    CHECK(gw_software(w, h, &u, overlay, NULL, comp));
    check_all_opaque(comp, w, h);

    CHECK(memcmp(px_at(base, w, 5, 5), px_at(comp, w, 5, 5), 4) == 0);

    const uint8_t *c_op = px_at(comp, w, 10, 10);
    CHECK(c_op[0] == 200u && c_op[1] == 120u && c_op[2] == 40u && c_op[3] == 255u);

    const uint8_t *b_semi = px_at(base, w, 20, 20);
    const uint8_t *c_semi = px_at(comp, w, 20, 20);
    for (int ch = 0; ch < 3; ++ch) {
        int expected = 128 + ((int)b_semi[ch] * 127 + 127) / 255;
        CHECK(abs((int)c_semi[ch] - expected) <= 1);
    }

    const uint8_t *b_add = px_at(base, w, 30, 30);
    const uint8_t *c_add = px_at(comp, w, 30, 30);
    CHECK(c_add[0] == (uint8_t)(b_add[0] + 50 > 255 ? 255 : b_add[0] + 50));
    CHECK(c_add[1] == (uint8_t)(b_add[1] + 30 > 255 ? 255 : b_add[1] + 30));
    CHECK(c_add[2] == (uint8_t)(b_add[2] + 10 > 255 ? 255 : b_add[2] + 10));

    free(base);
    free(comp);
    free(overlay);
}

static void test_atlas_and_drag(void) {
    const int w = 640, h = 360;
    static const uint8_t colors[GW_TRACKS][3] = {
        {235, 55, 35}, /* slot 0: main */
        {40, 215, 70}, /* slot 1 */
        {45, 95, 240}, /* slot 2 */
        {225, 50, 215}, /* slot 3 */
        {40, 220, 225}, /* slot 4 */
        {235, 225, 45}, /* slot 5 */
    };
    uint8_t *atlas = malloc((size_t)GW_ART_W * (size_t)GW_ART_H * 4u);
    uint8_t *out = malloc((size_t)w * (size_t)h * 4u);
    CHECK(atlas && out);
    fill_solid_atlas(atlas, colors);

    gw_uniforms u;
    build_scene(&u, w, h, GW_GLASS);
    CHECK(gw_software(w, h, &u, NULL, atlas, out));
    check_all_opaque(out, w, h);

    /* Main art center must match slot 0 */
    int mx = (int)(u.params[GW_MAIN_ART][0] + 0.5f * u.params[GW_MAIN_ART][2]);
    int my = (int)(u.params[GW_MAIN_ART][1] + 0.5f * u.params[GW_MAIN_ART][3]);
    const uint8_t *mp = px_at(out, w, mx, my);
    CHECK(abs((int)mp[0] - colors[0][0]) <= 3);
    CHECK(abs((int)mp[1] - colors[0][1]) <= 3);
    CHECK(abs((int)mp[2] - colors[0][2]) <= 3);

    /* Upcoming covers 0..4 centers must match slots 1..5 */
    for (int i = 0; i < GW_NEXT; ++i) {
        int cx = (int)(u.params[GW_COVERS + i][0] + 0.5f * u.params[GW_COVERS + i][2]);
        int cy = (int)(u.params[GW_COVERS + i][1] + 0.5f * u.params[GW_COVERS + i][3]);
        const uint8_t *cp = px_at(out, w, cx, cy);
        CHECK(abs((int)cp[0] - colors[i + 1][0]) <= 3);
        CHECK(abs((int)cp[1] - colors[i + 1][1]) <= 3);
        CHECK(abs((int)cp[2] - colors[i + 1][2]) <= 3);
    }

    /* Drag slot 2 (index 1) by (+70, -45) toward target slot 4 */
    u.params[GW_DRAG][0] = 70.0f;
    u.params[GW_DRAG][1] = -45.0f;
    u.params[GW_DRAG][2] = 2.0f;
    u.params[GW_DRAG][3] = 4.0f;
    CHECK(gw_software(w, h, &u, NULL, atlas, out));

    int ox = (int)(u.params[GW_COVERS + 1][0] + 0.5f * u.params[GW_COVERS + 1][2]);
    int oy = (int)(u.params[GW_COVERS + 1][1] + 0.5f * u.params[GW_COVERS + 1][3]);
    const uint8_t *orig_p = px_at(out, w, ox, oy);
    CHECK(orig_p[2] < 120u); /* The vacated slot shows the recess. */

    const uint8_t *drag_p = px_at(out, w, ox + 70, oy - 45);
    CHECK(abs((int)drag_p[0] - colors[2][0]) <= 3);
    CHECK(abs((int)drag_p[1] - colors[2][1]) <= 3);
    CHECK(abs((int)drag_p[2] - colors[2][2]) <= 3);

    /* A held sleeve occludes the text of every row it crosses. */
    uint8_t *labels = calloc((size_t)w * (size_t)h, 4u);
    CHECK(labels);
    memset(labels + 4u * ((size_t)(oy - 45) * (size_t)w + (size_t)(ox + 70)), 255, 4u);
    set_box(&u, GW_DROP, 380.f, 295.f, 100.f, 60.f);
    CHECK(gw_software(w, h, &u, labels, atlas, out));
    CHECK(abs((int)drag_p[0] - colors[2][0]) <= 3);
    CHECK(abs((int)drag_p[1] - colors[2][1]) <= 3);
    CHECK(abs((int)drag_p[2] - colors[2][2]) <= 3);
    CHECK(px_at(out, w, 478, 325)[0] > 155u);
    free(labels);

    free(atlas);
    free(out);
}

static void test_cover_turn(void) {
    enum { side = 320, bytes = side * side * 4 };
    uint8_t *atlas = calloc((size_t)GW_ART_W * GW_ART_H, 4u);
    uint8_t *upright = malloc(bytes);
    uint8_t *turned = malloc(bytes);
    CHECK(atlas && upright && turned);
    for (int y = 0; y < GW_ART_SIDE; ++y) {
        for (int x = 0; x < GW_ART_SIDE; ++x) {
            uint8_t *dst = atlas + ((size_t)y * GW_ART_W + (size_t)x) * 4u;
            dst[0] = x < GW_ART_SIDE / 2 ? 240 : 10;
            dst[1] = y < GW_ART_SIDE / 2 ? 10 : 240;
            dst[2] = 90;
            dst[3] = 255;
        }
    }

    for (int st = 0; st < GW_STYLES; ++st) {
        gw_uniforms u = {0};
        u.params[GW_STATE][3] = (float)st;
        u.params[GW_FLAGS][0] = 1.0f;
        set_box(&u, GW_MAIN_ART, 64, 64, 192, 192);
        CHECK(gw_software(side, side, &u, NULL, atlas, upright));
        u.params[136][0] = 1.57079633f;
        CHECK(gw_software(side, side, &u, NULL, atlas, turned));
        /* Each quadrant must follow the clockwise turn, including the arm and meters. */
        for (int y = 72; y < 248; y += 16) {
            for (int x = 72; x < 248; x += 16) {
                unsigned error = 0;
                for (int j = y; j < y + 16; ++j) {
                    for (int i = x; i < x + 16; ++i) {
                        const uint8_t *p = px_at(upright, side, i, j);
                        const uint8_t *q = px_at(turned, side, side - 1 - j, i);
                        for (int c = 0; c < 3; ++c) {
                            error += (unsigned)abs(p[c] - q[c]);
                        }
                    }
                }
                CHECK(error < 16 * 16 * 3 * 5);
            }
        }

        u.params[136][0] = 0.78539816f;
        CHECK(gw_software(side, side, &u, NULL, atlas, turned));
        CHECK(memcmp(px_at(upright, side, 160, 36), px_at(turned, side, 160, 36), 3) != 0);
        CHECK(memcmp(px_at(upright, side, 52, 52), px_at(turned, side, 52, 52), 4) == 0);
        u.params[136][0] = NAN;
        CHECK(gw_software(side, side, &u, NULL, atlas, turned));
        CHECK(memcmp(turned, upright, bytes) == 0);
    }
    free(turned);
    free(upright);
    free(atlas);
}

static void test_empty_and_missing_art(void) {
    const int w = 640, h = 360;
    static const uint8_t bright[GW_TRACKS][3] = {
        {250, 20, 20}, {20, 250, 20}, {20, 20, 250}, {250, 250, 20}, {20, 250, 250}, {250, 20, 250},
    };
    uint8_t *atlas = malloc((size_t)GW_ART_W * (size_t)GW_ART_H * 4u);
    uint8_t *out_zero = malloc((size_t)w * (size_t)h * 4u);
    uint8_t *out_no_boxes = malloc((size_t)w * (size_t)h * 4u);
    CHECK(atlas && out_zero && out_no_boxes);
    fill_solid_atlas(atlas, bright);

    /* Zero total count: placeholder in main art, NO queue items drawn */
    gw_uniforms u;
    build_scene(&u, w, h, GW_GLASS);
    u.params[GW_FLAGS][0] = 0.0f;
    CHECK(gw_software(w, h, &u, NULL, atlas, out_zero));

    int mx = (int)(u.params[GW_MAIN_ART][0] + 0.5f * u.params[GW_MAIN_ART][2]);
    int my = (int)(u.params[GW_MAIN_ART][1] + 0.5f * u.params[GW_MAIN_ART][3]);
    const uint8_t *mp = px_at(out_zero, w, mx, my);
    CHECK(mp[0] < 80u); /* Dark placeholder, NOT bright red atlas slot 0 */

    /* Zero out cover boxes and re-render: pixels must match identically since count == 0 drew no queue items */
    gw_uniforms u2 = u;
    for (int i = 0; i < GW_NEXT; ++i) {
        set_box(&u2, GW_COVERS + i, 0.0f, 0.0f, 0.0f, 0.0f);
    }
    CHECK(gw_software(w, h, &u2, NULL, atlas, out_no_boxes));
    CHECK(memcmp(out_zero, out_no_boxes, (size_t)w * (size_t)h * 4u) == 0);

    /* Count == 1: main art active, zero upcoming items */
    build_scene(&u, w, h, GW_GLASS);
    u.params[GW_FLAGS][0] = 1.0f;
    CHECK(gw_software(w, h, &u, NULL, atlas, out_zero));
    mp = px_at(out_zero, w, mx, my);
    CHECK(mp[0] > 230u && mp[1] < 40u);
    for (int i = 0; i < GW_NEXT; ++i) {
        int cx = (int)(u.params[GW_COVERS + i][0] + 0.5f * u.params[GW_COVERS + i][2]);
        int cy = (int)(u.params[GW_COVERS + i][1] + 0.5f * u.params[GW_COVERS + i][3]);
        const uint8_t *cp = px_at(out_zero, w, cx, cy);
        CHECK(cp[0] < 80u && cp[1] < 80u && cp[2] < 80u);
    }

    /* Missing atlas (NULL) with count == 6: clean placeholders everywhere */
    build_scene(&u, w, h, GW_GLASS);
    CHECK(gw_software(w, h, &u, NULL, NULL, out_zero));
    check_all_opaque(out_zero, w, h);

    free(atlas);
    free(out_zero);
    free(out_no_boxes);
}

static void test_glass_scene(void) {
    const int w = 960, h = 540;
    gw_uniforms u;
    build_scene(&u, w, h, GW_GLASS);
    uint8_t *out = malloc((size_t)w * (size_t)h * 4u);
    CHECK(out != NULL);
    CHECK(gw_software(w, h, &u, NULL, NULL, out));
    check_all_opaque(out, w, h);

    /* 1. Play orb interior must be bright golden-amber (high contrast for black glyph) */
    int pcx = (int)(u.params[GW_PLAY_BOX][0] + 0.5f * u.params[GW_PLAY_BOX][2]);
    int pcy = (int)(u.params[GW_PLAY_BOX][1] + 0.5f * u.params[GW_PLAY_BOX][3]);
    const uint8_t *pp = px_at(out, w, pcx, pcy);
    CHECK(pp[0] > 180u && pp[1] > 100u && pp[0] > pp[1] && pp[1] > pp[2]);

    /* 2. Fins warm left of lens, cool right of lens */
    int wy = (int)u.params[GW_INFO][0];
    int lx = (int)u.params[GW_LENS][0];
    int lr = (int)u.params[GW_LENS][2];
    long warm_r = 0, warm_b = 0, cool_r = 0, cool_b = 0;
    for (int y = wy - 40; y <= wy + 40; ++y) {
        for (int x = 20; x < lx - lr - 20; ++x) {
            const uint8_t *p = px_at(out, w, x, y);
            warm_r += p[0];
            warm_b += p[2];
        }
        for (int x = lx + lr + 40; x < w - 20; ++x) {
            const uint8_t *p = px_at(out, w, x, y);
            cool_r += p[0];
            cool_b += p[2];
        }
    }
    CHECK(warm_r > warm_b);
    CHECK(cool_b > cool_r);

    /* 3. Vertical highlight line below lens down to track center Y */
    int tcy = (int)(u.params[GW_TRACK_BOX][1] + 0.5f * u.params[GW_TRACK_BOX][3]);
    int mid_beam_y = (wy + lr + tcy) / 2;
    const uint8_t *beam_p = px_at(out, w, lx, mid_beam_y);
    const uint8_t *off_beam_p = px_at(out, w, lx + 25, mid_beam_y);
    CHECK((int)beam_p[0] > (int)off_beam_p[0] + 100);
    CHECK((int)beam_p[1] > (int)off_beam_p[1] + 80);

    /* 4. Time track at center Y of GW_TRACK_BOX: warm played left, cool unplayed right */
    float tx = u.params[GW_TRACK_BOX][0];
    float tw = u.params[GW_TRACK_BOX][2];
    const uint8_t *tr_played = px_at(out, w, (int)(tx + 0.15f * tw), tcy);
    const uint8_t *tr_unplayed = px_at(out, w, (int)(tx + 0.75f * tw), tcy);
    CHECK(tr_played[0] > tr_played[2] + 40);
    CHECK(tr_unplayed[2] > tr_unplayed[0] + 10);

    /* 5. Footer hairline spans center of GW_FOOTER_BOX */
    int fy = (int)u.params[GW_FOOTER_BOX][1];
    const uint8_t *fl = px_at(out, w, w / 2, fy);
    const uint8_t *fl_above = px_at(out, w, w / 2, fy - 4);
    CHECK((int)fl[2] > (int)fl_above[2] + 15);

    free(out);
}

static void test_sleeve_style(void) {
    const int w = 960, h = 540;
    gw_uniforms u_full, u_nofins;
    build_scene(&u_full, w, h, GW_SLEEVE);
    u_nofins = u_full;
    memset(u_nofins.fins, 0, sizeof(u_nofins.fins));
    u_nofins.params[GW_LENS][0] = 0.0f;
    u_nofins.params[GW_LENS][1] = 0.0f;
    u_nofins.params[GW_LENS][2] = 0.0f;

    uint8_t *a = malloc((size_t)w * (size_t)h * 4u);
    uint8_t *b = malloc((size_t)w * (size_t)h * 4u);
    CHECK(a && b);

    CHECK(gw_software(w, h, &u_full, NULL, NULL, a));
    CHECK(gw_software(w, h, &u_nofins, NULL, NULL, b));
    check_all_opaque(a, w, h);

    /* GW_SLEEVE must draw NO fins and NO lens */
    CHECK(memcmp(a, b, (size_t)w * (size_t)h * 4u) == 0);

    /* Cursor dot on thin track at GW_TRACK_BOX center Y */
    int tcy = (int)(u_full.params[GW_TRACK_BOX][1] + 0.5f * u_full.params[GW_TRACK_BOX][3]);
    int cur_x = (int)(u_full.params[GW_TRACK_BOX][0] + u_full.params[GW_TRACK_BOX][2] * u_full.params[GW_STATE][0]);
    const uint8_t *cp = px_at(a, w, cur_x, tcy);
    CHECK(cp[0] > 200u && cp[1] > 180u);

    /* Play orb present in GW_SLEEVE */
    int pcx = (int)(u_full.params[GW_PLAY_BOX][0] + 0.5f * u_full.params[GW_PLAY_BOX][2]);
    int pcy = (int)(u_full.params[GW_PLAY_BOX][1] + 0.5f * u_full.params[GW_PLAY_BOX][3]);
    const uint8_t *pp = px_at(a, w, pcx, pcy);
    CHECK(pp[0] > 180u && pp[1] > 100u && pp[0] > pp[2]);
    CHECK(pp[2] > 175u);
    u_full.params[GW_AVAILABLE][0] = 0.f;
    CHECK(gw_software(w, h, &u_full, NULL, NULL, a));
    CHECK(pp[0] < 128u && pp[2] < 128u);

    /* Only slot zero illuminates the Sleeve background. */
    uint8_t *atlas = calloc((size_t)GW_ART_W * GW_ART_H, 4u);
    CHECK(atlas);
    for (int y = 0; y < GW_ART_SIDE; ++y) {
        for (int x = 0; x < GW_ART_SIDE; ++x) {
            atlas[((size_t)y * GW_ART_W + (size_t)x) * 4u] = 255;
        }
    }
    CHECK(gw_software(w, h, &u_full, NULL, atlas, a));
    for (int y = 0; y < GW_ART_SIDE; ++y) {
        for (int x = 0; x < GW_ART_SIDE; ++x) {
            size_t i = ((size_t)y * GW_ART_W + (size_t)x) * 4u;
            atlas[i] = 0;
            atlas[i + 2] = 255;
        }
    }
    CHECK(gw_software(w, h, &u_full, NULL, atlas, b));
    int gx = (int)u_full.params[GW_MAIN_ART][0] - 14;
    int gy = (int)(u_full.params[GW_MAIN_ART][1] + .5f * u_full.params[GW_MAIN_ART][3]);
    CHECK(gx > 0 && px_at(a, w, gx, gy)[0] > px_at(b, w, gx, gy)[0] + 6);
    CHECK(px_at(b, w, gx, gy)[2] > px_at(a, w, gx, gy)[2] + 6);
    free(atlas);

    free(a);
    free(b);
}

static void test_hover_and_focus(void) {
    const int w = 640, h = 360;
    gw_uniforms u_base, u_hover, u_focus;
    build_scene(&u_base, w, h, GW_GLASS);
    u_hover = u_base;
    u_focus = u_base;
    /* Generic hover box over empty area must NOT draw a grey hover rectangle. */
    set_box(&u_hover, GW_HOVER, 40.0f, 30.0f, 120.0f, 40.0f);
    set_box(&u_focus, GW_FOCUS, 200.0f, 30.0f, 120.0f, 40.0f);

    uint8_t *base = malloc((size_t)w * (size_t)h * 4u);
    uint8_t *hov = malloc((size_t)w * (size_t)h * 4u);
    uint8_t *foc = malloc((size_t)w * (size_t)h * 4u);
    CHECK(base && hov && foc);

    CHECK(gw_software(w, h, &u_base, NULL, NULL, base));
    CHECK(gw_software(w, h, &u_hover, NULL, NULL, hov));
    CHECK(gw_software(w, h, &u_focus, NULL, NULL, foc));

    /* Generic hover box leaves pixels identical (no generic grey hover rectangle). */
    CHECK(memcmp(base, hov, (size_t)w * (size_t)h * 4u) == 0);

    /* Focus outline draws warm gold keyboard focus ring at top edge (260, 30), leaves far corner untouched. */
    const uint8_t *bf = px_at(base, w, 260, 30);
    const uint8_t *ff = px_at(foc, w, 260, 30);
    CHECK((int)ff[0] > (int)bf[0] + 140);
    CHECK(ff[0] > ff[2] + 60);
    CHECK(memcmp(px_at(base, w, 600, 340), px_at(foc, w, 600, 340), 4) == 0);

    /* Sleeve frame hover response on upcoming cover slot 2 in both Glasswave and Sleeve. */
    uint8_t *atlas = malloc((size_t)GW_ART_W * (size_t)GW_ART_H * 4u);
    CHECK(atlas != NULL);
    fill_artistic_atlas(atlas);
    for (int st = 0; st < GW_STYLES; ++st) {
        gw_uniforms u0, u1;
        build_scene(&u0, w, h, (gw_style)st);
        u1 = u0;
        float cx = u1.params[GW_COVERS + 1][0];
        float cy = u1.params[GW_COVERS + 1][1];
        float cw = u1.params[GW_COVERS + 1][2];
        float ch = u1.params[GW_COVERS + 1][3];
        set_box(&u1, GW_HOVER, cx, cy, cw, ch);
        set_ext(&u1, GW_POINTER, cx + 0.5f * cw, cy + 2.0f, (float)GW_PLAY, 0.0f);
        set_ext(&u1, GW_CONTACT, 1.0f, 0.0f, 0.0f, 100.0f);
        set_ext(&u1, GW_SLOTS, 2.0f, 0.0f, 1.0f, 0.0f);

        CHECK(gw_software(w, h, &u0, NULL, atlas, base));
        CHECK(gw_software(w, h, &u1, NULL, atlas, hov));

        /* Frame perimeter just outside top edge brightens warmly, while distant pixel stays unchanged. */
        int tx = (int)(cx + 0.5f * cw);
        int ty = (int)(cy - 2.0f);
        const uint8_t *p0 = px_at(base, w, tx, ty);
        const uint8_t *p1 = px_at(hov, w, tx, ty);
        CHECK((int)p1[0] + (int)p1[1] + (int)p1[2] > (int)p0[0] + (int)p0[1] + (int)p0[2] + 35);
        CHECK(memcmp(px_at(base, w, 10, 10), px_at(hov, w, 10, 10), 4) == 0);
    }

    free(atlas);
    free(base);
    free(hov);
    free(foc);
}

static void test_volume_control(void) {
    const int w = 960, h = 540;
    uint8_t *lo = malloc((size_t)w * (size_t)h * 4u);
    uint8_t *hi = malloc((size_t)w * (size_t)h * 4u);
    uint8_t *hov = malloc((size_t)w * (size_t)h * 4u);
    CHECK(lo && hi && hov);

    for (int st = 0; st < GW_STYLES; ++st) {
        gw_uniforms u_lo, u_hi, u_hov;
        build_scene(&u_lo, w, h, (gw_style)st);
        u_lo.params[GW_STATE][1] = 0.20f;
        u_hi = u_lo;
        u_hi.params[GW_STATE][1] = 0.85f;
        u_hov = u_hi;
        float vx = u_hov.params[GW_VOLUME_BOX][0];
        float vy = u_hov.params[GW_VOLUME_BOX][1];
        float vw = u_hov.params[GW_VOLUME_BOX][2];
        float vh = u_hov.params[GW_VOLUME_BOX][3];
        set_box(&u_hov, GW_HOVER, vx, vy, vw, vh);
        set_ext(&u_hov, GW_POINTER, vx + 0.85f * vw, vy + 0.5f * vh, (float)GW_VOLUME, (float)GW_VOLUME);
        set_ext(&u_hov, GW_CONTACT, 1.0f, 1.0f, 0.0f, 100.0f);

        CHECK(gw_software(w, h, &u_lo, NULL, NULL, lo));
        CHECK(gw_software(w, h, &u_hi, NULL, NULL, hi));
        CHECK(gw_software(w, h, &u_hov, NULL, NULL, hov));

        int cy = (int)(vy + 0.5f * vh);
        int mid_x = (int)(vx + 0.52f * vw);
        int kx_hi = (int)(vx + 0.85f * vw);

        /* Midpoint of rail is bright when volume=0.85 (filled) vs dimmer when volume=0.20 (unfilled). */
        const uint8_t *m_lo = px_at(lo, w, mid_x, cy);
        const uint8_t *m_hi = px_at(hi, w, mid_x, cy);
        CHECK((int)m_hi[0] + (int)m_hi[1] > (int)m_lo[0] + (int)m_lo[1] + 100);

        /* Bead at volume=0.85 is distinctly visible and brightens further on hover/press. */
        int bead_edge_y = cy + (int)(5.0f * u_hi.params[GW_SIZE][2]);
        const uint8_t *b_lo = px_at(lo, w, kx_hi, bead_edge_y);
        const uint8_t *b_hi = px_at(hi, w, kx_hi, bead_edge_y);
        const uint8_t *b_hov = px_at(hov, w, kx_hi, bead_edge_y);
        CHECK((int)b_hi[0] + (int)b_hi[1] + (int)b_hi[2] > (int)b_lo[0] + (int)b_lo[1] + (int)b_lo[2] + 60);
        CHECK((int)b_hov[0] > (int)b_hi[0] + 15);

        /* Disabled volume (GW_SLOTS[2] == 0) renders muted. */
        if (has_ext_abi()) {
            gw_uniforms u_dis = u_hi;
            set_ext(&u_dis, GW_SLOTS, 0.0f, 0.0f, 0.0f, 0.0f);
            CHECK(gw_software(w, h, &u_dis, NULL, NULL, lo));
            const uint8_t *m_dis = px_at(lo, w, mid_x, cy);
            CHECK((int)m_hi[0] > (int)m_dis[0] + 80);
            u_dis.params[GW_STATE][1] = 0.20f;
            CHECK(gw_software(w, h, &u_dis, NULL, NULL, hov));
            const uint8_t *m_empty = px_at(hov, w, mid_x, cy);
            CHECK((int)m_dis[0] > (int)m_empty[0] + 25);
        }
    }

    free(lo);
    free(hi);
    free(hov);
}

static void test_water_caustics_and_abi(void) {
    const int w = 640, h = 360;
    uint8_t *a = malloc((size_t)w * (size_t)h * 4u);
    uint8_t *b = malloc((size_t)w * (size_t)h * 4u);
    CHECK(a && b);

    /* 1. Displaced reflected fin lighting below waterline in GW_GLASS. */
    gw_uniforms u_fins, u_nofins;
    build_scene(&u_fins, w, h, GW_GLASS);
    u_nofins = u_fins;
    memset(u_nofins.fins, 0, sizeof(u_nofins.fins));
    u_nofins.params[GW_LENS][2] = 0.0f;
    CHECK(gw_software(w, h, &u_fins, NULL, NULL, a));
    CHECK(gw_software(w, h, &u_nofins, NULL, NULL, b));

    int pool_y0 = (int)(u_fins.params[GW_TRACK_BOX][1] + u_fins.params[GW_TRACK_BOX][3] + 8.0f);
    int pool_y1 = pool_y0 + 36;
    long diff_warm = 0, diff_cool = 0;
    int split_x = (int)u_fins.params[GW_LENS][0];
    for (int y = pool_y0; y < pool_y1; ++y) {
        for (int x = 30; x < split_x - 30; ++x) {
            diff_warm += (int)px_at(a, w, x, y)[0] - (int)px_at(b, w, x, y)[0];
        }
        for (int x = split_x + 40; x < w - 30; ++x) {
            diff_cool += (int)px_at(a, w, x, y)[2] - (int)px_at(b, w, x, y)[2];
        }
    }
    CHECK(diff_warm > 2000);
    CHECK(diff_cool > 2000);

    /* 2. Dynamic play caustic under GW_PLAY_BOX dims when playback is unavailable. */
    gw_uniforms u_avail = u_fins;
    gw_uniforms u_unavail = u_fins;
    u_unavail.params[GW_AVAILABLE][0] = 0.0f;
    CHECK(gw_software(w, h, &u_avail, NULL, NULL, a));
    CHECK(gw_software(w, h, &u_unavail, NULL, NULL, b));
    int pcx = (int)(u_avail.params[GW_PLAY_BOX][0] + 0.5f * u_avail.params[GW_PLAY_BOX][2]);
    int pby = (int)(u_avail.params[GW_PLAY_BOX][1] + u_avail.params[GW_PLAY_BOX][3] + 6.0f);
    CHECK((int)px_at(a, w, pcx, pby)[0] > (int)px_at(b, w, pcx, pby)[0] + 40);

    gw_uniforms alternate = u_avail;
    alternate.params[136][3] = 3;
    CHECK(gw_software(w, h, &alternate, NULL, NULL, b));
    CHECK(px_at(b, w, pcx, pby)[2] > px_at(b, w, pcx, pby)[0]);
    CHECK(px_at(b, w, pcx, pby)[2] > px_at(a, w, pcx, pby)[2] + 25);
    alternate.params[136][3] = 1;
    CHECK(gw_software(w, h, &alternate, NULL, NULL, b));
    CHECK(px_at(b, w, pcx, pby)[0] < px_at(a, w, pcx, pby)[0]);
    alternate.params[137][2] = 1;
    set_ext(&alternate, 122, .83f, .02f, .06f, 1);
    set_ext(&alternate, 123, .21f, .04f, .83f, 1);
    CHECK(gw_software(w, h, &alternate, NULL, NULL, a));
    set_ext(&alternate, 122, .06f, .02f, .83f, 1);
    CHECK(gw_software(w, h, &alternate, NULL, NULL, b));
    long tint = 0;
    for (int y = 0; y < pool_y0; y++) {
        for (int x = 0; x < split_x - 28; x++) {
            tint += (int)px_at(b, w, x, y)[2] - (int)px_at(a, w, x, y)[2];
        }
    }
    CHECK(tint > 10000);
    /* Water and lighting controls. */
    if (has_ext_abi()) {
        /* 3a. Water reflection weight (params[64][1]) controls reflected fin brightness. */
        gw_uniforms u_r0 = u_fins, u_r2 = u_fins;
        set_ext(&u_r0, 64, 1.0f, 0.0f, 1.0f, 1.0f);
        set_ext(&u_r2, 64, 1.0f, 1.8f, 1.0f, 1.0f);
        CHECK(gw_software(w, h, &u_r0, NULL, NULL, a));
        CHECK(gw_software(w, h, &u_r2, NULL, NULL, b));
        long r_diff = 0;
        for (int y = pool_y0; y < pool_y1; ++y) {
            for (int x = 30; x < w - 30; ++x) {
                r_diff += (int)px_at(b, w, x, y)[0] - (int)px_at(a, w, x, y)[0];
            }
        }
        CHECK(r_diff > 5000);

        /* 3b. Water ripple strength (params[64][0]) alters reflection displacement. */
        gw_uniforms u_w0 = u_fins, u_w2 = u_fins;
        set_ext(&u_w0, 64, 0.0f, 1.2f, 1.0f, 1.0f);
        set_ext(&u_w2, 64, 1.8f, 1.2f, 1.0f, 1.0f);
        CHECK(gw_software(w, h, &u_w0, NULL, NULL, a));
        CHECK(gw_software(w, h, &u_w2, NULL, NULL, b));
        CHECK(memcmp(a, b, (size_t)w * (size_t)h * 4u) != 0);

        /* 3c. Caustic weight (params[64][2]) controls play caustic intensity. */
        gw_uniforms u_c0 = u_fins, u_c2 = u_fins;
        set_ext(&u_c0, 64, 1.0f, 1.0f, 0.0f, 1.0f);
        set_ext(&u_c2, 64, 1.0f, 1.0f, 1.8f, 1.0f);
        CHECK(gw_software(w, h, &u_c0, NULL, NULL, a));
        CHECK(gw_software(w, h, &u_c2, NULL, NULL, b));
        CHECK((int)px_at(b, w, pcx, pby)[0] > (int)px_at(a, w, pcx, pby)[0] + 40);

        /* 3d. Orb amber (params[65][0]) shifts play orb warmth. */
        gw_uniforms u_a0 = u_fins, u_a2 = u_fins;
        set_ext(&u_a0, 65, 0.0f, 1.0f, 1.0f, 1.0f);
        set_ext(&u_a2, 65, 1.6f, 1.0f, 1.0f, 1.0f);
        CHECK(gw_software(w, h, &u_a0, NULL, NULL, a));
        CHECK(gw_software(w, h, &u_a2, NULL, NULL, b));
        int pcy = (int)(u_fins.params[GW_PLAY_BOX][1] + 0.5f * u_fins.params[GW_PLAY_BOX][3]);
        CHECK((int)px_at(a, w, pcx, pcy)[2] > (int)px_at(b, w, pcx, pcy)[2] + 60);

        /* 3e. Seek magnification (params[65][3]) modifies lens refraction. */
        gw_uniforms u_m0 = u_fins, u_m2 = u_fins;
        set_ext(&u_m0, 65, 1.0f, 1.0f, 1.0f, 0.0f);
        set_ext(&u_m2, 65, 1.0f, 1.0f, 1.0f, 1.8f);
        CHECK(gw_software(w, h, &u_m0, NULL, NULL, a));
        CHECK(gw_software(w, h, &u_m2, NULL, NULL, b));
        CHECK(memcmp(a, b, (size_t)w * (size_t)h * 4u) != 0);

        /* 3f. Play hit spring displacement & expanding ring (params[67][2..3]). */
        gw_uniforms u_hit = u_fins;
        set_ext(&u_hit, 66, (float)pcx, (float)pcy, (float)GW_TOGGLE, (float)GW_TOGGLE);
        set_ext(&u_hit, 67, 1.0f, 0.8f, 0.7f, 0.35f);
        CHECK(gw_software(w, h, &u_fins, NULL, NULL, a));
        CHECK(gw_software(w, h, &u_hit, NULL, NULL, b));
        CHECK((int)px_at(b, w, pcx + 18, pby)[0] > (int)px_at(a, w, pcx + 18, pby)[0] + 15);

        /* 3g. Soft radial icon button glow (GW_LIKE) without boxy rectangular corner outline. */
        gw_uniforms u_btn = u_fins;
        set_box(&u_btn, GW_HOVER, 60.0f, 40.0f, 48.0f, 48.0f);
        set_ext(&u_btn, GW_POINTER, 84.0f, 64.0f, (float)GW_LIKE, 0.0f);
        set_ext(&u_btn, GW_CONTACT, 1.0f, 0.0f, 0.0f, 100.0f);
        CHECK(gw_software(w, h, &u_fins, NULL, NULL, a));
        CHECK(gw_software(w, h, &u_btn, NULL, NULL, b));
        CHECK((int)px_at(b, w, 84, 64)[0] > (int)px_at(a, w, 84, 64)[0] + 10);
        CHECK(memcmp(px_at(a, w, 60, 40), px_at(b, w, 60, 40), 4) == 0);

        /* 3h. Cover edge and tint weights (GW_MATERIAL[1..2]) modify cover bevel & halo. */
        uint8_t *atlas = malloc((size_t)GW_ART_W * (size_t)GW_ART_H * 4u);
        CHECK(atlas != NULL);
        fill_artistic_atlas(atlas);
        gw_uniforms u_e0 = u_fins, u_e2 = u_fins;
        set_ext(&u_e0, GW_MATERIAL, 1.0f, 0.0f, 0.0f, 1.0f);
        set_ext(&u_e2, GW_MATERIAL, 1.0f, 1.8f, 1.8f, 1.0f);
        CHECK(gw_software(w, h, &u_e0, NULL, atlas, a));
        CHECK(gw_software(w, h, &u_e2, NULL, atlas, b));
        CHECK(memcmp(a, b, (size_t)w * (size_t)h * 4u) != 0);
        free(atlas);
    }

    free(a);
    free(b);
}

static void test_extreme_dimensions(void) {
    static const int dims[][2] = {
        {1, 1},    {2, 2},    {3, 7},    {16, 16},    {64, 64},    {1920, 1},
        {1920, 7}, {1, 1080}, {7, 1920}, {320, 1400}, {400, 1200}, {1672, 941},
    };
    uint8_t *atlas = malloc((size_t)GW_ART_W * (size_t)GW_ART_H * 4u);
    CHECK(atlas != NULL);
    fill_artistic_atlas(atlas);

    for (size_t d = 0; d < sizeof(dims) / sizeof(dims[0]); ++d) {
        int w = dims[d][0];
        int h = dims[d][1];
        uint8_t *out = malloc((size_t)w * (size_t)h * 4u);
        uint8_t *ov = calloc((size_t)w * (size_t)h * 4u, 1u);
        CHECK(out && ov);

        for (int st = 0; st < GW_STYLES; ++st) {
            gw_uniforms u;
            build_scene(&u, w, h, (gw_style)st);
            set_box(&u, GW_HOVER, -20.0f, -10.0f, 60.0f, 40.0f);
            set_box(&u, GW_FOCUS, (float)w - 15.0f, (float)h - 15.0f, 80.0f, 80.0f);
            set_box(&u, GW_PRESS, 1e9f, -1e9f, 1e9f, 1e9f);
            u.params[GW_DRAG][0] = -5000.0f;
            u.params[GW_DRAG][1] = 5000.0f;
            u.params[GW_DRAG][2] = 3.0f;
            u.params[GW_DRAG][3] = 1.0f;

            fill_synthetic_overlay(ov, w, h, &u);
            CHECK(gw_software(w, h, &u, ov, atlas, out));
            check_all_opaque(out, w, h);
        }

        /* Also test huge/negative coordinates & giant lens clipping */
        gw_uniforms u_wild;
        build_scene(&u_wild, w, h, GW_GLASS);
        set_box(&u_wild, GW_MAIN_ART, -1e8f, -1e8f, 2e8f, 2e8f);
        set_box(&u_wild, GW_TRACK_BOX, -1e7f, 0.5f * (float)h, 2e7f, 20.0f);
        set_box(&u_wild, GW_HOVER, -1e8f, -1e8f, 2e8f, 2e8f);
        u_wild.params[GW_LENS][0] = 1e8f;
        u_wild.params[GW_LENS][1] = -1e8f;
        u_wild.params[GW_LENS][2] = 1e8f;
        CHECK(gw_software(w, h, &u_wild, NULL, atlas, out));
        check_all_opaque(out, w, h);

        free(out);
        free(ov);
    }

    free(atlas);
}

static void test_determinism(void) {
    const int w = 480, h = 270;
    gw_uniforms u;
    build_scene(&u, w, h, GW_GLASS);
    uint8_t *atlas = malloc((size_t)GW_ART_W * (size_t)GW_ART_H * 4u);
    uint8_t *ov = malloc((size_t)w * (size_t)h * 4u);
    uint8_t *a = malloc((size_t)w * (size_t)h * 4u);
    uint8_t *b = malloc((size_t)w * (size_t)h * 4u);
    CHECK(atlas && ov && a && b);
    fill_artistic_atlas(atlas);
    fill_synthetic_overlay(ov, w, h, &u);

    CHECK(gw_software(w, h, &u, ov, atlas, a));
    CHECK(gw_software(w, h, &u, ov, atlas, b));
    CHECK(memcmp(a, b, (size_t)w * (size_t)h * 4u) == 0);

    free(atlas);
    free(ov);
    free(a);
    free(b);
}

static void test_fastpath_boundaries(void) {
    /* 1. Multi-chunk background seam (x=1024) + odd tail (w=1041) and fin tile seam (x=512). */
    const int w = 1041, h = 64;
    uint8_t *out = malloc((size_t)w * (size_t)h * 4u);
    CHECK(out != NULL);
    for (int st = 0; st < GW_STYLES; ++st) {
        gw_uniforms u;
        build_scene(&u, w, h, (gw_style)st);
        memset(u.fins, 0, sizeof(u.fins));
        u.params[GW_LENS][2] = 0.0f;
        set_box(&u, GW_MAIN_ART, 0, 0, 0, 0);
        set_box(&u, GW_PLAY_BOX, 0, 0, 0, 0);
        set_box(&u, GW_TRACK_BOX, 0, 0, 0, 0);
        set_box(&u, GW_FOOTER_BOX, 0, 0, 0, 0);
        for (int i = 0; i < GW_NEXT; ++i) {
            set_box(&u, GW_COVERS + i, 0, 0, 0, 0);
        }
        /* Single wide symmetric fin straddling the 512-px tile seam in GW_GLASS. */
        if (st == GW_GLASS) {
            u.fins[0][93][0] = 32.0f;
            u.fins[0][93][1] = 24.0f;
            u.fins[0][93][2] = 24.0f;
            u.fins[0][93][3] = 0.0f;
        }
        CHECK(gw_software(w, h, &u, NULL, NULL, out));
        check_all_opaque(out, w, h);
        for (int c = 0; c < 3; ++c) {
            CHECK(abs((int)px_at(out, w, 1023, 20)[c] - (int)px_at(out, w, 1024, 20)[c]) <= 3);
            CHECK(abs((int)px_at(out, w, 1024, 20)[c] - (int)px_at(out, w, 1025, 20)[c]) <= 3);
            if (st == GW_GLASS) {
                CHECK(abs((int)px_at(out, w, 511, 32)[c] - (int)px_at(out, w, 512, 32)[c]) <= 12);
            }
        }
        if (st == GW_GLASS) {
            CHECK(px_at(out, w, 511, 32)[2] > 60u && px_at(out, w, 512, 32)[2] > 60u);
        }
    }
    free(out);

    /* 2. Overlay 8-pixel zero-skip boundary across all lanes 0..7 and non-multiple-of-8 tail. */
    const int ow = 65, oh = 17;
    const size_t on = (size_t)ow * (size_t)oh;
    gw_uniforms u;
    build_scene(&u, ow, oh, GW_GLASS);
    uint8_t *base = malloc(on * 4u);
    uint8_t *comp = malloc(on * 4u);
    uint8_t *ov = calloc(on * 4u, 1u);
    CHECK(base && comp && ov);
    CHECK(gw_software(ow, oh, &u, NULL, NULL, base));

    const size_t lanes[] = {0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 15u, 16u, 31u, on - 1u};
    for (size_t k = 0; k < sizeof(lanes) / sizeof(lanes[0]); ++k) {
        size_t idx = lanes[k];
        ov[idx * 4u + 0u] = 240u;
        ov[idx * 4u + 1u] = 130u;
        ov[idx * 4u + 2u] = 50u;
        ov[idx * 4u + 3u] = 255u;
    }
    CHECK(gw_software(ow, oh, &u, ov, NULL, comp));
    for (size_t k = 0; k < sizeof(lanes) / sizeof(lanes[0]); ++k) {
        const uint8_t *p = comp + lanes[k] * 4u;
        CHECK(p[0] == 240u && p[1] == 130u && p[2] == 50u && p[3] == 255u);
    }
    CHECK(memcmp(base + 20u * 4u, comp + 20u * 4u, 4u) == 0);
    free(base);
    free(comp);
    free(ov);
}

static int cmp_double(const void *a, const void *b) {
    double da = *(const double *)a;
    double db = *(const double *)b;
    return (da > db) - (da < db);
}

static void bench_1080p(const char *dump_dir) {
    const int w = 1920, h = 1080;
    const int warmup = 3;
    const int iters = 25;
    uint8_t *atlas = malloc((size_t)GW_ART_W * (size_t)GW_ART_H * 4u);
    uint8_t *ov = malloc((size_t)w * (size_t)h * 4u);
    uint8_t *out = malloc((size_t)w * (size_t)h * 4u);
    CHECK(atlas && ov && out);
    fill_artistic_atlas(atlas);

    for (int st = 0; st < GW_STYLES; ++st) {
        gw_uniforms u;
        build_scene(&u, w, h, (gw_style)st);
        set_box(&u, GW_HOVER, u.params[GW_COVERS + 2][0], u.params[GW_COVERS + 2][1], u.params[GW_COVERS + 2][2],
                u.params[GW_COVERS + 2][3]);
        set_ext(&u, GW_POINTER, u.params[GW_COVERS + 2][0] + 0.5f * u.params[GW_COVERS + 2][2],
                u.params[GW_COVERS + 2][1] + 4.0f, (float)GW_PLAY, 0.0f);
        set_ext(&u, GW_CONTACT, 1.0f, 0.0f, 0.0f, 100.0f);
        set_ext(&u, GW_SLOTS, 3.0f, 0.0f, 1.0f, 0.0f);
        set_box(&u, GW_FOCUS, u.params[GW_PLAY_BOX][0], u.params[GW_PLAY_BOX][1], u.params[GW_PLAY_BOX][2],
                u.params[GW_PLAY_BOX][3]);
        fill_synthetic_overlay(ov, w, h, &u);

        for (int i = 0; i < warmup; ++i) {
            CHECK(gw_software(w, h, &u, ov, atlas, out));
        }

        double times[25];
        double sum = 0.0;
        for (int i = 0; i < iters; ++i) {
            u.params[GW_SIZE][3] = 0.1f * (float)i;
            double t0 = now_ms();
            CHECK(gw_software(w, h, &u, ov, atlas, out));
            double dt = now_ms() - t0;
            times[i] = dt;
            sum += dt;
        }
        qsort(times, (size_t)iters, sizeof(times[0]), cmp_double);
        printf("BENCH 1920x1080 %s: min=%.2f ms median=%.2f ms mean=%.2f ms p95=%.2f ms\n",
               st == GW_GLASS ? "GW_GLASS" : "GW_SLEEVE", times[0], times[iters / 2], sum / (double)iters,
               times[(iters * 95) / 100]);

        if (dump_dir != NULL) {
            char path[512];
            snprintf(path, sizeof(path), "%s/%s_1080p.ppm", dump_dir, st == GW_GLASS ? "glass" : "sleeve");
            write_ppm(path, out, w, h);
        }
    }

    free(atlas);
    free(ov);
    free(out);
}

static void fill_asymmetric_print_atlas(uint8_t *atlas) {
    memset(atlas, 0, (size_t)GW_ART_W * (size_t)GW_ART_H * 4u);
    for (int y = 0; y < GW_ART_SIDE; ++y) {
        float v = ((float)y + 0.5f) / (float)GW_ART_SIDE;
        uint8_t *dst = atlas + ((size_t)y * (size_t)GW_ART_W) * 4u;
        for (int x = 0; x < GW_ART_SIDE; ++x) {
            float u = ((float)x + 0.5f) / (float)GW_ART_SIDE;
            float r = 10.0f + 8.0f * (1.0f - v);
            float g = 28.0f + 16.0f * (1.0f - v);
            float b = 52.0f + 26.0f * (1.0f - v);
            float dx = u - 0.76f;
            float dy = v - 0.24f;
            float d = sqrtf(dx * dx + dy * dy);
            float halo = exp2f(-(d / 0.22f) * (d / 0.22f));
            r += 165.0f * halo;
            g += 68.0f * halo;
            b += 6.0f * halo;
            if (d < 0.16f) {
                float core = 1.0f - (d / 0.16f) * (d / 0.16f);
                r = 252.0f + 3.0f * core;
                g = 128.0f + 102.0f * core;
                b = 20.0f + 56.0f * core;
            }
            dst[x * 4 + 0] = (uint8_t)fminf(fmaxf(r, 0.0f), 255.0f);
            dst[x * 4 + 1] = (uint8_t)fminf(fmaxf(g, 0.0f), 255.0f);
            dst[x * 4 + 2] = (uint8_t)fminf(fmaxf(b, 0.0f), 255.0f);
            dst[x * 4 + 3] = 255u;
        }
    }
}

static void init_env_optics(gw_uniforms *u, float surface_mode, float waterline_y, float lx, float ly, float lz,
                            float art_present, float mask) {
    float len = sqrtf(lx * lx + ly * ly + lz * lz);
    set_ext(u, GW_ENV_LIGHT, lx / len, ly / len, lz / len, 1.0f);
    set_ext(u, GW_ENV_COLOR, 1.0f, 0.88f, 0.68f, 1.25f);
    set_ext(u, GW_ENV_ARTWORK, 0.0f, 0.0f, 1.0f, 0.65f);
    set_ext(u, GW_ENV_HORIZON, 0.42f, 0.0f, 0.20f, art_present);
    set_ext(u, GW_WATER_SURFACE, surface_mode, waterline_y, 1.35f, 1.20f);
    set_ext(u, GW_WATER_ABSORB, 1.35f, 0.42f, 0.20f, 0.65f);
    set_ext(u, GW_WATER_CAUSTIC, 0.50f, 0.72f, 0.95f, 1.35f);
    set_ext(u, GW_LENS_OPTICS, 1.50f, 0.95f, 0.60f, 1.20f);
    set_ext(u, GW_LENS_TINT, 1.0f, 1.0f, 1.0f, 1.0f);
    set_ext(u, GW_OPTICS_OVERRIDES, 0.0f, 0.0f, 1.25f, mask);
}

static double region_rms_diff(const uint8_t *a, const uint8_t *b, int w, int x0, int y0, int x1, int y1) {
    double sum2 = 0.0;
    size_t n = 0;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const uint8_t *pa = px_at(a, w, x, y);
            const uint8_t *pb = px_at(b, w, x, y);
            for (int c = 0; c < 3; ++c) {
                double d = (double)pa[c] - (double)pb[c];
                sum2 += d * d;
                ++n;
            }
        }
    }
    return n ? sqrt(sum2 / (double)n) : 0.0;
}

static double bright_centroid_x(const uint8_t *img, int w, int x0, int y0, int x1, int y1, double thresh) {
    double wx = 0.0, wsum = 0.0;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const uint8_t *p = px_at(img, w, x, y);
            double lum = 0.2126 * p[0] + 0.7152 * p[1] + 0.0722 * p[2];
            if (lum > thresh) {
                double wt = (lum - thresh) * (lum - thresh);
                wx += (double)x * wt;
                wsum += wt;
            }
        }
    }
    return wsum > 0.0 ? (wx / wsum) : 0.5 * (double)(x0 + x1);
}

static void test_env_optics_and_water_surface(void) {
    const int w = 400, h = 225;
    const size_t bytes = (size_t)w * (size_t)h * 4u;
    uint8_t *atlas = malloc((size_t)GW_ART_W * (size_t)GW_ART_H * 4u);
    uint8_t *a = malloc(bytes);
    uint8_t *b = malloc(bytes);
    uint8_t *c = malloc(bytes);
    CHECK(atlas && a && b && c);
    fill_asymmetric_print_atlas(atlas);

    /* 1. Exact legacy compatibility when authored == 0 (params[165].w < 0.5). */
    gw_uniforms u_leg, u_leg_mut;
    build_scene(&u_leg, w, h, GW_GLASS);
    u_leg_mut = u_leg;
    init_env_optics(&u_leg_mut, 1.0f, 0.44f, 0.5f, -0.5f, 0.7f, 1.0f, 31.0f);
    u_leg_mut.params[GW_ENV_LIGHT][3] = 0.0f;
    CHECK(gw_software(w, h, &u_leg, NULL, atlas, a));
    CHECK(gw_software(w, h, &u_leg_mut, NULL, atlas, b));
    CHECK(memcmp(a, b, bytes) == 0);

    /* 2. Move light direction independently -> coherent monotonic highlight shift on lens, play orb, and water. */
    gw_uniforms u_light;
    build_scene(&u_light, w, h, GW_GLASS);
    u_light.params[GW_LENS][0] = 0.50f * (float)w;
    u_light.params[GW_STATE][0] = 0.50f;
    float lxs[3] = {-0.70f, 0.0f, 0.70f};
    double lens_cx[3], orb_cx[3], water_cx[3];
    int lx = (int)u_light.params[GW_LENS][0], ly = (int)u_light.params[GW_LENS][1], lr = (int)u_light.params[GW_LENS][2];
    int ox0 = (int)u_light.params[GW_PLAY_BOX][0], oy0 = (int)u_light.params[GW_PLAY_BOX][1];
    int ox1 = ox0 + (int)u_light.params[GW_PLAY_BOX][2], oy1 = oy0 + (int)u_light.params[GW_PLAY_BOX][3];
    int wy0 = (int)(0.58f * (float)h), wy1 = (int)(0.73f * (float)h);
    for (int k = 0; k < 3; ++k) {
        gw_uniforms uk = u_light;
        init_env_optics(&uk, 0.0f, 0.54f, lxs[k], -0.45f, 0.55f, 0.0f, 31.0f);
        uk.params[GW_ENV_COLOR][3] = 1.85f;
        /* Measure pure specular shift against bit-0-off baseline so fixed features cancel cleanly. */
        gw_uniforms uk_no0 = uk;
        uk_no0.params[GW_OPTICS_OVERRIDES][3] = 30.0f;
        CHECK(gw_software(w, h, &uk, NULL, atlas, a));
        CHECK(gw_software(w, h, &uk_no0, NULL, atlas, b));
        for (size_t i = 0; i < (size_t)w * (size_t)h; ++i) {
            for (int ch = 0; ch < 3; ++ch) {
                int d = (int)a[i * 4 + ch] - (int)b[i * 4 + ch];
                c[i * 4 + ch] = (uint8_t)(d > 0 ? d : 0);
            }
            c[i * 4 + 3] = 255u;
        }
        lens_cx[k] = bright_centroid_x(c, w, lx - lr, ly - lr, lx + lr, ly + lr, 8.0);
        orb_cx[k] = bright_centroid_x(c, w, ox0, oy0, ox1, oy1, 8.0);
        water_cx[k] = bright_centroid_x(c, w, 20, wy0, w - 20, wy1, 4.0);
    }
    CHECK(lens_cx[0] + 4.0 < lens_cx[1] && lens_cx[1] + 4.0 < lens_cx[2]);
    CHECK(orb_cx[0] + 3.0 < orb_cx[1] && orb_cx[1] + 3.0 < orb_cx[2]);
    CHECK(water_cx[0] + 20.0 < water_cx[1] && water_cx[1] + 20.0 < water_cx[2]);

    /* 3. Move lens position independently -> reflected color inside lens changes & water contact patch follows. */
    gw_uniforms u_lens_l, u_lens_r;
    build_scene(&u_lens_l, w, h, GW_GLASS);
    memset(u_lens_l.fins, 0, sizeof u_lens_l.fins); /* Isolate environment reflection & contact patch cleanly. */
    u_lens_l.params[GW_LENS][0] = 0.22f * (float)w;
    u_lens_l.params[GW_STATE][0] = 0.22f;
    init_env_optics(&u_lens_l, 0.0f, 0.54f, -0.45f, -0.55f, 0.70f, 1.0f, 31.0f);
    u_lens_r = u_lens_l;
    u_lens_r.params[GW_LENS][0] = 0.78f * (float)w;
    u_lens_r.params[GW_STATE][0] = 0.78f;
    CHECK(gw_software(w, h, &u_lens_l, NULL, atlas, a));
    CHECK(gw_software(w, h, &u_lens_r, NULL, atlas, b));
    double warm_l = 0.0, warm_r = 0.0;
    int lyl = (int)u_lens_l.params[GW_LENS][1], lrl = (int)(u_lens_l.params[GW_LENS][2] * 0.75f);
    int lxl = (int)u_lens_l.params[GW_LENS][0], lxr = (int)u_lens_r.params[GW_LENS][0];
    for (int dy = -lrl; dy <= lrl; ++dy) {
        for (int dx = -lrl; dx <= lrl; ++dx) {
            if (dx * dx + dy * dy > lrl * lrl) {
                continue;
            }
            const uint8_t *pl = px_at(a, w, lxl + dx, lyl + dy);
            const uint8_t *pr = px_at(b, w, lxr + dx, lyl + dy);
            warm_l += (double)pl[0] - (double)pl[2];
            warm_r += (double)pr[0] - (double)pr[2];
        }
    }
    CHECK(warm_r > warm_l + 4000.0);
    /* Water contact patch follows lens X from left to right. */
    int py0 = (int)(0.54f * (float)h), py1 = (int)(0.64f * (float)h);
    double patch_l = 0.0, patch_r = 0.0;
    for (int y = py0; y < py1; ++y) {
        for (int dx = -16; dx <= 16; ++dx) {
            const uint8_t *pa_l = px_at(a, w, lxl + dx, y);
            const uint8_t *pb_l = px_at(b, w, lxl + dx, y);
            const uint8_t *pa_r = px_at(a, w, lxr + dx, y);
            const uint8_t *pb_r = px_at(b, w, lxr + dx, y);
            patch_l += ((double)pa_l[0] + pa_l[1] + pa_l[2]) - ((double)pb_l[0] + pb_l[1] + pb_l[2]);
            patch_r += ((double)pb_r[0] + pb_r[1] + pb_r[2]) - ((double)pa_r[0] + pa_r[1] + pa_r[2]);
        }
    }
    CHECK(patch_l > 800.0 && patch_r > 800.0);

    /* 4. Move waterline & caustic receiver independently: occlusion, bent submerged fins, strict zero caustic outside band. */
    gw_uniforms u_wl_hi, u_wl_lo;
    build_scene(&u_wl_hi, w, h, GW_GLASS);
    init_env_optics(&u_wl_hi, 1.0f, 0.40f, -0.45f, -0.55f, 0.70f, 1.0f, 31.0f);
    u_wl_lo = u_wl_hi;
    u_wl_lo.params[GW_WATER_SURFACE][1] = 0.54f;
    CHECK(gw_software(w, h, &u_wl_hi, NULL, atlas, a));
    CHECK(gw_software(w, h, &u_wl_lo, NULL, atlas, b));
    /* Between y=0.42 and y=0.51, hi-waterline occludes/submerges fins whereas lo-waterline leaves them in air. */
    CHECK(region_rms_diff(a, b, w, 20, (int)(0.42f * h), w - 20, (int)(0.51f * h)) > 10.0);

    /* Bent submerged fin silhouettes: changing fin_submerge_refract shifts pixels below waterline, zero above. */
    gw_uniforms u_sub0 = u_wl_hi, u_sub1 = u_wl_hi;
    u_sub0.params[GW_OPTICS_OVERRIDES][2] = 0.0f;
    u_sub1.params[GW_OPTICS_OVERRIDES][2] = 1.6f;
    CHECK(gw_software(w, h, &u_sub0, NULL, atlas, a));
    CHECK(gw_software(w, h, &u_sub1, NULL, atlas, b));
    CHECK(region_rms_diff(a, b, w, 20, (int)(0.42f * h), w - 20, (int)(0.52f * h)) > 2.5);
    CHECK(region_rms_diff(a, b, w, 0, 0, w, (int)(0.36f * h)) == 0.0);

    /* Strict zero caustic energy outside [caustic_min_y, caustic_max_y]. */
    gw_uniforms u_caust = u_wl_hi, u_nocaust = u_wl_hi;
    set_ext(&u_caust, GW_WATER_CAUSTIC, 0.54f, 0.68f, 1.0f, 1.6f);
    u_nocaust = u_caust;
    u_nocaust.params[GW_OPTICS_OVERRIDES][3] = 23.0f; /* bit 3 disabled */
    CHECK(gw_software(w, h, &u_caust, NULL, atlas, a));
    CHECK(gw_software(w, h, &u_nocaust, NULL, atlas, b));
    int c_y0 = (int)floorf(0.54f * (float)h);
    int c_y1 = (int)ceilf(0.68f * (float)h);
    CHECK(region_rms_diff(a, b, w, 0, 0, w, c_y0) == 0.0);
    CHECK(region_rms_diff(a, b, w, 0, c_y1 + 1, w, h) == 0.0);
    CHECK(region_rms_diff(a, b, w, 20, c_y0 + 3, w - 20, c_y1 - 3) > 3.0);

    /* 5. Ablation check across ALL 5 feature_mask bits 0..4 independently + all-disabled control. */
    gw_uniforms u_full;
    build_scene(&u_full, w, h, GW_GLASS);
    u_full.params[GW_LENS][0] = 0.72f * (float)w;
    u_full.params[GW_STATE][0] = 0.72f;
    init_env_optics(&u_full, 1.0f, 0.43f, 0.50f, -0.52f, 0.68f, 1.0f, 31.0f);
    CHECK(gw_software(w, h, &u_full, NULL, atlas, a));
    for (int bit = 0; bit < 5; ++bit) {
        gw_uniforms u_ab = u_full;
        u_ab.params[GW_OPTICS_OVERRIDES][3] = (float)(31 & ~(1 << bit));
        CHECK(gw_software(w, h, &u_ab, NULL, atlas, b));
        double rms = region_rms_diff(a, b, w, 0, 0, w, h);
        CHECK(rms > 0.6 && rms < 120.0);
    }
    gw_uniforms u_zero = u_full;
    u_zero.params[GW_OPTICS_OVERRIDES][3] = 0.0f;
    CHECK(gw_software(w, h, &u_zero, NULL, atlas, b));
    CHECK(region_rms_diff(a, b, w, 0, 0, w, h) > 5.0);

    /* 6. Deliberate overrides: lens tint, focal offset, dispersion, abstract dome, and NULL atlas safety. */
    gw_uniforms u_tint = u_full;
    set_ext(&u_tint, GW_LENS_TINT, 1.6f, 0.45f, 0.35f, 1.25f);
    CHECK(gw_software(w, h, &u_tint, NULL, atlas, b));
    CHECK(region_rms_diff(a, b, w, (int)(0.72f * w) - lr, ly - lr, (int)(0.72f * w) + lr, ly + lr) > 5.0);
    CHECK(region_rms_diff(a, b, w, 0, 0, 80, h) == 0.0);

    gw_uniforms u_focal = u_full;
    u_focal.params[GW_OPTICS_OVERRIDES][0] = 0.35f;
    u_focal.params[GW_OPTICS_OVERRIDES][1] = -0.25f;
    CHECK(gw_software(w, h, &u_focal, NULL, atlas, b));
    CHECK(region_rms_diff(a, b, w, (int)(0.72f * w) - lr, ly - lr, (int)(0.72f * w) + lr, ly + lr) > 2.5);

    gw_uniforms u_nodisp = u_full;
    u_nodisp.params[GW_LENS_OPTICS][1] = 0.0f;
    CHECK(gw_software(w, h, &u_nodisp, NULL, atlas, b));
    CHECK(region_rms_diff(a, b, w, (int)(0.72f * w) - lr, ly - lr, (int)(0.72f * w) + lr, ly + lr) > 1.5);

    /* Abstract dome fallback with NULL atlas must render cleanly without crashing. */
    gw_uniforms u_nullart = u_full;
    u_nullart.params[GW_ENV_HORIZON][3] = 1.0f;
    CHECK(gw_software(w, h, &u_nullart, NULL, NULL, b));
    check_all_opaque(b, w, h);

    free(atlas);
    free(a);
    free(b);
    free(c);
}

int main(int argc, char **argv) {
    const char *dump_dir = NULL;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--dump") == 0 && i + 1 < argc) {
            dump_dir = argv[++i];
        }
    }

    test_guards();
    test_overlay_composite();
    test_atlas_and_drag();
    test_cover_turn();
    test_empty_and_missing_art();
    test_glass_scene();
    test_sleeve_style();
    test_hover_and_focus();
    test_volume_control();
    test_water_caustics_and_abi();
    test_extreme_dimensions();
    test_determinism();
    test_fastpath_boundaries();
    test_env_optics_and_water_surface();
    bench_1080p(dump_dir);
    printf("ALL SOFTWARE TESTS PASSED\n");
    return 0;
}
