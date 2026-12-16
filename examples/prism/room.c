#include "gallery.h"
#include <math.h>
#include <stddef.h>

typedef struct {
    float lx, ly, lz, iw, ih, asp, warm[3], cool[3];
    int fy;
} ctx;
static inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}
static inline float invlen(float x, float y, float z) {
    return 1.0f / sqrtf(x * x + y * y + z * z);
}
static inline void fast_sc(float a, float *os, float *oc) {
    float t = a * 0.159154943f;
    t -= (float)(int)(t + (t >= 0.0f ? 0.5f : -0.5f));
    float s = 16.0f * t * (0.5f - fabsf(t)), tc = t + 0.25f - (t > 0.25f ? 1.0f : 0.0f);
    float c = 16.0f * tc * (0.5f - fabsf(tc));
    *os = s * (0.775f + 0.225f * fabsf(s));
    *oc = c * (0.775f + 0.225f * fabsf(c));
}
static inline float lin_srgb(float c) {
    c = c > 0.0f ? c / (1.0f + 0.22f * c) : 0.0f;
    float s = sqrtf(c), hi = (1.407933f * s + 1.63899f * c - 0.037747f) / (1.0f + 2.00602f * s) * 255.0f;
    return clampf(c <= 0.0031308f ? c * 3294.6f : hi, 0.0f, 254.99f);
}
static inline float hdot(float nx, float ny, float nz, float lx, float ly, float lz, float vx, float vy, float vz,
                         float *ndl) {
    float il = invlen(lx, ly, lz), hx = lx * il + vx, hy = ly * il + vy, hz = lz * il + vz;
    if (ndl != NULL) {
        *ndl = clampf((nx * lx + ny * ly + nz * lz) * il, 0.0f, 1.0f);
    }
    return clampf((nx * hx + ny * hy + nz * hz) * invlen(hx, hy, hz), 0.0f, 1.0f);
}

static void eval_wall(float *out, int n, int xb, int sx, int xe, int y, const ctx *g) {
    float v = ((float)y + 0.5f) * g->ih, wy = ((float)(g->fy - y) - 0.5f) * g->ih, ny = (v - 0.44f) * 2.0f;
    float tv = clampf((v - 0.04f) * 3.2f, 0.0f, 1.0f), cv = tv * tv * (3.0f - 2.0f * tv);
    float seam = 0.28f + 0.72f * (1.0f - 1.0f / (1.0f + wy * 56.0f)), dyb = ny - (g->ly * 0.18f + 0.12f);
    float kly = g->ly * 1.85f - 0.12f - ny, klz = g->lz * 1.85f + 0.22f;
    float cly = g->ly * 1.15f - 0.08f - ny, clz = g->lz * 1.35f + 0.35f;
    for (int i = 0; i < n; ++i) {
        int x = xb + i * sx < xe ? xb + i * sx : xe;
        float u = ((float)x + 0.5f) * g->iw, nx = (u - 0.5f) * (g->asp * 1.25f);
        float s0, c0, s1, c1, s2, c2, s3, c3, s5, c5;
        fast_sc(nx * 2.4f + ny * 1.25f + 0.35f, &s0, &c0);
        float px = nx + 0.048f * s0 + 0.018f * ny * c0, env = 0.54f + 0.46f * c0;
        fast_sc(px * 10.2f + ny * 0.14f + 0.5f, &s1, &c1);
        fast_sc(px * 16.9f - ny * 0.20f - 1.2f, &s2, &c2);
        fast_sc(px * 28.7f + ny * 0.30f + 2.1f, &s3, &c3);
        fast_sc(px * 3.4f + ny * 6.2f + 0.70f * s1, &s5, &c5);
        float h = 0.36f * s1 + 0.31f * s2 + 0.24f * env * s3 + 0.16f * s5;
        float dhx = 0.39f * c1 + 0.50f * c2 * (1.0f + 0.28f * s2) + 0.48f * env * c3 + 0.09f * c5;
        float dhy = 0.02f * (c1 - c2) + 0.03f * env * c3 + 0.20f * c5;
        float in = invlen(dhx, dhy, 1.0f), nmx = -dhx * in, nmy = -dhy * in, nmz = in;
        float iv = invlen(-nx * 0.28f, -ny * 0.20f, 1.0f), vx = -nx * 0.28f * iv, vy = -ny * 0.20f * iv;
        float ndl, ndlc, ndh = hdot(nmx, nmy, nmz, g->lx * 2.4f - nx, kly, klz, vx, vy, iv, &ndl);
        float ndhc = hdot(nmx, nmy, nmz, -g->lx * 2.2f + 0.30f - nx, cly, clz, vx, vy, iv, &ndlc);
        float h2 = ndh * ndh, h4 = h2 * h2, h8 = h4 * h4, h24 = h8 * h8 * h8, h64 = h24 * h24 * h8 * h8;
        float q2 = ndhc * ndhc, q4 = q2 * q2, q16 = q4 * q4 * q4 * q4, dxb = nx - g->lx * 0.85f;
        float beam = 1.0f / (1.0f + 0.85f * dxb * dxb + 1.15f * dyb * dyb);
        float cav = 0.20f + 0.80f * clampf(0.46f + 0.65f * h, 0.0f, 1.0f);
        float fr = 1.0f - clampf(nmx * vx + nmy * vy + nmz * iv, 0.0f, 1.0f), fres = fr * fr * fr;
        float side = clampf(fabsf(u - 0.5f) * 2.4f - 0.08f, 0.0f, 1.0f), cx = nx + g->lx * 0.85f;
        float gain = cav * seam * (0.03f + 0.97f * cv) * (1.0f - 0.86f * (1.0f - cv) * side * side);
        float kd = (0.0036f * ndl + 0.022f * h8 + 0.074f * h24 + 0.132f * h64 + 0.032f * fres * ndl) * beam;
        float cd = (0.0012f * ndlc + 0.008f * q4 * q2 + 0.026f * q16 + 0.011f * fres * ndlc) / (1.0f + 0.70f * cx * cx);
        for (int k = 0; k < 3; ++k) {
            out[i * 3 + k] =
                lin_srgb(gain * ((k == 2 ? 0.00048f : 0.0004f) + kd * (0.34f + 0.66f * g->warm[k]) + cd * g->cool[k]));
        }
    }
}

