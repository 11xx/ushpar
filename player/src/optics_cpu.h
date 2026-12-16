#ifndef GW_OPTICS_CPU_H
#define GW_OPTICS_CPU_H

#if !defined(GW_SINGLE_STYLE) || GW_SINGLE_STYLE == GW_GLASS

typedef struct gw_v2 {
    float x, y;
} gw_v2;

typedef struct gw_v3 {
    float x, y, z;
} gw_v3;

typedef struct gw_v4 {
    float x, y, z, w;
} gw_v4;

static inline gw_v2 gw_v2_make(float x, float y) {
    return (gw_v2){x, y};
}
static inline gw_v3 gw_v3_make(float x, float y, float z) {
    return (gw_v3){x, y, z};
}
static inline gw_v3 gw_v3_add(gw_v3 a, gw_v3 b) {
    return (gw_v3){a.x + b.x, a.y + b.y, a.z + b.z};
}
static inline gw_v3 gw_v3_sub(gw_v3 a, gw_v3 b) {
    return (gw_v3){a.x - b.x, a.y - b.y, a.z - b.z};
}
static inline gw_v3 gw_v3_mul(gw_v3 a, gw_v3 b) {
    return (gw_v3){a.x * b.x, a.y * b.y, a.z * b.z};
}
static inline gw_v3 gw_v3_scale(gw_v3 a, float s) {
    return (gw_v3){a.x * s, a.y * s, a.z * s};
}
static inline gw_v3 gw_v3_mix(gw_v3 a, gw_v3 b, float t) {
    return (gw_v3){a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}
static inline float gw_v2_dot(gw_v2 a, gw_v2 b) {
    return a.x * b.x + a.y * b.y;
}
static inline float gw_v2_len(gw_v2 a) {
    return sqrtf(a.x * a.x + a.y * a.y);
}
static inline float gw_v3_dot(gw_v3 a, gw_v3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
static inline float gw_v3_len(gw_v3 a) {
    return sqrtf(a.x * a.x + a.y * a.y + a.z * a.z);
}
static inline gw_v3 gw_v3_norm(gw_v3 a) {
    float l = gw_v3_len(a);
    return l > 1e-7f ? gw_v3_scale(a, 1.0f / l) : gw_v3_make(0.0f, 0.0f, 1.0f);
}
static inline gw_v3 gw_v3_cross(gw_v3 a, gw_v3 b) {
    return (gw_v3){a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
static inline gw_v3 gw_v3_reflect(gw_v3 i, gw_v3 n) {
    float k = 2.0f * gw_v3_dot(n, i);
    return (gw_v3){i.x - k * n.x, i.y - k * n.y, i.z - k * n.z};
}
static inline gw_v3 gw_v3_refract(gw_v3 i, gw_v3 n, float eta) {
    float ndi = gw_v3_dot(n, i);
    float k = 1.0f - eta * eta * (1.0f - ndi * ndi);
    if (k < 0.0f) {
        return gw_v3_make(0.0f, 0.0f, 0.0f);
    }
    float b = eta * ndi + sqrtf(k);
    return (gw_v3){eta * i.x - b * n.x, eta * i.y - b * n.y, eta * i.z - b * n.z};
}
static inline float gw_opt_sat(float v) {
    return gw_clampf(v, 0.0f, 1.0f);
}
static inline float gw_opt_sq(float v) {
    return v * v;
}
static inline float gw_opt_bell(float v) {
    return exp2f(-v * v);
}
static inline float gw_opt_peak(float v) {
    return 1.0f / (1.0f + v * v);
}
static inline float gw_opt_pow5(float v) {
    float v2 = v * v;
    return v2 * v2 * v;
}
static inline float gw_opt_pow_pos(float base, float e) {
    return base > 1e-7f ? powf(base, e) : 0.0f;
}
static inline float gw_opt_fract(float v) {
    return v - floorf(v);
}
static inline float gw_opt_step(float edge, float x) {
    return x < edge ? 0.0f : 1.0f;
}
static inline float gw_opt_round_box(gw_v2 p, gw_v2 b, float r) {
    float dx = fabsf(p.x) - b.x + r;
    float dy = fabsf(p.y) - b.y + r;
    float ox = dx > 0.0f ? dx : 0.0f;
    float oy = dy > 0.0f ? dy : 0.0f;
    float inside = dx > dy ? dx : dy;
    return (inside < 0.0f ? inside : 0.0f) + sqrtf(ox * ox + oy * oy) - r;
}
static inline gw_v4 gw_opt_p4(const gw_uniforms *u, int idx) {
    return (gw_v4){gw_finite(u->params[idx][0], 0.0f), gw_finite(u->params[idx][1], 0.0f),
                   gw_finite(u->params[idx][2], 0.0f), gw_finite(u->params[idx][3], 0.0f)};
}
static inline gw_v4 gw_opt_fin_at(const gw_uniforms *u, int bank, int j) {
    const float *f = u->fins[bank][j];
    return (gw_v4){gw_finite(f[0], 0.0f), gw_finite(f[1], 0.0f), gw_finite(f[2], 0.0f), gw_finite(f[3], 0.0f)};
}

typedef struct gw_opt_ctx {
    const gw_uniforms *u;
    const uint8_t *atlas;
    int w, h;
    gw_v2 size;
    float unit_px;
    float clock_time;
    gw_v4 state, field, rule, play_box, lens;
    float line_y, footer_y;
    int mask;
    gw_v3 light_dir;
    gw_v3 light_col;
    float hi_gain;
    gw_v2 crop0;
    float crop_scale, parallax;
    float horizon_y, env_angle, env_cos, env_sin, env_blur;
    bool art_present;
    float surface_mode, base_water_y, water_depth, meniscus;
    gw_v3 absorb;
    float scatter;
    float caustic_min, caustic_max, caustic_spread, caustic_gain;
    float ior, dispersion, ee_ratio, env_refl_gain;
    gw_v3 tint_col;
    float transmit_gain;
    gw_v2 focal_off;
    float submerge_refract;
    gw_v3 wave_opt;
    int fin_count;
    float pitch;
    gw_v3 p_dusk, p_warm, p_cool, p_glint;
    float focus_t, focus_horizon_y, focus_waterline_y;
    bool focus_active, focus_abstract;
    float focus_focal_u, focus_focal_v, focus_crop_scale, focus_chroma_sat;
    float focus_path_x0, focus_path_x1, focus_path_und;
    float focus_z_near, focus_z_far, focus_focal_px, focus_phase;
    float focus_chrome_fade, focus_shelf_fade;
} gw_opt_ctx;

static inline bool gw_opt_has(const gw_opt_ctx *c, int bit) {
    return (c->mask & bit) != 0;
}

static const gw_v3 GW_OPT_COPPER = {1.0f, 0.246f, 0.043f};
static const gw_v3 GW_OPT_ICE = {0.039f, 0.574f, 0.805f};
static const gw_v3 GW_OPT_PEARL = {1.0f, 0.921f, 0.818f};

static inline gw_v3 gw_opt_print_at(const uint8_t *atlas, int slot, gw_v2 uv) {
    if (!atlas || slot < 0 || slot >= GW_TRACKS) {
        return gw_v3_make(0.0f, 0.0f, 0.0f);
    }
    float uc = gw_clampf(uv.x, 0.0014f, 0.9986f);
    float vc = gw_clampf(uv.y, 0.0014f, 0.9986f);
    float tx = ((float)(slot % 3) + uc) * (float)GW_ART_SIDE - 0.5f;
    float ty = ((float)(slot / 3) + vc) * (float)GW_ART_SIDE - 0.5f;
    tx = gw_clampf(tx, 0.0f, (float)(GW_ART_W - 1));
    ty = gw_clampf(ty, 0.0f, (float)(GW_ART_H - 1));
    int x0 = (int)floorf(tx);
    int y0 = (int)floorf(ty);
    int x1 = x0 + 1 < GW_ART_W ? x0 + 1 : GW_ART_W - 1;
    int y1 = y0 + 1 < GW_ART_H ? y0 + 1 : GW_ART_H - 1;
    float fx = tx - (float)x0;
    float fy = ty - (float)y0;
    const uint8_t *p00 = atlas + ((size_t)y0 * (size_t)GW_ART_W + (size_t)x0) * 4u;
    const uint8_t *p10 = atlas + ((size_t)y0 * (size_t)GW_ART_W + (size_t)x1) * 4u;
    const uint8_t *p01 = atlas + ((size_t)y1 * (size_t)GW_ART_W + (size_t)x0) * 4u;
    const uint8_t *p11 = atlas + ((size_t)y1 * (size_t)GW_ART_W + (size_t)x1) * 4u;
    float w00 = (1.0f - fx) * (1.0f - fy);
    float w10 = fx * (1.0f - fy);
    float w01 = (1.0f - fx) * fy;
    float w11 = fx * fy;
    float r = ((float)p00[0] * w00 + (float)p10[0] * w10 + (float)p01[0] * w01 + (float)p11[0] * w11) * (1.0f / 255.0f);
    float g = ((float)p00[1] * w00 + (float)p10[1] * w10 + (float)p01[1] * w01 + (float)p11[1] * w11) * (1.0f / 255.0f);
    float b = ((float)p00[2] * w00 + (float)p10[2] * w10 + (float)p01[2] * w01 + (float)p11[2] * w11) * (1.0f / 255.0f);
    return gw_v3_make(r * r, g * g, b * b);
}

static inline gw_v3 gw_opt_color_at(const gw_opt_ctx *c, float x) {
    float t = gw_smoothstep(-0.036f, 0.063f, (x - c->lens.x) / gw_maxf(1.0f, c->size.x));
    if (gw_finite(c->u->params[137][2], 0.0f) == 0.0f) {
        return gw_v3_mix(GW_OPT_COPPER, GW_OPT_ICE, t);
    }
    gw_v4 p122 = gw_opt_p4(c->u, 122);
    gw_v4 p123 = gw_opt_p4(c->u, 123);
    gw_v3 lamp = gw_v3_mix(gw_v3_make(p122.x, p122.y, p122.z), gw_v3_make(p123.x, p123.y, p123.z), t);
    float luma = lamp.x * 0.2126f + lamp.y * 0.7152f + lamp.z * 0.0722f;
    gw_v3 m = gw_v3_mix(gw_v3_make(luma, luma, luma), lamp, p123.w);
    return gw_v3_make(gw_maxf(0.0f, m.x) * p122.w, gw_maxf(0.0f, m.y) * p122.w, gw_maxf(0.0f, m.z) * p122.w);
}

static inline gw_v3 gw_opt_softbox(const gw_opt_ctx *c, gw_v3 R, float x) {
    gw_v3 lamp = gw_opt_color_at(c, x);
    if (gw_finite(c->u->params[137][2], 0.0f) > 0.0f) {
        gw_v4 p124 = gw_opt_p4(c->u, 124);
        float ca = cosf(p124.x), sa = sinf(p124.x);
        float rx = ca * R.x - sa * R.y;
        float ry = sa * R.x + ca * R.y;
        R.x = rx;
        R.y = ry + 0.32f * (p124.y - 0.663225f);
        float sc = 1.25f - 0.25f * p124.z;
        R.x *= sc;
        R.y *= sc;
    }
    float key = gw_opt_bell((R.y + 0.81f) * 18.0f) * (0.18f + 0.82f * gw_opt_bell(R.x * 1.9f));
    float strip = gw_opt_bell((R.x + 0.75f) * 34.0f) * gw_opt_bell((R.y + 0.33f) * 3.0f);
    float kick = gw_opt_bell((R.y - 0.63f) * 37.0f) * gw_opt_bell((R.x - 0.4f) * 2.0f);
    float lfac = 0.065f + 0.9f * gw_opt_bell((R.x - 0.8f) * 6.0f) + 0.43f * gw_opt_bell((R.y + 0.29f) * 15.0f);
    float pfac = key * 5.0f + strip * 9.0f + kick * 3.0f;
    return gw_v3_add(gw_v3_scale(lamp, lfac), gw_v3_scale(GW_OPT_PEARL, pfac));
}

static inline gw_v3 gw_opt_ink(const gw_opt_ctx *c, gw_v2 p) {
    float qx = p.x / gw_maxf(1.0f, c->size.x);
    float qy = p.y / gw_maxf(1.0f, c->size.y);
    float t = c->clock_time;
    float a = qy + 0.09f * sinf(8.0f * qx + t * 0.4f) + 0.048f * sinf(15.0f * qx - 4.0f * qy - 0.6f * t);
    float b = fabsf(sinf(8.0f * a + 0.8f * sinf(6.0f * qx - 15.0f * qy + t * 0.2f)));
    float cv = sinf(12.0f * qx + 11.0f * qy + t * 0.13f);
    float hem = 0.42f * gw_opt_peak(24.0f * b) + 0.54f * gw_opt_peak(4.2f * b) + 0.26f * gw_opt_peak(7.0f * (cv + 0.8f));
    float corners = 0.22f + 0.78f * gw_opt_sat(gw_opt_sq(2.0f * qx - 1.0f) + gw_opt_sq(2.0f * qy - 1.0f));
    gw_v3 tint = gw_v3_mix(gw_v3_make(0.00035f, 0.0012f, 0.0019f), gw_v3_make(0.025f, 0.053f, 0.077f),
                           corners * hem * hem);
    return gw_v3_add(gw_v3_scale(tint, 0.42f + 0.58f * gw_opt_sq(cv)),
                     gw_v3_scale(gw_opt_color_at(c, p.x), 0.00024f));
}

static inline float gw_opt_waterline_px(const gw_opt_ctx *c, float x) {
    if (c->surface_mode <= 1e-4f) {
        return c->base_water_y;
    }
    float level = gw_clampf(gw_finite(c->u->params[64][0], 0.0f), 0.0f, 2.0f);
    float inv_w = 1.0f / gw_maxf(1.0f, c->size.x);
    float wv = (0.0055f * sinf(x * 16.0f * inv_w + c->clock_time * 1.4f) +
                0.0032f * sinf(x * 31.0f * inv_w - c->clock_time * 2.1f + 1.1f) +
                0.0016f * cosf(x * 57.0f * inv_w + c->clock_time * 2.8f)) *
               c->size.y * c->surface_mode * level;
    return c->base_water_y + wv;
}

static inline float gw_opt_caustic_band_mask(float y_norm, float c_min, float c_max) {
    if (c_max <= c_min + 1e-4f || y_norm <= c_min || y_norm >= c_max) {
        return 0.0f;
    }
    float edge = gw_minf(0.035f, 0.22f * (c_max - c_min));
    return gw_smoothstep(c_min, c_min + edge, y_norm) * (1.0f - gw_smoothstep(c_max - edge, c_max, y_norm));
}

static inline float gw_opt_focus_curve_z(const gw_opt_ctx *c, float f) {
    float z_mid = 0.5f * (c->focus_z_near + c->focus_z_far);
    float z_amp = 0.5f * (c->focus_z_near - c->focus_z_far);
    return z_mid + z_amp * sinf(6.2831853f * c->focus_path_und * f + c->focus_phase);
}

static inline float gw_opt_focus_curve_sx(const gw_opt_ctx *c, float f) {
    float flat_x = f * c->size.x;
    if (!c->focus_active) {
        return flat_x;
    }
    float cx = 0.5f * c->size.x;
    float focal = gw_maxf(1.0f, c->focus_focal_px);
    float wx = gw_lerpf(c->focus_path_x0, c->focus_path_x1, f);
    float wz = gw_opt_focus_curve_z(c, f);
    float k = focal / gw_maxf(1.0f, focal - wz);
    return gw_lerpf(flat_x, cx + k * (wx - cx), c->focus_t);
}

static inline float gw_opt_focus_screen_x_to_f(const gw_opt_ctx *c, float px, float *pitch_ratio) {
    if (!c->focus_active) {
        if (pitch_ratio) {
            *pitch_ratio = 1.0f;
        }
        return gw_clampf(px / gw_maxf(1.0f, c->size.x), 0.0f, 1.0f);
    }
    float lo = 0.0f, hi = 1.0f;
    for (int it = 0; it < 10; ++it) {
        float mid = 0.5f * (lo + hi);
        if (gw_opt_focus_curve_sx(c, mid) <= px) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    float x_lo = gw_opt_focus_curve_sx(c, lo);
    float x_hi = gw_opt_focus_curve_sx(c, hi);
    float f = gw_clampf(lo + (hi - lo) * gw_clampf((px - x_lo) / gw_maxf(1e-4f, x_hi - x_lo), 0.0f, 1.0f), 0.0f, 1.0f);
    if (pitch_ratio) {
        float fa = gw_maxf(0.0f, f - 0.002f);
        float fb = gw_minf(1.0f, f + 0.002f);
        float df = gw_maxf(1e-5f, fb - fa);
        *pitch_ratio =
            gw_clampf(((gw_opt_focus_curve_sx(c, fb) - gw_opt_focus_curve_sx(c, fa)) / df) / gw_maxf(1.0f, c->size.x),
                      0.35f, 2.0f);
    }
    return f;
}

static inline float gw_opt_focus_bank_z(const gw_opt_ctx *c, int bank, float f) {
    float z_base = gw_opt_focus_curve_z(c, f);
    float twist = 26.0f * sinf(6.2831853f * c->focus_path_und * f + (float)bank * 1.15f);
    return z_base + c->focus_t * ((1.0f - (float)bank) * 22.0f + twist);
}

static inline gw_v3 gw_opt_focus_abstract_sky(const gw_opt_ctx *c, gw_v2 uv) {
    float horizon_y = gw_clampf(c->horizon_y, 0.18f, 0.55f);
    float focal_u = c->focus_focal_u;
    float focal_v = c->focus_focal_v;
    float chroma_sat = c->focus_chroma_sat;
    float sky_t = gw_clampf(uv.y / gw_maxf(0.08f, horizon_y), 0.0f, 1.25f);
    float cloud = 0.5f + 0.32f * sinf(uv.x * 7.5f + c->clock_time * 0.18f + 1.4f * sinf(uv.y * 9.0f - c->clock_time * 0.1f)) +
                  0.18f * cosf(uv.x * 13.0f - uv.y * 11.0f + c->clock_time * 0.12f);
    float side_grad = gw_smoothstep(-0.45f, 0.45f, uv.x - focal_u);
    gw_v3 mid_hue = gw_v3_mix(c->p_cool, c->p_warm, 0.35f + 0.45f * side_grad);
    gw_v3 sky = gw_v3_mix(gw_v3_scale(c->p_dusk, 0.022f),
                          gw_v3_mix(gw_v3_scale(c->p_dusk, 0.09f), gw_v3_scale(mid_hue, 0.068f),
                                    gw_smoothstep(0.25f, 1.0f, sky_t)),
                          gw_smoothstep(0.05f, 0.96f, sky_t));
    float h_mist = gw_opt_bell((uv.y - horizon_y) * 8.5f);
    sky = gw_v3_add(sky, gw_v3_scale(gw_v3_mix(c->p_cool, c->p_warm, 0.50f), h_mist * (0.048f + 0.036f * cloud)));
    float aspect = c->size.x / gw_maxf(1.0f, c->size.y);
    gw_v2 fpos = {gw_lerpf(0.5f, focal_u, 0.65f), horizon_y * gw_lerpf(0.38f, 0.72f, focal_v)};
    gw_v2 fd = {(uv.x - fpos.x) * aspect, uv.y - fpos.y};
    float fdl = gw_v2_len(fd);
    float fglow = gw_opt_bell(fdl * 2.5f) * 0.085f + gw_opt_bell(fdl * 5.4f) * 0.075f;
    sky = gw_v3_add(sky, gw_v3_scale(gw_v3_mix(c->p_glint, c->p_warm, 0.30f), fglow * (0.60f + 0.40f * cloud)));
    float luma = sky.x * 0.2126f + sky.y * 0.7152f + sky.z * 0.0722f;
    sky = gw_v3_mix(gw_v3_make(luma, luma, luma), sky, gw_lerpf(0.06f, 1.0f, chroma_sat));
    gw_v2 cv = {(uv.x - 0.5f) * 1.08f, (uv.y - horizon_y * 0.88f) * 1.40f};
    float corner_vig = 1.0f - 0.82f * gw_smoothstep(0.32f, 1.02f, gw_v2_len(cv));
    sky = gw_v3_scale(sky, gw_maxf(0.04f, corner_vig));
    return gw_v3_make(gw_maxf(0.0f, sky.x), gw_maxf(0.0f, sky.y), gw_maxf(0.0f, sky.z));
}

static inline gw_v3 gw_opt_focus_artwork_sky(const gw_opt_ctx *c, gw_v2 uv) {
    gw_v3 atm = gw_opt_focus_abstract_sky(c, uv);
    if (c->focus_abstract || !gw_opt_has(c, 2) || !c->atlas) {
        return atm;
    }
    float horizon_y = gw_clampf(c->horizon_y, 0.18f, 0.55f);
    float focal_u = c->focus_focal_u;
    float aspect = c->size.x / gw_maxf(1.0f, c->size.y);
    float art_cx = gw_lerpf(0.5f, focal_u, 0.22f);
    float art_h = gw_maxf(0.28f, horizon_y * 1.24f);
    float art_w = gw_clampf(art_h / gw_maxf(0.45f, aspect) * 1.06f, 0.28f, 0.85f);
    float au = (uv.x - art_cx) / art_w + 0.5f;
    float av = (uv.y - (horizon_y - 0.72f * art_h)) / art_h;
    gw_v2 core_uv = {gw_clampf(au, 0.015f, 0.985f), gw_clampf(av, 0.015f, 0.985f)};
    gw_v3 art_col = gw_opt_print_at(c->atlas, 0, core_uv);
    float over_x = gw_maxf(0.0f, fabsf(au - 0.5f) - 0.40f);
    gw_v3 sky = art_col;
    if (over_x > 1e-4f) {
        gw_v3 e0 = gw_opt_print_at(c->atlas, 0, gw_v2_make(core_uv.x, gw_clampf(av - 0.06f, 0.015f, 0.985f)));
        gw_v3 e1 = gw_opt_print_at(c->atlas, 0, gw_v2_make(core_uv.x, gw_clampf(av + 0.06f, 0.015f, 0.985f)));
        gw_v3 edge_col = gw_v3_scale(gw_v3_add(gw_v3_add(art_col, e0), e1), 1.0f / 3.0f);
        float wing_blend = gw_smoothstep(0.0f, 0.45f, over_x);
        float far_atten = 1.0f - 0.52f * gw_smoothstep(0.15f, 0.95f, over_x);
        sky = gw_v3_mix(art_col, gw_v3_add(gw_v3_scale(edge_col, 0.62f * far_atten), gw_v3_scale(atm, 0.42f)), wing_blend);
    }
    float t_fade = gw_smoothstep(0.0f, 0.14f, uv.y);
    float x_fade = 1.0f - 0.86f * gw_smoothstep(0.36f, 0.98f, fabsf(uv.x - art_cx) * 2.0f);
    sky = gw_v3_scale(sky, gw_maxf(0.04f, t_fade * x_fade));
    float h_seam = gw_opt_bell((uv.y - horizon_y) * 18.0f);
    sky = gw_v3_add(sky, gw_v3_scale(gw_v3_mix(atm, sky, 0.55f), h_seam * 0.10f));
    return gw_v3_make(gw_maxf(0.0f, sky.x), gw_maxf(0.0f, sky.y), gw_maxf(0.0f, sky.z));
}

static inline gw_v3 gw_opt_focus_backdrop(const gw_opt_ctx *c, gw_v2 p, gw_v3 base_ink) {
    if (!c->focus_active) {
        return base_ink;
    }
    gw_v2 uv = {p.x / gw_maxf(1.0f, c->size.x), p.y / gw_maxf(1.0f, c->size.y)};
    float horizon_y = gw_clampf(c->horizon_y, 0.18f, 0.55f);
    float waterline_y = gw_clampf(c->focus_waterline_y, 0.28f, 0.68f);
    gw_v3 sky_col = gw_opt_focus_artwork_sky(c, uv);
    float below_hor = gw_smoothstep(-0.004f, 0.006f, uv.y - horizon_y);
    gw_v3 col = sky_col;
    if (below_hor > 1e-4f) {
        float sea_t = gw_clampf((uv.y - horizon_y) / gw_maxf(0.04f, waterline_y - horizon_y), 0.0f, 1.4f);
        float rip = (0.004f + 0.012f * sea_t) *
                    sinf(uv.y * 190.0f / gw_maxf(0.12f, sea_t + 0.12f) - c->clock_time * 2.2f + sinf(uv.x * 24.0f) * 1.8f);
        float rip_x = (0.002f + 0.008f * sea_t) * cosf(uv.y * 140.0f + uv.x * 32.0f + c->clock_time * 1.6f);
        gw_v2 ref_uv = {gw_clampf(uv.x + rip_x, 0.01f, 0.99f),
                        gw_clampf(horizon_y - (uv.y - horizon_y) * 0.95f + rip, 0.01f, horizon_y - 0.004f)};
        gw_v3 ref_col = gw_opt_focus_artwork_sky(c, ref_uv);
        float sh_s = sinf(uv.y * 220.0f + c->clock_time * 2.4f + uv.x * 11.0f);
        float shimmer = 0.58f + 0.42f * sh_s * sh_s;
        gw_v3 dist_sea = gw_v3_mix(gw_v3_make(0.0012f, 0.0030f, 0.0055f), gw_v3_scale(ref_col, 0.62f + 0.42f * shimmer),
                                   0.82f * (1.0f - 0.34f * gw_clampf(sea_t, 0.0f, 1.0f)));
        col = gw_v3_mix(sky_col, dist_sea, below_hor);
    }
    return gw_v3_mix(base_ink, col, c->focus_t);
}

static inline gw_v3 gw_env_sample(const gw_opt_ctx *c, gw_v3 dir, gw_v2 anchor_uv) {
    float dlen = gw_v3_len(dir);
    gw_v3 d = dlen > 1e-5f ? gw_v3_scale(dir, 1.0f / dlen) : gw_v3_make(0.0f, 0.0f, -1.0f);
    float dx = d.x * c->env_cos - d.y * c->env_sin;
    float dy = d.x * c->env_sin + d.y * c->env_cos;
    if (c->focus_active) {
        float u_base_f = gw_lerpf(0.5f, anchor_uv.x, 0.26f + 0.55f * c->parallax);
        float v_base_f = gw_lerpf(c->horizon_y * 0.58f, anchor_uv.y, 0.18f * c->parallax);
        gw_v2 f_sky_uv = {gw_clampf(u_base_f + dx * 0.56f, 0.004f, 0.996f),
                          gw_clampf(v_base_f + dy * 0.42f, 0.004f, 0.996f)};
        gw_v3 f_env = gw_opt_focus_artwork_sky(c, f_sky_uv);
        if (c->focus_t >= 0.999f) {
            return f_env;
        }
        float u_base = gw_lerpf(0.5f, anchor_uv.x, 0.35f + 0.65f * c->parallax);
        float v_base = gw_lerpf(c->horizon_y, anchor_uv.y, 0.30f + 0.55f * c->parallax);
        float eu = u_base + dx * 0.42f;
        float ev = v_base + dy * 0.42f;
        gw_v3 leg_env;
        if (gw_opt_has(c, 2) && c->art_present && c->atlas != NULL) {
            float cu = gw_clampf(c->crop0.x + gw_clampf(eu, 0.0f, 1.0f) * c->crop_scale, 0.002f, 0.998f);
            float cv = gw_clampf(c->crop0.y + gw_clampf(ev, 0.0f, 1.0f) * c->crop_scale, 0.002f, 0.998f);
            leg_env = gw_opt_print_at(c->atlas, 0, gw_v2_make(cu, cv));
        } else {
            leg_env = gw_opt_focus_abstract_sky(c, gw_v2_make(gw_clampf(eu, 0.0f, 1.0f), gw_clampf(ev, 0.0f, 1.0f)));
        }
        return gw_v3_mix(leg_env, f_env, c->focus_t);
    }
    float u_base = gw_lerpf(0.5f, anchor_uv.x, 0.35f + 0.65f * c->parallax);
    float v_base = gw_lerpf(c->horizon_y, anchor_uv.y, 0.30f + 0.55f * c->parallax);
    float eu = u_base + dx * 0.42f;
    float ev = v_base + dy * 0.42f;
    if (gw_opt_has(c, 2) && c->art_present && c->atlas != NULL) {
        float cu = gw_clampf(c->crop0.x + gw_clampf(eu, 0.0f, 1.0f) * c->crop_scale, 0.002f, 0.998f);
        float cv = gw_clampf(c->crop0.y + gw_clampf(ev, 0.0f, 1.0f) * c->crop_scale, 0.002f, 0.998f);
        gw_v3 c0 = gw_opt_print_at(c->atlas, 0, gw_v2_make(cu, cv));
        float rb = c->env_blur * 0.028f * c->crop_scale;
        if (rb > 1e-4f) {
            gw_v3 t0 = gw_opt_print_at(c->atlas, 0,
                                       gw_v2_make(gw_clampf(cu + rb, 0.002f, 0.998f), gw_clampf(cv + rb, 0.002f, 0.998f)));
            gw_v3 t1 = gw_opt_print_at(c->atlas, 0,
                                       gw_v2_make(gw_clampf(cu - rb, 0.002f, 0.998f), gw_clampf(cv + rb, 0.002f, 0.998f)));
            gw_v3 t2 = gw_opt_print_at(c->atlas, 0,
                                       gw_v2_make(gw_clampf(cu + rb, 0.002f, 0.998f), gw_clampf(cv - rb, 0.002f, 0.998f)));
            gw_v3 t3 = gw_opt_print_at(c->atlas, 0,
                                       gw_v2_make(gw_clampf(cu - rb, 0.002f, 0.998f), gw_clampf(cv - rb, 0.002f, 0.998f)));
            gw_v3 c_avg = gw_v3_scale(gw_v3_add(gw_v3_add(t0, t1), gw_v3_add(t2, t3)), 0.25f);
            c0 = gw_v3_mix(c0, c_avg, c->env_blur);
        }
        return c0;
    }
    float uvc_x = gw_clampf(eu, 0.0f, 1.0f);
    float uvc_y = gw_clampf(ev, 0.0f, 1.0f);
    float elev = gw_clampf(1.0f - uvc_y, 0.0f, 1.0f);
    float horiz_band = gw_opt_bell((uvc_y - c->horizon_y) * 4.5f);
    float side_t = gw_smoothstep(0.15f, 0.85f, uvc_x);
    gw_v3 mid = gw_v3_mix(c->p_cool, c->p_warm, side_t);
    gw_v3 dome = gw_v3_mix(gw_v3_scale(c->p_dusk, 0.35f), gw_v3_scale(mid, 0.42f), gw_smoothstep(0.0f, 0.75f, 1.0f - elev));
    dome = gw_v3_add(dome, gw_v3_scale(gw_v3_mix(c->p_cool, c->p_warm, 0.55f), horiz_band * 0.28f));
    if (gw_opt_has(c, 1)) {
        gw_v3 d_al = gw_v3_norm(gw_v3_make(d.x, d.y, fabsf(d.z)));
        gw_v3 l_al = gw_v3_norm(gw_v3_make(c->light_dir.x, c->light_dir.y, fabsf(c->light_dir.z)));
        float sd = gw_maxf(0.0f, gw_v3_dot(d_al, l_al));
        float g = (0.08f * gw_opt_pow_pos(sd, 4.0f) + 0.22f * gw_opt_pow_pos(sd, 20.0f)) * c->hi_gain;
        dome = gw_v3_add(dome, gw_v3_scale(c->p_glint, g));
    }
    return dome;
}

static inline float gw_opt_fin_sixth(float y) {
    float y3 = y * y * y;
    return y3 * y3;
}
static inline float gw_opt_fin_slope(float y) {
    return y * (0.18f + 3.28f * gw_opt_fin_sixth(y));
}
static inline gw_v3 gw_opt_fin_chroma(gw_v3 col, float chroma) {
    float y = col.x * 0.2126f + col.y * 0.7152f + col.z * 0.0722f;
    return gw_v3_make(gw_maxf(0.0f, gw_lerpf(y, col.x, chroma)), gw_maxf(0.0f, gw_lerpf(y, col.y, chroma)),
                      gw_maxf(0.0f, gw_lerpf(y, col.z, chroma)));
}
static inline gw_v4 gw_opt_fin_pose_at(const gw_opt_ctx *c, int bank, int j) {
    float count = (float)c->fin_count;
    float s = gw_clampf(((float)j + 0.5f) * (190.0f / count) - 0.5f, 0.0f, 189.0f);
    int j0 = (int)floorf(s);
    if (j0 > 188) {
        j0 = 188;
    }
    int j1 = j0 + 1 < 190 ? j0 + 1 : 189;
    float frac = s - (float)j0;
    gw_v4 a = gw_opt_fin_at(c->u, bank, j0);
    gw_v4 b = gw_opt_fin_at(c->u, bank, j1);
    gw_v4 pose = {gw_lerpf(a.x, b.x, frac), gw_lerpf(a.y, b.y, frac), gw_lerpf(a.z, b.z, frac), gw_lerpf(a.w, b.w, frac)};
    pose.z *= c->wave_opt.x / c->wave_opt.y;
    return pose;
}

typedef struct gw_opt_fin_hit {
    gw_v4 pose;
    gw_v2 q;
    float z2, dist, separation, rim, backlight, cap, area, detail;
} gw_opt_fin_hit;

static bool gw_opt_find_fin_hit(const gw_opt_ctx *c, gw_v2 p, int bank, gw_opt_fin_hit *out) {
    float pitch = c->pitch;
    float local_pitch = pitch;
    float xf = p.x / pitch - 0.5f;
    if (c->focus_active) {
        float pr = 1.0f;
        float sx0 = gw_opt_focus_curve_sx(c, 0.0f);
        float sx1 = gw_opt_focus_curve_sx(c, 1.0f);
        float f_coord = gw_opt_focus_screen_x_to_f(c, p.x, &pr);
        local_pitch = gw_maxf(0.5f, pitch * pr);
        if (p.x < sx0) {
            xf = -0.5f - (sx0 - p.x) / local_pitch;
        } else if (p.x > sx1) {
            xf = ((float)c->fin_count - 0.5f) + (p.x - sx1) / local_pitch;
        } else {
            xf = f_coord * (float)c->fin_count - 0.5f;
        }
    }
    int j_init = (int)floorf(xf + 0.5f);
    if (j_init < 0) {
        j_init = 0;
    } else if (j_init >= c->fin_count) {
        j_init = c->fin_count - 1;
    }
    gw_v4 a = gw_opt_fin_pose_at(c, bank, j_init);
    int k = (int)floorf(xf - (p.y - a.x) * a.w / local_pitch + 0.5f);
    gw_v2 q = {0.0f, 0.0f};
    float best = -2.0f, runner_up = -2.0f, rim = 0.0f, backlight = 0.0f, dist = -2.0f, cap = 0.0f;
    float best_area = 1.0f, best_detail = 1.0f;
    float pitch_resolve = gw_smoothstep(0.65f, 1.8f, local_pitch);
    float bevel = gw_maxf(0.61f, 0.066f * local_pitch);
    int span = (c->wave_opt.y > 1.25f || local_pitch < 2.0f) ? 2 : 1;
    for (int o = -span; o <= span; ++o) {
        int j = k + o;
        if (j < 0 || j >= c->fin_count) {
            continue;
        }
        gw_v4 f = gw_opt_fin_pose_at(c, bank, j);
        if (f.y <= 1e-4f) {
            continue;
        }
        float phys_rx = gw_maxf(0.05f, f.z);
        float eff_rx = gw_maxf(phys_rx, 0.55f);
        float fin_area = gw_clampf(phys_rx / eff_rx, 0.0f, 1.0f);
        float width_resolve = gw_smoothstep(0.35f, 0.8f, phys_rx);
        float fin_detail = pitch_resolve * width_resolve;
        float rim_filter = fin_area * gw_lerpf(0.35f, 1.0f, fin_detail);
        f.z = eff_rx;
        gw_v2 n = {((xf - (float)j) * local_pitch - (p.y - f.x) * f.w) / f.z, (p.y - f.x) / f.y};
        n.x -= 3.35f * f.w * n.y * n.y;
        f.w += 6.7f * f.w * f.z * n.y / f.y;
        float ny6 = gw_opt_fin_sixth(n.y);
        float d = 1.0f - n.x * n.x - n.y * n.y * (0.18f + 0.82f * ny6);
        if (d <= -1.8f) {
            continue;
        }
        gw_v2 g = {n.x / f.z, gw_opt_fin_slope(n.y) / f.y};
        g.y -= g.x * f.w;
        float inset = 0.5f * d / gw_maxf(0.001f, gw_v2_len(g));
        if (inset > dist) {
            dist = inset;
        }
        float outline = gw_opt_bell((inset - 0.38f * bevel) / bevel) * rim_filter;
        backlight += gw_opt_bell((inset - 2.0f * bevel) / bevel) * (0.5f + 0.4f * n.x) * rim_filter;
        rim += outline * (0.51f + 0.29f * n.x);
        cap += outline * gw_minf(1.0f, ny6);
        float cand = best < d ? best : d;
        if (cand > runner_up) {
            runner_up = cand;
        }
        if (d > best) {
            best = d;
            q = n;
            a = f;
            best_area = fin_area;
            best_detail = fin_detail;
        }
    }
    if (best <= -1.8f) {
        return false;
    }
    out->pose = a;
    out->q = q;
    out->z2 = best;
    out->dist = dist;
    out->separation = gw_smoothstep(0.0f, 1.35f, (best - runner_up) * a.z);
    out->rim = rim;
    out->backlight = backlight;
    out->cap = cap;
    out->area = best_area;
    out->detail = best_detail;
    return true;
}

static gw_v3 gw_opt_fin_light(const gw_opt_ctx *c, const gw_opt_fin_hit *hit, gw_v2 p, int bank, gw_v3 dye, gw_v3 R,
                              gw_v3 B, float F, float escape) {
    gw_v2 q = hit->q;
    float y = q.y;
    float u = p.x / gw_maxf(1.0f, c->size.x);
    float t = c->clock_time;
    float h = (p.y - c->line_y) / gw_maxf(1.0f, c->field.w);
    float lane = (float)bank;
    float shade = 0.11f + 0.89f * gw_opt_sq(sinf(17.0f * u + lane * 1.51f + 0.18f * t + 2.0f * h));
    float sun = 1.44f * gw_opt_bell((u - c->state.x + 0.205f) * 14.0f) + 0.44f * gw_opt_bell((u - c->state.x - 0.26f) * 12.0f);
    float lamp = (shade + sun) * (bank == 0 ? 1.0f : (bank == 1 ? 0.72f : 0.46f));
    float pl_c = cosf(21.0f * u - 0.31f * t + lane * 2.0f + 2.5f * h);
    float pool_light = gw_opt_sq(gw_opt_sq(pl_c));
    float ch_m = gw_minf(c->wave_opt.z, 1.0f);
    gw_v3 tint = gw_v3_mul(dye, gw_v3_mix(gw_v3_make(1.0f, 1.0f, 1.0f), gw_v3_make(0.94f, 1.15f, 0.81f), ch_m));
    float st_s = sinf(25.0f * u + 0.17f * t + 1.2f * lane + 2.45f * h);
    float streak = gw_opt_sq(gw_opt_sq(st_s));
    float fc_c = cosf(16.0f * u + 0.12f * t + lane * 0.67f - 1.6f * h);
    float focus = gw_opt_sq(gw_opt_sq(fc_c));
    float gradient = gw_opt_sat(0.6f - 0.53f * y + 0.29f * sinf(34.0f * u - 2.15f * lane));
    float bevel = gw_maxf(0.83f, 0.112f * c->pitch);
    float shimmer = gw_lerpf(0.35f, 1.0f, hit->detail);
    float edge = gw_opt_bell((hit->dist - 0.21f * bevel) / (0.66f * bevel)) * shimmer;
    float tip = gw_minf(1.0f, gw_opt_fin_sixth(y));

    float band = gw_opt_bell((R.z + 0.28f * y - 0.18f) * 3.8f) * gw_smoothstep(0.25f, 0.65f, -R.x);
    float strip = gw_opt_bell((B.x - 0.46f - 0.19f * y) * 7.5f);
    float spot = gw_opt_bell((B.y + 0.22f - y * 0.17f) * 5.3f);
    float arc = gw_opt_bell((y + 0.68f - 0.37f * q.x) * 6.0f);
    float spec = gw_opt_peak((R.y + 0.25f - 0.24f * R.x) * 9.0f) * gw_opt_bell(R.x * 2.0f) * shimmer;

    gw_v3 shell = gw_v3_add(gw_v3_scale(tint, 0.006f + 0.077f * strip + 0.023f * spot),
                            gw_v3_scale(GW_OPT_PEARL, (0.13f * band + 0.084f * spec) * pool_light));
    shell = gw_v3_add(shell, gw_v3_scale(tint, (0.008f + 0.65f * gradient * streak) * gw_opt_bell((q.x - 0.48f + 0.54f * y) * 4.8f)));
    shell = gw_v3_add(shell, gw_v3_scale(tint, (1.68f + 0.4f * spot) * gw_opt_sq(1.0f - gradient) *
                                                   gw_opt_bell((q.x + 0.36f - 0.49f * y) * 5.1f) * pool_light));
    shell = gw_v3_add(shell, gw_v3_scale(gw_v3_mix(dye, GW_OPT_PEARL, 0.26f),
                                         (0.011f + 1.48f * streak * gradient) * arc * (0.08f + gw_opt_sq(q.x))));
    shell = gw_v3_add(shell, gw_v3_scale(dye, (0.26f * gw_opt_sq(gw_opt_sq(q.x)) + 0.68f * gw_opt_sq(tip)) * gw_opt_sq(spot)));
    shell = gw_v3_add(shell, gw_v3_scale(GW_OPT_PEARL, (0.014f + arc * 0.86f) * band));

    gw_v3 glint = gw_v3_mix(tint, GW_OPT_PEARL, 0.067f + 0.39f * pool_light);
    float caustic = gw_opt_peak((h - 0.178f * cosf(23.0f * u + lane + 1.4f * y + 0.21f * t)) * 15.0f) *
                    gw_lerpf(0.45f, 1.0f, hit->detail);
    shell = gw_v3_add(shell, gw_v3_scale(dye, caustic * (0.53f + 0.24f * hit->backlight) * streak));
    shell = gw_v3_add(shell, gw_v3_scale(tint, pool_light * hit->backlight * 0.13f));
    float flare = gw_opt_bell((y - 0.56f + 0.41f * q.x + 2.1f * h - 0.26f * lane) * 9.0f);
    shell = gw_v3_add(shell, gw_v3_scale(gw_v3_mix(tint, GW_OPT_PEARL, 0.18f),
                                         focus * flare * (1.51f * strip + 2.34f * band + 1.31f * hit->rim)));
    shell = gw_v3_add(shell, gw_v3_scale(dye, (0.24f + 0.76f * focus) * gw_opt_sq(caustic) *
                                                  (0.32f + 0.51f * hit->backlight) * spot));
    float side = gw_opt_sat(0.65f - 0.42f * q.x - 0.22f * y);
    shell = gw_v3_add(shell, gw_v3_scale(glint, edge * (0.12f + 0.61f * side + 0.67f * tip) * (0.29f + 0.96f * pool_light)));
    shell = gw_v3_add(shell, gw_v3_scale(glint, hit->rim * (0.12f + tip * 0.72f) * (0.29f + pool_light + streak)));
    shell = gw_v3_add(shell, gw_v3_scale(GW_OPT_PEARL, hit->rim * (0.3f + 1.17f * tip) * gw_opt_sq(gradient) * pool_light));
    shell = gw_v3_add(shell, gw_v3_scale(GW_OPT_PEARL, (0.04f + 1.33f * tip) * edge * (0.1f + streak)));
    shell = gw_v3_add(shell, gw_v3_scale(glint, tip * tip * (0.22f + 0.64f * side) * (0.22f + pool_light)));
    shell = gw_v3_add(shell, gw_v3_scale(gw_opt_softbox(c, R, p.x), 0.12f * F));
    if (gw_opt_has(c, 1)) {
        gw_v3 r_al = gw_v3_norm(gw_v3_make(R.x, R.y, fabsf(R.z)));
        float key_spec = gw_opt_pow_pos(gw_maxf(0.0f, gw_v3_dot(r_al, c->light_dir)), 24.0f) * 0.52f * c->hi_gain * shimmer;
        shell = gw_v3_add(shell, gw_v3_scale(c->light_col, key_spec));
        gw_v2 puv = {p.x / gw_maxf(1.0f, c->size.x), p.y / gw_maxf(1.0f, c->size.y)};
        shell = gw_v3_add(shell, gw_v3_scale(gw_env_sample(c, R, puv), F * 0.26f * c->env_refl_gain));
    }
    shell = gw_v3_add(shell, gw_v3_scale(GW_OPT_PEARL,
                                         gw_opt_sq(gw_opt_sq(streak)) * gw_opt_peak(13.0f * (R.y + 0.13f * R.x - 0.08f)) *
                                             spot * band * 1.8f * shimmer));
    shell = gw_v3_add(shell, gw_v3_scale(glint, (0.18f + 0.84f * strip) * (1.0f - escape)));
    gw_v3 seam = gw_v3_add(gw_v3_scale(tint, 0.054f + 0.083f * streak),
                           gw_v3_scale(glint, 0.08f * hit->backlight + 0.17f * hit->rim + 0.83f * hit->cap));
    return gw_v3_scale(gw_v3_mix(seam, shell, hit->separation), lamp);
}

static gw_v3 gw_opt_laminate(const gw_opt_ctx *c, gw_v3 behind, gw_v2 p, int bank, gw_v3 dye) {
    const float index = 1.53f;
    const float critical_cos = sqrtf(1.0f - 1.0f / (index * index));
    float aperture = gw_maxf(0.68f + 0.06f * gw_maxf(0.0f, 5.0f - c->pitch), 0.72f);
    gw_v3 light = {0.0f, 0.0f, 0.0f};
    gw_v3 through = {1.0f, 1.0f, 1.0f};
    float p137z = gw_finite(c->u->params[137][2], 0.0f);
    float depth_mul = p137z == 0.0f ? 1.0f : gw_maxf(0.25f, gw_finite(c->u->params[124][3], 1.0f));
    float bend_mul = p137z == 0.0f ? 1.0f : gw_finite(c->u->params[137][0], 1.0f);
    int ord[3] = {0, 1, 2};
    float f_coord = 0.0f;
    if (c->focus_active) {
        f_coord = gw_opt_focus_screen_x_to_f(c, p.x, NULL);
        float bz[3] = {gw_opt_focus_bank_z(c, 0, f_coord), gw_opt_focus_bank_z(c, 1, f_coord),
                       gw_opt_focus_bank_z(c, 2, f_coord)};
        if (bz[1] > bz[0]) {
            float tz = bz[0];
            bz[0] = bz[1];
            bz[1] = tz;
            int tb = ord[0];
            ord[0] = ord[1];
            ord[1] = tb;
        }
        if (bz[2] > bz[1]) {
            float tz = bz[1];
            bz[1] = bz[2];
            bz[2] = tz;
            int tb = ord[1];
            ord[1] = ord[2];
            ord[2] = tb;
        }
        if (bz[1] > bz[0]) {
            float tz = bz[0];
            bz[0] = bz[1];
            bz[1] = tz;
            int tb = ord[0];
            ord[0] = ord[1];
            ord[1] = tb;
        }
    }
    for (int step_idx = bank; step_idx < 3; ++step_idx) {
        int i = ord[step_idx];
        gw_opt_fin_hit fin;
        if (!gw_opt_find_fin_hit(c, p, i, &fin) || fin.dist <= -aperture) {
            continue;
        }
        gw_v4 a = fin.pose;
        gw_v2 q = fin.q;
        float depth = 1.08f * a.z * depth_mul;
        gw_v3 radii = {a.z, a.y, depth};
        gw_v3 surf = {q.x, q.y, sqrtf(gw_maxf(0.015f, fin.z2))};
        gw_v3 grad = {q.x / radii.x, gw_opt_fin_slope(q.y) / radii.y, surf.z / radii.z};
        grad.y -= grad.x * a.w;
        float coverage = gw_smoothstep(-aperture, aperture, fin.dist) * fin.area;

        gw_v3 N = gw_v3_norm(grad);
        gw_v3 I = {0.0f, 0.0f, -1.0f};
        gw_v3 R = gw_v3_reflect(I, N);
        gw_v3 T = gw_v3_refract(I, N, 1.0f / index);
        gw_v3 V = {(T.x - a.w * T.y) / radii.x, T.y / radii.y, T.z / radii.z};
        float denom = gw_maxf(1e-6f, V.x * V.x + (0.18f + 22.96f * gw_opt_fin_sixth(q.y)) * V.y * V.y + V.z * V.z);
        float path = -2.0f * gw_v3_dot(grad, T) / denom;
        gw_v3 hit = gw_v3_add(surf, gw_v3_scale(V, path));
        gw_v3 rear = {hit.x / radii.x, gw_opt_fin_slope(hit.y) / radii.y, hit.z / radii.z};
        rear.y -= rear.x * a.w;
        rear = gw_v3_norm(rear);
        gw_v3 B = gw_v3_reflect(T, rear);
        gw_v3 ray = gw_v3_refract(T, gw_v3_scale(rear, -1.0f), index);
        float escape = gw_smoothstep(critical_cos, critical_cos + 0.073f, gw_v3_dot(T, rear));
        float r0 = gw_opt_sq((index - 1.0f) / (index + 1.0f));
        float F = gw_lerpf(r0, 1.0f, gw_opt_pow5(1.0f - N.z));
        gw_v3 fl = gw_opt_fin_light(c, &fin, p, i, dye, R, B, F, escape);
        if (c->focus_active) {
            float zn = gw_clampf((gw_opt_focus_bank_z(c, i, f_coord) - c->focus_z_far) /
                                     gw_maxf(1.0f, c->focus_z_near - c->focus_z_far),
                                 0.0f, 1.0f);
            fl = gw_v3_scale(fl, gw_lerpf(1.0f, 0.62f + 0.46f * zn, c->focus_t));
        }
        light = gw_v3_add(light, gw_v3_mul(through, gw_v3_scale(fl, coverage)));

        float pd = path / gw_maxf(1e-5f, depth);
        gw_v3 trans = {exp2f(-(0.84f - 0.42f * dye.x) * pd), exp2f(-(0.84f - 0.42f * dye.y) * pd),
                       exp2f(-(0.84f - 0.42f * dye.z) * pd)};
        float inside = gw_smoothstep(0.0f, 0.9f, fin.dist) * fin.area;
        float outside = 1.0f - gw_smoothstep(-aperture, 0.0f, fin.dist) * fin.area;
        float t_fac = inside * (1.0f - F) * escape * fin.separation;
        through = gw_v3_mul(through, gw_v3_make(outside + trans.x * t_fac, outside + trans.y * t_fac,
                                                outside + trans.z * t_fac));
        float rscale = gw_lerpf(0.35f, 1.0f, fin.detail);
        if (fin.dist > 0.0f) {
            p.x += (path * T.x + ray.x * (1.43f * a.z)) * bend_mul * rscale;
            p.y += (path * T.y + ray.y * (1.43f * a.z)) * bend_mul * rscale;
        }
    }
    return gw_v3_add(light, gw_v3_mul(through, behind));
}

static gw_v3 gw_opt_fins_at_unclipped(const gw_opt_ctx *c, gw_v2 p, gw_v3 bg) {
    float max_y = gw_maxf(c->rule.y, gw_opt_waterline_px(c, p.x) + 0.45f * c->field.w);
    float min_y = c->focus_active ? gw_minf(c->field.y - 1.0f, 0.06f * c->size.y) : (c->field.y - 1.0f);
    if (p.x < 0.0f || p.x > c->size.x || p.y < min_y || p.y > max_y) {
        return bg;
    }
    gw_v3 dye = gw_opt_color_at(c, p.x);
    float x = (p.x - c->lens.x) / gw_maxf(1.0f, c->size.x);
    dye = gw_v3_mix(dye, gw_v3_make(0.19f, 0.54f, 0.49f),
                    0.57f * gw_minf(c->wave_opt.z, 1.0f) * gw_smoothstep(0.0f, 0.06f, x) * gw_opt_bell((x - 0.122f) * 8.0f));
    dye = gw_opt_fin_chroma(dye, c->wave_opt.z);
    float d = (p.y - c->line_y) / gw_maxf(1.0f, c->field.w);
    float sun = gw_opt_peak((x + 0.096f) * 13.0f), cool = gw_opt_peak((x - 0.46f) * 10.0f);
    float glow_g = gw_finite(c->u->params[137][2], 0.0f) == 0.0f ? 1.0f : gw_finite(c->u->params[137][1], 1.0f);
    gw_v3 glow = gw_v3_scale(dye, (0.002f + 0.065f * sun + 0.019f * cool) * gw_opt_bell(d * 7.2f) * glow_g);
    return gw_v3_add(gw_opt_laminate(c, gw_v3_add(bg, glow), p, 0, dye), gw_v3_scale(glow, 0.13f));
}

static gw_v3 gw_opt_fins_at(const gw_opt_ctx *c, gw_v2 p, gw_v3 bg) {
    if (c->surface_mode <= 1e-4f) {
        return gw_opt_fins_at_unclipped(c, p, bg);
    }
    float surf_y = gw_opt_waterline_px(c, p.x);
    float air_mask = gw_lerpf(1.0f, 1.0f - gw_smoothstep(-2.2f, 2.2f, p.y - surf_y), c->surface_mode);
    if (air_mask <= 1e-4f) {
        return bg;
    }
    return gw_v3_mix(bg, gw_opt_fins_at_unclipped(c, p, bg), air_mask);
}

static void gw_opt_lens_trace(gw_v2 q, gw_v3 N, float eta, float ee_ratio, gw_v2 *near_img, gw_v3 *far_ray) {
    gw_v3 I = {0.0f, 0.0f, -1.0f};
    gw_v3 T1 = gw_v3_refract(I, N, 1.0f / eta);
    if (gw_v3_dot(T1, T1) < 1e-6f) {
        T1 = I;
    }
    gw_v3 exit_n = gw_v3_norm(gw_v3_sub(N, gw_v3_scale(T1, 2.0f * gw_v3_dot(N, T1))));
    gw_v3 T2 = gw_v3_refract(T1, gw_v3_scale(exit_n, -1.0f), eta);
    if (gw_v3_dot(T2, T2) < 1e-6f) {
        T2 = T1;
    }
    gw_v3 ray_out = gw_v3_norm(gw_v3_mix(T1, T2, ee_ratio));
    float r = gw_v2_len(q);
    float s = (1.02f + exit_n.z) / gw_maxf(0.42f, -ray_out.z);
    gw_v2 img = {exit_n.x + ray_out.x * s, exit_n.y + ray_out.y * s};
    float fold_t = gw_smoothstep(0.40f, 0.96f, r);
    float rim_k = 0.52f - 0.08f * r * r;
    *near_img = gw_v2_make(gw_lerpf(img.x, q.x * rim_k, fold_t), gw_lerpf(img.y, q.y * rim_k, fold_t));
    *far_ray = ray_out;
}

static gw_v3 gw_opt_lens_shade(const gw_opt_ctx *c, gw_v2 p, gw_v3 bg) {
    float radius = gw_maxf(0.1f, c->lens.z);
    gw_v2 q = {(p.x - c->lens.x) / radius, (p.y - c->lens.y) / radius};
    float r = gw_v2_len(q);
    if (r >= 1.01f) {
        return bg;
    }
    float f_att = 1.0f - 0.35f * r * r;
    gw_v2 qf = {gw_clampf(q.x - c->focal_off.x * f_att, -0.98f, 0.98f),
                gw_clampf(q.y - c->focal_off.y * f_att, -0.98f, 0.98f)};
    float rf2 = gw_minf(0.995f, gw_v2_dot(qf, qf));
    float nz = sqrtf(gw_maxf(0.005f, 1.0f - rf2));
    float fold = 1.0f + 0.12f * gw_smoothstep(0.65f, 0.98f, r);
    gw_v3 N = gw_v3_norm(gw_v3_make(qf.x * fold, qf.y * fold, nz));
    gw_v3 I = {0.0f, 0.0f, -1.0f}, V = {0.0f, 0.0f, 1.0f};
    float held = c->lens.w * gw_finite(c->u->params[67][1], 0.0f);
    gw_v2 tilt = {gw_clampf((gw_finite(c->u->params[66][0], 0.0f) - c->lens.x) / radius, -1.0f, 1.0f),
                  gw_clampf((gw_finite(c->u->params[66][1], 0.0f) - c->lens.y) / radius, -1.0f, 1.0f)};
    float hover = gw_finite(c->u->params[66][2], 0.0f) == 12.0f
                      ? gw_finite(c->u->params[67][0], 0.0f) * gw_opt_bell(gw_v2_len(tilt) * 1.32f)
                      : 0.0f;
    float mag_gain = gw_minf(1.22f, gw_finite(c->u->params[65][3], 1.0f) * (0.79f + 0.105f * held));
    gw_v2 lens_uv = {c->lens.x / gw_maxf(1.0f, c->size.x), c->lens.y / gw_maxf(1.0f, c->size.y)};
    float env_mix = gw_lerpf(0.32f + 0.42f * c->parallax, 0.56f, c->focus_t);
    float env_gain = gw_lerpf(0.62f, 0.88f, c->focus_t);
    gw_v3 refracted;
    if (gw_opt_has(c, 16)) {
        gw_v2 img_g;
        gw_v3 far_g;
        gw_opt_lens_trace(q, N, gw_clampf(c->ior, 1.01f, 2.0f), c->ee_ratio, &img_g, &far_g);
        gw_v2 pt_g = {c->lens.x + radius * gw_lerpf(q.x, img_g.x, mag_gain),
                      c->lens.y + radius * gw_lerpf(q.y, img_g.y, mag_gain)};
        gw_v3 env_g = gw_env_sample(c, gw_v3_norm(gw_v3_make(far_g.x, far_g.y, -gw_maxf(0.15f, fabsf(far_g.z)))), lens_uv);
        gw_v3 behind_g = gw_v3_mix(gw_opt_ink(c, pt_g), gw_v3_scale(env_g, env_gain), env_mix);
        gw_v3 base_g = gw_opt_fins_at(c, pt_g, behind_g);
        if (c->dispersion > 1e-3f) {
            float d_eta = c->dispersion * 0.065f;
            gw_v2 img_r, img_b;
            gw_v3 far_r, far_b;
            gw_opt_lens_trace(q, N, gw_clampf(c->ior - d_eta, 1.01f, 2.0f), c->ee_ratio, &img_r, &far_r);
            gw_opt_lens_trace(q, N, gw_clampf(c->ior + d_eta, 1.01f, 2.0f), c->ee_ratio, &img_b, &far_b);
            gw_v2 pt_r = {c->lens.x + radius * gw_lerpf(q.x, img_r.x, mag_gain),
                          c->lens.y + radius * gw_lerpf(q.y, img_r.y, mag_gain)};
            gw_v2 pt_b = {c->lens.x + radius * gw_lerpf(q.x, img_b.x, mag_gain),
                          c->lens.y + radius * gw_lerpf(q.y, img_b.y, mag_gain)};
            gw_v3 env_r = gw_env_sample(c, gw_v3_norm(gw_v3_make(far_r.x, far_r.y, -gw_maxf(0.15f, fabsf(far_r.z)))), lens_uv);
            gw_v3 env_b = gw_env_sample(c, gw_v3_norm(gw_v3_make(far_b.x, far_b.y, -gw_maxf(0.15f, fabsf(far_b.z)))), lens_uv);
            gw_v3 base_r = gw_opt_fins_at(c, pt_r, gw_v3_mix(gw_opt_ink(c, pt_r), gw_v3_scale(env_r, env_gain), env_mix));
            gw_v3 base_b = gw_opt_fins_at(c, pt_b, gw_v3_mix(gw_opt_ink(c, pt_b), gw_v3_scale(env_b, env_gain), env_mix));
            refracted = gw_v3_make(base_r.x, base_g.y, base_b.z);
        } else {
            refracted = base_g;
        }
    } else {
        gw_v3 env0 = gw_env_sample(c, gw_v3_make(0.0f, 0.0f, -1.0f), lens_uv);
        refracted = gw_opt_fins_at(c, p, gw_v3_mix(gw_opt_ink(c, p), gw_v3_scale(env0, 0.52f), 0.25f + 0.30f * c->parallax));
    }
    float r0 = gw_opt_sq((c->ior - 1.0f) / (c->ior + 1.0f));
    float F = r0 + (1.0f - r0) * gw_opt_pow5(1.0f - nz);
    gw_v3 transmitted = gw_v3_scale(gw_v3_mul(refracted, c->tint_col), (1.0f - F) * c->transmit_gain);
    gw_v3 reflected_env = {0.0f, 0.0f, 0.0f};
    gw_v3 spec_hi = {0.0f, 0.0f, 0.0f};
    if (gw_opt_has(c, 1)) {
        gw_v3 R = gw_v3_reflect(I, N);
        float t_mul = 0.08f * hover + 0.14f * held;
        gw_v3 env_dir_r = gw_v3_norm(gw_v3_make(R.x + tilt.x * t_mul, R.y + tilt.y * t_mul, -gw_maxf(0.15f, fabsf(R.z))));
        reflected_env = gw_v3_scale(gw_env_sample(c, env_dir_r, lens_uv), c->env_refl_gain);
        gw_v3 H = gw_v3_norm(gw_v3_add(c->light_dir, V));
        float ndh = gw_maxf(0.0f, gw_v3_dot(N, H));
        float sp = (gw_opt_pow_pos(ndh, gw_lerpf(72.0f, 112.0f, c->focus_t)) * gw_lerpf(1.25f, 0.82f, c->focus_t) +
                    gw_opt_pow_pos(ndh, gw_lerpf(16.0f, 28.0f, c->focus_t)) * gw_lerpf(0.22f, 0.10f, c->focus_t)) *
                   c->hi_gain;
        float qdl = q.x * c->light_dir.x + q.y * c->light_dir.y;
        float rim_catch = gw_opt_peak((r - 0.96f) * 52.0f) * gw_smoothstep(-0.15f, 0.85f, qdl) * c->hi_gain * 0.45f;
        spec_hi = gw_v3_scale(c->light_col, sp + rim_catch);
    }
    float ring = gw_opt_peak((r - 0.966f) * 84.0f);
    float halo = gw_opt_peak((r - 0.855f) * 20.0f);
    gw_v3 rim_col = gw_opt_has(c, 1) ? gw_v3_mix(c->light_col, gw_opt_color_at(c, p.x), 0.5f) : gw_opt_color_at(c, p.x);
    float upper_dome = 0.65f + 0.55f * (1.0f - gw_smoothstep(-0.85f, 0.25f, q.y));
    gw_v3 glass = gw_v3_add(gw_v3_add(transmitted, gw_v3_scale(reflected_env, (F * 1.05f + 0.12f) * upper_dome)), spec_hi);
    glass = gw_v3_add(glass, gw_v3_scale(rim_col, (0.24f * ring + 0.012f * halo) * (0.35f + 0.65f * c->env_refl_gain)));
    gw_v2 qt = {q.x - tilt.x, q.y - tilt.y};
    glass = gw_v3_add(glass, gw_v3_scale(GW_OPT_PEARL, (hover + 0.8f * held) * ring * gw_opt_bell(2.8f * gw_v2_len(qt))));
    glass = gw_v3_scale(glass, 0.78f + 0.22f * gw_smoothstep(0.70f, 0.86f, r) + 0.20f * gw_opt_bell(r * 0.95f));
    glass = gw_v3_add(glass, gw_v3_scale(GW_OPT_PEARL, gw_opt_peak((r - 0.995f) * 110.0f) * (0.08f + 0.20f * fabsf(q.y))));
    float a = gw_smoothstep(-1.0f, 1.0f, (1.0f - r) * radius);
    return gw_v3_mix(bg, glass, a);
}

static float gw_opt_projected_fold(const gw_opt_ctx *c, gw_v3 hit, gw_v3 L, float spread, int table) {
    L = gw_v3_norm(L);
    float h = gw_v3_dot(hit, L);
    float focus = gw_finite(c->u->params[table][2], 1.0f);
    float radial = gw_v3_len(gw_v3_cross(hit, L));
    if (h < 0.975f || h > focus + 0.35f || radial > 0.52f || focus <= 0.991f) {
        return 0.0f;
    }
    float at = 19.0f * sqrtf(gw_opt_sat((focus - h) / (focus - 0.99f)));
    int j = (int)at;
    if (j > 18) {
        j = 18;
    }
    float t = at - (float)j;
    gw_v4 a = gw_opt_p4(c->u, table + j), b = gw_opt_p4(c->u, table + j + 1);
    float radius = gw_lerpf(a.x, b.x, t * t * (3.0f - 2.0f * t)) + t * (1.0f - t) * ((1.0f - t) * a.w - t * b.w);
    float flux = gw_lerpf(a.y, b.y, t);
    float x = radius - radial;
    float area = (sqrtf(gw_maxf(0.0f, x + spread)) - sqrtf(gw_maxf(0.0f, x - spread))) / gw_maxf(1e-5f, spread);
    float fold = flux * area / gw_maxf(0.028f, radial);
    float core = gw_opt_bell(radial / gw_maxf(0.018f, spread * 2.0f)) * gw_opt_peak(5.4f * (focus - h)) * 7.4f;
    return gw_minf(27.0f, L.y * (fold + core)) * gw_smoothstep(0.975f, 1.0f, h) *
           (1.0f - gw_smoothstep(focus + 0.04f, focus + 0.35f, h));
}

static float gw_opt_pool_flux(const gw_opt_ctx *c, gw_v2 ground, float phase, int table, float width) {
    float rho = gw_v2_len(ground);
    if (rho >= 2.4f || rho < 0.24f) {
        return 0.0f;
    }
    gw_v2 q = ground;
    float h = 0.038f * sinf(9.0f * q.x - 4.0f * q.y + phase) + 0.048f * sinf(4.0f * q.x + 4.0f * q.y - phase) +
              0.015f * cosf(21.0f * q.x + 9.0f * q.y - phase * 0.5f);
    float angle = atan2f(q.y, q.x + 0.001f);
    gw_v3 point = {q.x, 1.0f + h, q.y};
    float ca = 0.0f;
    float tilt = 1.12f + 0.13f * cosf(3.0f * angle - 0.24f * phase) + 0.071f * sinf(7.0f * angle + 0.4f * phase);
    for (int j = -2; j <= 2; ++j) {
        float z = angle + (float)j * 0.054f;
        gw_v3 light = {tilt * cosf(z), 1.0f, tilt * sinf(z)};
        ca += gw_opt_projected_fold(c, point, light, width, table);
    }
    float a = sinf(angle * 4.0f + 0.55f * sinf(angle * 11.0f) + 0.12f * phase);
    float lamp = 0.05f + 0.95f * gw_opt_pow5(fabsf(a));
    return 0.008f * ca * lamp;
}

static gw_v2 gw_opt_slope_at(const gw_opt_ctx *c, gw_v2 pos, float footprint, float *focus) {
    gw_v2 slope = {0.0f, 0.0f};
    float curv = 0.0f;
    for (int i = 72; i < 120; ++i) {
        gw_v4 m = gw_opt_p4(c->u, i);
        float klen = sqrtf(m.x * m.x + m.y * m.y);
        float span = klen * footprint;
        if (span >= 3.2f) {
            break;
        }
        float phase = m.x * pos.x + m.y * pos.y + m.z;
        float amp = m.w * (1.0f - gw_smoothstep(1.0f, 3.2f, span));
        float ac = amp * cosf(phase);
        slope.x += m.x * ac;
        slope.y += m.y * ac;
        curv += (m.x * m.x + m.y * m.y) * amp * sinf(phase);
    }
    *focus = curv;
    return slope;
}

static gw_v2 gw_opt_wake(gw_v2 d, float age) {
    float r = gw_v2_len(d);
    float width = 0.043f + 0.04f * age;
    float dist = r - 0.55f * age;
    float pulse = gw_opt_bell(dist / width) * expf(-1.65f * age) * gw_smoothstep(0.0f, 0.07f, age);
    float mag = pulse * 0.074f * sinf(dist / (0.011f + 0.002f * age)) / gw_maxf(0.01f, r);
    return gw_v2_make(d.x * mag, d.y * mag);
}

static gw_v3 gw_opt_reflected_bank(const gw_opt_ctx *c, gw_v2 p, float width) {
    float count = (float)c->fin_count;
    float rho_p = gw_smoothstep(0.65f, 1.8f, c->pitch);
    float u_pos = c->focus_active ? gw_opt_focus_screen_x_to_f(c, p.x, NULL) : gw_clampf(p.x / gw_maxf(1.0f, c->size.x), 0.0f, 1.0f);
    float j = gw_clampf(u_pos * 190.0f - 0.5f, 0.0f, 188.999f);
    int i = (int)j;
    float frac = j - (float)i;
    gw_v3 dye = gw_opt_fin_chroma(gw_opt_color_at(c, p.x), c->wave_opt.z);
    gw_v3 light = {0.0f, 0.0f, 0.0f};
    float body_gain = gw_lerpf(0.68f, 1.0f, gw_clampf(c->wave_opt.x, 0.25f, 1.0f));
    float inv_w = 1.0f / gw_maxf(1.0f, c->size.x);
    for (int b = 2; b >= 0; --b) {
        gw_v4 fa = gw_opt_fin_at(c->u, b, i);
        gw_v4 fb = gw_opt_fin_at(c->u, b, i + 1);
        gw_v4 a = {gw_lerpf(fa.x, fb.x, frac), gw_lerpf(fa.y, fb.y, frac), gw_lerpf(fa.z, fb.z, frac),
                   gw_lerpf(fa.w, fb.w, frac)};
        float radial = fabsf(p.y - a.x);
        float band = 1.0f - gw_smoothstep(-width, width, radial - a.y);
        float cap = gw_opt_bell((radial - a.y) / gw_maxf(1e-4f, width));
        float cut = (u_pos * count - 0.5f) - a.w * (p.y - a.x) * count * inv_w;
        float side = 0.5f + 0.5f * rho_p * cosf(cut * 6.2831853f);
        float focus = gw_opt_bell((p.x - c->lens.x + c->size.x * 0.21f) * 12.0f * inv_w);
        float g = 0.22f + 0.56f * gw_opt_sq(sinf(16.0f * p.x * inv_w + 2.1f * (float)b + 0.16f * c->clock_time)) + focus;
        float key = 0.06f + 0.39f * cap + 0.14f * band * side;
        gw_v3 glass = gw_v3_scale(gw_v3_mix(dye, GW_OPT_PEARL, 0.16f * cap), key * g * body_gain);
        light = gw_v3_add(gw_v3_scale(light, 1.0f - 0.52f * band), gw_v3_scale(glass, gw_lerpf(0.44f, 1.0f, band)));
    }
    return light;
}

static gw_v3 gw_opt_reflected_floor(const gw_opt_ctx *c, gw_v2 p, gw_v3 bg) {
    float f = gw_maxf(1.0f, c->field.w);
    float sm = c->surface_mode;
    float surf_y = gw_opt_waterline_px(c, p.x);
    float water_start_y = gw_lerpf(c->base_water_y - 0.14f * f, surf_y, sm);
    float depth = (p.y - water_start_y) / f;
    float footer_y = c->footer_y > 1.0f ? c->footer_y : c->size.y;
    if (depth < -0.08f || p.y > footer_y + f * 0.22f) {
        return bg;
    }
    float foot_cut = c->footer_y > 1.0f ? (1.0f - gw_smoothstep(-0.05f, 0.22f, (p.y - footer_y) / f)) : 1.0f;
    float open_obs = gw_smoothstep(-0.06f, 0.06f, depth);
    float open_wat = gw_smoothstep(-2.2f, 2.2f, p.y - surf_y);
    float open = gw_lerpf(open_obs, open_wat, sm) * foot_cut;
    gw_v2 orb = {c->play_box.x + 0.5f * c->play_box.z, c->play_box.y + 0.5f * c->play_box.w};
    float R = c->play_box.z * 0.5f;
    gw_v3 meniscus_add = {0.0f, 0.0f, 0.0f};
    if (sm > 1e-4f && c->meniscus > 1e-4f) {
        float men_dist = fabsf(p.y - surf_y) / gw_maxf(1.5f, 3.0f * c->unit_px);
        float men_line = gw_opt_bell(men_dist) * sm * c->meniscus * foot_cut;
        float lens_prox = gw_opt_bell((p.x - c->lens.x) / gw_maxf(8.0f, 1.15f * c->lens.z));
        float orb_prox = R > 1.0f ? gw_opt_bell((p.x - orb.x) / gw_maxf(8.0f, 1.25f * R)) : 0.0f;
        gw_v3 men_col = gw_opt_has(c, 1) ? gw_v3_mix(GW_OPT_PEARL, c->light_col, 0.5f) : GW_OPT_PEARL;
        meniscus_add = gw_v3_scale(men_col,
                                   men_line * (gw_lerpf(0.22f, 0.025f, c->focus_t) +
                                               gw_lerpf(0.34f, 0.44f, c->focus_t) * lens_prox + 0.26f * orb_prox));
    }
    if (open <= 1e-4f) {
        return gw_v3_add(bg, meniscus_add);
    }
    float rise = gw_clampf(depth + 0.37f, 0.23f, 2.0f);
    float dx = (p.x - c->size.x * 0.5f) / f;
    float z = 1.68f / rise;
    gw_v2 pos = {dx * z * 0.25f, z};
    float footprint = z / (rise * f);
    float curve = 0.0f;
    gw_v2 grad = gw_opt_slope_at(c, pos, gw_maxf(0.009f, footprint * 2.0f), &curve);
    float contact = orb.y + 0.92f * R;
    float orb_z = 1.68f / gw_maxf(0.23f, (contact - water_start_y) / f + 0.37f);
    float orb_x = (orb.x - 0.5f * c->size.x) * orb_z / (4.0f * f);
    float age = gw_finite(c->u->params[67][3], 100.0f);
    if (age < 3.0f) {
        gw_v2 wk = gw_opt_wake(gw_v2_make(pos.x - orb_x, pos.y - orb_z), age);
        grad.x += wk.x;
        grad.y += wk.y;
    }
    float level = gw_finite(c->u->params[64][0], 1.0f);
    float rscale = level * gw_lerpf(0.22f, 0.52f, sm);
    grad.x *= rscale;
    grad.y *= rscale;
    gw_v3 N = gw_v3_norm(gw_v3_make(-grad.x, 1.0f, -grad.y));
    gw_v3 incident = gw_v3_norm(gw_v3_make(pos.x, -0.42f, pos.y));
    gw_v3 reflected = gw_v3_reflect(incident, N);
    float fresnel = 0.021f + 0.979f * gw_opt_pow5(1.0f - gw_opt_sat(-gw_v3_dot(incident, N)));
    const float wall = 1.68f / 0.37f;
    float ray_t = (wall - z) / gw_maxf(0.32f, reflected.z);
    float ruv_x = pos.x + reflected.x * ray_t;
    float ruv_y = -0.42f + reflected.y * ray_t;
    gw_v2 sample_pt = {c->size.x * 0.5f + ruv_x * (4.0f * f / wall),
                       water_start_y - 0.37f * f - ruv_y * (4.0f * f / wall)};
    float beam_filter = gw_smoothstep(0.65f, 1.8f, c->pitch);
    gw_v3 hue = gw_opt_fin_chroma(gw_opt_color_at(c, sample_pt.x), c->wave_opt.z);
    float refl = gw_finite(c->u->params[64][1], 1.0f);
    float rel_y = gw_maxf(0.0f, p.y - surf_y);
    float water_span = gw_maxf(0.12f * c->size.y, footer_y - c->base_water_y);
    float v_norm = gw_clampf(rel_y / water_span, 0.0f, 1.0f);
    float local_depth = c->water_depth * (0.12f + 1.85f * v_norm);
    gw_v3 under_water = gw_v3_scale(bg, 0.14f);
    if (sm > 1e-4f && gw_opt_has(c, 4)) {
        gw_v3 refr_w = gw_v3_refract(incident, N, 1.0f / 1.333f);
        float bend_px = c->submerge_refract * (14.0f + 52.0f * v_norm) * c->unit_px;
        gw_v2 sub_pt = {p.x + (grad.x * 2.6f + (refr_w.x - incident.x) * 4.2f) * bend_px,
                        surf_y + rel_y * gw_lerpf(1.0f, 0.72f, gw_opt_sat(c->submerge_refract * 0.5f)) +
                            grad.y * bend_px * 1.25f};
        gw_v3 sub_fins = gw_opt_fins_at_unclipped(c, sub_pt, gw_v3_make(0.0f, 0.0f, 0.0f));
        gw_v3 beer = {expf(-c->absorb.x * local_depth), expf(-c->absorb.y * local_depth),
                      expf(-c->absorb.z * local_depth)};
        gw_v3 sc_lo = gw_v3_mix(gw_v3_make(0.004f, 0.024f, 0.038f), gw_v3_make(0.0014f, 0.0065f, 0.011f), c->focus_t);
        gw_v3 sc_hi = gw_v3_mix(gw_v3_make(0.014f, 0.062f, 0.088f), gw_v3_make(0.0035f, 0.015f, 0.024f), c->focus_t);
        gw_v3 scatter_col = gw_v3_scale(gw_v3_mix(sc_lo, sc_hi, gw_opt_sat(c->scatter * 0.5f)), c->scatter);
        float sub_gain = gw_lerpf(1.32f, 1.58f, c->focus_t);
        under_water = gw_v3_make(sub_fins.x * sub_gain * beer.x + scatter_col.x * (1.0f - beer.x),
                                 sub_fins.y * sub_gain * beer.y + scatter_col.y * (1.0f - beer.y),
                                 sub_fins.z * sub_gain * beer.z + scatter_col.z * (1.0f - beer.z));
    }
    gw_v3 obs_base = gw_v3_mix(bg, gw_v3_make(0.001f, 0.0025f, 0.005f), 0.92f);
    gw_v3 surface = gw_v3_mix(obs_base, gw_v3_scale(under_water, 1.0f - fresnel * 0.45f), sm);
    float dist = gw_maxf(0.0f, depth);
    gw_v3 sheen = gw_v3_scale(gw_opt_ink(c, sample_pt), 0.42f);
    if (depth < 0.95f) {
        gw_v3 refl_fins = gw_opt_reflected_bank(c, sample_pt, (0.014f + 0.075f * dist) * f);
        if (dist < 0.135f) {
            refl_fins = gw_v3_mix(gw_opt_fins_at_unclipped(c, sample_pt, gw_v3_make(0.0f, 0.0f, 0.0f)), refl_fins,
                                  gw_smoothstep(0.012f, 0.135f, dist));
        }
        sheen = gw_v3_add(sheen, gw_v3_scale(refl_fins, expf(-dist * 3.9f) * 1.03f * (1.0f - gw_smoothstep(0.58f, 0.95f, depth))));
        gw_v2 lq = {(sample_pt.x - c->lens.x) / gw_maxf(1.0f, c->lens.z),
                    (sample_pt.y - c->lens.y) / gw_maxf(1.0f, c->lens.z)};
        float lr = gw_v2_len(lq);
        float lf = (1.0f - gw_smoothstep(0.41f, 0.87f, depth)) *
                   (0.48f * gw_opt_peak(34.0f * (lr - 0.98f)) + 0.12f * gw_opt_peak(lq.x * 15.0f) * gw_opt_bell(lr));
        sheen = gw_v3_add(sheen, gw_v3_scale(gw_v3_mix(GW_OPT_COPPER, GW_OPT_ICE, gw_opt_sat(lq.x + 0.5f)), lf));
    }
    gw_v2 uv = {p.x / gw_maxf(1.0f, c->size.x), p.y / gw_maxf(1.0f, c->size.y)};
    if (gw_opt_has(c, 1)) {
        gw_v3 env_dir = gw_v3_norm(gw_v3_make(reflected.x, -gw_maxf(0.02f, reflected.y), gw_maxf(0.15f, reflected.z)));
        gw_v3 env_refl = gw_env_sample(c, env_dir, gw_v2_make(uv.x, c->horizon_y));
        float env_g_w = gw_lerpf(0.38f, gw_lerpf(0.44f, 0.28f, c->focus_t), sm) * c->env_refl_gain *
                        (0.35f + 0.65f * fresnel) * (1.0f - 0.42f * v_norm);
        sheen = gw_v3_add(sheen, gw_v3_scale(env_refl, env_g_w));
    }
    surface = gw_v3_add(surface, gw_v3_scale(sheen, refl * (0.24f + fresnel * 0.66f)));
    if (gw_opt_has(c, 1)) {
        gw_v3 L = c->light_dir;
        gw_v3 Lw = gw_v3_norm(gw_v3_make(L.x, gw_maxf(0.08f, -L.y * 0.65f + L.z * 0.35f),
                                         gw_maxf(0.15f, L.z * 0.75f - L.y * 0.25f)));
        float rdl = gw_maxf(0.0f, gw_v3_dot(gw_v3_norm(reflected), Lw));
        float g_exp = gw_lerpf(64.0f, gw_lerpf(26.0f, 42.0f, c->focus_t), sm);
        float g_broad = gw_lerpf(12.0f, gw_lerpf(6.0f, 18.0f, c->focus_t), sm);
        float glint = (gw_opt_pow_pos(rdl, g_exp) * gw_lerpf(1.10f, 0.78f, c->focus_t) +
                       gw_opt_pow_pos(rdl, g_broad) * gw_lerpf(0.22f, 0.06f, c->focus_t)) *
                      c->hi_gain;
        surface = gw_v3_add(surface, gw_v3_scale(c->light_col, glint * refl * (0.25f + 0.75f * fresnel)));
    }
    float lens_base_y = c->focus_active ? c->lens.y : c->line_y;
    if (c->lens.z > 1.0f) {
        float lcy = gw_maxf(water_start_y + 4.0f * c->unit_px, lens_base_y + 0.90f * c->lens.z);
        gw_v2 lf = {(p.x - c->lens.x) / gw_maxf(1.0f, c->lens.z), (p.y - lcy) / gw_maxf(1.0f, c->lens.z)};
        gw_v2 lq = {lf.x + grad.x * 2.2f, lf.y * 3.2f + grad.y * 2.2f};
        float lrho = gw_v2_len(lq);
        if (lrho < 2.2f) {
            float c_shad = gw_opt_bell(lrho * 1.45f) * gw_lerpf(0.42f, 0.24f, sm);
            surface = gw_v3_scale(surface, 1.0f - c_shad);
            gw_v3 pcol = gw_opt_color_at(c, c->lens.x);
            if (gw_opt_has(c, 1)) {
                gw_v3 pe = gw_env_sample(c, gw_v3_norm(gw_v3_make(lq.x * 0.3f, -0.45f, -0.8f)),
                                         gw_v2_make(c->lens.x / gw_maxf(1.0f, c->size.x), c->horizon_y));
                pcol = gw_v3_mix(pcol, pe, 0.45f);
            }
            float pg = (gw_opt_bell(lrho * 2.2f) * 0.48f + gw_opt_peak((lrho - 0.78f) * 18.0f) * 0.22f) * refl *
                       (1.0f - gw_smoothstep(1.4f, 2.2f, lrho));
            surface = gw_v3_add(surface, gw_v3_scale(pcol, pg));
            if (c->focus_active) {
                float rs = sinf(lrho * 17.0f - c->clock_time * 2.1f);
                float rip_ring = rs * rs * gw_opt_bell(lrho * 0.95f) * c->focus_t;
                float streak = gw_opt_bell(lq.x * 3.4f) * expf(-gw_maxf(0.0f, lq.y) * 0.85f) * c->focus_t;
                surface = gw_v3_add(surface, gw_v3_scale(gw_v3_mix(GW_OPT_PEARL, pcol, 0.52f),
                                                         (rip_ring * 0.48f + streak * 0.36f) * refl));
            }
        }
    }
    float eff_caustic = gw_opt_has(c, 8)
                            ? (gw_finite(c->u->params[64][2], 1.0f) * c->caustic_gain *
                               gw_opt_caustic_band_mask(uv.y, c->caustic_min, c->caustic_max))
                            : 0.0f;
    float spread = gw_clampf(1.0f + curve * 0.26f * level, 0.06f, 2.6f);
    if (eff_caustic > 1e-5f) {
        float x = (p.x + grad.x * 55.0f * c->unit_px) / gw_maxf(1.0f, c->size.x);
        float x_fin = c->focus_active ? gw_opt_focus_screen_x_to_f(c, x * c->size.x, NULL) : x;
        float dy = depth + grad.y * 0.62f;
        float beam = 0.0f, spark = 0.0f;
        float sp_inv = 1.0f / gw_maxf(0.25f, c->caustic_spread);
        float fcount_f = (float)c->fin_count;
        if (depth < 0.65f) {
            for (int i = 0; i < 3; ++i) {
                float j = x_fin * 190.0f - 0.5f;
                int a = (int)floorf(j);
                if (a < 0) {
                    a = 0;
                } else if (a > 188) {
                    a = 188;
                }
                float fr = gw_opt_sat(j - (float)a);
                gw_v4 f0 = gw_opt_fin_at(c->u, i, a), f1 = gw_opt_fin_at(c->u, i, a + 1);
                gw_v4 fin = {gw_lerpf(f0.x, f1.x, fr), gw_lerpf(f0.y, f1.y, fr), gw_lerpf(f0.z, f1.z, fr),
                             gw_lerpf(f0.w, f1.w, fr)};
                float slp = 0.23f * fin.w + 0.83f * (fin.x + fin.y - c->line_y) / f;
                float ray = dy - 0.39f * slp - 0.046f * sinf(43.0f * x + 0.51f * (float)i + c->clock_time);
                float ca = gw_opt_peak(115.0f * sp_inv * ray) + 0.12f * gw_opt_peak(36.0f * sp_inv * ray);
                float mask = sinf(41.0f * x - 7.0f * depth + c->clock_time + 0.6f * (float)i);
                float m4 = gw_opt_sq(gw_opt_sq(mask));
                spark += ca * (0.09f + 1.8f * m4);
                float foc = gw_opt_fract(x_fin * fcount_f - 0.5f +
                                         dy * ((x - 0.5f) * c->size.x * 0.018f + fin.w * 22.0f) + grad.y * 1.7f);
                beam += gw_lerpf(0.28f, gw_opt_peak((foc - 0.52f) * 17.0f * sp_inv), beam_filter) * m4 *
                        gw_opt_bell((dy - slp * 0.27f) * 12.0f);
            }
        }
        float sh_s = gw_maxf(0.0f, sinf(24.0f * x + sinf(13.0f * x + c->clock_time)));
        float shaft = gw_opt_sq(gw_opt_sq(sh_s));
        float band = gw_opt_bell(depth * 4.2f);
        surface = gw_v3_add(surface, gw_v3_scale(hue, (spark * (0.09f + 0.95f * shaft) * band + 0.41f * beam + 0.016f * band) *
                                                          spread * eff_caustic));
        gw_v2 plane = {(p.x - c->lens.x) / gw_maxf(1.0f, c->lens.z),
                       ((p.y - (lens_base_y + 0.94f * c->lens.z)) / gw_maxf(1.0f, c->lens.z)) * 3.9f};
        if (gw_opt_has(c, 1)) {
            plane.x -= c->light_dir.x * 0.45f;
        }
        plane.x += grad.x * 3.0f;
        plane.y += grad.y * 3.0f;
        if (fabsf(plane.x) < 2.4f) {
            gw_v3 llight = gw_v3_mix(GW_OPT_COPPER, GW_OPT_ICE, gw_opt_sat(0.28f + 0.16f * plane.x));
            if (gw_finite(c->u->params[137][2], 0.0f) > 0.0f) {
                llight = gw_v3_mix(llight, gw_opt_color_at(c, p.x), 0.4f);
            }
            float pf = gw_opt_pool_flux(c, plane, c->clock_time, 24,
                                        (0.013f + 1.15f / gw_maxf(3.0f, c->lens.z)) * gw_maxf(0.25f, c->caustic_spread));
            surface = gw_v3_add(surface, gw_v3_scale(llight, pf * eff_caustic));
        }
        if (sm > 1e-4f) {
            float sp = gw_maxf(0.25f, c->caustic_spread);
            gw_v2 cp = {pos.x * (1.85f / sp) + grad.x * (5.5f * sp), pos.y * (1.85f / sp) + grad.y * (5.5f * sp)};
            gw_v2 ww = {cp.x + 0.38f * sinf(cp.y * 2.1f + c->clock_time * 0.9f + 0.4f * cp.x),
                        cp.y + 0.38f * cosf(cp.x * 1.9f - c->clock_time * 1.1f - 0.3f * cp.y)};
            float ca = sinf(ww.x * 2.7f + ww.y * 1.1f + c->clock_time * 0.85f + 0.6f * sinf(ww.y * 3.4f - c->clock_time * 0.6f));
            float cb = sinf(-ww.x * 1.3f + ww.y * 3.1f - c->clock_time * 1.05f + 0.6f * cosf(ww.x * 2.9f + c->clock_time * 0.7f));
            float cv = sinf(ww.x * 2.1f - ww.y * 2.5f + c->clock_time * 0.65f + 0.5f * sinf((ww.x + ww.y) * 2.2f - c->clock_time * 0.8f));
            float f1 = gw_opt_peak(3.4f * (ca + cb));
            float f2 = gw_opt_peak(3.8f * (cb - cv));
            float f3 = gw_opt_peak(3.2f * (ca + cv));
            float fil = (f1 * f2 + f2 * f3 + f3 * f1) * 0.85f + 0.22f * gw_opt_sq(f1);
            float w_focus = 0.45f + 0.95f * gw_opt_sat(0.35f + curve * 0.32f);
            float depth_atten = expf(-v_norm * 1.25f);
            gw_v3 ccol = gw_v3_mix(hue, c->light_col, 0.52f);
            if (gw_opt_has(c, 4)) {
                ccol = gw_v3_mul(ccol, gw_v3_make(expf(-c->absorb.x * local_depth * 0.45f),
                                                  expf(-c->absorb.y * local_depth * 0.45f),
                                                  expf(-c->absorb.z * local_depth * 0.45f)));
            }
            surface = gw_v3_add(surface, gw_v3_scale(ccol, fil * w_focus * depth_atten * gw_lerpf(0.42f, 0.82f, c->focus_t) * sm * eff_caustic));
        }
    }
    gw_v2 floor_pos = {(p.x - orb.x) / gw_maxf(R, 1.0f), (p.y - contact) / gw_maxf(R, 1.0f)};
    gw_v2 q = {floor_pos.x + grad.x * 3.8f, floor_pos.y * 3.35f + grad.y * 3.8f + gw_finite(c->u->params[67][2], 0.0f) * 0.17f};
    float rho = gw_v2_len(q);
    if (rho < 3.6f && gw_finite(c->u->params[22][0], 0.0f) > 0.5f && R > 1.0f) {
        float finish = gw_finite(c->u->params[136][3], 0.0f);
        float press = gw_finite(c->u->params[67][2], 0.0f);
        gw_v2 mirror_ray = {floor_pos.x + grad.x * 2.2f, floor_pos.y - 1.0f + grad.y * 2.2f};
        float mirror = gw_v2_len(mirror_ray);
        float fade = gw_smoothstep(-0.09f, 0.12f, floor_pos.y) * (1.0f - gw_smoothstep(0.12f, 0.52f, floor_pos.y));
        float light = gw_finite(c->u->params[137][2], 0.0f) > 0.0f ? gw_finite(c->u->params[122][3], 1.0f) : 1.0f;
        if (finish >= 0.5f && finish < 2.5f) {
            bool metal = finish < 1.5f;
            gw_v3 base = metal ? gw_v3_make(0.63f, 0.68f, 0.76f) : gw_v3_make(1.0f, 0.89f, 0.71f);
            float width = metal ? 0.041f : 0.088f;
            float glint = gw_opt_peak((mirror - 0.96f) / width) + 0.24f * gw_opt_peak((mirror - 0.79f) * 29.0f);
            gw_v3 ray = gw_v3_norm(gw_v3_make(mirror_ray.x, mirror_ray.y, 0.32f + 0.15f * press));
            gw_v3 reflection = gw_v3_add(gw_v3_scale(base, 0.16f * gw_opt_bell(mirror * 1.35f) + 0.39f * glint),
                                         gw_v3_scale(gw_opt_softbox(c, ray, p.x), (0.11f + 0.36f * glint) * (metal ? 0.45f : 0.20f)));
            surface = gw_v3_scale(surface, 1.0f - 0.58f * gw_opt_bell(rho * 0.84f));
            surface = gw_v3_add(surface, gw_v3_scale(reflection, refl * fade * light * (1.0f - gw_smoothstep(1.04f, 1.35f, mirror))));
        } else {
            bool gem = finish >= 2.5f;
            gw_v3 dye = gem ? gw_v3_mix(gw_v3_make(0.48f, 0.10f, 0.98f), gw_v3_make(1.0f, 0.54f, 0.11f),
                                        0.47f * gw_opt_sat(0.42f + 0.58f * q.x))
                            : gw_v3_make(1.0f, 0.208f, 0.012f);
            gw_v3 image = gw_v3_add(gw_v3_scale(dye, gw_opt_bell(mirror * 1.5f)),
                                    gw_v3_scale(gw_v3_mix(dye, GW_OPT_PEARL, 0.33f),
                                                0.67f * gw_opt_peak((mirror - 1.0f) * 41.0f) + 0.19f * gw_opt_bell(rho * 1.76f)));
            float gain = gem ? 0.36f : gw_finite(c->u->params[65][0], 1.0f);
            gw_v3 aureole = {0.0f, 0.0f, 0.0f};
            if (eff_caustic > 1e-5f) {
                float angle = atan2f(q.y, q.x + 0.00001f);
                float vv = rho + 0.09f * sinf(3.0f * angle + 0.2f * c->clock_time + rho) +
                           0.13f * cosf(7.0f * angle - 1.4f * rho) + 0.056f * sinf(13.0f * angle + 0.34f * c->clock_time) +
                           0.08f * press;
                float arc = gw_opt_peak((vv - 1.54f) * 30.0f) + 0.52f * gw_opt_peak((vv - 1.07f) * 44.0f) +
                            0.32f * gw_opt_peak((vv - 2.07f) * 28.0f);
                float s3 = fabsf(sinf(angle * 3.0f + rho));
                float s3_2 = s3 * s3;
                float lamp = 0.032f + 1.16f * s3_2 * s3_2 * s3_2;
                if (gem) {
                    lamp *= 0.32f + 1.26f * gw_opt_sq(cosf(14.0f * angle));
                }
                float flux = gw_opt_pool_flux(c, q, c->clock_time, 44,
                                              (0.008f + 0.64f / gw_maxf(3.0f, R)) * gw_maxf(0.25f, c->caustic_spread));
                aureole = gw_v3_scale(dye, flux + arc * lamp * spread + 0.069f * gw_opt_bell(rho * 0.77f));
            }
            gw_v3 comb = gw_v3_add(gw_v3_scale(aureole, eff_caustic), gw_v3_scale(image, refl * fade));
            surface = gw_v3_add(surface, gw_v3_scale(comb, gain * (1.0f - gw_smoothstep(2.5f, 3.6f, rho)) * light));
        }
    }
    float rule_quiet = (1.0f - sm) * 0.45f * gw_opt_bell((p.y - c->rule.y) / (18.0f * c->unit_px));
    return gw_v3_add(gw_v3_mix(bg, surface, open * (1.0f - rule_quiet)), meniscus_add);
}

static inline float gw_opt_glass_line(float offset, float sharpness, float scale) {
    float weight = 1.0f / sqrtf(1.0f + gw_opt_sq(0.32f * sharpness / gw_maxf(1e-4f, scale)));
    return weight * gw_opt_peak(offset * sharpness * weight);
}

static inline float gw_opt_obj_hover(const gw_opt_ctx *c, float action) {
    return gw_finite(c->u->params[66][2], 0.0f) == action ? gw_finite(c->u->params[67][0], 0.0f) : 0.0f;
}
static inline float gw_opt_obj_press(const gw_opt_ctx *c, float action) {
    return gw_finite(c->u->params[66][3], 0.0f) == action ? gw_finite(c->u->params[67][1], 0.0f) : 0.0f;
}

static gw_v3 gw_opt_play_glass(const gw_opt_ctx *c, gw_v2 p, gw_v3 bg) {
    float radius = 0.5f * c->play_box.z;
    if (radius <= 0.0f) {
        return bg;
    }
    gw_v2 center = {c->play_box.x + 0.5f * c->play_box.z, c->play_box.y + 0.5f * c->play_box.w};
    gw_v2 q = {(p.x - center.x) / radius, (p.y - center.y) / radius};
    if (gw_v2_dot(q, q) > 2.89f) {
        return bg;
    }
    float hover = gw_opt_obj_hover(c, 9.0f);
    float press = gw_finite(c->u->params[67][2], 0.0f);
    float age = gw_finite(c->u->params[67][3], 100.0f);
    float pulse = expf(-6.0f * age);
    float gain = gw_finite(c->u->params[65][0], 1.0f);
    float t = c->clock_time;
    gw_v2 tilt = {gw_clampf((gw_finite(c->u->params[66][0], 0.0f) - center.x) / radius, -1.0f, 1.0f) * hover,
                  gw_clampf((gw_finite(c->u->params[66][1], 0.0f) - center.y) / radius, -1.0f, 1.0f) * hover};
    q.x /= (1.0f + 0.018f * hover - press * 0.050f);
    q.y /= (1.0f + 0.018f * hover - press * 0.078f);
    float r = gw_v2_len(q);
    float light = (0.54f + 0.46f * gain) * (1.0f + 0.27f * hover + 0.44f * press + 0.42f * pulse);
    gw_v3 gold = {1.0f, 0.293f, 0.014f};
    gw_v3 halo = gw_v3_add(bg, gw_v3_scale(gw_v3_mix(gw_v3_make(0.40f, 0.47f, 0.52f), gold, gw_opt_sat(gain)),
                                           light * (0.021f * gw_opt_bell((r - 0.96f) * 4.7f) + 0.006f * gw_opt_bell((r - 1.0f) * 2.8f))));
    if ((r - 1.0f) * radius > 0.85f) {
        return halo;
    }
    float z = sqrtf(gw_maxf(0.0f, 1.0f - r * r));
    float rm = gw_maxf(1.0f, r);
    gw_v3 n = {q.x / rm, q.y / rm, z};
    gw_v3 front = {0.0f, 0.0f, -1.0f};
    gw_v3 ray = gw_v3_refract(front, n, 1.0f / 1.52f);
    float chord = -2.0f * gw_v3_dot(n, ray);
    gw_v3 back = gw_v3_add(n, gw_v3_scale(ray, chord));
    gw_v3 exit_ray = gw_v3_refract(ray, gw_v3_scale(back, -1.0f), 1.52f);
    gw_v3 reflection = gw_v3_reflect(front, n);
    float r_ax = gw_maxf(0.001f, r);
    gw_v2 axis = {q.x / r_ax, q.y / r_ax};
    float rock = 0.13f * sinf(t * 3.2f) + 0.24f * tilt.x - 0.34f * press + 0.13f * pulse * sinf(age * 26.0f);
    float cr = cosf(rock), sr = sinf(rock);
    gw_v2 u = {cr * q.x - sr * q.y, sr * q.x + cr * q.y};
    float bend = 0.052f * sinf(2.7f * t) + 0.05f * tilt.y + 0.04f * press;
    float hem = u.y + 0.90f * tanhf(4.6f * (u.x + bend)) * sqrtf(gw_maxf(0.0f, 0.84f * 0.84f - u.x * u.x));
    float flare = gw_opt_bell((fabsf(u.x) - 0.51f) * 4.1f);
    float path = gw_opt_bell(hem * 6.7f) * (0.11f + flare);
    float reflection_y = 0.38f * u.y + 0.25f * exit_ray.y;
    float shadow = gw_smoothstep(0.34f, 0.8f, r);
    gw_v3 amb_k = gw_v3_mix(gw_v3_make(0.42f, 1.28f, 2.52f), gw_v3_make(0.27f, 1.1f, 3.45f), gain * 0.5f);
    gw_v3 amber = {expf(-chord * amb_k.x), expf(-chord * amb_k.y), expf(-chord * amb_k.z)};
    gw_v3 core = gw_v3_scale(amber, 0.48f + 0.49f * back.y + 0.16f * exit_ray.x + 0.21f * path +
                                        0.049f * sinf(18.0f * reflection_y + bend));
    core = gw_v3_add(core, gw_v3_scale(gold, light * (0.46f * path + 0.065f * gw_opt_bell(hem * 3.0f) + 0.044f * gw_opt_sq(r))));
    core = gw_v3_add(core, gw_v3_scale(gw_v3_make(1.0f, 0.34f, 0.009f), light * (1.28f * path * flare + 0.4f * gw_opt_bell(hem * 27.0f) * flare)));
    core = gw_v3_add(core, gw_v3_scale(gw_v3_make(1.0f, 0.65f, 0.22f), light * 3.9f * gw_opt_bell(hem * 52.0f) * gw_opt_bell((fabsf(u.x) - 0.55f) * 11.0f)));
    float window = gw_v2_len(gw_v2_make(q.x + 0.23f, (q.y + 0.42f) * 1.48f));
    core = gw_v3_add(core, gw_v3_scale(gw_v3_make(1.0f, 0.60f, 0.63f), 0.086f * gw_smoothstep(0.51f, 0.69f, 1.28f - window) * gw_opt_bell(window * 1.6f)));
    core = gw_v3_scale(core, 1.0f - 0.28f * shadow * gw_opt_sat(-q.y));
    float gap = u.y + 0.13f * tanhf((u.x + bend) * 7.0f);
    core = gw_v3_add(core, gw_v3_scale(gold, light * 0.48f * gw_opt_bell((gap + 0.13f) * 9.0f) * gw_opt_bell((u.x - 0.05f) * 5.0f)));
    core = gw_v3_add(core, gw_v3_scale(gold, light * 0.58f * gw_opt_bell((gap - 0.19f) * 11.0f) * gw_opt_bell((u.x + 0.05f) * 5.0f)));
    core = gw_v3_add(core, gw_v3_scale(gw_v3_make(1.0f, 0.58f, 0.18f), light * 0.24f * gw_opt_bell(gw_v2_len(gw_v2_make(q.x - 0.43f, q.y - 0.54f)) * 4.0f)));
    core = gw_v3_add(core, gw_v3_scale(gw_v3_make(1.0f, 0.65f, 0.39f),
                                       light * gw_opt_bell((r - 0.777f) * 43.0f) * gw_opt_bell((axis.x - 0.65f) * 9.0f) * gw_opt_sat(axis.y) * 6.9f));

    float phase = 0.19f * sinf(t * 2.5f) + 0.13f * tilt.y + 0.16f * press;
    float top = gw_opt_bell((axis.x + 0.11f + phase) * 4.1f) * gw_opt_sat(-axis.y);
    float side = gw_opt_bell((axis.y + 0.54f - 0.45f * phase) * 6.2f) * gw_opt_sat(-axis.x);
    float base = gw_opt_bell((axis.y - 0.61f + 0.34f * phase) * 7.3f);
    float key = top + 0.54f * side + 0.57f * base;
    float kick = gw_opt_bell((axis.x + 0.36f - phase) * 4.6f) * gw_opt_sat(axis.y);
    float split = 0.5f + 0.5f * tanhf(22.0f * axis.x + phase);
    float band = gw_opt_glass_line(r - 0.93f - 0.012f * phase, 82.0f, radius);
    float edge = gw_opt_glass_line(r - 0.988f, 148.0f, radius);
    float inside = gw_opt_glass_line(r - 0.836f, 150.0f, radius);
    gw_v3 cool = {0.70f, 0.83f, 1.0f};
    gw_v3 body = gw_v3_scale(gold, light * (0.018f + 0.052f * gw_opt_sq(axis.y) + 0.039f * band + 0.51f * edge));
    body = gw_v3_scale(body, 0.28f + 0.72f * gw_opt_sq(sinf(11.0f * r + 1.9f * axis.x + 1.2f * axis.y + phase)));
    body = gw_v3_add(body, gw_v3_scale(gold, light * (0.23f * gw_opt_peak((r - 0.884f) * 100.0f) * (1.0f - key) + 0.17f * inside)));
    body = gw_v3_add(body, gw_v3_scale(gw_v3_mix(cool, gold, split), kick * (0.67f * gw_opt_peak((r - 0.878f) * 90.0f) + 1.03f * band)));
    body = gw_v3_add(body, gw_v3_scale(cool, (band + 0.12f * gw_opt_peak((r - 0.93f) * 36.0f)) * key * 1.6f));
    body = gw_v3_add(body, gw_v3_scale(GW_OPT_PEARL, edge * (0.046f + 3.0f * side + 2.1f * base + 0.46f * top)));
    body = gw_v3_add(body, gw_v3_scale(GW_OPT_PEARL, inside * (0.02f + 0.072f * gw_opt_sq(key))));
    body = gw_v3_add(body, gw_v3_scale(gold, light * gw_opt_peak((r - 0.963f) * 96.0f) * (0.073f + 0.83f * gw_opt_sq(axis.y))));
    body = gw_v3_add(body, gw_v3_scale(gold, light * gw_opt_sq(sinf(19.0f * axis.x + phase)) * gw_opt_sat(axis.y) * (0.19f + 1.1f * edge) * split));
    body = gw_v3_add(body, gw_v3_scale(GW_OPT_PEARL, gw_opt_sat(axis.y) * gw_smoothstep(0.89f, 0.99f, axis.y) * split * (0.89f * band + 0.81f * edge)));
    float streak = gw_opt_bell((axis.y - 0.32f + 0.18f * phase) * 13.0f) * gw_opt_sat(-axis.x);
    body = gw_v3_add(body, gw_v3_scale(GW_OPT_PEARL, streak * (1.9f * band + 0.88f * edge + 0.71f * gw_opt_peak((r - 0.887f) * 83.0f))));
    body = gw_v3_add(body, gw_v3_scale(GW_OPT_PEARL, gw_opt_bell((axis.y + 0.46f) * 17.0f) * gw_opt_sat(axis.x) * 1.66f * band));
    float star = gw_opt_bell((axis.y + 0.66f - 0.21f * phase) * 39.0f) * gw_opt_sat(-axis.x);
    body = gw_v3_add(body, gw_v3_scale(GW_OPT_PEARL, star * (0.89f * inside + 2.9f * band + edge)));
    float caustic = gw_opt_bell((r - 0.92f - 0.025f * axis.x) * 26.0f) * gw_opt_sat(axis.y);
    float slivers = gw_opt_peak((axis.x - 0.53f + 0.14f * phase) * 45.0f) + gw_opt_peak((axis.x - 0.67f - 0.24f * phase) * 39.0f);
    body = gw_v3_add(body, gw_v3_scale(gold, light * caustic * split * (slivers * 3.0f + 0.34f + 0.72f * gw_opt_sat(axis.y) * gw_opt_sq(sinf(12.0f * axis.x - 18.0f * r)))));
    body = gw_v3_add(body, gw_v3_scale(GW_OPT_PEARL, caustic * (slivers + 0.14f * split * gw_opt_sat(axis.y))));
    body = gw_v3_add(body, gw_v3_scale(gold, light * gw_opt_peak((r - 0.854f) * 81.0f) * gw_opt_sq(sinf(9.0f * axis.x + 4.5f * axis.y + phase)) * 0.35f));

    gw_v3 glass = gw_v3_mix(core, body, gw_smoothstep(0.811f, 0.835f, r));
    glass = gw_v3_add(glass, gw_v3_scale(gw_v3_make(0.78f, 0.88f, 1.0f), 0.019f * gw_opt_bell((reflection.y + 0.67f - 0.14f * phase) * 4.0f) * gw_opt_bell((q.x + 0.3f) * 2.0f)));
    glass = gw_v3_add(glass, gw_v3_scale(gold, light * (0.17f + 0.94f * key) * inside));
    glass = gw_v3_add(glass, gw_v3_scale(gold, 0.39f * pulse * gw_opt_bell((r - age * 4.0f) * 12.0f)));
    float neutral = glass.x * 0.213f + glass.y * 0.715f + glass.z * 0.072f;
    glass = gw_v3_mix(gw_v3_scale(gw_v3_make(0.89f, 0.96f, 1.0f), neutral), glass, gw_opt_sat(gain));
    if (gw_opt_has(c, 1)) {
        gw_v3 H = gw_v3_norm(gw_v3_add(c->light_dir, gw_v3_make(0.0f, 0.0f, 1.0f)));
        float ndh = gw_maxf(0.0f, gw_v3_dot(n, H));
        float sp = (gw_opt_pow_pos(ndh, 56.0f) * 1.15f + gw_opt_pow_pos(ndh, 12.0f) * 0.18f) * c->hi_gain;
        float f_orb = 0.04f + 0.96f * gw_opt_pow5(1.0f - n.z);
        gw_v3 env_r = gw_env_sample(c, gw_v3_norm(gw_v3_make(reflection.x, reflection.y, -gw_maxf(0.15f, fabsf(reflection.z)))),
                                    gw_v2_make(center.x / gw_maxf(1.0f, c->size.x), center.y / gw_maxf(1.0f, c->size.y)));
        glass = gw_v3_add(glass, gw_v3_add(gw_v3_scale(c->light_col, sp), gw_v3_scale(env_r, f_orb * 0.30f * c->env_refl_gain)));
    }
    return gw_v3_mix(halo, glass, gw_smoothstep(-0.78f, 0.78f, (1.0f - r) * radius));
}

static gw_v3 gw_opt_sleeve(const gw_opt_ctx *c, gw_v2 p, gw_v3 bg, gw_v4 b, int slot) {
    if (b.z <= 0.0f || b.w <= 0.0f) {
        return bg;
    }
    float sz = b.z;
    gw_v2 q = {p.x - b.x - 0.5f * b.z, p.y - b.y - 0.5f * b.w};
    if (fabsf(q.x) > 0.71f * b.z || fabsf(q.y) > 0.71f * b.w) {
        return bg;
    }
    bool carousel = slot > 0 && gw_finite(c->u->params[162][0], 0.0f) > 0.5f;
    gw_v4 pose = carousel ? gw_opt_p4(c->u, 156 + slot) : (gw_v4){0.0f, 0.0f, 0.0f, 0.0f};
    if (carousel) {
        float u = q.x / gw_maxf(1.0f, b.z);
        q.y /= (1.0f - 0.27f * sinf(pose.x) * u);
        q.x *= b.w / b.z;
        b.z = b.w;
        sz = b.w;
        gw_v4 p122 = gw_opt_p4(c->u, 122), p123 = gw_opt_p4(c->u, 123);
        gw_v3 gc = gw_v3_mix(gw_v3_make(p123.x, p123.y, p123.z), gw_v3_make(p122.x, p122.y, p122.z), 0.6f);
        bg = gw_v3_add(bg, gw_v3_scale(gc, 0.065f * pose.w * gw_opt_bell(q.x / (sz * 0.53f)) *
                                               gw_opt_bell((q.y - 0.46f * sz) / (0.11f * sz))));
    }
    bool hero = slot == 0;
    gw_v2 trim = (hero || gw_finite(c->u->params[137][2], 0.0f) == 0.0f)
                     ? gw_v2_make(gw_finite(c->u->params[65][1], 1.0f), gw_finite(c->u->params[65][2], 1.0f))
                     : gw_v2_make(gw_finite(c->u->params[136][1], 1.0f), gw_finite(c->u->params[136][2], 1.0f));
    bool drag = slot != 0 && gw_finite(c->u->params[9][2], 0.0f) == (float)slot;
    float hover = !hero && gw_finite(c->u->params[68][0], 0.0f) == (float)slot ? gw_opt_obj_hover(c, 13.0f) : 0.0f;
    float press = !hero && gw_finite(c->u->params[68][1], 0.0f) == (float)slot ? gw_opt_obj_press(c, 13.0f) : 0.0f;
    gw_v2 mouse = {(gw_finite(c->u->params[66][0], 0.0f) - b.x) / sz - 0.5f,
                   (gw_finite(c->u->params[66][1], 0.0f) - b.y) / sz - 0.5f};
    float lift = drag ? 1.0f : hover - 0.63f * press;
    float proximity = hero ? 1.0f - gw_smoothstep(0.36f, 0.52f, gw_maxf(fabsf(mouse.x), fabsf(mouse.y))) : gw_opt_sat(lift);
    q.y += lift * sz * 0.018f;
    q.x /= (1.0f + 0.016f * lift);
    q.y /= (1.0f + 0.016f * lift);
    float bevel = gw_maxf(1.3f, sz * (hero ? 0.078f : 0.086f));
    gw_v2 local = {fabsf(q.x) - 0.5f * b.z, fabsf(q.y) - 0.5f * b.w};
    float side = gw_maxf(local.x, local.y);
    float diagonal = 0.707107f * (local.x + local.y + 1.13f * bevel);
    float cut = gw_opt_sat(0.5f + (diagonal - side) / (0.55f * bevel));
    float d = gw_lerpf(side, diagonal, cut) + 0.275f * bevel * cut * (1.0f - cut);
    if (d > 1.16f * bevel) {
        return bg;
    }
    float a = -d / bevel;
    gw_v2 uv = {q.x / gw_maxf(0.5f, sz - 2.0f * bevel) + 0.5f, q.y / gw_maxf(0.5f, sz - 2.0f * bevel) + 0.5f};
    if (a > 1.04f) {
        if (!carousel) {
            return gw_opt_print_at(c->atlas, slot, uv);
        }
        float blur = pose.y * (1.0f - hover) * 0.012f;
        gw_v3 s = gw_v3_scale(gw_opt_print_at(c->atlas, slot, uv), 0.28f);
        float bo = blur * 0.71f;
        s = gw_v3_add(s, gw_v3_scale(gw_opt_print_at(c->atlas, slot, gw_v2_make(uv.x + bo, uv.y + bo)), 0.18f));
        s = gw_v3_add(s, gw_v3_scale(gw_opt_print_at(c->atlas, slot, gw_v2_make(uv.x - bo, uv.y + bo)), 0.18f));
        s = gw_v3_add(s, gw_v3_scale(gw_opt_print_at(c->atlas, slot, gw_v2_make(uv.x + bo, uv.y - bo)), 0.18f));
        s = gw_v3_add(s, gw_v3_scale(gw_opt_print_at(c->atlas, slot, gw_v2_make(uv.x - bo, uv.y - bo)), 0.18f));
        s = gw_v3_scale(s, 1.0f - 0.42f * pose.y * (1.0f - hover));
        gw_v4 p122 = gw_opt_p4(c->u, 122);
        return gw_v3_add(s, gw_v3_scale(gw_v3_make(p122.x, p122.y, p122.z),
                                        0.045f * gw_opt_bell(6.0f * (uv.x - 0.5f + 0.35f * sinf(pose.x))) * pose.y));
    }
    if (d > 0.0f) {
        gw_v2 v = {q.x / sz + 0.5f, q.y / sz + 0.5f};
        gw_v3 cx = gw_v3_mix(gw_opt_print_at(c->atlas, slot, gw_v2_make(0.21f, 0.29f)),
                             gw_opt_print_at(c->atlas, slot, gw_v2_make(0.67f, 0.32f)), gw_opt_sat(v.x));
        gw_v3 cy = gw_v3_mix(gw_opt_print_at(c->atlas, slot, gw_v2_make(0.26f, 0.62f)),
                             gw_opt_print_at(c->atlas, slot, gw_v2_make(0.73f, 0.71f)), gw_opt_sat(v.x));
        bg = gw_v3_add(bg, gw_v3_scale(gw_v3_mix(cx, cy, gw_opt_sat(v.y)),
                                       trim.y * (0.020f + 0.044f * gw_opt_sat(lift)) * gw_opt_bell(d / (0.43f * bevel))));
        if (d > 0.9f) {
            return bg;
        }
    }
    gw_v2 fn = local.x > local.y ? gw_v2_make(1.0f, 0.0f) : gw_v2_make(0.0f, 1.0f);
    gw_v2 mn = {gw_lerpf(fn.x, 0.707107f, cut), gw_lerpf(fn.y, 0.707107f, cut)};
    float mnl = gw_maxf(1e-6f, gw_v2_len(mn));
    float sx = q.x > 0.0f ? 1.0f : (q.x < 0.0f ? -1.0f : 0.0f);
    float sy = q.y > 0.0f ? 1.0f : (q.y < 0.0f ? -1.0f : 0.0f);
    gw_v2 n = {(mn.x / mnl) * sx, (mn.y / mnl) * sy};
    gw_v2 tan = {-n.y, n.x};
    float along = gw_v2_dot(q, tan) / sz;
    gw_v2 cm = {gw_clampf(mouse.x, -1.0f, 1.0f), gw_clampf(mouse.y, -1.0f, 1.0f)};
    float phase = pose.x + 0.42f * gw_finite(c->u->params[124][0], 0.0f) +
                  0.58f * sinf(c->clock_time * 1.7f + 0.83f * (float)slot) + 0.83f * proximity * gw_v2_dot(cm, tan);
    float edge = trim.x * (1.0f + 0.29f * lift);
    float tint = trim.y;
    gw_v2 tap = {0.5f + 0.78f * q.x / sz + 0.036f * tan.x * (a - 0.5f + proximity),
                 0.5f + 0.78f * q.y / sz + 0.036f * tan.y * (a - 0.5f + proximity)};
    gw_v3 b0 = gw_opt_print_at(c->atlas, slot, tap);
    gw_v3 b1 = gw_opt_print_at(c->atlas, slot, gw_v2_make(tap.x - 0.17f * n.x, tap.y - 0.17f * n.y));
    gw_v3 b2 = gw_opt_print_at(c->atlas, slot, gw_v2_make(tap.x - 0.31f * n.x, tap.y - 0.31f * n.y));
    gw_v3 bounce = gw_v3_scale(gw_v3_add(gw_v3_add(b0, b1), b2), 0.3333f);
    float seam = gw_opt_bell((cut - 0.46f) * 8.5f);
    float slope = sinf(9.0f * along + phase + 2.0f * n.y + 1.7f * n.x);
    float key = gw_opt_sq(0.5f + 0.5f * slope);
    float upper = gw_opt_sat(0.18f - 0.78f * n.y + 0.21f * n.x);
    float shine = 0.012f + 1.21f * key + 0.19f * upper;
    float outer = gw_opt_glass_line(a - 0.05f, 26.0f, bevel);
    float center_l = gw_opt_glass_line(a - 0.243f, 21.0f, bevel);
    float inner = gw_opt_glass_line(a - 0.918f, 28.0f, bevel);
    float fold = gw_opt_glass_line(a - 0.624f - 0.049f * slope, 24.0f, bevel);
    gw_v3 base = gw_v3_add(gw_v3_make(0.004f, 0.005f, 0.007f), gw_v3_scale(bounce, 0.036f * tint));
    gw_v3 silver = gw_v3_mix(gw_v3_make(0.69f, 0.83f, 1.0f), gw_opt_color_at(c, p.x), 0.22f);
    gw_v3 rim = gw_v3_add(base, gw_v3_scale(gw_v3_add(gw_v3_scale(silver, center_l * (0.02f + 0.98f * shine)),
                                                      gw_v3_scale(GW_OPT_PEARL, (inner + 0.6f * outer) * (0.06f + 0.71f * key))),
                                            edge));
    gw_v2 mq = {q.x / sz - gw_clampf(mouse.x, -0.45f, 0.45f), q.y / sz - gw_clampf(mouse.y, -0.45f, 0.45f)};
    float spot = gw_opt_bell(gw_v2_len(mq) * 4.0f);
    rim = gw_v3_add(rim, gw_v3_scale(gw_v3_add(gw_v3_add(gw_v3_scale(GW_OPT_PEARL, 0.7f * inner), gw_v3_scale(silver, 0.92f * center_l)),
                                               gw_v3_scale(bounce, 0.13f * tint)),
                                     edge * proximity * spot));
    rim = gw_v3_add(rim, gw_v3_scale(gw_v3_mix(GW_OPT_COPPER, silver, 0.5f + 0.5f * slope),
                                     edge * (0.024f + 0.092f * upper) * gw_opt_peak((a - 0.45f) * 10.0f)));
    rim = gw_v3_add(rim, gw_v3_scale(bounce, tint * (0.065f + 1.85f * fold) * (0.18f + 1.07f * gw_opt_sq(cosf(5.1f * along + phase)))));
    gw_v3 cut_rim = gw_v3_add(base, gw_v3_scale(gw_v3_add(gw_v3_add(gw_v3_scale(silver, 0.11f * center_l), gw_v3_scale(GW_OPT_PEARL, 0.34f * inner)),
                                                          gw_v3_scale(GW_OPT_COPPER, 0.23f * outer)),
                                                edge));
    rim = gw_v3_mix(rim, cut_rim, cut * 0.94f);
    rim = gw_v3_add(rim, gw_v3_scale(GW_OPT_PEARL, edge * (0.076f + 4.2f * outer + 2.21f * inner + 0.062f * center_l) * seam));
    float sparkle = gw_opt_bell((fabsf(along) - 0.5f + 1.32f * bevel / sz) * sz / (0.15f * bevel));
    rim = gw_v3_add(rim, gw_v3_scale(GW_OPT_PEARL, edge * sparkle * (inner + 0.85f * center_l) * gw_opt_sq(slope)));
    rim = gw_v3_add(rim, gw_v3_scale(GW_OPT_PEARL, edge * (0.029f + 0.45f * key) * outer * (0.12f + cut)));
    rim = gw_v3_add(rim, gw_v3_scale(gw_v3_make(1.0f, 0.47f, 0.17f), edge * seam * gw_opt_peak((a - 0.59f) * 11.0f) * 0.47f));
    rim = gw_v3_add(rim, gw_v3_scale(silver, edge * cut * gw_opt_sq(sinf(19.0f * along + 1.9f * a)) * (0.32f * center_l + 0.62f * outer) * gw_opt_sat(n.y)));
    rim = gw_v3_add(rim, gw_v3_scale(gw_v3_make(1.0f, 0.44f, 0.15f), edge * cut * gw_opt_sat(n.y - n.x) * gw_opt_peak((a - 0.57f + 0.92f * along) * 15.0f) * 0.36f));
    gw_v3 art = gw_opt_print_at(c->atlas, slot, uv);
    return gw_v3_mix(bg, gw_v3_mix(rim, art, gw_smoothstep(0.92f, 1.04f, a)), gw_smoothstep(-0.85f, 0.85f, -d));
}

static gw_v3 gw_opt_volume_rail(const gw_opt_ctx *c, gw_v2 d, float width, float at, gw_v3 bg) {
    float h = gw_v2_len(gw_v2_make(d.x - gw_clampf(d.x, 0.0f, width), d.y));
    gw_v3 rail = gw_v3_mix(GW_OPT_PEARL, gw_v3_make(0.136f, 0.13f, 0.12f), gw_smoothstep(-0.75f, 0.75f, d.x - at));
    return gw_v3_mix(bg, rail, 1.0f - gw_smoothstep(-0.75f, 0.75f, h - 1.52f * c->unit_px));
}

static gw_v3 gw_opt_volume_glass(const gw_opt_ctx *c, gw_v2 p, gw_v3 bg) {
    float ch_fade = c->focus_active ? c->focus_chrome_fade : 1.0f;
    if (ch_fade <= 1e-4f) {
        return bg;
    }
    gw_v4 b = gw_opt_p4(c->u, 6);
    gw_v2 d = {p.x - b.x, p.y - b.y - 0.5f * b.w};
    if (b.z <= 0.0f || fabsf(d.y) > 23.0f * c->unit_px || fabsf(d.x - 0.5f * b.z) > 0.5f * b.z + 23.0f * c->unit_px) {
        return bg;
    }
    float at = b.z * c->state.y;
    float hover = gw_opt_obj_hover(c, 5.0f), press = gw_opt_obj_press(c, 5.0f);
    float radius = gw_maxf(1.0f, (11.6f + 1.8f * hover + 1.05f * press) * c->unit_px);
    gw_v2 q = {(d.x - at) / radius, d.y / radius};
    gw_v2 trim = gw_finite(c->u->params[70][2], 0.0f) > 0.5f
                     ? gw_v2_make(gw_finite(c->u->params[70][0], 1.0f), gw_finite(c->u->params[70][1], 1.0f))
                     : gw_v2_make(gw_finite(c->u->params[65][1], 1.0f), gw_finite(c->u->params[65][2], 1.0f));
    float r = gw_v2_len(q), edge = trim.x, tint = trim.y;
    gw_v3 col = gw_opt_volume_rail(c, d, b.z, at, bg);
    col = gw_v3_add(col, gw_v3_scale(GW_OPT_COPPER, tint * 0.033f * gw_opt_bell((r - 0.9f) * 3.4f)));
    if ((r - 1.0f) * radius < 0.85f) {
        float rm = gw_maxf(1.0f, r);
        gw_v3 n = {q.x / rm, q.y / rm, sqrtf(gw_maxf(0.0f, 1.0f - r * r))};
        gw_v3 ray = gw_v3_refract(gw_v3_make(0.0f, 0.0f, -1.0f), n, 1.0f / 1.25f);
        gw_v3 back = gw_v3_sub(n, gw_v3_scale(ray, 2.0f * gw_v3_dot(n, ray)));
        gw_v3 out_ray = gw_v3_refract(ray, gw_v3_scale(back, -1.0f), 1.25f);
        float s = (1.03f + back.z) / gw_maxf(0.36f, -out_ray.z);
        gw_v2 img = {back.x + out_ray.x * s, back.y + out_ray.y * s};
        gw_v3 through = gw_opt_volume_rail(c, gw_v2_make(at + radius * img.x, radius * img.y), b.z, at, bg);
        gw_v3 lcol = {0.72f, 0.85f, 1.0f};
        float soft = gw_opt_bell((q.y + 0.67f - 0.65f * gw_opt_sq(q.x)) * 8.0f) * gw_opt_bell((q.x + 0.14f) * 3.8f);
        float focus = gw_opt_bell((r - 0.78f) * 8.0f) * gw_opt_bell((q.y - 0.62f + 0.36f * q.x) * 6.0f);
        gw_v3 body = gw_v3_add(gw_v3_add(gw_v3_scale(through, 0.049f), gw_v3_make(0.021f, 0.021f, 0.021f)),
                               gw_v3_scale(lcol, 0.14f * gw_opt_sq(q.y)));
        body = gw_v3_add(body, gw_v3_scale(gw_v3_make(0.85f, 0.69f, 0.49f), 0.061f * gw_opt_bell((q.y + 0.38f) * 3.6f)));
        body = gw_v3_add(body, gw_v3_scale(lcol, edge * (0.87f * soft + 1.56f * focus + 0.18f * gw_opt_peak((r - 0.92f) * 22.0f))));
        body = gw_v3_add(body, gw_v3_scale(gw_v3_make(1.0f, 0.42f, 0.11f), tint * gw_opt_peak((r - 0.9f) * 18.0f) * gw_opt_sq(q.x) * 1.18f));
        body = gw_v3_add(body, gw_v3_scale(GW_OPT_PEARL, edge * 1.36f * gw_opt_bell((q.x - 0.72f) * 11.0f) * gw_opt_bell((q.y + 0.41f) * 7.0f)));
        body = gw_v3_add(body, gw_v3_scale(GW_OPT_PEARL, edge * 0.87f * gw_opt_bell((q.x + 0.8f) * 10.0f) * gw_opt_bell(q.y * 10.0f)));
        if (gw_opt_has(c, 1)) {
            gw_v3 H = gw_v3_norm(gw_v3_add(c->light_dir, gw_v3_make(0.0f, 0.0f, 1.0f)));
            float ndh = gw_maxf(0.0f, gw_v3_dot(n, H));
            float sp = (gw_opt_pow_pos(ndh, 48.0f) * 1.05f + gw_opt_pow_pos(ndh, 10.0f) * 0.16f) * c->hi_gain;
            body = gw_v3_add(body, gw_v3_scale(c->light_col, sp));
        }
        col = gw_v3_mix(col, body, gw_smoothstep(-0.8f, 0.8f, (1.0f - r) * radius));
    }
    return gw_v3_mix(bg, col, (gw_finite(c->u->params[68][2], 1.0f) > 0.5f ? 1.0f : 0.29f) * ch_fade);
}

static gw_v3 gw_opt_score(const gw_opt_ctx *c, gw_v2 p, gw_v3 col) {
    float ch_fade = c->focus_active ? c->focus_chrome_fade : 1.0f;
    if (ch_fade <= 1e-4f) {
        return col;
    }
    float s = c->unit_px;
    float dy = p.y - c->rule.y - 0.5f * c->rule.w;
    if (c->rule.z <= 0.0f || c->rule.w <= 0.0f || fabsf(dy) > 7.0f * s) {
        return col;
    }
    float lx = (p.x - c->rule.x) / c->rule.z;
    if (lx < 0.0f || lx > 1.0f) {
        return col;
    }
    if (gw_finite(c->u->params[66][2], 0.0f) == 12.0f && c->lens.w < 0.5f) {
        float dx = p.x - gw_clampf(gw_finite(c->u->params[66][0], 0.0f), c->rule.x, c->rule.x + c->rule.z);
        col = gw_v3_add(col, gw_v3_scale(GW_OPT_PEARL,
                                         gw_finite(c->u->params[67][0], 0.0f) *
                                             (0.58f * gw_opt_bell(dx / (1.2f * s)) + 0.1f * gw_opt_bell(dx / (5.0f * s))) *
                                             ch_fade));
    }
    float tick = fabsf(gw_opt_fract(lx * 160.0f + 0.5f) - 0.5f) * c->rule.z / 160.0f;
    float tall = 4.0f + 1.5f * cosf(lx * 201.062f);
    float mask = (1.0f - gw_smoothstep(0.15f, 1.05f, tick)) * (1.0f - gw_smoothstep(-0.4f, 0.6f, fabsf(dy) - tall * s));
    gw_v3 tc = gw_v3_mix(gw_v3_make(0.45f, 0.52f, 0.56f), gw_v3_make(1.0f, 0.6f, 0.21f), gw_opt_step(lx, c->state.x));
    return gw_v3_add(col, gw_v3_scale(tc, (mask + 0.08f * gw_opt_bell(dy / gw_maxf(1e-4f, s))) * ch_fade));
}

static inline gw_v2 gw_opt_in_cover(const gw_opt_ctx *c, gw_v2 p) {
    float turn = gw_finite(c->u->params[136][0], 0.0f);
    if (turn == 0.0f) {
        return p;
    }
    gw_v4 b = gw_opt_p4(c->u, 4);
    float cx = b.x + 0.5f * b.z, cy = b.y + 0.5f * b.w;
    float dx = p.x - cx, dy = p.y - cy;
    float co = cosf(turn), si = sinf(turn);
    return gw_v2_make(cx + co * dx + si * dy, cy + co * dy - si * dx);
}

static inline gw_v3 gw_opt_tonemap(gw_v3 c) {
    float r = gw_maxf(0.0f, gw_minf(c.x, 0.65f) + 0.35f * (1.0f - expf(-gw_maxf(c.x - 0.65f, 0.0f) / 0.35f)));
    float g = gw_maxf(0.0f, gw_minf(c.y, 0.65f) + 0.35f * (1.0f - expf(-gw_maxf(c.y - 0.65f, 0.0f) / 0.35f)));
    float b = gw_maxf(0.0f, gw_minf(c.z, 0.65f) + 0.35f * (1.0f - expf(-gw_maxf(c.z - 0.65f, 0.0f) / 0.35f)));
    return gw_v3_make(sqrtf(r), sqrtf(g), sqrtf(b));
}

static bool gw_software_optics(int w, int h, const gw_uniforms *u, const uint8_t *overlay, const uint8_t *atlas,
                               uint8_t *out) {
    gw_opt_ctx c;
    memset(&c, 0, sizeof c);
    c.u = u;
    c.atlas = atlas;
    c.w = w;
    c.h = h;
    float fw = gw_finite(u->params[GW_SIZE][0], (float)w);
    float fh = gw_finite(u->params[GW_SIZE][1], (float)h);
    c.size = gw_v2_make(fw > 0.5f ? fw : (float)w, fh > 0.5f ? fh : (float)h);
    c.unit_px = gw_maxf(0.1f, gw_finite(u->params[GW_SIZE][2], 1.0f));
    c.clock_time = gw_finite(u->params[GW_SIZE][3], 0.0f);
    c.state = gw_opt_p4(u, GW_STATE);
    c.field = gw_opt_p4(u, GW_WAVE_BOX);
    c.rule = gw_opt_p4(u, GW_TRACK_BOX);
    c.play_box = gw_opt_p4(u, GW_PLAY_BOX);
    c.lens = gw_opt_p4(u, GW_LENS);
    c.line_y = gw_finite(u->params[GW_INFO][0], 0.38f * c.size.y);
    c.footer_y = gw_finite(u->params[GW_FOOTER_BOX][1], 0.0f);

    float raw_mask = gw_finite(u->params[GW_OPTICS_OVERRIDES][3], 31.0f);
    c.mask = (int)gw_clampf(floorf(raw_mask + 0.5f), 0.0f, 31.0f);
    gw_v3 raw_l = {gw_finite(u->params[GW_ENV_LIGHT][0], -0.495f), gw_finite(u->params[GW_ENV_LIGHT][1], -0.613f),
                   gw_finite(u->params[GW_ENV_LIGHT][2], 0.616f)};
    float llen = gw_v3_len(raw_l);
    c.light_dir = llen > 1e-4f ? gw_v3_scale(raw_l, 1.0f / llen) : gw_v3_norm(gw_v3_make(-0.495f, -0.613f, 0.616f));
    c.light_col = gw_v3_make(gw_clampf(gw_finite(u->params[GW_ENV_COLOR][0], 1.0f), 0.0f, 2.0f),
                             gw_clampf(gw_finite(u->params[GW_ENV_COLOR][1], 0.93f), 0.0f, 2.0f),
                             gw_clampf(gw_finite(u->params[GW_ENV_COLOR][2], 0.84f), 0.0f, 2.0f));
    c.hi_gain = gw_clampf(gw_finite(u->params[GW_ENV_COLOR][3], 1.0f), 0.0f, 2.0f);
    c.crop0 = gw_v2_make(gw_clampf(gw_finite(u->params[GW_ENV_ARTWORK][0], 0.0f), 0.0f, 1.0f),
                         gw_clampf(gw_finite(u->params[GW_ENV_ARTWORK][1], 0.0f), 0.0f, 1.0f));
    c.crop_scale = gw_clampf(gw_finite(u->params[GW_ENV_ARTWORK][2], 1.0f), 0.1f, 1.0f);
    c.parallax = gw_clampf(gw_finite(u->params[GW_ENV_ARTWORK][3], 0.45f), 0.0f, 1.0f);
    c.horizon_y = gw_clampf(gw_finite(u->params[GW_ENV_HORIZON][0], 0.44f), 0.0f, 1.0f);
    c.env_angle = gw_clampf(gw_finite(u->params[GW_ENV_HORIZON][1], 0.0f), -3.14159265f, 3.14159265f);
    c.env_cos = cosf(c.env_angle);
    c.env_sin = sinf(c.env_angle);
    c.env_blur = gw_clampf(gw_finite(u->params[GW_ENV_HORIZON][2], 0.35f), 0.0f, 1.0f);
    c.art_present = gw_finite(u->params[GW_ENV_HORIZON][3], 0.0f) > 0.5f;
    c.surface_mode = gw_clampf(gw_finite(u->params[GW_WATER_SURFACE][0], 0.0f), 0.0f, 1.0f);
    c.base_water_y = gw_clampf(gw_finite(u->params[GW_WATER_SURFACE][1], 0.54f), 0.05f, 0.95f) * c.size.y;
    c.water_depth = gw_clampf(gw_finite(u->params[GW_WATER_SURFACE][2], 1.0f), 0.05f, 4.0f);
    c.meniscus = gw_clampf(gw_finite(u->params[GW_WATER_SURFACE][3], 0.85f), 0.0f, 2.0f);
    c.absorb = gw_v3_make(gw_clampf(gw_finite(u->params[GW_WATER_ABSORB][0], 0.85f), 0.0f, 4.0f),
                          gw_clampf(gw_finite(u->params[GW_WATER_ABSORB][1], 0.38f), 0.0f, 4.0f),
                          gw_clampf(gw_finite(u->params[GW_WATER_ABSORB][2], 0.22f), 0.0f, 4.0f));
    c.scatter = gw_clampf(gw_finite(u->params[GW_WATER_ABSORB][3], 0.45f), 0.0f, 2.0f);
    c.caustic_min = gw_clampf(gw_finite(u->params[GW_WATER_CAUSTIC][0], 0.50f), 0.0f, 1.0f);
    c.caustic_max = gw_clampf(gw_finite(u->params[GW_WATER_CAUSTIC][1], 0.75f), 0.0f, 1.0f);
    c.caustic_spread = gw_clampf(gw_finite(u->params[GW_WATER_CAUSTIC][2], 1.0f), 0.0f, 2.0f);
    c.caustic_gain = gw_clampf(gw_finite(u->params[GW_WATER_CAUSTIC][3], 1.0f), 0.0f, 2.0f);
    c.ior = gw_clampf(gw_finite(u->params[GW_LENS_OPTICS][0], 1.48f), 1.0f, 1.8f);
    c.dispersion = gw_clampf(gw_finite(u->params[GW_LENS_OPTICS][1], 0.65f), 0.0f, 2.0f);
    c.ee_ratio = gw_clampf(gw_finite(u->params[GW_LENS_OPTICS][2], 0.55f), 0.0f, 1.0f);
    c.env_refl_gain = gw_clampf(gw_finite(u->params[GW_LENS_OPTICS][3], 1.0f), 0.0f, 2.0f);
    c.tint_col = gw_v3_make(gw_clampf(gw_finite(u->params[GW_LENS_TINT][0], 1.0f), 0.0f, 2.0f),
                            gw_clampf(gw_finite(u->params[GW_LENS_TINT][1], 1.0f), 0.0f, 2.0f),
                            gw_clampf(gw_finite(u->params[GW_LENS_TINT][2], 1.0f), 0.0f, 2.0f));
    c.transmit_gain = gw_clampf(gw_finite(u->params[GW_LENS_TINT][3], 1.0f), 0.0f, 2.0f);
    c.focal_off = gw_v2_make(gw_clampf(gw_finite(u->params[GW_OPTICS_OVERRIDES][0], 0.0f), -0.5f, 0.5f),
                             gw_clampf(gw_finite(u->params[GW_OPTICS_OVERRIDES][1], 0.0f), -0.5f, 0.5f));
    c.submerge_refract = gw_clampf(gw_finite(u->params[GW_OPTICS_OVERRIDES][2], 1.0f), 0.0f, 2.0f);

    if (gw_finite(u->params[GW_WAVE_OPTICS][3], 0.0f) < 0.5f) {
        c.wave_opt = gw_v3_make(1.0f, 1.0f, 1.0f);
    } else {
        c.wave_opt = gw_v3_make(gw_clampf(gw_finite(u->params[GW_WAVE_OPTICS][0], 1.0f), 0.25f, 2.0f),
                                gw_clampf(gw_finite(u->params[GW_WAVE_OPTICS][1], 1.0f), 0.5f, 2.0f),
                                gw_clampf(gw_finite(u->params[GW_WAVE_OPTICS][2], 1.0f), 0.0f, 2.0f));
    }
    c.fin_count = (int)floorf(190.0f * c.wave_opt.y + 0.5f);
    if (c.fin_count < 1) {
        c.fin_count = 1;
    }
    c.pitch = c.size.x / (float)c.fin_count;

    gw_v4 p129 = gw_opt_p4(u, 129), p130 = gw_opt_p4(u, 130), p131 = gw_opt_p4(u, 131), p132 = gw_opt_p4(u, 132);
    c.p_dusk = (p129.x + p129.y + p129.z > 1e-4f)
                   ? gw_v3_make(gw_maxf(0.0f, p129.x), gw_maxf(0.0f, p129.y), gw_maxf(0.0f, p129.z))
                   : gw_v3_make(0.018f, 0.026f, 0.048f);
    c.p_warm = (p130.x + p130.y + p130.z > 1e-4f)
                   ? gw_v3_make(gw_maxf(0.0f, p130.x), gw_maxf(0.0f, p130.y), gw_maxf(0.0f, p130.z))
                   : gw_v3_make(0.86f, 0.34f, 0.10f);
    c.p_cool = (p131.x + p131.y + p131.z > 1e-4f)
                   ? gw_v3_make(gw_maxf(0.0f, p131.x), gw_maxf(0.0f, p131.y), gw_maxf(0.0f, p131.z))
                   : gw_v3_make(0.09f, 0.38f, 0.62f);
    c.p_glint = (p132.x + p132.y + p132.z > 1e-4f)
                    ? gw_v3_make(gw_maxf(0.0f, p132.x), gw_maxf(0.0f, p132.y), gw_maxf(0.0f, p132.z))
                    : gw_v3_make(0.98f, 0.88f, 0.74f);

    c.focus_t = gw_clampf(gw_finite(u->params[GW_FOCUS_STATE][0], 0.0f), 0.0f, 1.0f);
    c.focus_active = c.focus_t > 1e-4f;
    c.focus_horizon_y = gw_clampf(gw_finite(u->params[GW_FOCUS_STATE][1], 0.52f), 0.15f, 0.80f);
    c.focus_waterline_y = gw_clampf(gw_finite(u->params[GW_FOCUS_STATE][2], 0.52f), 0.25f, 0.75f);
    c.focus_abstract = gw_finite(u->params[GW_FOCUS_STATE][3], 0.0f) >= 0.5f || !c.art_present;
    c.focus_focal_u = gw_clampf(gw_finite(u->params[GW_FOCUS_FOCAL][0], 0.5f), 0.0f, 1.0f);
    c.focus_focal_v = gw_clampf(gw_finite(u->params[GW_FOCUS_FOCAL][1], 0.42f), 0.0f, 1.0f);
    c.focus_crop_scale = gw_clampf(gw_finite(u->params[GW_FOCUS_FOCAL][2], 1.0f), 0.1f, 1.0f);
    c.focus_chroma_sat = gw_clampf(gw_finite(u->params[GW_FOCUS_FOCAL][3], 0.5f), 0.0f, 1.0f);
    c.focus_path_x0 = gw_finite(u->params[GW_FOCUS_PATH_A][0], 0.0f);
    c.focus_path_x1 = gw_finite(u->params[GW_FOCUS_PATH_A][1], c.size.x);
    c.focus_path_und = gw_finite(u->params[GW_FOCUS_PATH_A][3], 1.5f);
    c.focus_z_near = gw_finite(u->params[GW_FOCUS_PATH_B][0], 100.0f);
    c.focus_z_far = gw_finite(u->params[GW_FOCUS_PATH_B][1], -150.0f);
    c.focus_focal_px = gw_maxf(1.0f, gw_finite(u->params[GW_FOCUS_PATH_B][2], gw_maxf(c.size.x, c.size.y)));
    c.focus_phase = gw_finite(u->params[GW_FOCUS_PATH_C][2], 0.0f);
    c.focus_chrome_fade = gw_clampf(gw_finite(u->params[GW_FOCUS_CHROME][0], 1.0f), 0.0f, 1.0f);
    c.focus_shelf_fade = gw_clampf(gw_finite(u->params[GW_FOCUS_CHROME][1], 1.0f), 0.0f, 1.0f);

    gw_v4 hero_box = gw_opt_p4(u, 138), byline_box = gw_opt_p4(u, 139);
    float cover_fade = c.focus_active ? (1.0f - gw_smoothstep(0.0f, 0.55f, c.focus_t)) : 1.0f;
    float shelf_fade = c.focus_active ? c.focus_shelf_fade : 1.0f;
    float ray_end =
        c.focus_active
            ? gw_lerpf(c.rule.y + c.rule.w,
                       gw_minf(hero_box.y - 10.0f * c.unit_px, c.lens.y + c.lens.z + 26.0f * c.unit_px), c.focus_t)
            : (c.rule.y + c.rule.w);

    gw_v4 main_art = gw_opt_p4(u, 4);
    bool has_main_art = gw_finite(u->params[17][0], 0.0f) > 0.0f;
    bool play_avail = gw_finite(u->params[22][0], 0.0f) >= 0.5f;
    float finish = gw_finite(u->params[136][3], 0.0f);
    int vis_covers = (int)gw_clampf(gw_finite(u->params[8][2], 0.0f), 0.0f, (float)GW_NEXT);
    int dragged = (int)gw_clampf(gw_finite(u->params[9][2], 0.0f), 0.0f, (float)GW_NEXT);
    gw_v4 covers[GW_NEXT];
    for (int k = 0; k < vis_covers; ++k) {
        covers[k] = gw_opt_p4(u, 10 + k);
    }
    gw_v4 box15 = gw_opt_p4(u, 15), box16 = gw_opt_p4(u, 16);
    float inv_w = 1.0f / gw_maxf(1.0f, c.size.x);
    float inv_h = 1.0f / gw_maxf(1.0f, c.size.y);

    for (int y = 0; y < h; ++y) {
        float py = (float)y + 0.5f;
        float uv_y = py * inv_h;
        float top_mask = gw_smoothstep(0.15f, 0.36f, uv_y);
        float bot_mask = 1.0f - gw_smoothstep(0.66f, 0.80f, uv_y);
        float horiz_focus = 0.22f + 0.78f * gw_opt_bell((uv_y - c.horizon_y) * 3.4f);
        float bg_weight = gw_lerpf(0.05f, 0.36f, c.surface_mode) * top_mask * bot_mask * horiz_focus;
        bool in_lens_y = fabsf(py - c.lens.y) <= 1.02f * gw_maxf(0.1f, c.lens.z);
        float ray_y = gw_opt_step(c.lens.y - c.lens.z - 4.0f * c.unit_px, py) * gw_opt_step(py, ray_end);
        uint8_t *row = out + (size_t)y * (size_t)w * 4u;

        for (int x = 0; x < w; ++x) {
            float px = (float)x + 0.5f;
            gw_v2 p = {px, py};
            float uv_x = px * inv_w;

            gw_v3 col = gw_opt_ink(&c, p);
            if (c.focus_active) {
                col = gw_opt_focus_backdrop(&c, p, col);
            } else if (bg_weight > 1e-5f) {
                gw_v3 bg_dir = gw_v3_norm(gw_v3_make((uv_x - 0.5f) * 1.15f, (uv_y - c.horizon_y) * 1.15f, -0.9f));
                gw_v3 env_bg = gw_env_sample(&c, bg_dir, gw_v2_make(uv_x, uv_y));
                col = gw_v3_mix(col, gw_v3_add(gw_v3_scale(col, 0.42f), gw_v3_scale(env_bg, 0.55f)), bg_weight);
            }
            col = gw_opt_reflected_floor(&c, p, col);
            col = gw_opt_fins_at(&c, p, col);
            if (in_lens_y && fabsf(px - c.lens.x) <= 1.02f * gw_maxf(0.1f, c.lens.z)) {
                col = gw_opt_lens_shade(&c, p, col);
            }
            if (ray_y > 0.5f) {
                float dx_r = px - c.lens.x;
                gw_v3 beam = gw_v3_add(gw_v3_scale(gw_v3_make(3.0f, 1.35f, 0.48f), gw_opt_bell(dx_r / (1.65f * c.unit_px))),
                                       gw_v3_scale(GW_OPT_COPPER, 0.4f * gw_opt_peak(dx_r / (6.0f * c.unit_px))));
                col = gw_v3_add(col, beam);
            }
            if (cover_fade > 1e-4f) {
                gw_v3 cov = col;
                if (has_main_art) {
                    cov = gw_opt_sleeve(&c, gw_opt_in_cover(&c, p), col, main_art, 0);
                } else if (main_art.z > 0.0f && main_art.w > 0.0f) {
                    gw_v2 d = {(px - main_art.x) / main_art.z - 0.5f, (py - main_art.y) / main_art.w - 0.5f};
                    float dr = gw_v2_len(d);
                    if (dr < 0.477f) {
                        cov = gw_v3_mix(gw_v3_make(0.022f, 0.027f, 0.031f), gw_v3_make(0.08f, 0.096f, 0.118f),
                                        gw_opt_sq(sinf(atan2f(d.x, d.y + 0.0001f) + 0.52f)));
                        cov = gw_v3_scale(cov, 0.94f + 0.06f * cosf(351.0f * dr));
                        if (dr < 0.16f) {
                            cov = gw_v3_scale(GW_OPT_COPPER, 0.43f);
                        }
                        if (dr < 0.031f) {
                            cov = gw_v3_make(0.002f, 0.002f, 0.002f);
                        }
                    }
                }
                col = gw_v3_mix(col, cov, cover_fade);
            }
            col = gw_opt_score(&c, p, col);
            if (!play_avail) {
                if (c.play_box.z > 0.0f) {
                    float dd = gw_v2_len(gw_v2_make(px - c.play_box.x - 0.5f * c.play_box.z,
                                                    py - c.play_box.y - 0.5f * c.play_box.w)) -
                               0.5f * c.play_box.z;
                    col = gw_v3_mix(col, gw_v3_make(0.079f, 0.082f, 0.092f), 1.0f - gw_smoothstep(-0.6f, 0.6f, dd));
                }
            } else if (finish < 0.5f) {
                col = gw_opt_play_glass(&c, p, col);
            }
            if (shelf_fade > 1e-4f) {
                for (int k = 0; k < vis_covers; ++k) {
                    if (k + 1 != dragged) {
                        gw_v3 sc = gw_opt_sleeve(&c, p, col, covers[k], k + 1);
                        col = gw_v3_mix(col, sc, shelf_fade);
                    }
                }
            }
            if (dragged > 0 && dragged <= vis_covers) {
                gw_v4 origin = covers[dragged - 1];
                float cut = gw_opt_round_box(gw_v2_make(px - origin.x - 0.5f * origin.z, py - origin.y - 0.5f * origin.w),
                                             gw_v2_make(0.5f * origin.z, 0.5f * origin.w), 0.09f * origin.z);
                col = gw_v3_add(col, gw_v3_scale(GW_OPT_PEARL, 0.20f * gw_opt_bell(cut / gw_maxf(1.0f, c.unit_px))));
                gw_v4 gap = gw_opt_p4(u, 21);
                if (gap.z > 0.0f) {
                    float gx = gap.x + gw_opt_step((float)dragged, gw_finite(u->params[9][3], 0.0f)) * gap.z - 4.0f * c.unit_px;
                    float gz = gw_clampf(py, gap.y + 7.0f * c.unit_px, gap.y + gap.w - 18.0f * c.unit_px);
                    float dgx = gw_v2_len(gw_v2_make(px - gx, py - gz));
                    col = gw_v3_add(col, gw_v3_scale(gw_v3_make(1.0f, 0.48f, 0.18f),
                                                     0.31f * gw_opt_peak(dgx / (5.0f * c.unit_px)) +
                                                         1.32f * gw_opt_bell(dgx / (1.75f * c.unit_px))));
                }
            }
            col = gw_opt_volume_glass(&c, p, col);
            if (box15.z > 0.0f && box15.z < 0.5f * c.size.x) {
                float p66z = gw_finite(u->params[66][2], 0.0f);
                if (p66z != 9.0f && p66z != 5.0f && p66z != 13.0f) {
                    gw_v2 loc = {(px - box15.x - 0.5f * box15.z) / gw_maxf(1.0f, box15.z),
                                 (py - box15.y - 0.5f * box15.w) / gw_maxf(1.0f, box15.w)};
                    if (fabsf(loc.x) < 1.5f && fabsf(loc.y) < 1.5f) {
                        float strength = gw_finite(u->params[67][0], 0.0f);
                        float prs = gw_finite(u->params[67][1], 0.0f);
                        gw_v3 lamp = gw_v3_mix(GW_OPT_PEARL, gw_opt_color_at(&c, px), 0.54f);
                        float ll = gw_v2_len(loc);
                        float w1 = strength * (0.113f * gw_opt_bell(4.0f * gw_v2_len(gw_v2_make(loc.x, loc.y - 0.18f))) +
                                               0.21f * gw_opt_bell((ll - 0.39f) * 33.0f) * gw_opt_sat(loc.y + 0.24f));
                        float w2 = prs * 0.19f * gw_opt_bell(2.8f * ll);
                        col = gw_v3_add(col, gw_v3_scale(lamp, w1 + w2));
                    }
                }
            }
            if (box16.z > 0.0f) {
                float fd = gw_opt_round_box(gw_v2_make(px - box16.x - 0.5f * box16.z, py - box16.y - 0.5f * box16.w),
                                            gw_v2_make(0.5f * box16.z, 0.5f * box16.w), 9.0f * c.unit_px);
                col = gw_v3_add(col, gw_v3_scale(gw_v3_make(0.94f, 0.55f, 0.19f), gw_opt_bell(fd / (1.35f * c.unit_px))));
            }
            if (c.focus_active) {
                float hax = (px - hero_box.x - 0.5f * hero_box.z) / gw_maxf(1.0f, 0.58f * hero_box.z);
                float hay = (py - hero_box.y - 0.5f * hero_box.w) / gw_maxf(1.0f, 0.85f * hero_box.w);
                float hbx = (px - byline_box.x - 0.5f * byline_box.z) / gw_maxf(1.0f, 0.58f * byline_box.z);
                float hby = (py - byline_box.y - 0.5f * byline_box.w) / gw_maxf(1.0f, 1.05f * byline_box.w);
                float va = gw_opt_bell(hax * hax) * gw_opt_bell(hay);
                float vb = gw_opt_bell(hbx * hbx) * gw_opt_bell(hby);
                float tv = va > vb ? va : vb;
                col = gw_v3_scale(col, 1.0f - 0.46f * c.focus_t * tv);
            }
            gw_v3 out_c = gw_opt_tonemap(col);
            if (overlay != NULL) {
                const uint8_t *ov = overlay + ((size_t)y * (size_t)w + (size_t)x) * 4u;
                if (ov[0] | ov[1] | ov[2] | ov[3]) {
                    float oa = (float)ov[3] * (1.0f / 255.0f);
                    float inv_a = 1.0f - oa;
                    out_c.x = out_c.x * inv_a + (float)ov[0] * (1.0f / 255.0f);
                    out_c.y = out_c.y * inv_a + (float)ov[1] * (1.0f / 255.0f);
                    out_c.z = out_c.z * inv_a + (float)ov[2] * (1.0f / 255.0f);
                }
            }
            if (dragged > 0 && dragged <= vis_covers) {
                gw_v4 rect = covers[dragged - 1];
                rect.x += gw_finite(u->params[9][0], 0.0f);
                rect.y += gw_finite(u->params[9][1], 0.0f);
                float dd = gw_opt_round_box(gw_v2_make(px - rect.x - 0.5f * rect.z,
                                                       py - rect.y - 0.5f * rect.w - 4.0f * c.unit_px),
                                            gw_v2_make(0.5f * rect.z, 0.5f * rect.w), 0.09f * rect.z);
                float sh = 1.0f - 0.70f * gw_opt_bell(gw_maxf(dd, 0.0f) / (11.0f * c.unit_px));
                out_c = gw_v3_scale(out_c, sh);
                gw_v3 dc = gw_opt_sleeve(&c, p, gw_v3_mul(out_c, out_c), rect, dragged);
                out_c = gw_v3_make(sqrtf(gw_maxf(0.0f, dc.x)), sqrtf(gw_maxf(0.0f, dc.y)), sqrtf(gw_maxf(0.0f, dc.z)));
            }
            uint8_t *dst = row + (size_t)x * 4u;
            dst[0] = gw_u8(out_c.x * 255.0f);
            dst[1] = gw_u8(out_c.y * 255.0f);
            dst[2] = gw_u8(out_c.z * 255.0f);
            dst[3] = 255u;
        }
    }
    if (play_avail && finish >= 0.5f) {
        int fin_i = (int)gw_clampf(finish + 0.5f, 1.0f, 3.0f);
        gw_ext ext = gw_read_ext(u);
        gw_rect pbox = gw_read_rect(u, GW_PLAY_BOX);
        float play_hover = ext.has_materials && ext.hover_action == GW_TOGGLE ? ext.hover_mix : 0.0f;
        float play_press = ext.has_materials && ext.held_action == GW_TOGGLE ? ext.press_mix : 0.0f;
        gw_key_face(w, h, pbox, fin_i, u, play_hover, gw_maxf(play_press, ext.play_disp), out);
        gw_composite_overlay(w, h, overlay, out);
    }
#if !defined(GW_SINGLE_LOUPE) || GW_SINGLE_LOUPE
    if (gw_finite(u->params[140][0], 0.0f) + gw_finite(u->params[140][1], 0.0f) > 0.5f) {
        gw_loupe(w, h, u, out);
        gw_composite_overlay(w, h, overlay, out);
    }
#endif
    return true;
}

#endif
#endif
