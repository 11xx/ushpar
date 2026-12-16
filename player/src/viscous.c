#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif

#ifdef __FAST_MATH__
#error "viscous.c requires IEEE-754 finite math (disable -ffast-math)"
#endif

#include "viscous.h"

#include <assert.h>
#include <math.h>
#include <stddef.h>

static const double GW_FIXED_DT = 1.0 / 240.0;
static const double GW_STEP_EPS = 1.0e-12;
static const double GW_MAX_ACTIVE_DT = 0.25;
static const double GW_SILENT_FLUSH_DT = 8.0;

static const float GW_WAVE_RATIO = 400.0f; /* 16000 Hz / 40 Hz */

static const float GW_WAVE_SPEED = 0.56f;
static const float GW_VISCOSITY = 0.0038f;
static const float GW_STIFFNESS = 10.5f;
static const float GW_DAMPING = 3.8f;

static const float GW_ENV_FAST_ALPHA = 0.06932f;
static const float GW_ENV_SLOW_ALPHA = 0.009425f;

static const float GW_FLUX_DEADZONE = 0.016f;
static const float GW_FLUX_KNEE = 0.065f;
static const float GW_FLUX_NEG_WEIGHT = 0.65f;

static const float GW_PROM_FLOOR = 0.88f;
static const float GW_DIRECT_FLUX_FLOOR = 0.34f;
static const float GW_COUPLE_FLUX_FLOOR = 0.78f;
static const float GW_DIRECT_OMEGA2 = 76.0f;
static const float GW_DIRECT_DAMP = 17.5f;
static const float GW_DIRECT_STEADY = 0.23f;
static const float GW_DIRECT_FLUX = 0.27f;
static const float GW_DIRECT_MAX_VEL = 10.0f;

static const float GW_COUPLE_STEADY = 1.80f;
static const float GW_COUPLE_FLUX = 15.2f;

static const float GW_IMPULSE_SIGMA = 0.042f;
static const float GW_IMPULSE_GAIN = 5.2f;
static const float GW_MAX_VEL = 14.0f;
static const float GW_SOFT_KNEE = 0.65f;

static const float GW_REST_DISP_EPS = 1.0e-4f;
static const float GW_REST_VEL_EPS = 2.0e-4f;
static const float GW_REST_ENV_EPS = 1.0e-4f;
static const float GW_DENORM_EPS = 1.0e-12f;