static void eval_floor(float *out, int n, int xb, int sx, int xe, int y, const ctx *g) {
    float v = ((float)y + 0.5f) * g->ih, dy = ((float)(y - g->fy) + 0.5f) * g->ih, tz = 1.0f / (dy + 0.080f);
    float xsc = g->asp * 0.45f * tz, tz2 = tz * tz * 0.0022f;
    float a1 = 0.014f / (1.0f + 3.9f * tz2), a2 = 0.013f / (1.0f + 6.7f * tz2);
    float a3 = 0.011f / (1.0f + 12.4f * tz2), a4 = 0.009f / (1.0f + 19.2f * tz2);
    float upl = clampf(-g->ly, 0.0f, 1.0f), wly = -0.21f - 0.15f * upl, cly = -0.19f - 0.12f * upl;
    float wlz = -0.89f - 0.24f * clampf(g->lz, 0.0f, 1.0f), woff = g->lx * 0.94f;
    float coff = -g->lx * 0.84f + 0.30f * (1.0f - 0.50f * g->lx * g->lx);
    float ty = (v - 0.86f) / 0.19f, ty2 = 1.0f + 0.78f * ty * ty, seam = 0.0060f / (1.0f + dy * 260.0f);
    for (int i = 0; i < n; ++i) {
        int x = xb + i * sx < xe ? xb + i * sx : xe;
        float u = ((float)x + 0.5f) * g->iw, wx = (u - 0.5f) * xsc, s1, c1, s2, c2, s3, c3, s4, c4;
        fast_sc(wx * 2.2f + tz * 3.9f, &s1, &c1);
        fast_sc(-wx * 3.6f + tz * 6.7f + 0.75f, &s2, &c2);
        fast_sc(wx * 6.2f + tz * 12.4f - 1.35f, &s3, &c3);
        fast_sc(-wx * 9.8f + tz * 19.2f + 2.10f, &s4, &c4);
        float mod = 1.0f + 0.28f * s1;
        float dnx = a1 * 1.1f * c1 - a2 * 1.4f * c2 + (a3 * 1.7f * c3 - a4 * 1.9f * c4) * mod;
        float dnz = a1 * 2.0f * c1 + a2 * 2.6f * c2 + (a3 * 3.1f * c3 + a4 * 3.5f * c4) * mod;
        float in = invlen(dnx, 1.0f, dnz), nmx = dnx * in, nmy = -in, nmz = dnz * in;
        float iv = invlen(-wx * 0.55f, -0.92f, tz * 0.42f);
        float vx = -wx * 0.55f * iv, vy = -0.92f * iv, vz = tz * 0.42f * iv;
        float ndhw = hdot(nmx, nmy, nmz, woff - wx * 0.14f, wly, wlz, vx, vy, vz, NULL);
        float ndhc = hdot(nmx, nmy, nmz, coff - wx * 0.12f, cly, -0.94f, vx, vy, vz, NULL);
        float omv = 1.0f - clampf(nmx * vx + nmy * vy + nmz * vz, 0.0f, 1.0f);
        float fres = 0.030f + 0.970f * omv * omv * omv * omv;
        float w2 = ndhw * ndhw, w4 = w2 * w2, w16 = w4 * w4 * w4 * w4, w64 = w16 * w16 * w16 * w16;
        float q2 = ndhc * ndhc, q4 = q2 * q2, q16 = q4 * q4 * q4 * q4, q64 = q16 * q16 * q16 * q16;
        float tx = (u - 0.5f) / 0.44f, tm = 1.0f / (ty2 + 0.62f * tx * tx);
        float quiet = (1.0f - 0.95f * tm * tm) * (1.0f - 0.52f * clampf((u - 0.5f) * (u - 0.5f) * 3.0f, 0.0f, 1.0f));
        float wi = fres * quiet * (0.015f * w4 * w4 + 0.13f * w16 * w16 + 0.54f * w64 * w64);
        float ci = fres * quiet * (0.010f * q4 * q4 + 0.09f * q16 * q16 + 0.36f * q64 * q64);
        float b0 = 0.00032f + 0.0010f * fres * quiet;
        for (int k = 0; k < 3; ++k) {
            out[i * 3 + k] = lin_srgb((k == 2 ? b0 * 1.25f : b0) + (wi + 0.55f * seam) * g->warm[k] +
                                      (ci + 0.35f * seam) * g->cool[k]);
        }
    }
}

