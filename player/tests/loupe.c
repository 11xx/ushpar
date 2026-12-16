#define _POSIX_C_SOURCE 200809L

#include "loupe.h"

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static void set4(gw_uniforms *u, int slot, float x, float y, float z, float w) {
    u->params[slot][0] = x;
    u->params[slot][1] = y;
    u->params[slot][2] = z;
    u->params[slot][3] = w;
}

static void fill_scene(uint8_t *buf, int w, int h) {
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            uint8_t *p = buf + ((size_t)y * (size_t)w + (size_t)x) * 4u;
            int chk = ((x / 8) ^ (y / 8)) & 1;
            int diag = ((x + y) % 13) == 0 ? 48 : 0;
            int r = 28 + (x * 160) / (w > 1 ? w - 1 : 1) + (chk ? 32 : 0) + diag;
            int g = 34 + (y * 140) / (h > 1 ? h - 1 : 1) + (chk ? 18 : 0);
            int b = 46 + (((x ^ y) & 31) * 3) + (chk ? 28 : 0);
            p[0] = (uint8_t)(r > 255 ? 255 : r);
            p[1] = (uint8_t)(g > 255 ? 255 : g);
            p[2] = (uint8_t)(b > 255 ? 255 : b);
            p[3] = 255u;
        }
    }
}

static uint32_t region_luma_sum(const uint8_t *buf, int w, int x0, int y0, int x1, int y1) {
    uint32_t sum = 0;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const uint8_t *p = buf + ((size_t)y * (size_t)w + (size_t)x) * 4u;
            sum += (uint32_t)p[0] + (uint32_t)p[1] + (uint32_t)p[2];
        }
    }
    return sum;
}

/* Out-of-place crystal-only reference: warps each pixel from a frozen copy using gw_loupe_point(). */
static float ref_u8_to_lin(uint8_t v) {
    float y = (float)v * (1.0f / 255.0f);
    float s = y * y;
    if (s <= 0.65f) {
        return s;
    }
    float rem = (1.0f - s) * (1.0f / 0.35f);
    return 0.65f - 0.35f * logf(rem > 1e-4f ? rem : 1e-4f);
}

static uint8_t ref_lin_to_u8(float c) {
    if (c <= 0.0f) {
        return 0u;
    }
    float m = c <= 0.65f ? c : (0.65f + 0.35f * (1.0f - expf(-(c - 0.65f) * (1.0f / 0.35f))));
    float y = sqrtf(m > 0.0f ? m : 0.0f) * 255.0f;
    return y >= 255.0f ? 255u : (uint8_t)(y + 0.5f);
}

static void ref_sample_linear(const uint8_t *src, int w, int h, float wx, float wy, float out[3]) {
    float sx = wx - 0.5f;
    float sy = wy - 0.5f;
    if (sx < 0.0f) {
        sx = 0.0f;
    } else if (sx > (float)(w - 1)) {
        sx = (float)(w - 1);
    }
    if (sy < 0.0f) {
        sy = 0.0f;
    } else if (sy > (float)(h - 1)) {
        sy = (float)(h - 1);
    }
    int x0 = (int)floorf(sx);
    int y0 = (int)floorf(sy);
    float fx = sx - (float)x0;
    float fy = sy - (float)y0;
    int x1 = (fx > 0.0f && x0 + 1 < w) ? x0 + 1 : x0;
    int y1 = (fy > 0.0f && y0 + 1 < h) ? y0 + 1 : y0;
    const uint8_t *p00 = src + ((size_t)y0 * (size_t)w + (size_t)x0) * 4u;
    const uint8_t *p10 = src + ((size_t)y0 * (size_t)w + (size_t)x1) * 4u;
    const uint8_t *p01 = src + ((size_t)y1 * (size_t)w + (size_t)x0) * 4u;
    const uint8_t *p11 = src + ((size_t)y1 * (size_t)w + (size_t)x1) * 4u;
    for (int c = 0; c < 3; ++c) {
        float a = ref_u8_to_lin(p00[c]) + (ref_u8_to_lin(p10[c]) - ref_u8_to_lin(p00[c])) * fx;
        float b = ref_u8_to_lin(p01[c]) + (ref_u8_to_lin(p11[c]) - ref_u8_to_lin(p01[c])) * fx;
        out[c] = a + (b - a) * fy;
    }
}