static float clampf(float v, float lo, float hi) {
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static float sanitize_unit(float v) {
    if (!isfinite(v) || v <= 0.0f) {
        return 0.0f;
    }
    if (v >= 1.0f) {
        return 1.0f;
    }
    return v;
}

static float sanitize_gain(float v) {
    if (!isfinite(v) || v <= 0.0f) {
        return 0.0f;
    }
    if (v >= 2.0f) {
        return 2.0f;
    }
    return v;
}

static float soft_limit(float v) {
    float mag = fabsf(v);
    if (mag <= GW_SOFT_KNEE) {
        return v;
    }
    float span = 1.0f - GW_SOFT_KNEE;
    float excess = (mag - GW_SOFT_KNEE) / span;
    float limited = GW_SOFT_KNEE + span * tanhf(excess);
    return (v < 0.0f) ? -limited : limited;
}

static float band_weight(size_t idx) {
    float t = (float)idx / (float)(GW_VISCOUS_BANDS - 1);
    return 1.0f - 0.14f * t * (0.45f + 0.55f * t);
}

static float catmull_rom(float p0, float p1, float p2, float p3, float t) {
    float t2 = t * t;
    float t3 = t2 * t;
    float a = 2.0f * p1;
    float b = p2 - p0;
    float c = 2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3;
    float d = -p0 + 3.0f * p1 - 3.0f * p2 + p3;
    return 0.5f * (a + b * t + c * t2 + d * t3);
}

/* Compact C1 non-negative quadratic B-spline over the 32 log-frequency bands.
 * Support is strictly within +-1.5 bands around each excited band with zero overshoot. */
static float sample_band_bspline(const float curve[GW_VISCOUS_BANDS], float u) {
    float pos = clampf(u, 0.0f, 1.0f);
    float s = clampf(pos * (float)GW_VISCOUS_BANDS - 0.5f, 0.0f, (float)(GW_VISCOUS_BANDS - 1));
    int k = (int)floorf(s + 0.5f);
    if (k < 0) {
        k = 0;
    } else if (k >= (int)GW_VISCOUS_BANDS) {
        k = (int)GW_VISCOUS_BANDS - 1;
    }
    float t = s - (float)k;
    float w0 = 0.5f * (0.5f - t) * (0.5f - t);
    float w1 = 0.75f - t * t;
    float w2 = 0.5f * (0.5f + t) * (0.5f + t);
    size_t i0 = (k > 0) ? (size_t)(k - 1) : 0u;
    size_t i1 = (size_t)k;
    size_t i2 = (k + 1 < (int)GW_VISCOUS_BANDS) ? (size_t)(k + 1) : (GW_VISCOUS_BANDS - 1);
    return w0 * curve[i0] + w1 * curve[i1] + w2 * curve[i2];
}

float gw_wave_freq_hz(float u) {
    float pos = isfinite(u) ? clampf(u, 0.0f, 1.0f) : 0.0f;
    return GW_WAVE_MIN_HZ * powf(GW_WAVE_RATIO, pos);
}

float gw_wave_freq_u(float hz) {
    if (!isfinite(hz) || hz <= GW_WAVE_MIN_HZ) {
        return 0.0f;
    }
    if (hz >= GW_WAVE_MAX_HZ) {
        return 1.0f;
    }
    return clampf(logf(hz / GW_WAVE_MIN_HZ) / logf(GW_WAVE_RATIO), 0.0f, 1.0f);
}

float gw_wave_band_u(size_t band) {
    if (band >= GW_VISCOUS_BANDS) {
        band = GW_VISCOUS_BANDS - 1;
    }
    return ((float)band + 0.5f) / (float)GW_VISCOUS_BANDS;
}

static void apply_flux_floor(const float raw_flux[GW_VISCOUS_BANDS], float pos_mean, float neg_mean, float factor,
                             float out[GW_VISCOUS_BANDS]) {
    float pos_floor = factor * pos_mean;
    float neg_floor = factor * neg_mean;
    for (size_t b = 0; b < GW_VISCOUS_BANDS; ++b) {
        float f = raw_flux[b];
        if (f > 0.0f) {
            f -= pos_floor;
            out[b] = (f > 0.0f) ? f : 0.0f;
        } else if (f < 0.0f) {
            f -= neg_floor;
            out[b] = (f < 0.0f) ? f : 0.0f;
        } else {
            out[b] = 0.0f;
        }
    }
}

static float update_envelopes(gw_viscous *s, const float raw[GW_VISCOUS_BANDS], float prom[GW_VISCOUS_BANDS],
                              float direct_flux[GW_VISCOUS_BANDS], float couple_flux[GW_VISCOUS_BANDS]) {
    float max_env = 0.0f;
    float slow_sum = 0.0f;

    for (size_t b = 0; b < GW_VISCOUS_BANDS; ++b) {
        float x = raw[b];
        float ef = s->env_fast[b] + GW_ENV_FAST_ALPHA * (x - s->env_fast[b]);
        float es = s->env_slow[b] + GW_ENV_SLOW_ALPHA * (x - s->env_slow[b]);
        s->env_fast[b] = (ef > GW_DENORM_EPS) ? ef : 0.0f;
        s->env_slow[b] = (es > GW_DENORM_EPS) ? es : 0.0f;

        if (s->env_fast[b] > max_env) {
            max_env = s->env_fast[b];
        }
        if (s->env_slow[b] > max_env) {
            max_env = s->env_slow[b];
        }
        slow_sum += s->env_slow[b];
    }

    float floor_level = GW_PROM_FLOOR * (slow_sum / (float)GW_VISCOUS_BANDS);
    float raw_flux[GW_VISCOUS_BANDS];
    float pos_flux_sum = 0.0f;
    float neg_flux_sum = 0.0f;
    for (size_t b = 0; b < GW_VISCOUS_BANDS; ++b) {
        float w = band_weight(b);
        float p = s->env_slow[b] - floor_level;
        prom[b] = (p > 0.0f) ? (w * p) : 0.0f;

        float d = s->env_fast[b] - s->env_slow[b];
        float ad = fabsf(d);
        if (ad > GW_FLUX_DEADZONE) {
            float excess = ad - GW_FLUX_DEADZONE;
            float mag = excess / (excess + GW_FLUX_KNEE);
            float f = w * ((d >= 0.0f) ? mag : (-GW_FLUX_NEG_WEIGHT * mag));
            raw_flux[b] = f;
            if (f > 0.0f) {
                pos_flux_sum += f;
            } else {
                neg_flux_sum += f;
            }
        } else {
            raw_flux[b] = 0.0f;
        }
    }

    /* Rectified broadband flux suppression keeps silent bands at exact 0 while
     * preventing simultaneous full-spectrum noise bursts from slamming all mounts. */
    float inv_bands = 1.0f / (float)GW_VISCOUS_BANDS;
    apply_flux_floor(raw_flux, pos_flux_sum * inv_bands, neg_flux_sum * inv_bands, GW_DIRECT_FLUX_FLOOR, direct_flux);
    apply_flux_floor(raw_flux, pos_flux_sum * inv_bands, neg_flux_sum * inv_bands, GW_COUPLE_FLUX_FLOOR, couple_flux);

    return max_env;
}

static void step_direct_channel(gw_viscous *s, const float prom[GW_VISCOUS_BANDS], const float flux[GW_VISCOUS_BANDS],
                                float *out_max_disp, float *out_max_vel) {
    const float h = (float)GW_FIXED_DT;
    const float denom = 1.0f + h * GW_DIRECT_DAMP + h * h * GW_DIRECT_OMEGA2;
    const float inv_denom = 1.0f / denom;
    float max_d = 0.0f;
    float max_v = 0.0f;

    for (size_t b = 0; b < GW_VISCOUS_BANDS; ++b) {
        float target = GW_DIRECT_STEADY * prom[b] + GW_DIRECT_FLUX * flux[b];
        float v = (s->direct_vel[b] + h * GW_DIRECT_OMEGA2 * (target - s->direct_disp[b])) * inv_denom;
        v = clampf(v, -GW_DIRECT_MAX_VEL, GW_DIRECT_MAX_VEL);
        if (fabsf(v) <= GW_DENORM_EPS) {
            v = 0.0f;
        }
        float d = s->direct_disp[b] + h * v;
        if (fabsf(d) <= GW_DENORM_EPS) {
            d = 0.0f;
        }
        s->direct_vel[b] = v;
        s->direct_disp[b] = d;
        float ad = fabsf(d);
        float av = fabsf(v);
        if (ad > max_d) {
            max_d = ad;
        }
        if (av > max_v) {
            max_v = av;
        }
    }

    *out_max_disp = max_d;
    *out_max_vel = max_v;
}

static void smooth_bands_3tap(const float in[GW_VISCOUS_BANDS], float out[GW_VISCOUS_BANDS]) {
    for (size_t i = 0; i < GW_VISCOUS_BANDS; ++i) {
        size_t im1 = (i >= 1) ? (i - 1) : 0;
        size_t ip1 = (i + 1 < GW_VISCOUS_BANDS) ? (i + 1) : (GW_VISCOUS_BANDS - 1);
        out[i] = 0.25f * in[im1] + 0.50f * in[i] + 0.25f * in[ip1];
    }
}

static void build_coupled_force(const float prom[GW_VISCOUS_BANDS], const float flux[GW_VISCOUS_BANDS], float spread,
                                float force[GW_VISCOUS_NODES]) {
    if (spread <= 1.0e-4f) {
        for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
            force[i] = 0.0f;
        }
        return;
    }

    float sp = sanitize_gain(spread);
    float flux_s[GW_VISCOUS_BANDS];
    smooth_bands_3tap(flux, flux_s);

    /* Match 1D wave impedance so wider spread extends reach without diluting amplitude. */
    float imp_scale = 0.55f + 0.45f * sp;
    float band_force[GW_VISCOUS_BANDS];
    for (size_t b = 0; b < GW_VISCOUS_BANDS; ++b) {
        band_force[b] = imp_scale * (GW_COUPLE_STEADY * prom[b] + GW_COUPLE_FLUX * flux_s[b]);
    }

    float inv_nm1 = 1.0f / (float)(GW_VISCOUS_NODES - 1);
    for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
        float u = (float)i * inv_nm1;
        force[i] = sample_band_bspline(band_force, u);
    }
}

