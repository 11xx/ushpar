#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif
#ifdef __FAST_MATH__
#error "Path placement requires finite checks"
#endif

#include <ushpar/path.h>

#include <errno.h>
#include <float.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const double USP_PI = 3.14159265358979323846;
static const double USP_TAU = 6.28318530717958647692;
static const double USP_MAX_COORD = 1e9;
static const double USP_MAX_ARC = 1e12;

/* ------------------------------------------------------------------------- */
/* Vector, scalar, and projection helpers                                    */
/* ------------------------------------------------------------------------- */

static double norm_zero(double v) {
    return v == 0.0 ? 0.0 : v;
}

static double clamp_d(double v, double lo, double hi) {
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static bool finite_bound(double v, double limit) {
    return isfinite(v) && fabs(v) <= limit;
}

static bool vec_ok(usp_vec3 v) {
    return finite_bound(v.x, USP_MAX_COORD) && finite_bound(v.y, USP_MAX_COORD) && finite_bound(v.z, USP_MAX_COORD);
}

static bool rect_ok(usp_rect r) {
    return finite_bound(r.x, USP_MAX_COORD) && finite_bound(r.y, USP_MAX_COORD) && isfinite(r.width) &&
           isfinite(r.height) && r.width >= 0.0 && r.height >= 0.0 && r.width <= USP_MAX_COORD &&
           r.height <= USP_MAX_COORD;
}

static usp_rect rect_intersect(usp_rect a, usp_rect b) {
    double x = fmax(a.x, b.x);
    double y = fmax(a.y, b.y);
    double right = fmin(a.x + a.width, b.x + b.width);
    double bottom = fmin(a.y + a.height, b.y + b.height);
    return (usp_rect){x, y, fmax(0.0, right - x), fmax(0.0, bottom - y)};
}

static usp_vec3 v_add(usp_vec3 a, usp_vec3 b) {
    return (usp_vec3){a.x + b.x, a.y + b.y, a.z + b.z};
}

static usp_vec3 v_sub(usp_vec3 a, usp_vec3 b) {
    return (usp_vec3){a.x - b.x, a.y - b.y, a.z - b.z};
}

static usp_vec3 v_mul(usp_vec3 a, double t) {
    return (usp_vec3){a.x * t, a.y * t, a.z * t};
}

static double v_dot(usp_vec3 a, usp_vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static usp_vec3 v_cross(usp_vec3 a, usp_vec3 b) {
    return (usp_vec3){
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

static double v_len2(usp_vec3 a) {
    return v_dot(a, a);
}

static double v_len(usp_vec3 a) {
    return sqrt(v_len2(a));
}

static bool v_norm(usp_vec3 a, usp_vec3 *out) {
    double l = v_len(a);
    if (!(l > 1e-15)) {
        return false;
    }
    double inv = 1.0 / l;
    *out = (usp_vec3){a.x * inv, a.y * inv, a.z * inv};
    return true;
}

static usp_vec3 v_lerp(usp_vec3 a, usp_vec3 b, double t) {
    return v_add(v_mul(a, 1.0 - t), v_mul(b, t));
}

static usp_vec3 v_rot_axis(usp_vec3 v, usp_vec3 axis, double angle) {
    double c = cos(angle);
    double s = sin(angle);
    usp_vec3 cx = v_cross(axis, v);
    double d = v_dot(axis, v);
    return v_add(v_add(v_mul(v, c), v_mul(cx, s)), v_mul(axis, d * (1.0 - c)));
}

static usp_vec3 v_any_perp(usp_vec3 t) {
    static const usp_vec3 candidates[3] = {
        {0.0, 0.0, 1.0},
        {1.0, 0.0, 0.0},
        {0.0, 1.0, 0.0},
    };
    for (size_t i = 0; i < 3; ++i) {
        usp_vec3 proj = v_sub(candidates[i], v_mul(t, v_dot(candidates[i], t)));
        usp_vec3 u;
        if (v_norm(proj, &u)) {
            return u;
        }
    }
    return (usp_vec3){0.0, 0.0, 1.0};
}

static usp_vec3 v_slerp_unit(usp_vec3 a, usp_vec3 b, double t) {
    double c = clamp_d(v_dot(a, b), -1.0, 1.0);
    usp_vec3 out;
    if (c > 0.999999) {
        if (v_norm(v_lerp(a, b, t), &out)) {
            return out;
        }
        return a;
    }
    if (c < -0.999999) {
        usp_vec3 axis = v_any_perp(a);
        if (v_norm(v_rot_axis(a, axis, t * USP_PI), &out)) {
            return out;
        }
        return a;
    }
    double omega = acos(c);
    double so = sin(omega);
    double wa = sin((1.0 - t) * omega) / so;
    double wb = sin(t * omega) / so;
    if (v_norm(v_add(v_mul(a, wa), v_mul(b, wb)), &out)) {
        return out;
    }
    return a;
}

static double wrap_s(double s, double length) {
    double w = fmod(s, length);
    if (w < 0.0) {
        w += length;
    }
    if (w >= length) {
        w = 0.0;
    }
    return norm_zero(w);
}

/* Exact camera projection and clipping matching src/projection.c. */
static bool project_pt(usp_vec3 eye, usp_vec3 v, usp_vec3 *result) {
    double distance = eye.z - v.z;
    if (!vec_ok(v) || !(distance > eye.z * 1e-6)) {
        return false;
    }
    double k = eye.z / distance;
    *result = (usp_vec3){eye.x + k * (v.x - eye.x), eye.y + k * (v.y - eye.y), v.z};
    return true;
}

static bool outline_append(usp_outline *p, usp_vec3 v) {
    if (p->count >= USP_OUTLINE_LIMIT) {
        return false;
    }
    p->points[p->count++] = v;
    return true;
}

static double clip_side(usp_vec3 v, int edge, double limit) {
    double d = (edge < 2 ? v.x : v.y) - limit;
    return (edge % 2) ? -d : d;
}

static bool clip_quad(usp_vec3 corners[4], double focal, usp_rect clip, usp_outline *out) {
    usp_outline a = {0};
    if (!(clip.width > 0.0 && clip.height > 0.0)) {
        *out = a;
        return true;
    }
    for (int i = 0; i < 4; ++i) {
        outline_append(&a, corners[i]);
    }
    const double limits[4] = {clip.x, clip.x + clip.width, clip.y, clip.y + clip.height};
    for (int edge = 0; edge < 4 && a.count; ++edge) {
        usp_outline b = {0};
        usp_vec3 prev = a.points[a.count - 1];
        double d = clip_side(prev, edge, limits[edge]);
        for (size_t i = 0; i < a.count; ++i) {
            usp_vec3 cur = a.points[i];
            double e = clip_side(cur, edge, limits[edge]);
            if ((d < 0.0 && e > 0.0) || (d > 0.0 && e < 0.0)) {
                double t = d / (d - e);
                usp_vec3 v = v_add(prev, v_mul(v_sub(cur, prev), t));
                if (edge < 2) {
                    v.x = limits[edge];
                } else {
                    v.y = limits[edge];
                }
                v.z = focal - 1.0 / ((1.0 - t) / (focal - prev.z) + t / (focal - cur.z));
                if (!outline_append(&b, v)) {
                    return false;
                }
            }
            if (e >= 0.0 && !outline_append(&b, cur)) {
                return false;
            }
            prev = cur;
            d = e;
        }
        a = b;
    }
    *out = a.count >= 3 ? a : (usp_outline){0};
    return true;
}

static usp_vec3 face_corner(const usp_face *q, int i) {
    double x = (i == 1 || i == 2) ? 0.5 : -0.5;
    double y = i >= 2 ? 0.5 : -0.5;
    return v_add(q->frame.center, v_add(v_mul(q->frame.right, q->width * x), v_mul(q->frame.down, q->height * y)));
}

static bool prepare_face(usp_face *q) {
    const usp_frame3 *frame = &q->frame;
    if (!(q->width >= 1e-6 && q->width <= USP_MAX_COORD && q->height >= 1e-6 && q->height <= USP_MAX_COORD) ||
        !(frame->scale >= 1e-8 && frame->scale <= 1e8)) {
        return false;
    }
    q->plane = v_dot(frame->normal, v_sub(frame->center, q->eye));
    for (int i = 0; i < 4; ++i) {
        if (!project_pt(q->eye, face_corner(q, i), &q->corners[i])) {
            return false;
        }
    }
    if (!clip_quad(q->corners, q->eye.z, frame->clip, &q->focus)) {
        return false;
    }
    q->bounds = (usp_rect){0};
    if (fabs(q->plane) < q->eye.z * 1e-12 || !q->focus.count) {
        q->focus.count = 0;
        return true;
    }
    double x = q->focus.points[0].x;
    double y = q->focus.points[0].y;
    double r = x;
    double b = y;
    for (size_t i = 1; i < q->focus.count; ++i) {
        usp_vec3 v = q->focus.points[i];
        x = fmin(x, v.x);
        y = fmin(y, v.y);
        r = fmax(r, v.x);
        b = fmax(b, v.y);
    }
    q->bounds = (usp_rect){x, y, r - x, b - y};
    return true;
}

/* ------------------------------------------------------------------------- */
/* Curve representation and evaluation                                       */
/* ------------------------------------------------------------------------- */

typedef struct arc3_info {
    bool active;
    usp_vec3 center;
    usp_vec3 e1, e2;
    double radius;
    double theta_b, theta_c, total_angle;
} arc3_info;

typedef struct curve_ctx {
    usp_path_kind kind;
    bool closed;
    size_t n;
    size_t seg_count;
    usp_vec3 eff[USP_PATH_MAX_POINTS];
    double twist[USP_PATH_MAX_POINTS];
    double scale[USP_PATH_MAX_POINTS];
    arc3_info arc;
} curve_ctx;

static bool init_arc3(const usp_vec3 p[3], bool closed, arc3_info *out) {
    *out = (arc3_info){0};
    usp_vec3 u = v_sub(p[1], p[0]);
    usp_vec3 v = v_sub(p[2], p[0]);
    usp_vec3 w = v_cross(u, v);
    double u2 = v_len2(u);
    double v2 = v_len2(v);
    double w2 = v_len2(w);
    if (!(w2 > 1e-12 * u2 * v2)) {
        return false;
    }
    double inv2w2 = 1.0 / (2.0 * w2);
    usp_vec3 offset = v_mul(v_add(v_mul(v_cross(w, u), v2), v_mul(v_cross(v, w), u2)), inv2w2);
    double radius = v_len(offset);
    if (!(radius >= 1e-6 && radius <= 1e8)) {
        return false;
    }
    usp_vec3 center = v_add(p[0], offset);
    usp_vec3 e1, plane_n;
    if (!v_norm(v_sub(p[0], center), &e1) || !v_norm(w, &plane_n)) {
        return false;
    }
    usp_vec3 e2 = v_cross(plane_n, e1);
    if (!v_norm(e2, &e2)) {
        return false;
    }
    usp_vec3 db = v_sub(p[1], center);
    usp_vec3 dc = v_sub(p[2], center);
    double tb = atan2(v_dot(db, e2), v_dot(db, e1));
    double tc = atan2(v_dot(dc, e2), v_dot(dc, e1));
    if (tb < 0.0) {
        tb += USP_TAU;
    }
    if (tc < 0.0) {
        tc += USP_TAU;
    }
    if (tb > tc) {
        e2 = v_mul(e2, -1.0);
        tb = USP_TAU - tb;
        tc = USP_TAU - tc;
    }
    if (!(tb > 1e-9 && tc > tb + 1e-9 && tc < USP_TAU - 1e-9)) {
        return false;
    }
    out->active = true;
    out->center = center;
    out->e1 = e1;
    out->e2 = e2;
    out->radius = radius;
    out->theta_b = tb;
    out->theta_c = tc;
    out->total_angle = closed ? USP_TAU : tc;
    return true;
}

static bool point_valid(usp_path_point pt) {
    if (!vec_ok(pt.pos) || !finite_bound(pt.twist_rad, 1e6) || !finite_bound(pt.z_bias, USP_MAX_COORD) ||
        !(isfinite(pt.scale) && pt.scale >= 1e-6 && pt.scale <= 1e6)) {
        return false;
    }
    return finite_bound(pt.pos.z + pt.z_bias, USP_MAX_COORD);
}

static bool build_curve_ctx(usp_path_kind kind, bool closed, const usp_path_point *pts, size_t n, curve_ctx *ctx) {
    if (!pts || (unsigned)kind > USP_PATH_WAVE_DEPTH || n < 2 || n > USP_PATH_MAX_POINTS) {
        return false;
    }
    if (closed && n < 3) {
        return false;
    }
    if (kind == USP_PATH_CUBIC_BEZIER) {
        if (closed) {
            if (n < 3 || (n % 3) != 0) {
                return false;
            }
        } else {
            if (n < 4 || ((n - 1) % 3) != 0) {
                return false;
            }
        }
    }
    *ctx = (curve_ctx){.kind = kind, .closed = closed, .n = n};
    for (size_t i = 0; i < n; ++i) {
        if (!point_valid(pts[i])) {
            return false;
        }
        ctx->eff[i] = (usp_vec3){pts[i].pos.x, pts[i].pos.y, pts[i].pos.z + pts[i].z_bias};
        ctx->twist[i] = pts[i].twist_rad;
        ctx->scale[i] = pts[i].scale;
    }
    if (kind == USP_PATH_CUBIC_BEZIER) {
        ctx->seg_count = closed ? (n / 3) : ((n - 1) / 3);
        return ctx->seg_count > 0;
    }
    if (kind == USP_PATH_ARC && n == 3) {
        for (size_t i = 0; i + 1 < n; ++i) {
            if (!(v_len(v_sub(ctx->eff[i + 1], ctx->eff[i])) >= 1e-6)) {
                return false;
            }
        }
        if (closed && !(v_len(v_sub(ctx->eff[0], ctx->eff[2])) >= 1e-6)) {
            return false;
        }
        if (init_arc3(ctx->eff, closed, &ctx->arc)) {
            ctx->seg_count = 1;
            return true;
        }
    }
    ctx->seg_count = closed ? n : (n - 1);
    for (size_t k = 0; k < ctx->seg_count; ++k) {
        size_t a = k;
        size_t b = (k + 1) % n;
        if (!(v_len(v_sub(ctx->eff[b], ctx->eff[a])) >= 1e-6)) {
            return false;
        }
    }
    return true;
}

static void catmull_rom_vec3(usp_vec3 p0, usp_vec3 p1, usp_vec3 p2, usp_vec3 p3, double u, usp_vec3 *pos_out,
                             usp_vec3 *deriv_out) {
    double d01 = v_len(v_sub(p1, p0));
    double d12 = v_len(v_sub(p2, p1));
    double d23 = v_len(v_sub(p3, p2));
    double dt01 = d01 > 1e-12 ? sqrt(d01) : 1e-6;
    double dt12 = d12 > 1e-12 ? sqrt(d12) : 1e-6;
    double dt23 = d23 > 1e-12 ? sqrt(d23) : 1e-6;
    double t0 = 0.0;
    double t1 = dt01;
    double t2 = t1 + dt12;
    double t3 = t2 + dt23;
    double t = t1 + u * dt12;

    double inv01 = 1.0 / (t1 - t0);
    double inv12 = 1.0 / (t2 - t1);
    double inv23 = 1.0 / (t3 - t2);
    double inv02 = 1.0 / (t2 - t0);
    double inv13 = 1.0 / (t3 - t1);

    usp_vec3 a1 = v_mul(v_add(v_mul(p0, t1 - t), v_mul(p1, t - t0)), inv01);
    usp_vec3 a2 = v_mul(v_add(v_mul(p1, t2 - t), v_mul(p2, t - t1)), inv12);
    usp_vec3 a3 = v_mul(v_add(v_mul(p2, t3 - t), v_mul(p3, t - t2)), inv23);

    usp_vec3 b1 = v_mul(v_add(v_mul(a1, t2 - t), v_mul(a2, t - t0)), inv02);
    usp_vec3 b2 = v_mul(v_add(v_mul(a2, t3 - t), v_mul(a3, t - t1)), inv13);

    *pos_out = v_mul(v_add(v_mul(b1, t2 - t), v_mul(b2, t - t1)), inv12);

    usp_vec3 da1 = v_mul(v_sub(p1, p0), inv01);
    usp_vec3 da2 = v_mul(v_sub(p2, p1), inv12);
    usp_vec3 da3 = v_mul(v_sub(p3, p2), inv23);

    usp_vec3 db1 = v_mul(v_add(v_sub(a2, a1), v_add(v_mul(da1, t2 - t), v_mul(da2, t - t0))), inv02);
    usp_vec3 db2 = v_mul(v_add(v_sub(a3, a2), v_add(v_mul(da2, t3 - t), v_mul(da3, t - t1))), inv13);

    usp_vec3 dc_dt = v_mul(v_add(v_sub(b2, b1), v_add(v_mul(db1, t2 - t), v_mul(db2, t - t1))), inv12);
    /* Chain rule: dP/du = (dP/dt) * (dt/du) = dc_dt * dt12. */
    *deriv_out = v_mul(dc_dt, dt12);
}

static double catmull_rom_scalar(double s0, double s1, double s2, double s3, double dt01, double dt12, double dt23,
                                 double u) {
    double t0 = 0.0;
    double t1 = dt01;
    double t2 = t1 + dt12;
    double t3 = t2 + dt23;
    double t = t1 + u * dt12;
    double a1 = ((t1 - t) * s0 + (t - t0) * s1) / (t1 - t0);
    double a2 = ((t2 - t) * s1 + (t - t1) * s2) / (t2 - t1);
    double a3 = ((t3 - t) * s2 + (t - t2) * s3) / (t3 - t2);
    double b1 = ((t2 - t) * a1 + (t - t0) * a2) / (t2 - t0);
    double b2 = ((t3 - t) * a2 + (t - t1) * a3) / (t3 - t1);
    return ((t2 - t) * b1 + (t - t1) * b2) / (t2 - t1);
}

static void eval_segment(const curve_ctx *ctx, size_t seg, double u, usp_vec3 *pos_out, usp_vec3 *deriv_out,
                         double *twist_out, double *scale_out) {
    u = clamp_d(u, 0.0, 1.0);
    if (ctx->kind == USP_PATH_ARC && ctx->arc.active) {
        const arc3_info *a = &ctx->arc;
        double th = u * a->total_angle;
        double c = cos(th);
        double s = sin(th);
        *pos_out = v_add(a->center, v_mul(v_add(v_mul(a->e1, c), v_mul(a->e2, s)), a->radius));
        *deriv_out = v_mul(v_add(v_mul(a->e1, -s), v_mul(a->e2, c)), a->radius * a->total_angle);
        double tw, sc;
        if (th <= a->theta_b) {
            double f = th / a->theta_b;
            tw = ctx->twist[0] + (ctx->twist[1] - ctx->twist[0]) * f;
            sc = ctx->scale[0] + (ctx->scale[1] - ctx->scale[0]) * f;
        } else if (th <= a->theta_c || !ctx->closed) {
            double f = clamp_d((th - a->theta_b) / (a->theta_c - a->theta_b), 0.0, 1.0);
            tw = ctx->twist[1] + (ctx->twist[2] - ctx->twist[1]) * f;
            sc = ctx->scale[1] + (ctx->scale[2] - ctx->scale[1]) * f;
        } else {
            double f = clamp_d((th - a->theta_c) / (USP_TAU - a->theta_c), 0.0, 1.0);
            tw = ctx->twist[2] + (ctx->twist[0] - ctx->twist[2]) * f;
            sc = ctx->scale[2] + (ctx->scale[0] - ctx->scale[2]) * f;
        }
        *twist_out = tw;
        *scale_out = clamp_d(sc, 1e-6, 1e6);
        return;
    }
    if (ctx->kind == USP_PATH_POLYLINE) {
        size_t i0 = seg;
        size_t i1 = (seg + 1) % ctx->n;
        *pos_out = v_lerp(ctx->eff[i0], ctx->eff[i1], u);
        *deriv_out = v_sub(ctx->eff[i1], ctx->eff[i0]);
        *twist_out = ctx->twist[i0] + (ctx->twist[i1] - ctx->twist[i0]) * u;
        *scale_out = clamp_d(ctx->scale[i0] + (ctx->scale[i1] - ctx->scale[i0]) * u, 1e-6, 1e6);
        return;
    }
    if (ctx->kind == USP_PATH_CUBIC_BEZIER) {
        size_t i0 = 3 * seg;
        size_t i1 = i0 + 1;
        size_t i2 = i0 + 2;
        size_t i3 = (i0 + 3) % ctx->n;
        usp_vec3 p0 = ctx->eff[i0];
        usp_vec3 p1 = ctx->eff[i1];
        usp_vec3 p2 = ctx->eff[i2];
        usp_vec3 p3 = ctx->eff[i3];
        double om = 1.0 - u;
        double om2 = om * om;
        double u2 = u * u;
        double b0 = om2 * om;
        double b1 = 3.0 * om2 * u;
        double b2 = 3.0 * om * u2;
        double b3 = u2 * u;
        *pos_out = v_add(v_add(v_mul(p0, b0), v_mul(p1, b1)), v_add(v_mul(p2, b2), v_mul(p3, b3)));
        usp_vec3 d01 = v_sub(p1, p0);
        usp_vec3 d12 = v_sub(p2, p1);
        usp_vec3 d23 = v_sub(p3, p2);
        usp_vec3 d = v_add(v_add(v_mul(d01, 3.0 * om2), v_mul(d12, 6.0 * om * u)), v_mul(d23, 3.0 * u2));
        if (v_len2(d) <= 1e-24) {
            if (u < 0.5) {
                d = v_len2(v_sub(p2, p0)) > 1e-24 ? v_sub(p2, p0) : v_sub(p3, p0);
            } else {
                d = v_len2(v_sub(p3, p1)) > 1e-24 ? v_sub(p3, p1) : v_sub(p3, p0);
            }
        }
        *deriv_out = d;
        *twist_out = b0 * ctx->twist[i0] + b1 * ctx->twist[i1] + b2 * ctx->twist[i2] + b3 * ctx->twist[i3];
        double sc = b0 * ctx->scale[i0] + b1 * ctx->scale[i1] + b2 * ctx->scale[i2] + b3 * ctx->scale[i3];
        *scale_out = clamp_d(sc, 1e-6, 1e6);
        return;
    }

    /* Centripetal (alpha = 0.5) Catmull-Rom for CATMULL_ROM, multi-point ARC, and presets. */
    size_t n = ctx->n;
    usp_vec3 p0, p1, p2, p3;
    double tw0, tw1, tw2, tw3;
    double sc0, sc1, sc2, sc3;
    if (ctx->closed) {
        size_t i0 = (seg + n - 1) % n;
        size_t i1 = seg % n;
        size_t i2 = (seg + 1) % n;
        size_t i3 = (seg + 2) % n;
        p0 = ctx->eff[i0];
        p1 = ctx->eff[i1];
        p2 = ctx->eff[i2];
        p3 = ctx->eff[i3];
        tw0 = ctx->twist[i0];
        tw1 = ctx->twist[i1];
        tw2 = ctx->twist[i2];
        tw3 = ctx->twist[i3];
        sc0 = ctx->scale[i0];
        sc1 = ctx->scale[i1];
        sc2 = ctx->scale[i2];
        sc3 = ctx->scale[i3];
    } else {
        size_t i1 = seg;
        size_t i2 = seg + 1;
        p1 = ctx->eff[i1];
        p2 = ctx->eff[i2];
        tw1 = ctx->twist[i1];
        tw2 = ctx->twist[i2];
        sc1 = ctx->scale[i1];
        sc2 = ctx->scale[i2];
        if (i1 == 0) {
            p0 = v_sub(v_mul(p1, 2.0), p2);
            tw0 = 2.0 * tw1 - tw2;
            sc0 = 2.0 * sc1 - sc2;
        } else {
            p0 = ctx->eff[i1 - 1];
            tw0 = ctx->twist[i1 - 1];
            sc0 = ctx->scale[i1 - 1];
        }
        if (i2 + 1 >= n) {
            p3 = v_sub(v_mul(p2, 2.0), p1);
            tw3 = 2.0 * tw2 - tw1;
            sc3 = 2.0 * sc2 - sc1;
        } else {
            p3 = ctx->eff[i2 + 1];
            tw3 = ctx->twist[i2 + 1];
            sc3 = ctx->scale[i2 + 1];
        }
    }
    catmull_rom_vec3(p0, p1, p2, p3, u, pos_out, deriv_out);
    double d01 = v_len(v_sub(p1, p0));
    double d12 = v_len(v_sub(p2, p1));
    double d23 = v_len(v_sub(p3, p2));
    double dt01 = d01 > 1e-12 ? sqrt(d01) : 1e-6;
    double dt12 = d12 > 1e-12 ? sqrt(d12) : 1e-6;
    double dt23 = d23 > 1e-12 ? sqrt(d23) : 1e-6;
    *twist_out = catmull_rom_scalar(tw0, tw1, tw2, tw3, dt01, dt12, dt23, u);
    *scale_out = clamp_d(catmull_rom_scalar(sc0, sc1, sc2, sc3, dt01, dt12, dt23, u), 1e-6, 1e6);
}

static double quad_gl4_seg(const curve_ctx *ctx, size_t seg, double ua, double ub) {
    /* 4-point Gauss-Legendre nodes and weights on [-1, 1]. */
    static const double x1 = 0.33998104358485626480;
    static const double x2 = 0.86113631159405257522;
    static const double w1 = 0.65214515486254614263;
    static const double w2 = 0.34785484513745385737;
    double mid = 0.5 * (ua + ub);
    double half = 0.5 * (ub - ua);
    if (!(half > 0.0)) {
        return 0.0;
    }
    const double nodes[4] = {mid - half * x2, mid - half * x1, mid + half * x1, mid + half * x2};
    const double weights[4] = {w2, w1, w1, w2};
    double sum = 0.0;
    for (int i = 0; i < 4; ++i) {
        usp_vec3 pos, deriv;
        double tw, sc;
        eval_segment(ctx, seg, nodes[i], &pos, &deriv, &tw, &sc);
        sum += weights[i] * v_len(deriv);
    }
    return half * sum;
}

static double integrate_tau_range(const curve_ctx *ctx, double tau_a, double tau_b) {
    if (!(tau_b > tau_a)) {
        return 0.0;
    }
    double total = 0.0;
    double cur = tau_a;
    while (cur < tau_b) {
        size_t seg = (size_t)floor(cur);
        if (seg >= ctx->seg_count) {
            seg = ctx->seg_count - 1;
        }
        double next = fmin(tau_b, (double)(seg + 1));
        double ua = cur - (double)seg;
        double ub = next - (double)seg;
        total += quad_gl4_seg(ctx, seg, ua, ub);
        if (next <= cur) {
            break;
        }
        cur = next;
    }
    return total;
}

/* Double-reflection Rotation-Minimizing Frame (Bishop frame) step with
   proper-rotation fallback when either reflection plane degenerates. */
static usp_vec3 rmf_step(usp_vec3 p0, usp_vec3 t0, usp_vec3 r0, usp_vec3 p1, usp_vec3 t1) {
    usp_vec3 v1 = v_sub(p1, p0);
    double c1 = v_len2(v1);
    usp_vec3 r1 = r0;
    bool used_double = false;
    if (c1 > 1e-20) {
        double k1 = 2.0 / c1;
        usp_vec3 rL = v_sub(r0, v_mul(v1, k1 * v_dot(v1, r0)));
        usp_vec3 tL = v_sub(t0, v_mul(v1, k1 * v_dot(v1, t0)));
        usp_vec3 v2 = v_sub(t1, tL);
        double c2 = v_len2(v2);
        if (c2 > 1e-12) {
            double k2 = 2.0 / c2;
            r1 = v_sub(rL, v_mul(v2, k2 * v_dot(v2, rL)));
            used_double = true;
        }
    }
    if (!used_double) {
        usp_vec3 axis = v_cross(t0, t1);
        double s = v_len(axis);
        double c = clamp_d(v_dot(t0, t1), -1.0, 1.0);
        if (s > 1e-12) {
            usp_vec3 uaxis = v_mul(axis, 1.0 / s);
            r1 = v_rot_axis(r0, uaxis, atan2(s, c));
        } else if (c < 0.0) {
            /* 180-degree reversal: rotate smoothly about r0's complement in the normal plane. */
            r1 = v_mul(r0, -1.0);
        }
    }
    usp_vec3 ortho = v_sub(r1, v_mul(t1, v_dot(r1, t1)));
    usp_vec3 out;
    if (!v_norm(ortho, &out)) {
        out = v_any_perp(t1);
    }
    return out;
}

static void basis_from_bishop(usp_path_kind kind, usp_vec3 tan, usp_vec3 nrm_bishop, double twist_rad,
                              usp_vec3 *right_out, usp_vec3 *down_out, usp_vec3 *normal_out) {
    usp_vec3 n_rot = v_add(v_mul(nrm_bishop, cos(twist_rad)), v_mul(v_cross(tan, nrm_bishop), sin(twist_rad)));
    usp_vec3 n_unit;
    if (!v_norm(v_sub(n_rot, v_mul(tan, v_dot(n_rot, tan))), &n_unit)) {
        n_unit = v_any_perp(tan);
    }
    if (kind == USP_PATH_VERTICAL_SPINE) {
        *down_out = tan;
        *normal_out = n_unit;
        usp_vec3 r = v_cross(tan, n_unit);
        if (!v_norm(r, right_out)) {
            *right_out = v_any_perp(tan);
        }
    } else {
        *right_out = tan;
        *normal_out = n_unit;
        usp_vec3 d = v_cross(n_unit, tan);
        if (!v_norm(d, down_out)) {
            *down_out = v_any_perp(tan);
        }
    }
}

/* ------------------------------------------------------------------------- */
/* Path build and presets                                                    */
/* ------------------------------------------------------------------------- */

bool usp_path_build(usp_path *out, usp_path_kind kind, bool closed, const usp_path_point *pts, size_t n,
                    usp_vec3 up_hint) {
    if (!out || !vec_ok(up_hint)) {
        return false;
    }
    curve_ctx ctx;
    if (!build_curve_ctx(kind, closed, pts, n, &ctx)) {
        return false;
    }

    usp_path tmp = {0};
    tmp.kind = kind;
    tmp.closed = closed;
    tmp.point_count = n;
    for (size_t i = 0; i < n; ++i) {
        tmp.points[i] = pts[i];
    }
    tmp.up_hint = up_hint;

    /* Evaluate LUT positions, tangents, twist, scale, and cumulative arc length. */
    double prev_tau = 0.0;
    tmp.lut_s[0] = 0.0;
    for (size_t k = 0; k <= USP_PATH_LUT_SAMPLES; ++k) {
        double tau = (double)ctx.seg_count * (double)k / (double)USP_PATH_LUT_SAMPLES;
        size_t seg;
        double u;
        if (k == USP_PATH_LUT_SAMPLES) {
            seg = ctx.seg_count - 1;
            u = 1.0;
        } else {
            seg = (size_t)floor(tau);
            if (seg >= ctx.seg_count) {
                seg = ctx.seg_count - 1;
            }
            u = tau - (double)seg;
        }
        usp_vec3 pos, deriv;
        double tw, sc;
        eval_segment(&ctx, seg, u, &pos, &deriv, &tw, &sc);
        if (!vec_ok(pos) || !isfinite(tw) || !(sc >= 1e-6 && sc <= 1e6)) {
            return false;
        }
        usp_vec3 tan;
        if (!v_norm(deriv, &tan)) {
            /* Degenerate local derivative; probe neighbor inside the same segment. */
            double probe_u = u < 0.5 ? fmin(1.0, u + 1e-4) : fmax(0.0, u - 1e-4);
            usp_vec3 p_probe, d_probe;
            double tw_p, sc_p;
            eval_segment(&ctx, seg, probe_u, &p_probe, &d_probe, &tw_p, &sc_p);
            if (!v_norm(d_probe, &tan)) {
                return false;
            }
        }
        if (k > 0) {
            double ds = integrate_tau_range(&ctx, prev_tau, tau);
            if (!isfinite(ds) || ds < 0.0) {
                return false;
            }
            tmp.lut_s[k] = tmp.lut_s[k - 1] + ds;
            prev_tau = tau;
        }
        tmp.lut_pos[k] = pos;
        tmp.lut_tan[k] = tan;
        tmp.lut_twist[k] = tw;
        tmp.lut_scale[k] = sc;
    }

    tmp.total_length = tmp.lut_s[USP_PATH_LUT_SAMPLES];
    if (!(tmp.total_length >= 1e-6 && tmp.total_length <= 1e10)) {
        return false;
    }

    /* Enforce exact C0/tangent match at closed seams (including C0 closed polylines/Beziers). */
    if (closed) {
        usp_vec3 seam_tan = v_add(tmp.lut_tan[0], tmp.lut_tan[USP_PATH_LUT_SAMPLES]);
        usp_vec3 unit_seam;
        if (v_norm(seam_tan, &unit_seam)) {
            tmp.lut_tan[0] = unit_seam;
            tmp.lut_tan[USP_PATH_LUT_SAMPLES] = unit_seam;
        } else {
            tmp.lut_tan[USP_PATH_LUT_SAMPLES] = tmp.lut_tan[0];
        }
        tmp.lut_pos[USP_PATH_LUT_SAMPLES] = tmp.lut_pos[0];
        tmp.lut_twist[USP_PATH_LUT_SAMPLES] = tmp.lut_twist[0];
        tmp.lut_scale[USP_PATH_LUT_SAMPLES] = tmp.lut_scale[0];
    }

    /* Initialize initial Bishop normal from up_hint (zero vector defaults to +z). */
    usp_vec3 ref_n = v_len2(up_hint) > 1e-24 ? up_hint : (usp_vec3){0.0, 0.0, 1.0};
    usp_vec3 proj0 = v_sub(ref_n, v_mul(tmp.lut_tan[0], v_dot(ref_n, tmp.lut_tan[0])));
    if (!v_norm(proj0, &tmp.lut_nrm[0])) {
        tmp.lut_nrm[0] = v_any_perp(tmp.lut_tan[0]);
    }

    /* Double-reflection RMF transport across all LUT samples. */
    for (size_t k = 0; k < USP_PATH_LUT_SAMPLES; ++k) {
        tmp.lut_nrm[k + 1] =
            rmf_step(tmp.lut_pos[k], tmp.lut_tan[k], tmp.lut_nrm[k], tmp.lut_pos[k + 1], tmp.lut_tan[k + 1]);
    }

    /* Closed-loop holonomy compensation so sample(0) == sample(L) seamlessly. */
    tmp.holonomy_rad = 0.0;
    if (closed) {
        usp_vec3 n_start = tmp.lut_nrm[0];
        usp_vec3 n_end = tmp.lut_nrm[USP_PATH_LUT_SAMPLES];
        usp_vec3 t_start = tmp.lut_tan[0];
        double sin_h = v_dot(v_cross(n_start, n_end), t_start);
        double cos_h = clamp_d(v_dot(n_start, n_end), -1.0, 1.0);
        double hol = norm_zero(atan2(sin_h, cos_h));
        tmp.holonomy_rad = hol;
        if (fabs(hol) > 1e-15) {
            for (size_t k = 1; k < USP_PATH_LUT_SAMPLES; ++k) {
                double frac = tmp.lut_s[k] / tmp.total_length;
                usp_vec3 rot = v_rot_axis(tmp.lut_nrm[k], tmp.lut_tan[k], -frac * hol);
                usp_vec3 ortho = v_sub(rot, v_mul(tmp.lut_tan[k], v_dot(rot, tmp.lut_tan[k])));
                if (!v_norm(ortho, &tmp.lut_nrm[k])) {
                    tmp.lut_nrm[k] = v_any_perp(tmp.lut_tan[k]);
                }
            }
        }
        tmp.lut_nrm[USP_PATH_LUT_SAMPLES] = tmp.lut_nrm[0];
    }

    *out = tmp;
    return true;
}

bool usp_path_make_ellipse_ribbon(usp_path *out, usp_vec3 center, double rx, double ry, double rz, double tilt_x,
                                  double twist_amp, double phase_twist) {
    if (!out || !vec_ok(center) || !(isfinite(rx) && rx >= 1e-3 && rx <= USP_MAX_COORD) ||
        !(isfinite(ry) && ry >= 0.0 && ry <= USP_MAX_COORD) || !(isfinite(rz) && rz >= 0.0 && rz <= USP_MAX_COORD) ||
        !(hypot(ry, rz) >= 1e-3) || !finite_bound(tilt_x, 1e6) || !finite_bound(twist_amp, 1e6) ||
        !finite_bound(phase_twist, 1e6)) {
        return false;
    }
    enum { N = 32 };
    usp_path_point pts[N];
    double ct = cos(tilt_x);
    double st = sin(tilt_x);
    for (size_t i = 0; i < N; ++i) {
        double th = USP_TAU * (double)i / (double)N;
        double lx = rx * sin(th);
        double ly0 = ry * cos(th);
        double lz0 = rz * cos(th);
        double ly = ly0 * ct + lz0 * st;
        double lz = -ly0 * st + lz0 * ct;
        pts[i] = (usp_path_point){
            .pos = {center.x + lx, center.y + ly, center.z + lz},
            .twist_rad = twist_amp * sin(th + phase_twist),
            .scale = 1.0,
            .z_bias = 0.0,
        };
    }
    double ly_front = ry * ct + rz * st;
    double lz_front = -ry * st + rz * ct;
    usp_vec3 up_hint = {0.0, 0.0, 1.0};
    if (fabs(lz_front) > 1e-3) {
        double sgn = lz_front > 0.0 ? 1.0 : -1.0;
        usp_vec3 cand = {0.0, sgn * ly_front, sgn * lz_front};
        if (!v_norm(cand, &up_hint)) {
            up_hint = (usp_vec3){0.0, 0.0, 1.0};
        }
    }
    return usp_path_build(out, USP_PATH_ELLIPSE_RIBBON, true, pts, N, up_hint);
}

bool usp_path_make_rosette_fan(usp_path *out, usp_vec3 center, double radius, double arc_span_rad, double max_tilt_rad,
                               double z_crown) {
    if (!out || !vec_ok(center) || !(isfinite(radius) && radius >= 1e-3 && radius <= USP_MAX_COORD) ||
        !(isfinite(arc_span_rad) && arc_span_rad >= 1e-3 && arc_span_rad <= USP_TAU) ||
        !finite_bound(max_tilt_rad, USP_PI) || !finite_bound(z_crown, USP_MAX_COORD)) {
        return false;
    }
    enum { N = 17 };
    usp_path_point pts[N];
    for (size_t i = 0; i < N; ++i) {
        double f = (double)i / (double)(N - 1);
        double t_norm = 2.0 * f - 1.0;
        double th = t_norm * (arc_span_rad * 0.5);
        pts[i] = (usp_path_point){
            .pos =
                {
                    center.x + radius * sin(th),
                    center.y + radius * (1.0 - cos(th)),
                    center.z + z_crown * cos(t_norm * (USP_PI * 0.5)),
                },
            .twist_rad = max_tilt_rad * t_norm,
            .scale = 1.0,
            .z_bias = 0.0,
        };
    }
    return usp_path_build(out, USP_PATH_ROSETTE_FAN, false, pts, N, (usp_vec3){0.0, 0.0, 1.0});
}

bool usp_path_make_vertical_spine(usp_path *out, usp_vec3 top, double height, double bow_x, double depth_z,
                                  double scale_far) {
    if (!out || !vec_ok(top) || !(isfinite(height) && height >= 1e-3 && height <= USP_MAX_COORD) ||
        !finite_bound(bow_x, USP_MAX_COORD) || !finite_bound(depth_z, USP_MAX_COORD) ||
        !(isfinite(scale_far) && scale_far >= 1e-4 && scale_far <= 1e4)) {
        return false;
    }
    enum { N = 17 };
    usp_path_point pts[N];
    for (size_t i = 0; i < N; ++i) {
        double f = (double)i / (double)(N - 1);
        pts[i] = (usp_path_point){
            .pos =
                {
                    top.x + bow_x * sin(USP_PI * f),
                    top.y + height * f,
                    top.z + depth_z * f,
                },
            .twist_rad = 0.0,
            .scale = 1.0 + (scale_far - 1.0) * f,
            .z_bias = 0.0,
        };
    }
    return usp_path_build(out, USP_PATH_VERTICAL_SPINE, false, pts, N, (usp_vec3){0.0, 0.0, 1.0});
}

bool usp_path_make_wave_depth(usp_path *out, double x0, double x1, double base_y, double z_near, double z_far,
                              double undulations) {
    if (!out || !finite_bound(x0, USP_MAX_COORD) || !finite_bound(x1, USP_MAX_COORD) || !(fabs(x1 - x0) >= 1e-3) ||
        !finite_bound(base_y, USP_MAX_COORD) || !finite_bound(z_near, USP_MAX_COORD) ||
        !finite_bound(z_far, USP_MAX_COORD) || !(isfinite(undulations) && undulations >= 0.0 && undulations <= 8.0)) {
        return false;
    }
    size_t n = (size_t)ceil(undulations * 12.0) + 1;
    if (n < 9) {
        n = 9;
    }
    if (n > USP_PATH_MAX_POINTS) {
        n = USP_PATH_MAX_POINTS;
    }
    usp_path_point pts[USP_PATH_MAX_POINTS];
    double z_mid = 0.5 * (z_near + z_far);
    double z_amp = 0.5 * (z_near - z_far);
    for (size_t i = 0; i < n; ++i) {
        double f = (double)i / (double)(n - 1);
        double z = undulations > 0.0 ? (z_mid + z_amp * sin(USP_TAU * undulations * f)) : z_mid;
        pts[i] = (usp_path_point){
            .pos = {x0 + (x1 - x0) * f, base_y, z},
            .twist_rad = 0.0,
            .scale = 1.0,
            .z_bias = 0.0,
        };
    }
    return usp_path_build(out, USP_PATH_WAVE_DEPTH, false, pts, n, (usp_vec3){0.0, 0.0, 1.0});
}

bool usp_path_make_open_fan(usp_path *out, usp_vec3 center, double span_x, double depth_z, double arc_y,
                            double twist_amp, double scale_edge) {
    if (!out || !vec_ok(center) || !(isfinite(span_x) && span_x >= 1e-3 && span_x <= USP_MAX_COORD) ||
        !finite_bound(depth_z, USP_MAX_COORD) || !finite_bound(arc_y, USP_MAX_COORD) ||
        !finite_bound(twist_amp, USP_PI) || !(isfinite(scale_edge) && scale_edge >= 1e-4 && scale_edge <= 1e4)) {
        return false;
    }
    enum { N = 17 };
    usp_path_point pts[N];
    for (size_t i = 0; i < N; ++i) {
        double f = (double)i / (double)(N - 1);
        double t = 2.0 * f - 1.0;
        double t2 = t * t;
        pts[i] = (usp_path_point){
            .pos =
                {
                    center.x + (span_x * 0.5) * t,
                    center.y + arc_y * t2,
                    center.z - depth_z * t2,
                },
            .twist_rad = twist_amp * t,
            .scale = 1.0 + (scale_edge - 1.0) * t2,
            .z_bias = 0.0,
        };
    }
    return usp_path_build(out, USP_PATH_CATMULL_ROM, false, pts, N, (usp_vec3){0.0, 0.0, 1.0});
}

/* ------------------------------------------------------------------------- */
/* LUT lookup and sampling                                                   */
/* ------------------------------------------------------------------------- */

static bool path_valid(const usp_path *p) {
    return p != NULL && (unsigned)p->kind <= USP_PATH_WAVE_DEPTH && p->point_count >= 2 &&
           p->point_count <= USP_PATH_MAX_POINTS && isfinite(p->total_length) && p->total_length >= 1e-6 &&
           p->total_length <= 1e10 && p->lut_s[0] == 0.0 && isfinite(p->lut_s[USP_PATH_LUT_SAMPLES]) &&
           fabs(p->lut_s[USP_PATH_LUT_SAMPLES] - p->total_length) <= 1e-6 * fmax(1.0, p->total_length);
}

static size_t lut_find_lo(const usp_path *p, double s, size_t step) {
    size_t segs = USP_PATH_LUT_SAMPLES / step;
    size_t lo = 0;
    size_t hi = segs;
    while (lo + 1 < hi) {
        size_t mid = lo + ((hi - lo) >> 1);
        if (p->lut_s[mid * step] <= s) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return lo * step;
}

static void sample_lut_raw(const usp_path *p, double s, size_t step, usp_vec3 *pos_out, usp_vec3 *tan_out,
                           usp_vec3 *nrm_out, double *twist_out, double *scale_out, double *curv_out) {
    size_t i0 = lut_find_lo(p, s, step);
    size_t i1 = i0 + step;
    if (i1 > USP_PATH_LUT_SAMPLES) {
        i1 = USP_PATH_LUT_SAMPLES;
    }
    double s0 = p->lut_s[i0];
    double s1 = p->lut_s[i1];
    double ds = s1 - s0;
    double w = ds > 1e-15 ? clamp_d((s - s0) / ds, 0.0, 1.0) : 0.0;

    *pos_out = v_lerp(p->lut_pos[i0], p->lut_pos[i1], w);
    usp_vec3 t0 = p->lut_tan[i0];
    usp_vec3 t1 = p->lut_tan[i1];
    usp_vec3 tan = v_slerp_unit(t0, t1, w);
    usp_vec3 nrm = v_slerp_unit(p->lut_nrm[i0], p->lut_nrm[i1], w);
    usp_vec3 n_ortho = v_sub(nrm, v_mul(tan, v_dot(nrm, tan)));
    if (!v_norm(n_ortho, nrm_out)) {
        *nrm_out = v_any_perp(tan);
    }
    *tan_out = tan;
    *twist_out = p->lut_twist[i0] + (p->lut_twist[i1] - p->lut_twist[i0]) * w;
    *scale_out = clamp_d(p->lut_scale[i0] + (p->lut_scale[i1] - p->lut_scale[i0]) * w, 1e-6, 1e6);
    if (curv_out) {
        double dt = v_len(v_sub(t1, t0));
        double half_chord = clamp_d(0.5 * dt, 0.0, 1.0);
        *curv_out = ds > 1e-12 ? (2.0 * asin(half_chord) / ds) : 0.0;
    }
}

bool usp_path_sample_s(const usp_path *p, double s, usp_path_sample *out) {
    if (!path_valid(p) || !out || !finite_bound(s, USP_MAX_ARC)) {
        return false;
    }
    double s_clamped = p->closed ? wrap_s(s, p->total_length) : clamp_d(s, 0.0, p->total_length);
    usp_vec3 pos, tan, nrm_bishop, right, down, normal;
    double twist, scale, curv;
    sample_lut_raw(p, s_clamped, 1, &pos, &tan, &nrm_bishop, &twist, &scale, &curv);
    basis_from_bishop(p->kind, tan, nrm_bishop, twist, &right, &down, &normal);

    *out = (usp_path_sample){
        .pos = pos,
        .tangent = tan,
        .right = right,
        .down = down,
        .normal = normal,
        .s = s_clamped,
        .u = s_clamped / p->total_length,
        .curvature = curv,
        .twist_rad = twist,
        .scale = scale,
    };
    return true;
}

bool usp_path_sample_u(const usp_path *p, double u, usp_path_sample *out) {
    if (!path_valid(p) || !out || !finite_bound(u, USP_MAX_COORD)) {
        return false;
    }
    return usp_path_sample_s(p, u * p->total_length, out);
}

/* ------------------------------------------------------------------------- */
/* Camera & repeat validation, placement, and deterministic z_order          */
/* ------------------------------------------------------------------------- */

static bool camera_valid(const usp_path_camera *cam) {
    return cam != NULL && rect_ok(cam->viewport) && cam->viewport.width > 0.0 && cam->viewport.height > 0.0 &&
           isfinite(cam->focal) && cam->focal >= 1e-3 && cam->focal <= USP_MAX_COORD && rect_ok(cam->clip);
}

static bool repeat_valid(const usp_path_repeat *rep, double focal) {
    if (!rep || (unsigned)rep->quality > USP_PATH_QUALITY_PLANAR ||
        !(isfinite(rep->stride) && rep->stride >= 0.0 && rep->stride <= USP_MAX_COORD) ||
        !finite_bound(rep->phase_s, USP_MAX_ARC) ||
        !(isfinite(rep->item_width) && rep->item_width >= 1e-6 && rep->item_width <= USP_MAX_COORD) ||
        !(isfinite(rep->item_height) && rep->item_height >= 1e-6 && rep->item_height <= USP_MAX_COORD) ||
        !finite_bound(rep->focus_s, USP_MAX_ARC) ||
        !(isfinite(rep->defocus_falloff) && rep->defocus_falloff >= 0.0 && rep->defocus_falloff <= USP_MAX_COORD) ||
        !finite_bound(rep->min_z, USP_MAX_COORD) || !finite_bound(rep->max_z, USP_MAX_COORD) ||
        !(isfinite(rep->min_footprint_px) && rep->min_footprint_px >= 0.0 && rep->min_footprint_px <= USP_MAX_COORD)) {
        return false;
    }
    if (rep->min_z != 0.0 || rep->max_z != 0.0) {
        if (rep->min_z > rep->max_z || !(rep->max_z < focal)) {
            return false;
        }
    }
    return true;
}

static bool placement_before(const usp_path_placement *arr, size_t a, size_t b) {
    if (arr[a].z_depth != arr[b].z_depth) {
        return arr[a].z_depth < arr[b].z_depth;
    }
    return arr[a].index < arr[b].index;
}

static void sift_down(const usp_path_placement *arr, size_t *heap, size_t root, size_t end) {
    while (2 * root + 1 < end) {
        size_t child = 2 * root + 1;
        if (child + 1 < end && placement_before(arr, heap[child], heap[child + 1])) {
            ++child;
        }
        if (placement_before(arr, heap[root], heap[child])) {
            size_t t = heap[root];
            heap[root] = heap[child];
            heap[child] = t;
            root = child;
        } else {
            break;
        }
    }
}

static void assign_z_order(usp_path_placement *out, size_t count) {
    enum { STACK_SORT_CAP = 1024 };
    size_t vis_count = 0;
    for (size_t i = 0; i < count; ++i) {
        if (out[i].visible) {
            ++vis_count;
        }
    }
    if (vis_count == 0) {
        return;
    }
    if (vis_count <= STACK_SORT_CAP) {
        size_t order[STACK_SORT_CAP];
        size_t n = 0;
        for (size_t i = 0; i < count; ++i) {
            if (out[i].visible) {
                order[n++] = i;
            }
        }
        /* Max-heap sort ascending by (z_depth, index) in O(n log n) with zero heap allocation. */
        for (size_t start = n / 2; start > 0; --start) {
            sift_down(out, order, start - 1, n);
        }
        for (size_t end = n; end > 1; --end) {
            size_t t = order[end - 1];
            order[end - 1] = order[0];
            order[0] = t;
            sift_down(out, order, 0, end - 1);
        }
        for (size_t rank = 0; rank < n; ++rank) {
            out[order[rank]].z_order = (uint32_t)rank;
        }
        return;
    }
    /* Unbounded fallback for counts > 1024 without heap allocation. */
    for (size_t i = 0; i < count; ++i) {
        if (!out[i].visible) {
            continue;
        }
        uint32_t rank = 0;
        for (size_t j = 0; j < count; ++j) {
            if (j != i && out[j].visible && placement_before(out, j, i)) {
                ++rank;
            }
        }
        out[i].z_order = rank;
    }
}

static void compute_ribbon_planar_bounds(const usp_path *p, double *mid_x_out, double *span_x_out, double *mid_y_out) {
    double min_x = p->lut_pos[0].x;
    double max_x = min_x;
    double min_y = p->lut_pos[0].y;
    double max_y = min_y;
    for (size_t k = 1; k <= USP_PATH_LUT_SAMPLES; ++k) {
        min_x = fmin(min_x, p->lut_pos[k].x);
        max_x = fmax(max_x, p->lut_pos[k].x);
        min_y = fmin(min_y, p->lut_pos[k].y);
        max_y = fmax(max_y, p->lut_pos[k].y);
    }
    *mid_x_out = 0.5 * (min_x + max_x);
    *span_x_out = max_x - min_x;
    *mid_y_out = 0.5 * (min_y + max_y);
}

size_t usp_path_place(const usp_path *p, const usp_path_camera *cam, const usp_path_repeat *rep,
                      const uint64_t *stable_keys_opt, usp_path_placement *out, size_t cap) {
    if (!path_valid(p) || !camera_valid(cam) || !repeat_valid(rep, cam->focal)) {
        return 0;
    }
    if (rep->count == 0) {
        return 0;
    }
    if (!out || cap < rep->count) {
        return 0;
    }

    const double length = p->total_length;
    const double stride_s = rep->normalized_stride ? (rep->stride * length) : rep->stride;
    if (!finite_bound(stride_s, USP_MAX_ARC)) {
        return 0;
    }
    const usp_vec3 eye = {
        cam->viewport.x + cam->viewport.width * 0.5,
        cam->viewport.y + cam->viewport.height * 0.5,
        cam->focal,
    };
    const usp_rect eff_clip = rect_intersect(cam->viewport, cam->clip);
    const bool z_cull_active = (rep->min_z != 0.0 || rep->max_z != 0.0);
    const double focus_ref = p->closed ? wrap_s(rep->focus_s, length) : rep->focus_s;

    double rib_mid_x = 0.0, rib_span_x = 0.0, rib_mid_y = 0.0;
    if (rep->quality == USP_PATH_QUALITY_PLANAR && p->kind == USP_PATH_ELLIPSE_RIBBON) {
        compute_ribbon_planar_bounds(p, &rib_mid_x, &rib_span_x, &rib_mid_y);
    }

    for (size_t i = 0; i < rep->count; ++i) {
        double s_raw = rep->phase_s + (double)i * stride_s;
        uint64_t key = stable_keys_opt ? stable_keys_opt[i] : (uint64_t)(i + 1);
        uint64_t face_id = key != 0 ? key : (uint64_t)(i + 1);

        usp_path_placement pl = {
            .index = i,
            .stable_key = key,
            .z_order = UINT32_MAX,
        };

        double s = 0.0;
        if (p->closed) {
            pl.seam_wrapped = (s_raw < 0.0 || s_raw >= length);
            s = wrap_s(s_raw, length);
        } else {
            if (s_raw < -1e-9 || s_raw > length + 1e-9) {
                pl.s = s_raw;
                pl.u = s_raw / length;
                out[i] = pl;
                continue;
            }
            s = clamp_d(s_raw, 0.0, length);
        }

        double u = s / length;
        usp_vec3 pos, tan, nrm_bishop, right, down, normal;
        double twist, scale;

        if (rep->quality == USP_PATH_QUALITY_FULL) {
            sample_lut_raw(p, s, 1, &pos, &tan, &nrm_bishop, &twist, &scale, NULL);
            basis_from_bishop(p->kind, tan, nrm_bishop, twist, &right, &down, &normal);
        } else if (rep->quality == USP_PATH_QUALITY_CONSERVATIVE) {
            sample_lut_raw(p, s, 4, &pos, &tan, &nrm_bishop, &twist, &scale, NULL);
            pos.z *= 0.5;
            twist = clamp_d(twist, -0.25, 0.25);
            usp_vec3 flat_tan = {tan.x, tan.y, tan.z * 0.5};
            if (!v_norm(flat_tan, &tan)) {
                tan = (usp_vec3){1.0, 0.0, 0.0};
            }
            usp_vec3 n_proj = v_sub(nrm_bishop, v_mul(tan, v_dot(nrm_bishop, tan)));
            if (!v_norm(n_proj, &nrm_bishop)) {
                nrm_bishop = v_any_perp(tan);
            }
            basis_from_bishop(p->kind, tan, nrm_bishop, twist, &right, &down, &normal);
        } else {
            /* USP_PATH_QUALITY_PLANAR: flat z = 0, twist = 0 fallback preserving order and identity. */
            sample_lut_raw(p, s, 1, &pos, &tan, &nrm_bishop, &twist, &scale, NULL);
            if (p->kind == USP_PATH_ELLIPSE_RIBBON) {
                double u_signed = u <= 0.5 ? u : (u - 1.0);
                pos.x = rib_mid_x + u_signed * rib_span_x;
                pos.y = rib_mid_y;
            }
            pos.z = 0.0;
            right = (usp_vec3){1.0, 0.0, 0.0};
            down = (usp_vec3){0.0, 1.0, 0.0};
            normal = (usp_vec3){0.0, 0.0, 1.0};
        }

        double dist_s = fabs(s - focus_ref);
        if (p->closed && dist_s > 0.5 * length) {
            dist_s = length - dist_s;
        }
        double defocus = rep->defocus_falloff > 0.0 ? clamp_d(dist_s / rep->defocus_falloff, 0.0, 1.0) : 0.0;

        pl.s = s;
        pl.u = u;
        pl.z_depth = pos.z;
        pl.defocus = defocus;
        pl.frame = (usp_frame3){
            .center = pos,
            .right = right,
            .down = down,
            .normal = normal,
            .scale = scale,
            .clip = eff_clip,
        };
        pl.backface = (v_dot(normal, v_sub(eye, pos)) <= 0.0);

        usp_face face = {
            .id = face_id,
            .frame = pl.frame,
            .width = rep->item_width * scale,
            .height = rep->item_height * scale,
            .eye = eye,
        };
        if (!prepare_face(&face)) {
            pl.clipped = true;
            pl.visible = false;
            out[i] = pl;
            continue;
        }

        pl.face = face;
        bool outside_clip = (face.focus.count == 0);
        bool partial_clip = false;
        for (int c = 0; c < 4; ++c) {
            double cx = face.corners[c].x;
            double cy = face.corners[c].y;
            if (cx < eff_clip.x - 1e-9 || cx > eff_clip.x + eff_clip.width + 1e-9 || cy < eff_clip.y - 1e-9 ||
                cy > eff_clip.y + eff_clip.height + 1e-9) {
                partial_clip = true;
                break;
            }
        }
        pl.clipped = outside_clip || partial_clip;

        bool depth_culled = z_cull_active && (pos.z < rep->min_z || pos.z > rep->max_z);
        bool footprint_culled = rep->min_footprint_px > 0.0 && (face.bounds.width < rep->min_footprint_px ||
                                                                face.bounds.height < rep->min_footprint_px);
        bool bf_culled = rep->cull_backface && pl.backface;

        pl.visible = !outside_clip && !depth_culled && !footprint_culled && !bf_culled && face.bounds.width > 0.0 &&
                     face.bounds.height > 0.0;
        out[i] = pl;
    }

    assign_z_order(out, rep->count);
    return rep->count;
}

/* ------------------------------------------------------------------------- */
/* Inverse selection and seam-safe pointer projection                        */
/* ------------------------------------------------------------------------- */

bool usp_path_pick(const usp_path_placement *items, size_t count, double px, double py, usp_path_hit *out) {
    if (!items || !out || count == 0 || !isfinite(px) || !isfinite(py)) {
        return false;
    }
    bool found = false;
    size_t best_idx = 0;
    uint32_t best_zorder = 0;
    usp_hit3 best_hit = {0};

    for (size_t i = 0; i < count; ++i) {
        const usp_path_placement *it = &items[i];
        if (!it->visible || it->backface) {
            continue;
        }
        usp_hit3 h;
        if (!usp_face_hit(&it->face, px, py, &h)) {
            continue;
        }
        double tol = 16.0 * DBL_EPSILON * it->face.eye.z;
        if (!found || h.z > best_hit.z + tol || (fabs(h.z - best_hit.z) <= tol && it->z_order > best_zorder)) {
            found = true;
            best_idx = i;
            best_zorder = it->z_order;
            best_hit = h;
        }
    }
    if (!found) {
        return false;
    }
    const usp_path_placement *win = &items[best_idx];
    *out = (usp_path_hit){
        .index = win->index,
        .stable_key = win->stable_key,
        .s = win->s,
        .u_arc = win->u,
        .hit = best_hit,
    };
    return true;
}

static bool eval_screen_dist2(const usp_path *p, usp_vec3 eye, double base_s, double delta, double px, double py,
                              double *dist2_out, double *z_out, double *sx_out, double *sy_out) {
    double s = p->closed ? wrap_s(base_s + delta, p->total_length) : clamp_d(base_s + delta, 0.0, p->total_length);
    size_t i0 = lut_find_lo(p, s, 1);
    size_t i1 = i0 < USP_PATH_LUT_SAMPLES ? i0 + 1 : USP_PATH_LUT_SAMPLES;
    double ds = p->lut_s[i1] - p->lut_s[i0];
    double w = ds > 1e-15 ? clamp_d((s - p->lut_s[i0]) / ds, 0.0, 1.0) : 0.0;
    usp_vec3 pos = v_lerp(p->lut_pos[i0], p->lut_pos[i1], w);
    usp_vec3 proj;
    if (!project_pt(eye, pos, &proj)) {
        return false;
    }
    double dx = proj.x - px;
    double dy = proj.y - py;
    *dist2_out = dx * dx + dy * dy;
    if (z_out) {
        *z_out = proj.z;
    }
    if (sx_out) {
        *sx_out = proj.x;
    }
    if (sy_out) {
        *sy_out = proj.y;
    }
    return true;
}

bool usp_path_pointer_to_s(const usp_path *p, const usp_path_camera *cam, double px, double py, bool has_prev,
                           double prev_s, double trust_window_s, double *out_s) {
    if (!path_valid(p) || !camera_valid(cam) || !out_s || !finite_bound(px, USP_MAX_COORD) ||
        !finite_bound(py, USP_MAX_COORD)) {
        return false;
    }
    if (has_prev) {
        if (!finite_bound(prev_s, USP_MAX_ARC) ||
            !(isfinite(trust_window_s) && trust_window_s > 0.0 && trust_window_s <= USP_MAX_ARC)) {
            return false;
        }
    }

    const double length = p->total_length;
    const usp_vec3 eye = {
        cam->viewport.x + cam->viewport.width * 0.5,
        cam->viewport.y + cam->viewport.height * 0.5,
        cam->focal,
    };

    double base_s, d_lo, d_hi;
    if (has_prev) {
        if (p->closed) {
            base_s = wrap_s(prev_s, length);
            double half_w = fmin(trust_window_s, 0.5 * length);
            d_lo = -half_w;
            d_hi = half_w;
        } else {
            base_s = clamp_d(prev_s, 0.0, length);
            d_lo = fmax(-trust_window_s, -base_s);
            d_hi = fmin(trust_window_s, length - base_s);
        }
    } else {
        base_s = 0.0;
        d_lo = 0.0;
        d_hi = length;
    }

    const size_t steps = USP_PATH_LUT_SAMPLES;
    const double span = d_hi - d_lo;
    double step_d = span / (double)steps;

    bool found = false;
    double best_d = d_lo;
    double best_dist2 = DBL_MAX;
    double best_z = -DBL_MAX;

    bool prev_valid = false;
    double prev_d = d_lo;
    double prev_sx = 0.0;
    double prev_sy = 0.0;

    for (size_t k = 0; k <= steps; ++k) {
        double d = (k == steps) ? d_hi : (d_lo + step_d * (double)k);
        double d2, z, sx, sy;
        if (!eval_screen_dist2(p, eye, base_s, d, px, py, &d2, &z, &sx, &sy)) {
            prev_valid = false;
            continue;
        }
        bool better = !found || d2 < best_dist2 - 1e-6 || (!has_prev && fabs(d2 - best_dist2) <= 1e-6 && z > best_z);
        if (better) {
            found = true;
            best_d = d;
            best_dist2 = d2;
            best_z = z;
        }
        /* Sub-segment projection onto the 2D screen chord between consecutive samples. */
        if (prev_valid) {
            double ex = sx - prev_sx;
            double ey = sy - prev_sy;
            double e2 = ex * ex + ey * ey;
            if (e2 > 1e-12) {
                double t = clamp_d(((px - prev_sx) * ex + (py - prev_sy) * ey) / e2, 0.0, 1.0);
                if (t > 0.0 && t < 1.0) {
                    double cand_d = prev_d + t * (d - prev_d);
                    double cd2, cz;
                    if (eval_screen_dist2(p, eye, base_s, cand_d, px, py, &cd2, &cz, NULL, NULL)) {
                        bool cbetter = !found || cd2 < best_dist2 - 1e-6 ||
                                       (!has_prev && fabs(cd2 - best_dist2) <= 1e-6 && cz > best_z);
                        if (cbetter) {
                            found = true;
                            best_d = cand_d;
                            best_dist2 = cd2;
                            best_z = cz;
                        }
                    }
                }
            }
        }
        prev_valid = true;
        prev_d = d;
        prev_sx = sx;
        prev_sy = sy;
    }

    if (!found) {
        return false;
    }

    /* Local safeguarded golden-section refinement inside [best_d - step_d, best_d + step_d]. */
    if (step_d > 1e-12) {
        static const double INV_PHI = 0.61803398874989484820;
        double a = fmax(d_lo, best_d - step_d);
        double b = fmin(d_hi, best_d + step_d);
        double x1 = b - (b - a) * INV_PHI;
        double x2 = a + (b - a) * INV_PHI;
        double f1, f2;
        bool ok1 = eval_screen_dist2(p, eye, base_s, x1, px, py, &f1, NULL, NULL, NULL);
        bool ok2 = eval_screen_dist2(p, eye, base_s, x2, px, py, &f2, NULL, NULL, NULL);
        if (ok1 && ok2) {
            for (int iter = 0; iter < 32 && (b - a) > 1e-10 * fmax(1.0, length); ++iter) {
                if (f1 < f2) {
                    b = x2;
                    x2 = x1;
                    f2 = f1;
                    x1 = b - (b - a) * INV_PHI;
                    if (!eval_screen_dist2(p, eye, base_s, x1, px, py, &f1, NULL, NULL, NULL)) {
                        break;
                    }
                } else {
                    a = x1;
                    x1 = x2;
                    f1 = f2;
                    x2 = a + (b - a) * INV_PHI;
                    if (!eval_screen_dist2(p, eye, base_s, x2, px, py, &f2, NULL, NULL, NULL)) {
                        break;
                    }
                }
            }
            double mid = 0.5 * (a + b);
            double fmid;
            if (eval_screen_dist2(p, eye, base_s, mid, px, py, &fmid, NULL, NULL, NULL) && fmid < best_dist2) {
                best_d = mid;
            }
        }
    }

    double res = p->closed ? wrap_s(base_s + best_d, length) : clamp_d(base_s + best_d, 0.0, length);
    *out_s = res;
    return true;
}

/* ------------------------------------------------------------------------- */
/* Canonical serializable recipe: init, FNV-1a64 hash, text codec, replay    */
/* ------------------------------------------------------------------------- */

static const char *const KIND_NAMES[] = {
    [USP_PATH_POLYLINE] = "polyline",
    [USP_PATH_CATMULL_ROM] = "catmull_rom",
    [USP_PATH_CUBIC_BEZIER] = "cubic_bezier",
    [USP_PATH_ARC] = "arc",
    [USP_PATH_ELLIPSE_RIBBON] = "ellipse_ribbon",
    [USP_PATH_ROSETTE_FAN] = "rosette_fan",
    [USP_PATH_VERTICAL_SPINE] = "vertical_spine",
    [USP_PATH_WAVE_DEPTH] = "wave_depth",
};

static const char *const QUALITY_NAMES[] = {
    [USP_PATH_QUALITY_FULL] = "full",
    [USP_PATH_QUALITY_CONSERVATIVE] = "conservative",
    [USP_PATH_QUALITY_PLANAR] = "planar",
};

static bool recipe_validate(const usp_path_recipe *r, usp_path *built_out) {
    if (!r || r->version != USP_PATH_RECIPE_VER || (unsigned)r->kind > USP_PATH_WAVE_DEPTH || r->point_count < 2 ||
        r->point_count > USP_PATH_MAX_POINTS || !vec_ok(r->up_hint) || !camera_valid(&r->camera) ||
        !repeat_valid(&r->repeat, r->camera.focal)) {
        return false;
    }
    usp_path local_path;
    usp_path *target = built_out ? built_out : &local_path;
    return usp_path_build(target, r->kind, r->closed, r->points, r->point_count, r->up_hint);
}

bool usp_path_recipe_init(usp_path_recipe *out, const usp_path *p, const usp_path_camera *cam,
                          const usp_path_repeat *rep) {
    if (!out || !path_valid(p) || !camera_valid(cam) || !repeat_valid(rep, cam->focal)) {
        return false;
    }
    usp_path_recipe tmp = {
        .version = USP_PATH_RECIPE_VER,
        .kind = p->kind,
        .closed = p->closed,
        .point_count = (uint32_t)p->point_count,
        .up_hint = p->up_hint,
        .camera = *cam,
        .repeat = *rep,
    };
    for (size_t i = 0; i < p->point_count; ++i) {
        tmp.points[i] = p->points[i];
    }
    *out = tmp;
    return true;
}

static void fnv_u8(uint64_t *h, uint8_t b) {
    *h = (*h ^ (uint64_t)b) * UINT64_C(1099511628211);
}

static void fnv_u32(uint64_t *h, uint32_t v) {
    for (int i = 0; i < 4; ++i) {
        fnv_u8(h, (uint8_t)((v >> (8 * i)) & 0xFFu));
    }
}

static void fnv_u64(uint64_t *h, uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        fnv_u8(h, (uint8_t)((v >> (8 * i)) & 0xFFu));
    }
}

static void fnv_f64(uint64_t *h, double d) {
    double v = norm_zero(d);
    uint64_t bits = 0;
    memcpy(&bits, &v, sizeof bits);
    fnv_u64(h, bits);
}

static void fnv_vec3(uint64_t *h, usp_vec3 v) {
    fnv_f64(h, v.x);
    fnv_f64(h, v.y);
    fnv_f64(h, v.z);
}

static void fnv_rect(uint64_t *h, usp_rect r) {
    fnv_f64(h, r.x);
    fnv_f64(h, r.y);
    fnv_f64(h, r.width);
    fnv_f64(h, r.height);
}

uint64_t usp_path_recipe_hash(const usp_path_recipe *r) {
    if (!r) {
        return 0;
    }
    uint64_t h = UINT64_C(14695981039346656037);
    fnv_u32(&h, r->version);
    fnv_u32(&h, (uint32_t)r->kind);
    fnv_u8(&h, r->closed ? 1u : 0u);
    uint32_t n = r->point_count <= USP_PATH_MAX_POINTS ? r->point_count : (uint32_t)USP_PATH_MAX_POINTS;
    fnv_u32(&h, n);
    for (uint32_t i = 0; i < n; ++i) {
        fnv_vec3(&h, r->points[i].pos);
        fnv_f64(&h, r->points[i].twist_rad);
        fnv_f64(&h, r->points[i].scale);
        fnv_f64(&h, r->points[i].z_bias);
    }
    fnv_vec3(&h, r->up_hint);
    fnv_rect(&h, r->camera.viewport);
    fnv_f64(&h, r->camera.focal);
    fnv_rect(&h, r->camera.clip);
    fnv_u64(&h, (uint64_t)r->repeat.count);
    fnv_f64(&h, r->repeat.stride);
    fnv_u8(&h, r->repeat.normalized_stride ? 1u : 0u);
    fnv_f64(&h, r->repeat.phase_s);
    fnv_f64(&h, r->repeat.item_width);
    fnv_f64(&h, r->repeat.item_height);
    fnv_f64(&h, r->repeat.focus_s);
    fnv_f64(&h, r->repeat.defocus_falloff);
    fnv_f64(&h, r->repeat.min_z);
    fnv_f64(&h, r->repeat.max_z);
    fnv_f64(&h, r->repeat.min_footprint_px);
    fnv_u8(&h, r->repeat.cull_backface ? 1u : 0u);
    fnv_u32(&h, (uint32_t)r->repeat.quality);
    return h;
}

typedef struct text_writer {
    char *buf;
    size_t cap;
    size_t len;
    bool overflow;
} text_writer;

static void tw_append_line(text_writer *w, const char *line, int n) {
    if (n < 0) {
        w->overflow = true;
        return;
    }
    size_t add = (size_t)n;
    if (w->buf) {
        if (w->len + add + 1 <= w->cap) {
            memcpy(w->buf + w->len, line, add);
            w->buf[w->len + add] = '\0';
        } else {
            w->overflow = true;
        }
    }
    w->len += add;
}

static bool encode_pass(const usp_path_recipe *r, text_writer *w) {
    char line[512];
    int n = snprintf(line, sizeof line, "usp_path_recipe %" PRIu32 "\n", r->version);
    if (n <= 0 || (size_t)n >= sizeof line) {
        return false;
    }
    tw_append_line(w, line, n);

    n = snprintf(line, sizeof line, "kind %s\nclosed %u\nup %.17g %.17g %.17g\n", KIND_NAMES[r->kind],
                 r->closed ? 1u : 0u, norm_zero(r->up_hint.x), norm_zero(r->up_hint.y), norm_zero(r->up_hint.z));
    if (n <= 0 || (size_t)n >= sizeof line) {
        return false;
    }
    tw_append_line(w, line, n);

    const usp_path_camera *c = &r->camera;
    n = snprintf(line, sizeof line, "camera %.17g %.17g %.17g %.17g %.17g %.17g %.17g %.17g %.17g\n",
                 norm_zero(c->viewport.x), norm_zero(c->viewport.y), norm_zero(c->viewport.width),
                 norm_zero(c->viewport.height), norm_zero(c->focal), norm_zero(c->clip.x), norm_zero(c->clip.y),
                 norm_zero(c->clip.width), norm_zero(c->clip.height));
    if (n <= 0 || (size_t)n >= sizeof line) {
        return false;
    }
    tw_append_line(w, line, n);

    const usp_path_repeat *rp = &r->repeat;
    n = snprintf(line, sizeof line, "repeat %zu %.17g %u %.17g %.17g %.17g %.17g %.17g %.17g %.17g %.17g %u %s\n",
                 rp->count, norm_zero(rp->stride), rp->normalized_stride ? 1u : 0u, norm_zero(rp->phase_s),
                 norm_zero(rp->item_width), norm_zero(rp->item_height), norm_zero(rp->focus_s),
                 norm_zero(rp->defocus_falloff), norm_zero(rp->min_z), norm_zero(rp->max_z),
                 norm_zero(rp->min_footprint_px), rp->cull_backface ? 1u : 0u, QUALITY_NAMES[rp->quality]);
    if (n <= 0 || (size_t)n >= sizeof line) {
        return false;
    }
    tw_append_line(w, line, n);

    n = snprintf(line, sizeof line, "points %" PRIu32 "\n", r->point_count);
    if (n <= 0 || (size_t)n >= sizeof line) {
        return false;
    }
    tw_append_line(w, line, n);

    for (uint32_t i = 0; i < r->point_count; ++i) {
        const usp_path_point *pt = &r->points[i];
        n = snprintf(line, sizeof line, "p %.17g %.17g %.17g %.17g %.17g %.17g\n", norm_zero(pt->pos.x),
                     norm_zero(pt->pos.y), norm_zero(pt->pos.z), norm_zero(pt->twist_rad), norm_zero(pt->scale),
                     norm_zero(pt->z_bias));
        if (n <= 0 || (size_t)n >= sizeof line) {
            return false;
        }
        tw_append_line(w, line, n);
    }
    return !w->overflow;
}

bool usp_path_recipe_encode(const usp_path_recipe *r, char *buf, size_t cap, size_t *out_len) {
    if (!recipe_validate(r, NULL)) {
        return false;
    }
    if (!buf && cap > 0) {
        return false;
    }
    if (!buf && !out_len) {
        return false;
    }
    /* Dry-run sizing pass guarantees buf and *out_len stay untouched on insufficient cap. */
    text_writer measure = {.buf = NULL, .cap = 0, .len = 0, .overflow = false};
    if (!encode_pass(r, &measure)) {
        return false;
    }
    if (!buf) {
        *out_len = measure.len;
        return true;
    }
    if (cap < measure.len + 1) {
        return false;
    }
    text_writer write = {.buf = buf, .cap = cap, .len = 0, .overflow = false};
    if (!encode_pass(r, &write) || write.len != measure.len) {
        return false;
    }
    if (out_len) {
        *out_len = write.len;
    }
    return true;
}

typedef struct line_cursor {
    const char *cur;
    const char *end;
} line_cursor;

static bool next_line(line_cursor *lc, char *out, size_t cap) {
    if (lc->cur >= lc->end) {
        return false;
    }
    const char *start = lc->cur;
    const char *nl = start;
    while (nl < lc->end && *nl != '\n') {
        if (*nl == '\0') {
            return false;
        }
        ++nl;
    }
    size_t len = (size_t)(nl - start);
    if (len > 0 && start[len - 1] == '\r') {
        --len;
    }
    if (len == 0 || len >= cap) {
        return false;
    }
    memcpy(out, start, len);
    out[len] = '\0';
    lc->cur = (nl < lc->end) ? (nl + 1) : lc->end;
    return true;
}

static bool next_token(const char **p, char *tok, size_t cap) {
    const char *s = *p;
    while (*s == ' ' || *s == '\t') {
        ++s;
    }
    if (!*s) {
        return false;
    }
    const char *start = s;
    while (*s && *s != ' ' && *s != '\t') {
        ++s;
    }
    size_t len = (size_t)(s - start);
    if (len == 0 || len >= cap) {
        return false;
    }
    memcpy(tok, start, len);
    tok[len] = '\0';
    *p = s;
    return true;
}

static bool line_done(const char *p) {
    while (*p == ' ' || *p == '\t') {
        ++p;
    }
    return *p == '\0';
}

static bool parse_f64(const char **p, double limit, double *out) {
    char tok[64];
    if (!next_token(p, tok, sizeof tok)) {
        return false;
    }
    char *endp = NULL;
    errno = 0;
    double v = strtod(tok, &endp);
    if (endp == tok || *endp != '\0' || !isfinite(v) || fabs(v) > limit) {
        return false;
    }
    if (errno == ERANGE && fabs(v) > 1.0) {
        return false;
    }
    *out = norm_zero(v);
    return true;
}

static bool parse_u64(const char **p, uint64_t max_val, uint64_t *out) {
    char tok[64];
    if (!next_token(p, tok, sizeof tok) || tok[0] < '0' || tok[0] > '9') {
        return false;
    }
    char *endp = NULL;
    errno = 0;
    unsigned long long v = strtoull(tok, &endp, 10);
    if (endp == tok || *endp != '\0' || errno == ERANGE || v > max_val) {
        return false;
    }
    *out = (uint64_t)v;
    return true;
}

static bool parse_bool01(const char **p, bool *out) {
    uint64_t v = 0;
    if (!parse_u64(p, 1, &v)) {
        return false;
    }
    *out = v != 0;
    return true;
}

bool usp_path_recipe_decode(const char *buf, size_t len, usp_path_recipe *out) {
    if (!buf || !out || len == 0 || len > 65536) {
        return false;
    }
    for (size_t i = 0; i < len; ++i) {
        if (buf[i] == '\0') {
            return false;
        }
    }

    usp_path_recipe tmp = {0};
    line_cursor lc = {.cur = buf, .end = buf + len};
    char line[512];
    char key[64];
    const char *p;

    /* 1. Header: usp_path_recipe <version> */
    if (!next_line(&lc, line, sizeof line)) {
        return false;
    }
    p = line;
    uint64_t ver = 0;
    if (!next_token(&p, key, sizeof key) || strcmp(key, "usp_path_recipe") != 0 || !parse_u64(&p, UINT32_MAX, &ver) ||
        !line_done(p) || ver != USP_PATH_RECIPE_VER) {
        return false;
    }
    tmp.version = (uint32_t)ver;

    /* 2. kind <name> */
    if (!next_line(&lc, line, sizeof line)) {
        return false;
    }
    p = line;
    char kind_tok[64];
    if (!next_token(&p, key, sizeof key) || strcmp(key, "kind") != 0 || !next_token(&p, kind_tok, sizeof kind_tok) ||
        !line_done(p)) {
        return false;
    }
    bool kind_found = false;
    for (size_t i = 0; i < sizeof KIND_NAMES / sizeof *KIND_NAMES; ++i) {
        if (strcmp(kind_tok, KIND_NAMES[i]) == 0) {
            tmp.kind = (usp_path_kind)i;
            kind_found = true;
            break;
        }
    }
    if (!kind_found) {
        return false;
    }

    /* 3. closed <0|1> */
    if (!next_line(&lc, line, sizeof line)) {
        return false;
    }
    p = line;
    if (!next_token(&p, key, sizeof key) || strcmp(key, "closed") != 0 || !parse_bool01(&p, &tmp.closed) ||
        !line_done(p)) {
        return false;
    }

    /* 4. up <x> <y> <z> */
    if (!next_line(&lc, line, sizeof line)) {
        return false;
    }
    p = line;
    if (!next_token(&p, key, sizeof key) || strcmp(key, "up") != 0 || !parse_f64(&p, USP_MAX_COORD, &tmp.up_hint.x) ||
        !parse_f64(&p, USP_MAX_COORD, &tmp.up_hint.y) || !parse_f64(&p, USP_MAX_COORD, &tmp.up_hint.z) ||
        !line_done(p)) {
        return false;
    }

    /* 5. camera <vx> <vy> <vw> <vh> <focal> <cx> <cy> <cw> <ch> */
    if (!next_line(&lc, line, sizeof line)) {
        return false;
    }
    p = line;
    if (!next_token(&p, key, sizeof key) || strcmp(key, "camera") != 0 ||
        !parse_f64(&p, USP_MAX_COORD, &tmp.camera.viewport.x) ||
        !parse_f64(&p, USP_MAX_COORD, &tmp.camera.viewport.y) ||
        !parse_f64(&p, USP_MAX_COORD, &tmp.camera.viewport.width) ||
        !parse_f64(&p, USP_MAX_COORD, &tmp.camera.viewport.height) ||
        !parse_f64(&p, USP_MAX_COORD, &tmp.camera.focal) || !parse_f64(&p, USP_MAX_COORD, &tmp.camera.clip.x) ||
        !parse_f64(&p, USP_MAX_COORD, &tmp.camera.clip.y) || !parse_f64(&p, USP_MAX_COORD, &tmp.camera.clip.width) ||
        !parse_f64(&p, USP_MAX_COORD, &tmp.camera.clip.height) || !line_done(p)) {
        return false;
    }

    /* 6. repeat <count> <stride> <norm_stride> <phase_s> <w> <h> <focus_s> <falloff> <min_z> <max_z> <min_fp> <cull_bf> <quality> */
    if (!next_line(&lc, line, sizeof line)) {
        return false;
    }
    p = line;
    uint64_t rep_count = 0;
    char qual_tok[64];
    if (!next_token(&p, key, sizeof key) || strcmp(key, "repeat") != 0 || !parse_u64(&p, SIZE_MAX, &rep_count) ||
        !parse_f64(&p, USP_MAX_COORD, &tmp.repeat.stride) || !parse_bool01(&p, &tmp.repeat.normalized_stride) ||
        !parse_f64(&p, USP_MAX_ARC, &tmp.repeat.phase_s) || !parse_f64(&p, USP_MAX_COORD, &tmp.repeat.item_width) ||
        !parse_f64(&p, USP_MAX_COORD, &tmp.repeat.item_height) || !parse_f64(&p, USP_MAX_ARC, &tmp.repeat.focus_s) ||
        !parse_f64(&p, USP_MAX_COORD, &tmp.repeat.defocus_falloff) ||
        !parse_f64(&p, USP_MAX_COORD, &tmp.repeat.min_z) || !parse_f64(&p, USP_MAX_COORD, &tmp.repeat.max_z) ||
        !parse_f64(&p, USP_MAX_COORD, &tmp.repeat.min_footprint_px) || !parse_bool01(&p, &tmp.repeat.cull_backface) ||
        !next_token(&p, qual_tok, sizeof qual_tok) || !line_done(p)) {
        return false;
    }
    tmp.repeat.count = (size_t)rep_count;
    bool qual_found = false;
    for (size_t i = 0; i < sizeof QUALITY_NAMES / sizeof *QUALITY_NAMES; ++i) {
        if (strcmp(qual_tok, QUALITY_NAMES[i]) == 0) {
            tmp.repeat.quality = (usp_path_quality)i;
            qual_found = true;
            break;
        }
    }
    if (!qual_found) {
        return false;
    }

    /* 7. points <n> */
    if (!next_line(&lc, line, sizeof line)) {
        return false;
    }
    p = line;
    uint64_t pt_count = 0;
    if (!next_token(&p, key, sizeof key) || strcmp(key, "points") != 0 ||
        !parse_u64(&p, USP_PATH_MAX_POINTS, &pt_count) || !line_done(p) || pt_count < 2) {
        return false;
    }
    tmp.point_count = (uint32_t)pt_count;

    /* 8. n lines of: p <x> <y> <z> <twist> <scale> <z_bias> */
    for (uint32_t i = 0; i < tmp.point_count; ++i) {
        if (!next_line(&lc, line, sizeof line)) {
            return false;
        }
        p = line;
        usp_path_point *pt = &tmp.points[i];
        if (!next_token(&p, key, sizeof key) || strcmp(key, "p") != 0 || !parse_f64(&p, USP_MAX_COORD, &pt->pos.x) ||
            !parse_f64(&p, USP_MAX_COORD, &pt->pos.y) || !parse_f64(&p, USP_MAX_COORD, &pt->pos.z) ||
            !parse_f64(&p, 1e6, &pt->twist_rad) || !parse_f64(&p, 1e6, &pt->scale) ||
            !parse_f64(&p, USP_MAX_COORD, &pt->z_bias) || !line_done(p)) {
            return false;
        }
    }

    /* Reject any trailing data after the final point line. */
    if (lc.cur != lc.end) {
        return false;
    }
    if (!recipe_validate(&tmp, NULL)) {
        return false;
    }
    *out = tmp;
    return true;
}

bool usp_path_place_recipe(const usp_path_recipe *r, const uint64_t *keys, usp_path_placement *out, size_t cap,
                           size_t *out_count) {
    usp_path path;
    if (!recipe_validate(r, &path)) {
        return false;
    }
    if (r->repeat.count == 0) {
        if (out_count) {
            *out_count = 0;
        }
        return true;
    }
    if (!out || cap < r->repeat.count) {
        return false;
    }
    size_t placed = usp_path_place(&path, &r->camera, &r->repeat, keys, out, cap);
    if (placed != r->repeat.count) {
        return false;
    }
    if (out_count) {
        *out_count = placed;
    }
    return true;
}
