#include <ushpar/projection.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "projection:%d: %s\n", __LINE__, #condition);                                              \
            exit(EXIT_FAILURE);                                                                                        \
        }                                                                                                              \
    } while (0)
#define POSE(px, py, pz) ((usp_pose){.center = {(px), (py), (pz)}, .scale = 1})
#define NEAR(a, b) (fabs((a) - (b)) <= 1e-6)

static const double pi = 3.14159265358979323846;

static bool vec_eq(usp_vec3 a, usp_vec3 b) {
    return NEAR(a.x, b.x) && NEAR(a.y, b.y) && NEAR(a.z, b.z);
}
static bool rect_eq(usp_rect a, usp_rect b) {
    return NEAR(a.x, b.x) && NEAR(a.y, b.y) && NEAR(a.width, b.width) && NEAR(a.height, b.height);
}
static bool hit_eq(usp_hit3 a, usp_hit3 b) {
    return a.id == b.id && a.u == b.u && a.v == b.v && a.z == b.z;
}
static bool add_at(usp_projection *s, uint64_t id, usp_pose p, double w, double h) {
    return usp_projection_push(s, p, NULL) && usp_projection_add(s, id, w, h) && usp_projection_pop(s);
}
static double poly_area(const usp_outline *o) {
    double sum = 0;
    for (size_t i = 0; i < o->count; ++i) {
        usp_vec3 a = o->points[i], b = o->points[(i + 1) % o->count];
        sum += a.x * b.y - b.x * a.y;
    }
    return fabs(sum) * 0.5;
}

static void test_begin_and_nested(void) {
    usp_projection s;
    usp_rect vp = {20, 10, 400, 300};
    usp_pose p1 = {.center = {100, 80, 0}, .roll = pi * 0.5, .scale = 2},
             p2 = {.center = {15, -10, 0}, .roll = pi * 0.5, .scale = 1.5};
    CHECK(usp_projection_begin(&s, vp, 500) && s.depth == 0 && s.count == 0 && NEAR(s.stack[0].scale, 1));
    CHECK(vec_eq(s.eye, (usp_vec3){220, 160, 500}) && rect_eq(s.stack[0].clip, vp));
    CHECK(vec_eq(s.stack[0].center, (usp_vec3){0, 0, 0}) && vec_eq(s.stack[0].right, (usp_vec3){1, 0, 0}));
    CHECK(vec_eq(s.stack[0].down, (usp_vec3){0, 1, 0}) && vec_eq(s.stack[0].normal, (usp_vec3){0, 0, 1}));
    CHECK(usp_projection_push(&s, p1, NULL) && s.depth == 1 && NEAR(s.stack[1].scale, 2));
    CHECK(vec_eq(s.stack[1].center, (usp_vec3){100, 80, 0}) && vec_eq(s.stack[1].right, (usp_vec3){0, 1, 0}));
    CHECK(vec_eq(s.stack[1].down, (usp_vec3){-1, 0, 0}) && usp_projection_push(&s, p2, NULL) && s.depth == 2);
    CHECK(NEAR(s.stack[2].scale, 3) && vec_eq(s.stack[2].center, (usp_vec3){120, 110, 0}));
    CHECK(vec_eq(s.stack[2].right, (usp_vec3){-1, 0, 0}) && vec_eq(s.stack[2].down, (usp_vec3){0, -1, 0}));
    CHECK(usp_projection_add(&s, 1, 20, 10) && s.count == 1 && vec_eq(s.faces[0].corners[0], (usp_vec3){150, 125, 0}));
    CHECK(vec_eq(s.faces[0].corners[2], (usp_vec3){90, 95, 0}));
    usp_hit3 hit = {0};
    CHECK(usp_projection_pick(&s, 105, 102.5, &hit) && hit.id == 1 && NEAR(hit.u, 0.75) && NEAR(hit.v, 0.75));
    CHECK(NEAR(hit.z, 0) && usp_projection_pop(&s) && s.depth == 1 && usp_projection_add(&s, 2, 20, 10));
    CHECK(usp_projection_pick(&s, 95, 90, &hit) && hit.id == 2 && NEAR(hit.u, 0.75) && NEAR(hit.v, 0.75));
    CHECK(usp_projection_begin(&s, vp, 500) && s.depth == 0 && s.count == 0);
}