static void solve_implicit_wave(gw_viscous *s, const float force[GW_VISCOUS_NODES], float spread, float *out_max_disp,
                                float *out_max_vel) {
    const float h = (float)GW_FIXED_DT;
    const float nm1 = (float)(GW_VISCOUS_NODES - 1);
    const float inv_dx2 = nm1 * nm1;
    const float sp = sanitize_gain(spread);
    const float wave_speed = (sp > 1.0e-4f) ? (GW_WAVE_SPEED * (0.25f + 0.75f * sp)) : 0.0f;
    const float viscosity = (sp > 1.0e-4f) ? (GW_VISCOSITY * (0.40f + 0.60f * sp)) : 0.0f;
    const float damp = (sp > 1.0e-4f) ? (GW_DAMPING * (1.45f - 0.45f * fminf(sp, 1.8f))) : (GW_DAMPING * 1.45f);
    const float c2_dx2 = wave_speed * wave_speed * inv_dx2;
    const float alpha = 1.0f + h * damp + h * h * GW_STIFFNESS;
    const float beta = h * (viscosity + h * wave_speed * wave_speed) * inv_dx2;
    const float bc_damp = h * wave_speed * nm1;
    const float diag_mid = alpha + 2.0f * beta;
    const float diag_edge = alpha + beta + bc_damp;

    float rhs[GW_VISCOUS_NODES];
    float q[GW_VISCOUS_NODES];

    for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
        float lap;
        if (i == 0) {
            lap = s->disp[1] - s->disp[0];
        } else if (i == GW_VISCOUS_NODES - 1) {
            lap = s->disp[GW_VISCOUS_NODES - 2] - s->disp[GW_VISCOUS_NODES - 1];
        } else {
            lap = s->disp[i - 1] - 2.0f * s->disp[i] + s->disp[i + 1];
        }
        rhs[i] = s->vel[i] + h * (c2_dx2 * lap - GW_STIFFNESS * s->disp[i] + force[i]);
    }

    float inv_piv = 1.0f / diag_edge;
    q[0] = beta * inv_piv;
    rhs[0] *= inv_piv;

    for (size_t i = 1; i < GW_VISCOUS_NODES; ++i) {
        float diag = (i == GW_VISCOUS_NODES - 1) ? diag_edge : diag_mid;
        inv_piv = 1.0f / (diag - beta * q[i - 1]);
        q[i] = beta * inv_piv;
        rhs[i] = (rhs[i] + beta * rhs[i - 1]) * inv_piv;
    }

    float max_d = 0.0f;
    float max_v = 0.0f;
    s->vel[GW_VISCOUS_NODES - 1] = clampf(rhs[GW_VISCOUS_NODES - 1], -GW_MAX_VEL, GW_MAX_VEL);
    for (size_t i = GW_VISCOUS_NODES - 1; i-- > 0;) {
        float v = rhs[i] + q[i] * s->vel[i + 1];
        s->vel[i] = clampf(v, -GW_MAX_VEL, GW_MAX_VEL);
    }

    for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
        float v = (fabsf(s->vel[i]) > GW_DENORM_EPS) ? s->vel[i] : 0.0f;
        float d = s->disp[i] + h * v;
        d = (fabsf(d) > GW_DENORM_EPS) ? d : 0.0f;
        s->vel[i] = v;
        s->disp[i] = d;
        float ad = fabsf(d);
        float av = fabsf(v);
        if (ad > max_d) {
            max_d = ad;
        }
        if (av > max_v) {
            max_v = av;
        }
    }

    *out_max_disp = max_d;
    *out_max_vel = max_v;
}

