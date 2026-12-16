#include "gallery.h"
#include <math.h>
#include <stddef.h>

static float clampf(float x, float a, float b) {
    return x < a ? a : (x > b ? b : x);
}

static float smoothf(float a, float b, float x) {
    float t = clampf((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static float bellf(float x, float w) {
    float t = x / w, d = 1.0f + t * t;
    return 1.0f / (d * d);
}

static float p8(float x) {
    float x2 = x * x, x4 = x2 * x2;
    return x4 * x4;
}

static void norm3(float v[3], float fx, float fy, float fz) {
    float l2 = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
    float inv = l2 > 1e-12f ? 1.0f / sqrtf(l2) : 0.0f;
    v[0] = inv > 0.0f ? v[0] * inv : fx;
    v[1] = inv > 0.0f ? v[1] * inv : fy;
    v[2] = inv > 0.0f ? v[2] * inv : fz;
}

static float rim_lobe(const float N[3], const float V[3], float lx, float ly, float lz, float edge, float ridge,
                      float *out_h8) {
    float Lr[3] = {lx, ly, lz};
    norm3(Lr, lx, ly, lz);
    float Hr[3] = {Lr[0] + V[0], Lr[1] + V[1], Lr[2] + V[2]};
    norm3(Hr, 0.0f, 0.0f, 1.0f);
    float h8 = p8(clampf(N[0] * Hr[0] + N[1] * Hr[1] + N[2] * Hr[2], 0.0f, 1.0f));
    *out_h8 = h8;
    return h8 * h8 * h8 * 1.50f +
           edge * (0.04f + 0.18f * clampf(N[0] * Lr[0] + N[1] * Lr[1] + N[2] * Lr[2], 0.0f, 1.0f) + 0.94f * ridge);
}

static void sample_print(const uint8_t *print, int side, float u, float v, float out[3]) {
    u = clampf(u < 0.0f ? -u : (u > 1.0f ? 2.0f - u : u), 0.0f, 1.0f);
    v = clampf(v < 0.0f ? -v : (v > 1.0f ? 2.0f - v : v), 0.0f, 1.0f);
    float fx = u * (float)(side - 1), fy = v * (float)(side - 1);
    int x0 = (int)fx, y0 = (int)fy, x1 = x0 + 1 < side ? x0 + 1 : side - 1, y1 = y0 + 1 < side ? y0 + 1 : side - 1;
    float tx = fx - (float)x0, ty = fy - (float)y0;
    size_t row = (size_t)side * 4u;
    const uint8_t *r0 = print + (size_t)y0 * row, *r1 = print + (size_t)y1 * row;
    const uint8_t *p00 = r0 + (size_t)x0 * 4u, *p10 = r0 + (size_t)x1 * 4u;
    const uint8_t *p01 = r1 + (size_t)x0 * 4u, *p11 = r1 + (size_t)x1 * 4u;
    for (int i = 0; i < 3; i++) {
        float a = (float)p00[i] + ((float)p10[i] - (float)p00[i]) * tx;
        float b = (float)p01[i] + ((float)p11[i] - (float)p01[i]) * tx;
        float c = (a + (b - a) * ty) * (1.0f / 255.0f);
        out[i] = c * (c * (c * 0.305306011f + 0.682171111f) + 0.012522878f);
    }
}

static void sample_art(const prism_card *card, float u, float v, float blur, float out[3]) {
    static const float taps[8][2] = {
        {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {0.707f, 0.707f}, {-0.707f, 0.707f}, {0.707f, -0.707f}, {-0.707f, -0.707f}};
    if (!card || !card->print || card->side <= 0) {
        out[0] = 0.014f;
        out[1] = 0.016f;
        out[2] = 0.022f;
        return;
    }
    sample_print(card->print, card->side, u, v, out);
    if (blur > 0.001f) {
        float r = blur * 0.016f, t[3];
        out[0] *= 0.2f;
        out[1] *= 0.2f;
        out[2] *= 0.2f;
        for (int i = 0; i < 8; i++) {
            sample_print(card->print, card->side, u + taps[i][0] * r, v + taps[i][1] * r, t);
            out[0] += t[0] * 0.1f;
            out[1] += t[1] * 0.1f;
            out[2] += t[2] * 0.1f;
        }
    }
}

void prism_glass(uint8_t rgba[4], const prism_card *card, const prism_light *rig, float u, float v) {
    u = clampf(u, 0.0f, 1.0f);
    v = clampf(v, 0.0f, 1.0f);
    float cx = u * 2.0f - 1.0f, cy = v * 2.0f - 1.0f;
    float ex = fminf(u, 1.0f - u), ey = fminf(v, 1.0f - v), d = fminf(ex, ey);
    float aa = clampf(card ? card->pixel : 0.0026f, 0.0012f, 0.02f);
    float hv = clampf(card ? card->hover : 0.0f, 0.0f, 1.0f), blur = clampf(card ? card->blur : 0.0f, 0.0f, 1.0f);
    float warm[3] = {rig ? rig->warm[0] : 1.0f, rig ? rig->warm[1] : 0.55f, rig ? rig->warm[2] : 0.25f};
    float cool[3] = {rig ? rig->cool[0] : 0.22f, rig ? rig->cool[1] : 0.80f, rig ? rig->cool[2] : 1.0f};
    float L[3] = {card ? card->light[0] : -0.4f, card ? card->light[1] : -0.72f, card ? card->light[2] : 0.56f};
    float V0[3] = {card ? card->eye[0] : 0.0f, card ? card->eye[1] : 0.0f, card ? card->eye[2] : 1.0f};
    norm3(L, -0.4f, -0.72f, 0.56f);
    norm3(V0, 0.0f, 0.0f, 1.0f);
    float V[3] = {V0[0] - cx * 0.28f, V0[1] - cy * 0.28f, fmaxf(V0[2], 0.08f)};
    norm3(V, 0.0f, 0.0f, 1.0f);

    const float bw = 0.034f, cw = 0.004f;
    float bevel = 0.0f, chamfer = 0.0f, fx = 0.0f, fy = 0.0f, groove = 0.0f, inner_lip = 0.0f,
          N[3] = {0.0f, 0.0f, 1.0f};
    if (d < bw + aa * 5.0f) {
        bevel = 1.0f - smoothf(bw - aa * 1.2f, bw + aa * 1.2f, d);
        chamfer = 1.0f - smoothf(cw - aa, cw + aa, d);
        float m = smoothf(-aa * 1.2f, aa * 1.2f, ey - ex);
        fx = m * (u < 0.5f ? -1.0f : 1.0f);
        fy = (1.0f - m) * (v < 0.5f ? -1.0f : 1.0f);
        float fl = sqrtf(fx * fx + fy * fy);
        float lip = clampf(d / bw, 0, 1);
        float slope = (.18f + .74f * (1 - lip * lip)) * bevel;
        fx /= fl;
        fy /= fl;
        N[0] = fx * slope;
        N[1] = fy * slope;
        N[2] = sqrtf(fmaxf(1.0f - slope * slope, 0.08f));
        groove = bellf(d - bw, aa * 1.55f);
        inner_lip = bellf(d - (bw - aa * 0.9f), aa * 1.35f);
    }

    float au = (u - 0.030f) * (1.0f / 0.940f) - V[0] * 0.004f - N[0] * (0.056f + 0.034f * chamfer);
    float av = (v - 0.030f) * (1.0f / 0.940f) - V[1] * 0.004f - N[1] * (0.056f + 0.034f * chamfer);
    float col[3];
    if (bevel > 0.01f && blur <= 0.01f && card && card->print && card->side > 0) {
        float cr[3], cb[3], disp = 0.0075f * bevel;
        sample_print(card->print, card->side, au + fx * disp, av + fy * disp, cr);
        sample_print(card->print, card->side, au, av, col);
        sample_print(card->print, card->side, au - fx * disp, av - fy * disp, cb);
        col[0] = cr[0];
        col[2] = cb[2];
    } else {
        sample_art(card, au, av, blur, col);
    }

    float atten = 1.0f - 0.22f * bevel - 0.42f * groove;
    float om = 1.0f - clampf(N[0] * V[0] + N[1] * V[1] + N[2] * V[2], 0.0f, 1.0f);
    float fres = 0.042f + 0.958f * (om * om) * (om * om) * om;
    float H[3] = {L[0] + V[0], L[1] + V[1], L[2] + V[2]};
    norm3(H, 0.0f, 0.0f, 1.0f);
    float lvis = smoothf(-0.18f, 0.14f, N[0] * L[0] + N[1] * L[1] + N[2] * L[2]);
    float h8 = p8(clampf(N[0] * H[0] + N[1] * H[1] + N[2] * H[2], 0.0f, 1.0f));
    float ew = smoothf(0.42f, -0.82f, cx), ec = smoothf(-0.42f, 0.82f, cx), face = 1.0f - bevel;
    float diag = (cx * L[0] + cy * L[1]) + (V0[0] * L[0] + V0[1] * L[1]) * 0.55f - hv * 0.34f;
    float g1 = smoothf(0.20f, 0.25f, diag) * (1.0f - smoothf(0.25f, 0.66f, diag));
    float sheen =
        face * lvis *
        (h8 * h8 * (0.032f + 0.030f * hv) + (g1 * 0.027f + bellf(diag - 0.08f, 0.030f) * 0.017f) * (1.0f + 0.85f * hv));

    float key_s = 0.0f, w_s = 0.0f, c_s = 0.0f, back = 0.0f, glint = 0.0f;
    if (bevel > 0.001f) {
        float w8, c8, h32 = (h8 * h8) * (h8 * h8), ridge = 0.68f * chamfer + 0.54f * inner_lip,
                      lz = fmaxf(L[2], -0.35f);
        key_s = bevel * lvis * (h32 * h32 * (2.8f + 0.8f * hv) + h8 * h8 * 0.36f + h8 * 0.36f * ridge);
        w_s = bevel * rim_lobe(N, V, -0.88f + 0.24f * L[0], -0.22f + 0.22f * L[1], 0.42f + 0.18f * lz, ew, ridge, &w8);
        c_s = bevel * rim_lobe(N, V, 0.88f - 0.22f * L[0], 0.18f - 0.22f * L[1], 0.44f + 0.16f * lz, ec, ridge, &c8);
        back = smoothf(0.22f, -0.38f, L[2]) * bevel * (0.14f + 0.74f * ridge) *
               (0.35f + 0.65f * clampf(fx * L[0] + fy * L[1], 0.0f, 1.0f));
        glint = bellf(ex - ey, aa * 1.3f) * bevel * (0.34f + 2.25f * smoothf(bw * 1.9f, 0.0f, ex + ey)) *
                (0.38f + 0.62f * lvis + 0.45f * hv) * (0.24f + 0.76f * fmaxf(h8, fmaxf(w8, c8)));
    }

    if (bevel > 0) {
        float phase = d / bw;
        float edge_pos = fy * fy * cx + fx * fx * cy;
        float softbox = bellf(edge_pos + .55f * L[0] - .3f * V[0] - .4f * cy, .19f);
        float strip = bellf(phase - .30f - .13f * (edge_pos + L[0]), .038f + aa);
        float sparkle = bellf(phase - .54f + .11f * L[0], .07f) * bellf(fabsf(edge_pos) - .85f, .068f);
        float ridge = .68f * chamfer + .54f * inner_lip;
        float reflect = .033f + strip * .56f + (.15f + .76f * softbox) * ridge;
        w_s *= reflect;
        c_s *= reflect;
        key_s *= .55f;
        glint += bevel * ((.064f + softbox * 1.35f) * strip + sparkle * .96f);
        atten *= 1 - bevel * (.60f + .34f * bellf(phase - .70f, .16f));
    }
    float tint[3] = {1.0f - 0.05f * bevel, 1.0f - 0.01f * bevel, 1.0f + 0.04f * bevel}, boost = 1.0f + 0.28f * hv;
    for (int i = 0; i < 3; i++) {
        float rim_c = ew * warm[i] + ec * cool[i], kt = 0.82f + 0.18f * warm[i];
        col[i] =
            col[i] * atten * tint[i] * (1.0f - fres * (0.22f * face + 0.45f * bevel)) + (0.011f + 0.12f * rim_c) * fres;
        col[i] += sheen * (0.76f + 0.24f * kt) * (0.85f + 2.0f * fres);
        col[i] += (key_s * kt + w_s * warm[i] + c_s * cool[i] + back * (0.4f + 0.6f * rim_c)) * boost;
        col[i] += glint * (0.64f + 0.36f * rim_c) + inner_lip * (0.03f + 0.12f * rim_c) * (0.6f + 0.4f * hv);
    }
    float peak = fmaxf(col[0], fmaxf(col[1], col[2])), over = peak > 1.0f ? (peak - 1.0f) / (peak + 0.55f) : 0.0f;
    for (int i = 0; i < 3; i++) {
        float c = peak > 1.0f ? col[i] / peak + over * (1.0f - col[i] / peak) : clampf(col[i], 0.0f, 1.0f);
        float s = c <= 0.0031308f ? 12.92f * c
                                  : -0.083085f + 0.326406f * sqrtf(sqrtf(c)) + 0.800510f * sqrtf(c) - 0.044037f * c;
        rgba[i] = (uint8_t)(clampf(s, 0.0f, 1.0f) * 255.0f + 0.5f);
    }
    rgba[3] = 255u;
}
