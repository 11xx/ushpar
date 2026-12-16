#include <ushpar/projection.h>

#include <float.h>
#include <math.h>
#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif
#ifdef __FAST_MATH__
#error "Projection requires finite checks"
#endif

static usp_vec3 sum(usp_vec3 a, usp_vec3 b) {
    return (usp_vec3){a.x + b.x, a.y + b.y, a.z + b.z};
}

static usp_vec3 sub(usp_vec3 a, usp_vec3 b) {
    return (usp_vec3){a.x - b.x, a.y - b.y, a.z - b.z};
}

static usp_vec3 mul(usp_vec3 a, double t) {
    return (usp_vec3){a.x * t, a.y * t, a.z * t};
}

static double dot(usp_vec3 a, usp_vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static bool point(usp_vec3 v) {
    return fabs(v.x) <= 1e9 && fabs(v.y) <= 1e9 && fabs(v.z) <= 1e9;
}

static bool box(usp_rect r) {
    return fabs(r.x) <= 1e9 && fabs(r.y) <= 1e9 && r.width >= 0 && r.height >= 0 && r.width <= 1e9 && r.height <= 1e9;
}

static usp_rect intersect(usp_rect a, usp_rect b) {
    double x = fmax(a.x, b.x), y = fmax(a.y, b.y);
    double right = fmin(a.x + a.width, b.x + b.width), bottom = fmin(a.y + a.height, b.y + b.height);
    return (usp_rect){x, y, fmax(0, right - x), fmax(0, bottom - y)};
}

static usp_vec3 world(const usp_frame3 *parent, usp_vec3 v) {
    return sum(sum(mul(parent->right, v.x), mul(parent->down, v.y)), mul(parent->normal, v.z));
}

static usp_vec3 local(const usp_frame3 *frame, usp_vec3 v) {
    return (usp_vec3){dot(frame->right, v), dot(frame->down, v), dot(frame->normal, v)};
}

bool usp_projection_begin(usp_projection *s, usp_rect viewport, double focal) {
    if (!s || !box(viewport) || !(viewport.width > 0 && viewport.height > 0 && focal >= 1e-3 && focal <= 1e9)) {
        return false;
    }
    *s = (usp_projection){.eye = {viewport.x + viewport.width * .5, viewport.y + viewport.height * .5, focal}};
    s->stack[0] =
        (usp_frame3){.right = {1, 0, 0}, .down = {0, 1, 0}, .normal = {0, 0, 1}, .scale = 1, .clip = viewport};
    return true;
}

bool usp_projection_push(usp_projection *s, usp_pose pose, const usp_rect *clip) {
    if (!s || s->depth >= USP_PROJECTION_DEPTH || (clip && !box(*clip)) || !point(pose.center) ||
        !isfinite(pose.pitch) || !isfinite(pose.yaw) || !isfinite(pose.roll)) {
        return false;
    }
    const usp_frame3 *p = &s->stack[s->depth];
    double scale = pose.scale * p->scale;
    usp_vec3 center = sum(p->center, world(p, mul(pose.center, p->scale)));
    if (!point(center) || !(scale >= 1e-8 && scale <= 1e8)) {
        return false;
    }
    double cy = cos(pose.yaw), sy = sin(pose.yaw);
    double cp = cos(pose.pitch), sp = sin(pose.pitch);
    double cr = cos(pose.roll), sr = sin(pose.roll);
    usp_frame3 f = {
        .center = center,
        .right = world(p, (usp_vec3){cy * cr + sy * sp * sr, cp * sr, -sy * cr + cy * sp * sr}),
        .down = world(p, (usp_vec3){-cy * sr + sy * sp * cr, cp * cr, sy * sr + cy * sp * cr}),
        .normal = world(p, (usp_vec3){sy * cp, -sp, cy * cp}),
        .scale = scale,
        .clip = clip ? intersect(p->clip, *clip) : p->clip,
    };
    s->stack[++s->depth] = f;
    return true;
}

bool usp_projection_pop(usp_projection *s) {
    if (!s || !s->depth || s->depth > USP_PROJECTION_DEPTH) {
        return false;
    }
    --s->depth;
    return true;
}

static bool project(usp_vec3 eye, usp_vec3 v, usp_vec3 *result) {
    double distance = eye.z - v.z;
    if (!point(v) || !(distance > eye.z * 1e-6)) {
        return false;
    }
    double k = eye.z / distance;
    *result = (usp_vec3){eye.x + k * (v.x - eye.x), eye.y + k * (v.y - eye.y), v.z};
    return true;
}

static bool append(usp_outline *p, usp_vec3 v) {
    if (p->count >= USP_OUTLINE_LIMIT) {
        return false;
    }
    p->points[p->count++] = v;
    return true;
}

static double side(usp_vec3 v, int edge, double limit) {
    double d = (edge < 2 ? v.x : v.y) - limit;
    return edge % 2 ? -d : d;
}

/* Intersections interpolate reciprocal eye distance in screen space. */
static bool clipped(usp_vec3 corners[4], double focal, usp_rect clip, usp_outline *out) {
    usp_outline a = {0};
    if (!(clip.width > 0 && clip.height > 0)) {
        *out = a;
        return true;
    }
    for (int i = 0; i < 4; i++) {
        append(&a, corners[i]);
    }
    const double limits[] = {clip.x, clip.x + clip.width, clip.y, clip.y + clip.height};
    for (int edge = 0; edge < 4 && a.count; edge++) {
        usp_outline b = {0};
        usp_vec3 prev = a.points[a.count - 1];
        double d = side(prev, edge, limits[edge]);
        for (size_t i = 0; i < a.count; i++) {
            usp_vec3 cur = a.points[i];
            double e = side(cur, edge, limits[edge]);
            if ((d < 0 && e > 0) || (d > 0 && e < 0)) {
                double t = d / (d - e);
                usp_vec3 v = sum(prev, mul(sub(cur, prev), t));
                if (edge < 2) {
                    v.x = limits[edge];
                } else {
                    v.y = limits[edge];
                }
                v.z = focal - 1 / ((1 - t) / (focal - prev.z) + t / (focal - cur.z));
                if (!append(&b, v)) {
                    return false;
                }
            }
            if (e >= 0 && !append(&b, cur)) {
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

static usp_vec3 corner(const usp_face *q, int i) {
    double x = (i == 1 || i == 2) ? .5 : -.5, y = i >= 2 ? .5 : -.5;
    return sum(q->frame.center, sum(mul(q->frame.right, q->width * x), mul(q->frame.down, q->height * y)));
}

static bool prepare(usp_face *q) {
    const usp_frame3 *frame = &q->frame;
    q->plane = dot(frame->normal, sub(frame->center, q->eye));
    for (int i = 0; i < 4; i++) {
        if (!project(q->eye, corner(q, i), &q->corners[i])) {
            return false;
        }
    }
    if (!clipped(q->corners, q->eye.z, frame->clip, &q->focus)) {
        return false;
    }
    q->bounds = (usp_rect){0};
    if (fabs(q->plane) < q->eye.z * 1e-12 || !q->focus.count) {
        q->focus.count = 0;
        return true;
    }
    double x = q->focus.points[0].x, y = q->focus.points[0].y, r = x, b = y;
    for (size_t i = 1; i < q->focus.count; i++) {
        usp_vec3 v = q->focus.points[i];
        x = fmin(x, v.x);
        y = fmin(y, v.y);
        r = fmax(r, v.x);
        b = fmax(b, v.y);
    }
    q->bounds = (usp_rect){x, y, r - x, b - y};
    return true;
}

bool usp_projection_add(usp_projection *s, uint64_t id, double width, double height) {
    if (!s || !id || s->depth > USP_PROJECTION_DEPTH || s->count >= USP_PROJECTION_LIMIT) {
        return false;
    }
    for (size_t i = 0; i < s->count; i++) {
        if (s->faces[i].id == id) {
            return false;
        }
    }
    usp_frame3 f = s->stack[s->depth];
    usp_face q = {.id = id, .frame = f, .width = width * f.scale, .height = height * f.scale, .eye = s->eye};
    if (!(q.width >= 1e-6 && q.height >= 1e-6) || !prepare(&q)) {
        return false;
    }
    s->faces[s->count++] = q;
    return true;
}

bool usp_face_hit(const usp_face *q, double x, double y, usp_hit3 *hit) {
    if (!q || !hit || !q->focus.count ||
        !(x >= q->bounds.x && x <= q->bounds.x + q->bounds.width && y >= q->bounds.y &&
          y <= q->bounds.y + q->bounds.height)) {
        return false;
    }
    const usp_frame3 *f = &q->frame;
    if (x >= f->clip.x + f->clip.width || y >= f->clip.y + f->clip.height) {
        return false;
    }
    usp_vec3 ray = {x - q->eye.x, y - q->eye.y, -q->eye.z};
    double divisor = dot(f->normal, ray);
    if (divisor == 0) {
        return false;
    }
    double t = q->plane / divisor;
    usp_vec3 delta = sum(sub(q->eye, f->center), mul(ray, t));
    double u = .5 + dot(delta, f->right) / q->width;
    double v = .5 + dot(delta, f->down) / q->height;
    if (!(t > 0 && u >= 0 && u < 1 && v >= 0 && v < 1)) {
        return false;
    }
    *hit = (usp_hit3){q->id, u, v, q->eye.z * (1 - t)};
    return true;
}

bool usp_projection_pick(const usp_projection *s, double x, double y, usp_hit3 *hit) {
    if (!s || !hit || s->count > USP_PROJECTION_LIMIT) {
        return false;
    }
    bool found = false;
    usp_hit3 best = {0};
    for (size_t i = 0; i < s->count; i++) {
        usp_hit3 h;
        if (usp_face_hit(&s->faces[i], x, y, &h) && (!found || h.z >= best.z - 16 * DBL_EPSILON * s->eye.z)) {
            best = h;
            found = true;
        }
    }
    if (found) {
        *hit = best;
    }
    return found;
}

bool usp_face_light(const usp_face *q, usp_vec3 direction, double floor_y, usp_illumination *out) {
    if (!q || !out || !point(direction) || !(direction.y < 0) || !isfinite(floor_y)) {
        return false;
    }
    double magnitude = sqrt(dot(direction, direction));
    usp_vec3 view = sub(q->eye, q->frame.center);
    double distance = sqrt(dot(view, view));
    if (!(magnitude > 0 && distance > 0)) {
        return false;
    }
    usp_illumination light = {
        .key = local(&q->frame, mul(direction, 1 / magnitude)),
        .eye = local(&q->frame, mul(view, 1 / distance)),
        .reflection = *q,
    };
    usp_vec3 shadow[4];
    for (int i = 0; i < 4; i++) {
        usp_vec3 v = corner(q, i);
        if (v.y > floor_y) {
            return false;
        }
        usp_vec3 cast = sum(v, mul(direction, (floor_y - v.y) / direction.y));
        if (!project(q->eye, cast, &shadow[i])) {
            return false;
        }
    }
    usp_frame3 *frame = &light.reflection.frame;
    frame->center.y = 2 * floor_y - frame->center.y;
    frame->right.y *= -1;
    frame->down.y *= -1;
    frame->normal.y *= -1;
    if (!prepare(&light.reflection) || !clipped(shadow, q->eye.z, frame->clip, &light.shadow)) {
        return false;
    }
    *out = light;
    return true;
}