static bool step_substep(gw_viscous *s, const float raw[GW_VISCOUS_BANDS], bool silent_input, float spread) {
    assert(s != NULL);

    float prom[GW_VISCOUS_BANDS];
    float direct_flux[GW_VISCOUS_BANDS];
    float couple_flux[GW_VISCOUS_BANDS];
    float force[GW_VISCOUS_NODES];
    float max_env = update_envelopes(s, raw, prom, direct_flux, couple_flux);

    float max_direct_disp = 0.0f;
    float max_direct_vel = 0.0f;
    step_direct_channel(s, prom, direct_flux, &max_direct_disp, &max_direct_vel);

    build_coupled_force(prom, couple_flux, spread, force);

    float max_disp = 0.0f;
    float max_vel = 0.0f;
    solve_implicit_wave(s, force, spread, &max_disp, &max_vel);

    if (silent_input && max_disp < GW_REST_DISP_EPS && max_vel < GW_REST_VEL_EPS &&
        max_direct_disp < GW_REST_DISP_EPS && max_direct_vel < GW_REST_VEL_EPS && max_env < GW_REST_ENV_EPS) {
        gw_viscous_reset(s);
        return false;
    }
    return true;
}

void gw_viscous_reset(gw_viscous *s) {
    if (s == NULL) {
        return;
    }
    *s = (gw_viscous){0};
}