static void test_perspective_and_ties(void) {
    usp_projection s;
    usp_rect vp = {0, 0, 400, 300};
    usp_pose tilted = {.center = {200, 150, 0}, .yaw = pi / 3, .scale = 1};
    CHECK(usp_projection_begin(&s, vp, 400) && add_at(&s, 10, tilted, 160, 100));
    const usp_face *f = &s.faces[0];
    double zr = f->corners[1].z, hx = 80 * cos(pi / 3), tr_s = 400 / (400 - zr), tl_s = 400 / (400 + zr);
    CHECK(NEAR(fabs(zr), 80 * sin(pi / 3)) && NEAR(f->corners[0].z, -zr) && NEAR(f->corners[2].z, zr));
    CHECK(NEAR(f->corners[0].x, 200 - hx * tl_s) && NEAR(f->corners[0].y, 150 - 50 * tl_s));
    CHECK(NEAR(f->corners[1].x, 200 + hx * tr_s) && NEAR(f->corners[2].y, 150 + 50 * tr_s));
    usp_hit3 hit = {0};
    CHECK(usp_projection_pick(&s, 200, 150, &hit) && hit.id == 10 && NEAR(hit.u, 0.5) && NEAR(hit.v, 0.5));
    double pz = 0.5 * zr, ps = 400 / (400 - pz), sx = 200 + 40 * cos(pi / 3) * ps, sy = 150 - 25 * ps;
    CHECK(usp_face_hit(f, sx, sy, &hit) && hit.id == 10 && NEAR(hit.u, 0.75) && NEAR(hit.v, 0.25) && NEAR(hit.z, pz));
    CHECK(usp_projection_pick(&s, sx, sy, &hit) && hit.id == 10 && NEAR(hit.u, 0.75) && NEAR(hit.v, 0.25));
    CHECK(usp_face_hit(f, 0.5 * (f->corners[0].x + f->corners[1].x), 150, &hit) && fabs(hit.u - 0.5) > 0.02);
    CHECK(usp_projection_begin(&s, vp, 400) && add_at(&s, 20, POSE(200, 150, 40), 80, 80));
    CHECK(add_at(&s, 21, POSE(200, 150, -40), 80, 80) && usp_projection_pick(&s, 200, 150, &hit) && hit.id == 20);
    CHECK(NEAR(hit.z, 40) && add_at(&s, 22, POSE(200, 150, 40), 80, 80));
    CHECK(usp_projection_pick(&s, 200, 150, &hit) && hit.id == 22 && NEAR(hit.z, 40));
}

static void test_focus_and_clip(void) {
    usp_projection s;
    usp_rect vp = {0, 0, 400, 300}, clip = {150, 100, 160, 100}, c2 = {220, 120, 100, 100};
    usp_pose rot = {.center = {200, 150, 100}, .roll = pi * 0.25, .scale = 1};
    CHECK(usp_projection_begin(&s, vp, 600) && usp_projection_push(&s, rot, &clip));
    CHECK(usp_projection_add(&s, 1, 100, 100) && s.count == 1);
    const usp_face *f = &s.faces[0];
    double d = 60 * sqrt(2), cut = d - 50, x0 = f->focus.points[0].x, x1 = x0, y0 = f->focus.points[0].y, y1 = y0;
    CHECK(f->focus.count == 7 && NEAR(poly_area(&f->focus), 14400 - 3 * cut * cut));
    for (size_t i = 1; i < f->focus.count; ++i) {
        x0 = fmin(x0, f->focus.points[i].x), x1 = fmax(x1, f->focus.points[i].x);
        y0 = fmin(y0, f->focus.points[i].y), y1 = fmax(y1, f->focus.points[i].y);
    }
    CHECK(NEAR(x0, 150) && NEAR(y0, 100) && NEAR(x1, 200 + d) && NEAR(y1, 200));
    CHECK(rect_eq(f->bounds, (usp_rect){150, 100, 50 + d, 100}));
    usp_hit3 sentinel = {.id = 999, .u = 0.25, .v = 0.75, .z = -3.5}, hit = sentinel;
    CHECK(usp_projection_pick(&s, 280, 150, &hit) && hit.id == 1 && !usp_face_hit(f, 145, 150, &hit) &&
          !usp_face_hit(f, 155, 105, &hit));
    usp_pose unrot = {.center = {0, 0, -100}, .roll = -pi * 0.25, .scale = 1};
    CHECK(usp_projection_push(&s, unrot, &c2) && usp_projection_add(&s, 2, 100, 100));
    CHECK(rect_eq(s.stack[2].clip, (usp_rect){220, 120, 90, 80}));
    CHECK(usp_face_hit(&s.faces[1], 230, 150, &hit) && NEAR(hit.u, 0.8) && !usp_face_hit(&s.faces[1], 210, 150, &hit));
    CHECK(usp_projection_pop(&s) && rect_eq(s.stack[1].clip, clip));
    usp_rect left = {20, 20, 60, 60}, right = {120, 20, 60, 60};
    CHECK(usp_projection_begin(&s, vp, 600) && usp_projection_push(&s, POSE(100, 100, 0), &left) &&
          usp_projection_push(&s, POSE(0, 0, 0), &right) && usp_projection_add(&s, 3, 200, 200));
    hit = sentinel;
    CHECK(!usp_projection_pick(&s, 50, 50, &hit) && !usp_projection_pick(&s, 100, 100, &hit) &&
          !usp_projection_pick(&s, 150, 50, &hit) && hit_eq(hit, sentinel));
    if (s.count > 0) {
        CHECK(s.faces[0].focus.count == 0 && s.faces[0].bounds.width == 0 && s.faces[0].bounds.height == 0);
        CHECK(!usp_face_hit(&s.faces[0], 100, 100, &hit) && hit_eq(hit, sentinel));
    }
}