static void fill_band(uint8_t *rgba, int w, int xb, int sx, int xe, int nc, int y0, int y1, int iy_inc,
                      const float *top, const float *bot) {
    float iy = y1 > y0 ? 1.0f / (float)(y1 - y0) : 0.0f;
    int ye = iy_inc ? y1 : y1 - 1, segs = nc > 1 ? nc - 1 : 1;
    for (int y = y0; y <= ye; ++y) {
        float ty = (float)(y - y0) * iy;
        uint8_t *row = rgba + (size_t)y * (size_t)w * 4u;
        int d_ev = (y & 1) ? 49152 : 8192, d_od = (y & 1) ? 24576 : 40960;
        for (int i = 0; i < segs; ++i) {
            int xa = xb + i * sx, xb2 = xa + sx < xe ? xa + sx : xe, xend = i == segs - 1 ? xb2 : xb2 - 1;
            int j = nc > 1 ? i + 1 : 0, l[3], d[3];
            float ix = xb2 > xa ? 1.0f / (float)(xb2 - xa) : 0.0f;
            for (int k = 0; k < 3; ++k) {
                float a = top[i * 3 + k] + (bot[i * 3 + k] - top[i * 3 + k]) * ty;
                float b = top[j * 3 + k] + (bot[j * 3 + k] - top[j * 3 + k]) * ty;
                l[k] = (int)(a * 65536.0f);
                d[k] = (int)((b - a) * ix * 65536.0f);
            }
            uint8_t *dst = row + (size_t)xa * 4u;
            for (int x = xa; x <= xend; ++x, dst += 4) {
                int dt = (x & 1) ? d_od : d_ev;
                for (int k = 0; k < 3; ++k) {
                    dst[k] = (uint8_t)((l[k] + dt) >> 16);
                    l[k] += d[k];
                }
                dst[3] = 255u;
            }
        }
    }
}

void prism_room(uint8_t *rgba, int width, int height, int floor_y, const prism_light *rig) {
    if (rgba == NULL || width <= 0 || height <= 0) {
        return;
    }
    ctx g = {rig ? rig->x : -0.4f, rig ? rig->y : -0.72f, rig ? rig->z : 0.56f,
             1.0f / (float)width,  1.0f / (float)height,  clampf((float)width / (float)height, 0.5f, 3.0f),
             {1.0f, 0.55f, 0.25f}, {0.22f, 0.80f, 1.0f},  floor_y};
    for (int i = 0; rig != NULL && i < 3; ++i) {
        g.warm[i] = rig->warm[i] > 0.0f ? rig->warm[i] : 0.0f;
        g.cool[i] = rig->cool[i] > 0.0f ? rig->cool[i] : 0.0f;
    }
    float l2 = g.lx * g.lx + g.ly * g.ly + g.lz * g.lz, il = l2 < 1e-12f ? 0.0f : 1.0f / sqrtf(l2);
    g.lx = l2 < 1e-12f ? 0.0f : g.lx * il;
    g.ly = l2 < 1e-12f ? -0.70710678f : g.ly * il;
    g.lz = l2 < 1e-12f ? 0.70710678f : g.lz * il;
    int split = floor_y < 0 ? 0 : (floor_y > height ? height : floor_y);
    float buf[2][195];
    for (int pass = 0; pass < 2; ++pass) {
        int ys = pass ? split : 0, ye = pass ? height : split, sx = 8, sy = pass ? 2 : 6;
        for (int xb = 0; ys < ye && xb < width; xb += 64 * sx) {
            int xe = xb + 64 * sx - 1 < width - 1 ? xb + 64 * sx - 1 : width - 1;
            int nc = xb == xe ? 1 : (xe - xb + sx - 1) / sx + 1, cur = 0;
            (pass ? eval_floor : eval_wall)(buf[0], nc, xb, sx, xe, ys, &g);
            for (int y0 = ys, y1; y0 < ye; y0 = y1 == ye - 1 ? ye : y1) {
                y1 = y0 + sy < ye - 1 ? y0 + sy : ye - 1;
                if (y1 > y0) {
                    (pass ? eval_floor : eval_wall)(buf[cur ^ 1], nc, xb, sx, xe, y1, &g);
                }
                fill_band(rgba, width, xb, sx, xe, nc, y0, y1, y1 == ye - 1, buf[cur], buf[y1 > y0 ? cur ^ 1 : cur]);
                cur ^= 1;
            }
        }
    }
}