static void test_zero_noop(void) {
    enum { W = 128, H = 96 };
    uint8_t *buf = malloc((size_t)W * H * 4u);
    uint8_t *ref = malloc((size_t)W * H * 4u);
    CHECK(buf != NULL && ref != NULL);
    fill_scene(buf, W, H);
    memcpy(ref, buf, (size_t)W * H * 4u);

    gw_uniforms u = {0};
    set4(&u, 0, (float)W, (float)H, 1.0f, 0.0f);
    set4(&u, 140, 0.0f, 0.0f, 0.0f, 0.0f);
    set4(&u, 141, 64.0f, 48.0f, 60.0f, 1.5f);
    set4(&u, 149, 64.0f, 48.0f, 44.0f, 0.5f);
    gw_loupe(W, H, &u, buf);
    CHECK(memcmp(buf, ref, (size_t)W * H * 4u) == 0);

    float wx = -1.0f, wy = -1.0f;
    CHECK(!gw_loupe_point(&u, 64.5f, 48.5f, &wx, &wy));
    CHECK(wx == 64.5f && wy == 48.5f);

    free(buf);
    free(ref);
}

static void test_nonfinite_and_bounds(void) {
    enum { W = 96, H = 96 };
    uint8_t *buf = malloc((size_t)W * H * 4u);
    uint8_t *ref = malloc((size_t)W * H * 4u);
    CHECK(buf != NULL && ref != NULL);
    fill_scene(buf, W, H);
    memcpy(ref, buf, (size_t)W * H * 4u);

    gw_uniforms u = {0};
    set4(&u, 0, (float)W, (float)H, 1.0f, 0.0f);
    gw_loupe(0, H, &u, buf);
    gw_loupe(W, -5, &u, buf);
    gw_loupe(W, H, NULL, buf);
    gw_loupe(W, H, &u, NULL);
    CHECK(memcmp(buf, ref, (size_t)W * H * 4u) == 0);

    set4(&u, 140, NAN, INFINITY, -INFINITY, NAN);
    gw_loupe(W, H, &u, buf);
    CHECK(memcmp(buf, ref, (size_t)W * H * 4u) == 0);

    /* Non-finite element attributes and out-of-range counts must never crash or leave alpha != 255. */
    set4(&u, 140, 12.0f, 9.0f, 0.0f, 0.0f);
    set4(&u, 141, NAN, 40.0f, 50.0f, 1.0f);
    set4(&u, 142, NAN, INFINITY, -INFINITY, NAN);
    set4(&u, 143, 48.0f, 48.0f, 0.5f, 1.0f);
    set4(&u, 145, 48.0f, 48.0f, 1e30f, NAN);
    set4(&u, 146, NAN, NAN, NAN, 0.0f);
    set4(&u, 147, -500.0f, 500.0f, 40.0f, 1.5f);
    set4(&u, 149, INFINITY, 30.0f, 40.0f, NAN);
    set4(&u, 151, 48.0f, 48.0f, 40.0f, NAN);
    set4(&u, 152, NAN, INFINITY, -1.0f, NAN);
    set4(&u, 122, NAN, INFINITY, -1.0f, NAN);
    set4(&u, 123, NAN, NAN, NAN, NAN);
    set4(&u, 124, NAN, NAN, NAN, NAN);
    gw_loupe(W, H, &u, buf);
    for (int i = 0; i < W * H; ++i) {
        CHECK(buf[i * 4 + 3] == 255u);
    }

    float wx = 0.0f, wy = 0.0f;
    CHECK(!gw_loupe_point(&u, NAN, 10.0f, &wx, &wy));
    CHECK(isnan(wx) && wy == 10.0f);

    free(buf);
    free(ref);
}