void gw_viscous_step_spread(gw_viscous *s, double dt, const float bands[GW_VISCOUS_BANDS], float spread) {
    if (s == NULL || !isfinite(dt) || dt <= 0.0) {
        return;
    }

    float sp = isfinite(spread) ? sanitize_gain(spread) : 1.0f;
    float raw[GW_VISCOUS_BANDS] = {0};
    bool silent_input = true;
    if (bands != NULL) {
        for (size_t b = 0; b < GW_VISCOUS_BANDS; ++b) {
            float v = sanitize_unit(bands[b]);
            raw[b] = v;
            if (v > 0.0f) {
                silent_input = false;
            }
        }
    }

    if (!s->active && silent_input) {
        return;
    }

    if (silent_input && dt >= GW_SILENT_FLUSH_DT) {
        gw_viscous_reset(s);
        return;
    }

    if (!silent_input) {
        s->active = true;
        if (dt > GW_MAX_ACTIVE_DT) {
            dt = GW_MAX_ACTIVE_DT;
        }
    }

    s->accum += dt;
    while (s->accum + GW_STEP_EPS >= GW_FIXED_DT) {
        s->accum -= GW_FIXED_DT;
        if (s->accum < 0.0) {
            s->accum = 0.0;
        }
        if (!step_substep(s, raw, silent_input, sp)) {
            return;
        }
    }
}

void gw_viscous_step(gw_viscous *s, double dt, const float bands[GW_VISCOUS_BANDS]) {
    gw_viscous_step_spread(s, dt, bands, 1.0f);
}