static void test_limits_and_errors(void) {
    usp_projection s;
    usp_rect vp = {0, 0, 400, 300}, bad_c[2] = {{0, 0, -1, 10}, {NAN, 0, 10, 10}};
    double bad[4] = {0, -1, NAN, INFINITY};
    CHECK(!usp_projection_begin(NULL, vp, 400) && !usp_projection_begin(&s, (usp_rect){NAN, 0, 10, 10}, 400));
    for (size_t i = 0; i < 4; ++i) {
        CHECK(!usp_projection_begin(&s, vp, bad[i]) && !usp_projection_begin(&s, (usp_rect){0, 0, bad[i], 10}, 400));
    }
    CHECK(usp_projection_begin(&s, vp, 400) && !usp_projection_pop(NULL) && !usp_projection_pop(&s));
    for (size_t i = 0; i < USP_PROJECTION_DEPTH; ++i) {
        CHECK(usp_projection_push(&s, POSE(0, 0, 0), NULL));
    }
    CHECK(s.depth == USP_PROJECTION_DEPTH && !usp_projection_push(&s, POSE(0, 0, 0), NULL));
    for (size_t i = 0; i < USP_PROJECTION_DEPTH; ++i) {
        CHECK(usp_projection_pop(&s));
    }
    CHECK(s.depth == 0 && !usp_projection_pop(&s) && !usp_projection_push(NULL, POSE(0, 0, 0), NULL));
    CHECK(!usp_projection_push(&s, (usp_pose){.center = {NAN, 0, 0}, .scale = 1}, NULL));
    CHECK(!usp_projection_push(&s, (usp_pose){.yaw = INFINITY, .scale = 1}, NULL));
    CHECK(!usp_projection_push(&s, POSE(0, 0, 0), &bad_c[0]) && !usp_projection_push(&s, POSE(0, 0, 0), &bad_c[1]));
    CHECK(s.depth == 0 && usp_projection_push(&s, POSE(200, 150, 0), NULL));
    CHECK(!usp_projection_add(NULL, 1, 20, 20) && !usp_projection_add(&s, 0, 20, 20));
    for (size_t i = 0; i < 4; ++i) {
        CHECK(!usp_projection_push(&s, (usp_pose){.scale = bad[i]}, NULL));
        CHECK(!usp_projection_add(&s, 1, bad[i], 20) && !usp_projection_add(&s, 1, 20, bad[i]));
    }
    CHECK(s.depth == 1 && usp_projection_add(&s, 1, 40, 40) && !usp_projection_add(&s, 1, 40, 40) && s.count == 1);
    usp_pose crossing = {.center = {200, 150, 380}, .yaw = pi / 3, .scale = 1};
    CHECK(usp_projection_pop(&s) && usp_projection_push(&s, POSE(200, 150, 400), NULL));
    CHECK(!usp_projection_add(&s, 2, 40, 40) && usp_projection_pop(&s) && usp_projection_push(&s, crossing, NULL));
    CHECK(!usp_projection_add(&s, 3, 160, 60) && usp_projection_pop(&s) && s.count == 1);
    CHECK(usp_projection_begin(&s, vp, 400) && usp_projection_push(&s, POSE(200, 150, 0), NULL));
    for (size_t i = 0; i < USP_PROJECTION_LIMIT; ++i) {
        CHECK(usp_projection_add(&s, (uint64_t)(i + 1), 40, 40));
    }
    CHECK(s.count == USP_PROJECTION_LIMIT && !usp_projection_add(&s, USP_PROJECTION_LIMIT + 1, 40, 40));
    usp_hit3 sentinel = {.id = 777, .u = 0.125, .v = 0.875, .z = -7.5}, hit = sentinel;
    CHECK(!usp_projection_pick(NULL, 200, 150, &hit) && !usp_face_hit(NULL, 200, 150, &hit));
    CHECK(!usp_projection_pick(&s, 5, 5, &hit) && !usp_projection_pick(&s, NAN, 150, &hit));
    CHECK(!usp_projection_pick(&s, 200, INFINITY, &hit) && !usp_face_hit(&s.faces[0], 5, 5, &hit));
    CHECK(!usp_face_hit(&s.faces[0], NAN, 150, &hit) && hit_eq(hit, sentinel));
}

int main(void) {
    test_begin_and_nested();
    test_perspective_and_ties();
    test_focus_and_clip();
    test_limits_and_errors();
    puts("projection tests passed");
    return 0;
}