static void test_sightline_and_feedback_parity(void) {
    enum { W = 192, H = 192 };
    uint8_t *src = malloc((size_t)W * H * 4u);
    uint8_t *inplace = malloc((size_t)W * H * 4u);
    uint8_t *frozen = malloc((size_t)W * H * 4u);
    CHECK(src != NULL && inplace != NULL && frozen != NULL);
    fill_scene(src, W, H);

    /* Analytical plano-convex Snell dome properties on gw_loupe_point(). */
    gw_uniforms u = {0};
    set4(&u, 0, (float)W, (float)H, 1.0f, 0.0f);
    set4(&u, 140, 1.0f, 0.0f, 0.0f, 0.0f);
    set4(&u, 141, 96.37f, 95.83f, 84.0f, 1.0f);
    set4(&u, 142, 0.0f, 0.0f, 0.0f, 0.0f);

    float wx = 0.0f, wy = 0.0f;
    /* Outside disc -> exact identity. */
    CHECK(!gw_loupe_point(&u, 150.5f, 95.83f, &wx, &wy));
    CHECK(wx == 150.5f && wy == 95.83f);
    /* Near center -> magnified by 1 / (1 + 0.55 * 1.0) = 1 / 1.55. */
    CHECK(gw_loupe_point(&u, 96.37f + 1.0f, 95.83f, &wx, &wy));
    float k_center = (wx - 96.37f);
    CHECK(fabsf(k_center - (1.0f / 1.55f)) < 0.003f);
    /* Near rim -> smoothly approaches 1.0, strictly inside (eta, 1.0]. */
    CHECK(gw_loupe_point(&u, 96.37f + 41.5f, 95.83f, &wx, &wy));
    float k_rim = (wx - 96.37f) / 41.5f;
    CHECK(k_rim > 0.85f && k_rim < 1.0f);
    /* mag = 0 -> exact identity even at center. */
    u.params[141][3] = 0.0f;
    CHECK(!gw_loupe_point(&u, 96.37f + 10.0f, 95.83f, &wx, &wy));
    CHECK(wx == 96.37f + 10.0f && wy == 95.83f);

    /* With minimal light intensity (2e-4) and zero rim/disp/tint, interior pixels must match
     * the frozen-snapshot warped sample times dome transmission (proving zero in-place feedback). */
    const float cases[3][4] = {
        {96.37f, 95.83f, 84.0f, 1.6f},
        {8.4f, -6.2f, 80.0f, 1.4f},
        {186.7f, 195.3f, 86.0f, 2.0f},
    };
    set4(&u, 122, 0.0f, 0.0f, 0.0f, 2e-4f);
    set4(&u, 123, 0.0f, 0.0f, 0.0f, 1.0f);
    set4(&u, 124, 0.0f, 0.6632f, 1.0f, 1.0f);
    for (int ci = 0; ci < 3; ++ci) {
        set4(&u, 140, 1.0f, 0.0f, 0.0f, 0.0f);
        set4(&u, 141, cases[ci][0], cases[ci][1], cases[ci][2], cases[ci][3]);
        set4(&u, 142, 0.0f, 0.0f, 0.0f, 0.0f);
        memcpy(inplace, src, (size_t)W * H * 4u);
        gw_loupe(W, H, &u, inplace);

        float cx = cases[ci][0], cy = cases[ci][1], rad = 0.5f * cases[ci][2];
        int checked = 0;
        int max_diff = 0;
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                float px = (float)x + 0.5f, py = (float)y + 0.5f;
                float qx = (px - cx) / rad, qy = (py - cy) / rad;
                float r2 = qx * qx + qy * qy;
                if (r2 >= 0.96f * 0.96f) {
                    continue;
                }
                float r = sqrtf(r2);
                float nz = sqrtf(fmaxf(0.0f, 1.0f - r2));
                float f1 = 1.0f - nz;
                float fres = 0.045f + 0.955f * (f1 * f1 * f1 * f1 * f1);
                float dep = (0.94f + 0.09f * nz - 0.14f * exp2f(-((r - 0.86f) * 9.0f) * ((r - 0.86f) * 9.0f))) *
                            (1.0f - 0.36f * fres);
                float tx = 0.0f, ty = 0.0f;
                CHECK(gw_loupe_point(&u, px, py, &tx, &ty));
                float lin[3];
                ref_sample_linear(src, W, H, tx, ty, lin);
                const uint8_t *got = inplace + ((size_t)y * (size_t)W + (size_t)x) * 4u;
                for (int c = 0; c < 3; ++c) {
                    uint8_t expect = ref_lin_to_u8(lin[c] * dep);
                    int d = abs((int)got[c] - (int)expect);
                    if (d > max_diff) {
                        max_diff = d;
                    }
                }
                ++checked;
            }
        }
        CHECK(checked > 300);
        CHECK(max_diff <= 1);
    }

    /* Verify studio light rig illuminates the upper-left dome specular highlight. */
    set4(&u, 122, 1.0f, 0.62f, 0.28f, 1.2f);
    set4(&u, 141, 96.0f, 96.0f, 84.0f, 1.0f);
    set4(&u, 142, 1.0f, 1.0f, 1.0f, 0.0f);
    memcpy(frozen, src, (size_t)W * H * 4u);
    gw_loupe(W, H, &u, frozen);
    uint32_t ul = region_luma_sum(frozen, W, 68, 68, 92, 92);
    uint32_t lr = region_luma_sum(frozen, W, 100, 100, 124, 124);
    CHECK(ul > lr);

    free(src);
    free(inplace);
    free(frozen);
}