void gw_viscous_impulse(gw_viscous *s, float x, float strength) {
    if (s == NULL || !isfinite(x) || !isfinite(strength)) {
        return;
    }
    float amp = sanitize_unit(strength);
    if (amp <= 0.0f) {
        return;
    }

    float center = clampf(x, 0.0f, 1.0f);
    float inv_nm1 = 1.0f / (float)(GW_VISCOUS_NODES - 1);
    float inv_2sigma2 = 0.5f / (GW_IMPULSE_SIGMA * GW_IMPULSE_SIGMA);
    float peak = GW_IMPULSE_GAIN * amp;

    for (size_t i = 0; i < GW_VISCOUS_NODES; ++i) {
        float pos = (float)i * inv_nm1;
        float dx = pos - center;
        float dv = peak * expf(-dx * dx * inv_2sigma2);
        if (dv > GW_DENORM_EPS) {
            s->vel[i] = clampf(s->vel[i] + dv, -GW_MAX_VEL, GW_MAX_VEL);
        }
    }
    s->active = true;
}

static float sample_direct_raw(const gw_viscous *s, float u) {
    float rem = (float)s->accum;
    float curve[GW_VISCOUS_BANDS];
    for (size_t b = 0; b < GW_VISCOUS_BANDS; ++b) {
        curve[b] = s->direct_disp[b] + rem * s->direct_vel[b];
    }
    return sample_band_bspline(curve, u);
}

static float sample_coupled_raw(const gw_viscous *s, float x) {
    float pos = clampf(x, 0.0f, 1.0f);
    float u = pos * (float)(GW_VISCOUS_NODES - 1);
    size_t idx = (size_t)u;
    float rem = (float)s->accum;

    if (idx >= GW_VISCOUS_NODES - 1) {
        return s->disp[GW_VISCOUS_NODES - 1] + rem * s->vel[GW_VISCOUS_NODES - 1];
    }

    float frac = u - (float)idx;
    size_t i0 = (idx > 0) ? (idx - 1) : 0;
    size_t i1 = idx;
    size_t i2 = idx + 1;
    size_t i3 = (idx + 2 < GW_VISCOUS_NODES) ? (idx + 2) : (GW_VISCOUS_NODES - 1);

    float p0 = s->disp[i0] + rem * s->vel[i0];
    float p1 = s->disp[i1] + rem * s->vel[i1];
    float p2 = s->disp[i2] + rem * s->vel[i2];
    float p3 = s->disp[i3] + rem * s->vel[i3];

    return catmull_rom(p0, p1, p2, p3, frac);
}

float gw_viscous_sample_direct(const gw_viscous *s, float u) {
    if (s == NULL || !s->active || !isfinite(u)) {
        return 0.0f;
    }
    return clampf(soft_limit(sample_direct_raw(s, u)), -1.0f, 1.0f);
}

float gw_viscous_sample_coupled(const gw_viscous *s, float u) {
    if (s == NULL || !s->active || !isfinite(u)) {
        return 0.0f;
    }
    return clampf(soft_limit(sample_coupled_raw(s, u)), -1.0f, 1.0f);
}

float gw_viscous_sample_channels(const gw_viscous *s, float u, float direct_gain, float coupling_gain) {
    if (s == NULL || !s->active || !isfinite(u)) {
        return 0.0f;
    }
    float dg = sanitize_gain(direct_gain);
    float cg = sanitize_gain(coupling_gain);
    if (dg <= 0.0f && cg <= 0.0f) {
        return 0.0f;
    }
    float sum = 0.0f;
    if (dg > 0.0f) {
        sum += dg * sample_direct_raw(s, u);
    }
    if (cg > 0.0f) {
        sum += cg * sample_coupled_raw(s, u);
    }
    return clampf(soft_limit(sum), -1.0f, 1.0f);
}

float gw_viscous_sample(const gw_viscous *s, float x) {
    return gw_viscous_sample_channels(s, x, 1.0f, 1.0f);
}

bool gw_viscous_rest(const gw_viscous *s) {
    return (s == NULL) || !s->active;
}
