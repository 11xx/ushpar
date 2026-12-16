#include <ushpar/projection.h>

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define V(x, y, z) ((usp_vec3){(x), (y), (z)})
#define EQ(a, b) (fabs((a) - (b)) <= 1e-11)
#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fprintf(stderr, "light:%d: %s\n", __LINE__, #cond);                                                        \
            exit(EXIT_FAILURE);                                                                                        \
        }                                                                                                              \
    } while (0)

static bool eq3(usp_vec3 a, usp_vec3 b) {
    return EQ(a.x, b.x) && EQ(a.y, b.y) && EQ(a.z, b.z);
}

static double vdot(usp_vec3 a, usp_vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static usp_vec3 rot(usp_pose p, usp_vec3 v) {
    double c = cos(p.roll), s = sin(p.roll);
    usp_vec3 r = {c * v.x - s * v.y, s * v.x + c * v.y, v.z};
    c = cos(p.pitch), s = sin(p.pitch);
    usp_vec3 q = {r.x, c * r.y - s * r.z, s * r.y + c * r.z};
    c = cos(p.yaw), s = sin(p.yaw);
    return V(c * q.x + s * q.z, q.y, -s * q.x + c * q.z);
}

static usp_vec3 persp(usp_vec3 eye, usp_vec3 v) {
    double k = eye.z / (eye.z - v.z);
    return V(eye.x + k * (v.x - eye.x), eye.y + k * (v.y - eye.y), v.z);
}

static void expect_fail(const usp_face *f, usp_vec3 dir, double floor_y) {
    usp_illumination out, saved;
    memset(&out, 0xA5, sizeof out);
    memcpy(&saved, &out, sizeof out);
    CHECK(!usp_face_light(f, dir, floor_y, &out) && memcmp(&out, &saved, sizeof out) == 0);
}

static void flat_plane(void) {
    usp_projection s;
    usp_pose p = {.center = {400, 350, 0}, .scale = 1};
    CHECK(usp_projection_begin(&s, (usp_rect){0, 0, 800, 600}, 1000) && usp_projection_push(&s, p, NULL) &&
          usp_projection_add(&s, 7, 200, 100));
    const usp_face *f = &s.faces[0];
    usp_illumination a, b, c;
    CHECK(usp_face_light(f, V(3, -4, 12), 400, &a));
    double d = hypot(50, 1000);
    CHECK(EQ(vdot(a.key, a.key), 1) && eq3(a.key, V(3.0 / 13, -4.0 / 13, 12.0 / 13)));
    CHECK(EQ(vdot(a.eye, a.eye), 1) && eq3(a.eye, V(0, -50 / d, 1000 / d)));
    CHECK(eq3(a.reflection.corners[0], V(300, 500, 0)) && eq3(a.reflection.corners[1], V(500, 500, 0)));
    CHECK(eq3(a.reflection.corners[2], f->corners[2]) && eq3(a.reflection.corners[3], f->corners[3]));
    CHECK(a.shadow.count == 4 && eq3(a.shadow.points[0], V(400 - 1750.0 / 13, 300 + 1000.0 / 13, -300)));
    CHECK(eq3(a.shadow.points[1], V(400 + 250.0 / 13, 300 + 1000.0 / 13, -300)));
    CHECK(eq3(a.shadow.points[2], f->corners[2]) && eq3(a.shadow.points[3], f->corners[3]));
    usp_hit3 h;
    CHECK(usp_face_hit(&a.reflection, 350, 425, &h) && h.id == 7 && EQ(h.u, 0.25) && EQ(h.v, 0.75) && EQ(h.z, 0));
    CHECK(usp_face_hit(&a.reflection, 450, 475, &h) && h.id == 7 && EQ(h.u, 0.75) && EQ(h.v, 0.25) && EQ(h.z, 0));
    CHECK(usp_face_light(f, V(-2, -1, 2), 400, &b));
    CHECK(EQ(vdot(b.key, b.key), 1) && eq3(b.key, V(-2.0 / 3, -1.0 / 3, 2.0 / 3)) && eq3(b.eye, a.eye));
    CHECK(b.shadow.count == 4 && eq3(b.shadow.points[0], V(400 + 500.0 / 6, 300 + 500.0 / 6, -200)));
    CHECK(eq3(b.shadow.points[1], V(650, 300 + 500.0 / 6, -200)));
    CHECK(eq3(b.shadow.points[2], f->corners[2]) && eq3(b.shadow.points[3], f->corners[3]));
    CHECK(usp_face_light(f, V(-20, -10, 20), 400, &c) && eq3(c.key, b.key) &&
          eq3(c.shadow.points[0], b.shadow.points[0]));
}

static void tilted_translated(void) {
    usp_projection s;
    usp_pose p = {.center = {460, 310, -40}, .yaw = 0.4, .pitch = -0.3, .roll = 0.25, .scale = 1.5};
    CHECK(usp_projection_begin(&s, (usp_rect){120, 80, 640, 560}, 800) && usp_projection_push(&s, p, NULL) &&
          usp_projection_add(&s, 11, 120, 80));
    usp_vec3 eye = {440, 360, 800}, dir = {2, -5, 4}, view = {-20, 50, 840};
    usp_vec3 R = rot(p, V(1, 0, 0)), D = rot(p, V(0, 1, 0)), N = rot(p, V(0, 0, 1));
    double fy = 430, max_y = -1e9, ld = sqrt(vdot(dir, dir)), vd = sqrt(vdot(view, view));
    usp_illumination L;
    CHECK(usp_face_light(&s.faces[0], dir, fy, &L) && L.shadow.count == 4);
    CHECK(EQ(vdot(L.key, L.key), 1) && eq3(L.key, V(vdot(R, dir) / ld, vdot(D, dir) / ld, vdot(N, dir) / ld)));
    CHECK(EQ(vdot(L.eye, L.eye), 1) && eq3(L.eye, V(vdot(R, view) / vd, vdot(D, view) / vd, vdot(N, view) / vd)));
    for (int i = 0; i < 4; i++) {
        usp_vec3 o = rot(p, V((i == 1 || i == 2 ? 0.5 : -0.5) * 180, (i >= 2 ? 0.5 : -0.5) * 120, 0));
        usp_vec3 v = V(p.center.x + o.x, p.center.y + o.y, p.center.z + o.z);
        double t = (fy - v.y) / -dir.y;
        max_y = fmax(max_y, v.y);
        CHECK(eq3(L.reflection.corners[i], persp(eye, V(v.x, 2 * fy - v.y, v.z))));
        CHECK(eq3(L.shadow.points[i], persp(eye, V(v.x - t * dir.x, fy, v.z - t * dir.z))));
    }
    usp_vec3 o = rot(p, V(-36, 24, 0)), sp = persp(eye, V(460 + o.x, 2 * fy - 310 - o.y, o.z - 40));
    usp_hit3 h;
    CHECK(usp_face_hit(&L.reflection, sp.x, sp.y, &h) && h.id == 11 && EQ(h.u, 0.3) && EQ(h.v, 0.7) &&
          EQ(h.z, o.z - 40));
    expect_fail(&s.faces[0], dir, max_y - 1e-3);
}

static void clips_and_errors(void) {
    usp_projection s;
    usp_rect vp = {0, 0, 800, 600}, clip = {320, 300, 150, 150}, high = {0, 0, 800, 350};
    usp_pose p = {.center = {400, 350, 0}, .scale = 1};
    usp_vec3 dir = {3, -4, 12};
    CHECK(usp_projection_begin(&s, vp, 1000) && usp_projection_push(&s, p, &clip) &&
          usp_projection_add(&s, 1, 200, 100));
    CHECK(usp_projection_pop(&s) && usp_projection_push(&s, p, &high) && usp_projection_add(&s, 2, 200, 100));
    usp_illumination L;
    usp_hit3 h;
    CHECK(usp_face_light(&s.faces[0], dir, 400, &L));
    usp_rect b = L.reflection.bounds;
    CHECK(EQ(b.x, 320) && EQ(b.y, 400) && EQ(b.width, 150) && EQ(b.height, 50));
    CHECK(usp_face_hit(&L.reflection, 350, 425, &h) && EQ(h.u, 0.25) && EQ(h.v, 0.75));
    CHECK(!usp_face_hit(&L.reflection, 310, 425, &h) && !usp_face_hit(&L.reflection, 350, 460, &h));
    CHECK(L.shadow.count == 5 && eq3(L.shadow.points[2], V(470, 300 + 640.0 / 7, -93.75)));
    for (size_t i = 0; i < L.shadow.count; i++) {
        usp_vec3 v = L.shadow.points[i];
        CHECK(v.x >= 320 - 1e-11 && v.x <= 470 + 1e-11 && v.y >= 300 - 1e-11 && v.y <= 450 + 1e-11);
        CHECK(EQ(300 + (v.y - 300) * (1000 - v.z) / 1000, 400));
    }
    CHECK(usp_face_light(&s.faces[1], dir, 400, &L) && L.reflection.focus.count == 0 && L.shadow.count == 0);
    CHECK(!usp_face_light(s.faces, dir, 400, NULL));
    expect_fail(NULL, dir, 400);
    usp_vec3 bd[] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {NAN, -1, 0}, {2e9, -1, 0}, {0, -DBL_TRUE_MIN, 0}, {0, -1, -12}};
    for (size_t i = 0; i < sizeof bd / sizeof bd[0]; i++) {
        expect_fail(s.faces, bd[i], 400);
    }
    double by[] = {NAN, INFINITY, 1e9, 399.9};
    for (size_t i = 0; i < sizeof by / sizeof by[0]; i++) {
        expect_fail(s.faces, dir, by[i]);
    }
    usp_face at_eye = s.faces[0];
    at_eye.frame.center = at_eye.eye;
    expect_fail(&at_eye, dir, 400);
}

int main(void) {
    flat_plane();
    tilted_translated();
    clips_and_errors();
    return 0;
}