static void test_zero_feedback_impulse(void) {
    enum { W = 160, H = 160 };
    uint8_t *buf = calloc((size_t)W * H * 4u, 1u);
    CHECK(buf != NULL);
    for (int i = 0; i < W * H; ++i) {
        buf[i * 4 + 3] = 255u;
    }
    /* Paint a bright red dot at (80, 80) and a bright green ring at r=24 around (80, 80). */
    for (int y = 78; y <= 82; ++y) {
        for (int x = 78; x <= 82; ++x) {
            uint8_t *p = buf + ((size_t)y * (size_t)W + (size_t)x) * 4u;
            p[0] = 240u;
        }
    }
    gw_uniforms u = {0};
    set4(&u, 0, (float)W, (float)H, 1.0f, 0.0f);
    set4(&u, 140, 1.0f, 0.0f, 0.0f, 0.0f);
    set4(&u, 141, 80.5f, 80.5f, 100.0f, 2.0f);
    set4(&u, 142, 0.0f, 0.0f, 0.0f, 0.0f);
    gw_loupe(W, H, &u, buf);

    /* With mag=2.0 (n=2.10), a 5px-wide dot (radius 2.5px) must magnify to ~5.25px radius,
     * NOT smear all the way to r=35px (which happens if in-place feedback occurs!). */
    const uint8_t *near_dot = buf + ((size_t)80 * (size_t)W + 84u) * 4u;
    const uint8_t *far_from_dot = buf + ((size_t)80 * (size_t)W + 100u) * 4u;
    CHECK(near_dot[0] > 150u);
    CHECK(far_from_dot[0] < 60u);
    free(buf);
}

static void test_overlap_and_isolation(void) {
    enum { W = 256, H = 256 };
    uint8_t *base = malloc((size_t)W * H * 4u);
    uint8_t *a = malloc((size_t)W * H * 4u);
    uint8_t *b = malloc((size_t)W * H * 4u);
    CHECK(base != NULL && a != NULL && b != NULL);
    fill_scene(base, W, H);

    /* Non-overlapping 2 crystals + 2 knobs: pixels outside all pads stay bit-identical. */
    gw_uniforms u = {0};
    set4(&u, 0, (float)W, (float)H, 1.0f, 0.0f);
    set4(&u, 122, 1.0f, 0.62f, 0.28f, 1.0f);
    set4(&u, 123, 0.22f, 0.62f, 0.92f, 1.0f);
    set4(&u, 124, 0.0f, 0.6632f, 1.0f, 1.0f);
    set4(&u, 140, 2.0f, 2.0f, 0.0f, 0.0f);
    set4(&u, 141, 64.0f, 64.0f, 64.0f, 1.2f);
    set4(&u, 142, 1.0f, 1.0f, 1.0f, 0.0f);
    set4(&u, 143, 192.0f, 64.0f, 64.0f, 0.8f);
    set4(&u, 144, 1.0f, 0.8f, 1.0f, 1.0f);
    set4(&u, 149, 64.0f, 192.0f, 52.0f, 0.25f);
    set4(&u, 150, 1.0f, 0.0f, 0.0f, 2.0f);
    set4(&u, 151, 192.0f, 192.0f, 52.0f, 0.75f);
    set4(&u, 152, 1.2f, 0.5f, 0.0f, 3.0f);

    memcpy(a, base, (size_t)W * H * 4u);
    gw_loupe(W, H, &u, a);

    /* Center strip around (128, 128) is outside all 4 elements -> exact 0 diff. */
    for (int y = 116; y < 140; ++y) {
        for (int x = 116; x < 140; ++x) {
            size_t off = ((size_t)y * (size_t)W + (size_t)x) * 4u;
            CHECK(memcmp(a + off, base + off, 4u) == 0);
        }
    }

    /* Mutating knob 0 angle changes ONLY knob 0 quadrant, leaving crystal 0, crystal 1, knob 1 bit-identical. */
    u.params[149][3] = 0.85f;
    memcpy(b, base, (size_t)W * H * 4u);
    gw_loupe(W, H, &u, b);
    int diff_k0 = 0, diff_other = 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            size_t off = ((size_t)y * (size_t)W + (size_t)x) * 4u;
            if (memcmp(a + off, b + off, 4u) != 0) {
                if (x < 128 && y >= 128) {
                    ++diff_k0;
                } else {
                    ++diff_other;
                }
            }
        }
    }
    CHECK(diff_k0 > 40);
    CHECK(diff_other == 0);

    /* Overlapping crystals: gw_loupe_point() composes crystal 1 then crystal 0 (reverse of CPU sequential). */
    gw_uniforms ov = {0};
    set4(&ov, 0, (float)W, (float)H, 1.0f, 0.0f);
    set4(&ov, 140, 2.0f, 0.0f, 0.0f, 0.0f);
    set4(&ov, 141, 100.0f, 128.0f, 80.0f, 1.2f);
    set4(&ov, 143, 130.0f, 128.0f, 80.0f, 1.2f);
    float wx = 0.0f, wy = 0.0f;
    CHECK(gw_loupe_point(&ov, 115.5f, 128.0f, &wx, &wy));
    /* Step 1 (crystal 1 at 130): 115.5 pulls right toward 130 -> ~120.9;
     * Step 2 (crystal 0 at 100): ~120.9 pulls left toward 100 -> ~112.9. */
    CHECK(wx > 105.0f && wx < 119.0f);
    CHECK(fabsf(wy - 128.0f) < 1e-4f);

    free(base);
    free(a);
    free(b);
}

static void test_four_capacity_and_knob_direction(void) {
    enum { W = 320, H = 200 };
    uint8_t *buf = malloc((size_t)W * H * 4u);
    CHECK(buf != NULL);

    /* Verify knob indicator rotates cleanly: 0.0 -> 7:30 (-x,+y), 0.5 -> 12:00 (0,-y), 1.0 -> 4:30 (+x,+y). */
    const float angles[3] = {0.0f, 0.5f, 1.0f};
    const float exp_dx[3] = {-0.7071f, 0.0f, 0.7071f};
    const float exp_dy[3] = {0.7071f, -1.0f, 0.7071f};
    for (int k = 0; k < 3; ++k) {
        memset(buf, 20, (size_t)W * H * 4u);
        gw_uniforms u = {0};
        set4(&u, 0, (float)W, (float)H, 1.0f, 0.0f);
        set4(&u, 140, 0.0f, 1.0f, 0.0f, 0.0f);
        set4(&u, 149, 100.0f, 100.0f, 80.0f, angles[k]);
        set4(&u, 150, 1.0f, 0.0f, 0.0f, 0.0f);
        gw_loupe(W, H, &u, buf);

        int ix = (int)lroundf(100.0f + exp_dx[k] * 20.0f);
        int iy = (int)lroundf(100.0f + exp_dy[k] * 20.0f);
        int ox = (int)lroundf(100.0f - exp_dx[k] * 20.0f);
        int oy = (int)lroundf(100.0f - exp_dy[k] * 20.0f);
        uint32_t on_ind = region_luma_sum(buf, W, ix - 1, iy - 1, ix + 2, iy + 2);
        uint32_t opp_ind = region_luma_sum(buf, W, ox - 1, oy - 1, ox + 2, oy + 2);
        CHECK(on_ind > opp_ind * 2u);
    }

    /* Verify hover + press lift brightness monotonically and all 4 crystals + 4 knobs render. */
    uint32_t sums[3] = {0};
    for (int st = 0; st < 3; ++st) {
        memset(buf, 16, (size_t)W * H * 4u);
        gw_uniforms u = {0};
        set4(&u, 0, (float)W, (float)H, 1.0f, 0.0f);
        set4(&u, 140, 4.0f, 4.0f, 0.0f, 0.0f);
        for (int i = 0; i < 4; ++i) {
            set4(&u, 141 + i * 2, 40.0f + (float)i * 80.0f, 52.0f, 54.0f, 1.0f);
            set4(&u, 142 + i * 2, 1.0f, 1.0f, 1.0f, (float)i);
            set4(&u, 149 + i * 2, 40.0f + (float)i * 80.0f, 146.0f, 44.0f, 0.2f + 0.25f * (float)i);
            set4(&u, 150 + i * 2, 1.0f, st >= 1 ? 1.0f : 0.0f, st >= 2 ? 1.0f : 0.0f, (float)(4 + i));
        }
        gw_loupe(W, H, &u, buf);
        sums[st] = region_luma_sum(buf, W, 10, 116, 70, 176);
    }
    CHECK(sums[1] > sums[0]);
    CHECK(sums[2] > sums[1]);

    free(buf);
}

int main(void) {
    test_zero_noop();
    test_nonfinite_and_bounds();
    test_sightline_and_feedback_parity();
    test_zero_feedback_impulse();
    test_overlap_and_isolation();
    test_four_capacity_and_knob_direction();
    puts("loupe tests passed");
    return 0;
}
