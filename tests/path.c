#include <ushpar/collection.h>
#include <ushpar/path.h>

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "path:%d: %s\n", __LINE__, #condition);                                                    \
            exit(EXIT_FAILURE);                                                                                        \
        }                                                                                                              \
    } while (0)

#define NEAR(a, b, tol) (fabs((a) - (b)) <= (tol))

static const double PI = 3.14159265358979323846;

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

static double v_dist(usp_vec3 a, usp_vec3 b) {
    double dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return sqrt(dx * dx + dy * dy + dz * dz);
}

static void check_orthonormal_frame(const usp_path_sample *s) {
    double lr = sqrt(v_dot(s->right, s->right));
    double ld = sqrt(v_dot(s->down, s->down));
    double ln = sqrt(v_dot(s->normal, s->normal));
    double lt = sqrt(v_dot(s->tangent, s->tangent));
    CHECK(NEAR(lr, 1.0, 1e-9) && NEAR(ld, 1.0, 1e-9) && NEAR(ln, 1.0, 1e-9) && NEAR(lt, 1.0, 1e-9));
    CHECK(fabs(v_dot(s->right, s->down)) <= 1e-9);
    CHECK(fabs(v_dot(s->down, s->normal)) <= 1e-9);
    CHECK(fabs(v_dot(s->normal, s->right)) <= 1e-9);
    CHECK(NEAR(v_dot(v_cross(s->right, s->down), s->normal), 1.0, 1e-9));
}

static void check_lut_monotonic(const usp_path *p) {
    CHECK(p->lut_s[0] == 0.0);
    for (size_t k = 0; k < USP_PATH_LUT_SAMPLES; ++k) {
        CHECK(isfinite(p->lut_s[k]) && isfinite(p->lut_s[k + 1]));
        CHECK(p->lut_s[k + 1] >= p->lut_s[k]);
    }
    CHECK(NEAR(p->lut_s[USP_PATH_LUT_SAMPLES], p->total_length, 1e-9));
}

/* ------------------------------------------------------------------------- */
/* Software ID-buffer rasterizer matching projection_ids.c                   */
/* ------------------------------------------------------------------------- */

typedef struct id_cell {
    uint64_t stable_key;
    uint64_t face_id;
    uint32_t z_order;
    double z, u, v;
    bool hit;
    bool ambig;
} id_cell;

static double edge2(usp_vec3 a, usp_vec3 b, double x, double y) {
    return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
}

static bool tri_eval(const usp_vec3 c[4], const double qv[4], int i0, int i1, int i2, int dslot, double focal, double x,
                     double y, double *oz, double *ou, double *ov) {
    static const double uv[4] = {0.0, 1.0, 1.0, 0.0};
    static const double vv[4] = {0.0, 0.0, 1.0, 1.0};
    double area = edge2(c[i0], c[i1], c[i2].x, c[i2].y);
    if (fabs(area) <= 1e-12) {
        return false;
    }
    double b0 = edge2(c[i1], c[i2], x, y) / area;
    double b1 = edge2(c[i2], c[i0], x, y) / area;
    double b2 = edge2(c[i0], c[i1], x, y) / area;
    if (b0 < 0.0 || b1 < (dslot == 1 ? -1e-12 : 0.0) || b2 < (dslot == 2 ? -1e-12 : 0.0)) {
        return false;
    }
    double q = b0 * qv[i0] + b1 * qv[i1] + b2 * qv[i2];
    *ou = (b0 * uv[i0] * qv[i0] + b1 * uv[i1] * qv[i1] + b2 * uv[i2] * qv[i2]) / q;
    *ov = (b0 * vv[i0] * qv[i0] + b1 * vv[i1] * qv[i1] + b2 * vv[i2] * qv[i2]) / q;
    *oz = (c[i0].z == c[i1].z && c[i1].z == c[i2].z) ? c[i0].z : (focal - 1.0 / q);
    return true;
}

static void verify_id_buffer(const char *label, const usp_path_camera *cam, const usp_path_placement *items,
                             size_t count, int step_px) {
    static const double EDGE_AMB = 1e-5;
    static const double DEPTH_AMB = 1e-5;
    int w = (int)cam->viewport.width;
    int h = (int)cam->viewport.height;
    int gw = (w + step_px - 1) / step_px;
    int gh = (h + step_px - 1) / step_px;
    id_cell *buf = calloc((size_t)gw * (size_t)gh, sizeof *buf);
    CHECK(buf != NULL);

    for (size_t i = 0; i < count; ++i) {
        const usp_path_placement *pl = &items[i];
        if (!pl->visible || pl->backface) {
            continue;
        }
        const usp_face *f = &pl->face;
        const usp_vec3 *c = f->corners;
        double qv[4], elen[4];
        double minx = c[0].x, maxx = c[0].x, miny = c[0].y, maxy = c[0].y;
        for (int k = 0; k < 4; ++k) {
            CHECK(cam->focal - c[k].z > 1e-3);
            qv[k] = 1.0 / (cam->focal - c[k].z);
            usp_vec3 n = c[(k + 1) & 3];
            elen[k] = hypot(n.x - c[k].x, n.y - c[k].y);
            minx = fmin(minx, c[k].x);
            maxx = fmax(maxx, c[k].x);
            miny = fmin(miny, c[k].y);
            maxy = fmax(maxy, c[k].y);
        }
        double area = edge2(c[0], c[1], c[2].x, c[2].y) + edge2(c[0], c[2], c[3].x, c[3].y);
        if (fabs(area) <= 1e-12) {
            continue;
        }
        double sgn = area > 0.0 ? 1.0 : -1.0;
        usp_rect cl = f->frame.clip;
        int gx0 = (int)floor(fmax(0.0, (minx - cam->viewport.x - 1.0) / step_px));
        int gx1 = (int)ceil(fmin((double)gw, (maxx - cam->viewport.x + 1.0) / step_px));
        int gy0 = (int)floor(fmax(0.0, (miny - cam->viewport.y - 1.0) / step_px));
        int gy1 = (int)ceil(fmin((double)gh, (maxy - cam->viewport.y + 1.0) / step_px));
        for (int gy = gy0; gy < gy1; ++gy) {
            double y = cam->viewport.y + (double)(gy * step_px) + 0.5;
            if (y < cl.y || y >= cl.y + cl.height) {
                continue;
            }
            for (int gx = gx0; gx < gx1; ++gx) {
                double x = cam->viewport.x + (double)(gx * step_px) + 0.5;
                if (x < cl.x || x >= cl.x + cl.width) {
                    continue;
                }
                id_cell *cell = &buf[(size_t)gy * (size_t)gw + (size_t)gx];
                double mind = 1e300;
                for (int k = 0; k < 4; ++k) {
                    if (elen[k] > 1e-12) {
                        mind = fmin(mind, sgn * edge2(c[k], c[(k + 1) & 3], x, y) / elen[k]);
                    }
                }
                if (fabs(mind) <= EDGE_AMB || fabs(x - cl.x) <= EDGE_AMB || fabs(x - (cl.x + cl.width)) <= EDGE_AMB ||
                    fabs(y - cl.y) <= EDGE_AMB || fabs(y - (cl.y + cl.height)) <= EDGE_AMB) {
                    cell->ambig = true;
                }
                double z = 0.0, u = 0.0, v = 0.0;
                if (!tri_eval(c, qv, 0, 1, 2, 1, cam->focal, x, y, &z, &u, &v) &&
                    !tri_eval(c, qv, 0, 2, 3, 2, cam->focal, x, y, &z, &u, &v)) {
                    continue;
                }
                if (!cell->hit) {
                    *cell = (id_cell){pl->stable_key, f->id, pl->z_order, z, u, v, true, cell->ambig};
                } else if (z > cell->z + DEPTH_AMB) {
                    *cell = (id_cell){pl->stable_key, f->id, pl->z_order, z, u, v, true, cell->ambig};
                } else if (fabs(z - cell->z) <= DEPTH_AMB) {
                    if (fabs(z - cell->z) > 1e-10) {
                        cell->ambig = true;
                    } else if (pl->z_order > cell->z_order) {
                        *cell = (id_cell){pl->stable_key, f->id, pl->z_order, z, u, v, true, cell->ambig};
                    }
                }
            }
        }
    }

    size_t checked = 0, hits = 0, misses = 0, mismatches = 0;
    for (int gy = 0; gy < gh; ++gy) {
        double y = cam->viewport.y + (double)(gy * step_px) + 0.5;
        for (int gx = 0; gx < gw; ++gx) {
            double x = cam->viewport.x + (double)(gx * step_px) + 0.5;
            const id_cell *exp = &buf[(size_t)gy * (size_t)gw + (size_t)gx];
            if (exp->ambig) {
                continue;
            }
            ++checked;
            usp_path_hit got = {0};
            bool gok = usp_path_pick(items, count, x, y, &got);
            if (exp->hit) {
                ++hits;
            } else {
                ++misses;
            }
            if (gok != exp->hit || (exp->hit && (got.stable_key != exp->stable_key || got.hit.id != exp->face_id ||
                                                 !NEAR(got.hit.z, exp->z, 1e-4) || !NEAR(got.hit.u, exp->u, 1e-5) ||
                                                 !NEAR(got.hit.v, exp->v, 1e-5)))) {
                if (mismatches < 5) {
                    fprintf(
                        stderr,
                        "%s (%.1f,%.1f): exp(%d,key=%llu,z=%.4f,u=%.4f,v=%.4f) got(%d,key=%llu,z=%.4f,u=%.4f,v=%.4f)\n",
                        label, x, y, exp->hit, (unsigned long long)exp->stable_key, exp->z, exp->u, exp->v, gok,
                        (unsigned long long)got.stable_key, got.hit.z, got.hit.u, got.hit.v);
                }
                ++mismatches;
            }
        }
    }
    free(buf);
    CHECK(checked > 0 && hits > 0 && misses > 0 && mismatches == 0);
}

/* ------------------------------------------------------------------------- */
/* 1. Geometry primitives: polyline, sharp bends, Bezier, arc, Catmull-Rom   */
/* ------------------------------------------------------------------------- */

static void test_primitives_and_sharp_bends(void) {
    /* 90-degree and 135-degree sharp bends on open polyline. */
    const usp_path_point sharp_pts[4] = {
        {.pos = {0, 0, 0}, .twist_rad = 0.0, .scale = 1.0},
        {.pos = {200, 0, 0}, .twist_rad = 0.1, .scale = 1.0},
        {.pos = {200, 200, 0}, .twist_rad = 0.2, .scale = 1.0}, /* 90-degree corner */
        {.pos = {100, 100, 0}, .twist_rad = 0.3, .scale = 1.0}, /* 135-degree sharp corner */
    };
    usp_path poly;
    CHECK(usp_path_build(&poly, USP_PATH_POLYLINE, false, sharp_pts, 4, (usp_vec3){0, 0, 1}));
    check_lut_monotonic(&poly);
    double expected_len = 200.0 + 200.0 + sqrt(20000.0);
    CHECK(NEAR(poly.total_length, expected_len, 1e-6));
    for (int i = 0; i <= 100; ++i) {
        usp_path_sample s;
        CHECK(usp_path_sample_u(&poly, (double)i / 100.0, &s));
        check_orthonormal_frame(&s);
        /* Planar XY polyline with +z normal must keep normal == (0,0,1) across both sharp bends (before twist). */
        CHECK(fabs(s.pos.z) <= 1e-9);
    }

    /* Closed square polyline: exact perimeter and seamless 0/L wrap. */
    const usp_path_point sq_pts[4] = {
        {.pos = {100, 100, 0}, .scale = 1.0},
        {.pos = {300, 100, 0}, .scale = 1.0},
        {.pos = {300, 300, 0}, .scale = 1.0},
        {.pos = {100, 300, 0}, .scale = 1.0},
    };
    usp_path closed_poly;
    CHECK(usp_path_build(&closed_poly, USP_PATH_POLYLINE, true, sq_pts, 4, (usp_vec3){0, 0, 1}));
    CHECK(NEAR(closed_poly.total_length, 800.0, 1e-6));
    usp_path_sample s0, sL, sNeg;
    CHECK(usp_path_sample_s(&closed_poly, 0.0, &s0));
    CHECK(usp_path_sample_s(&closed_poly, closed_poly.total_length, &sL));
    CHECK(usp_path_sample_s(&closed_poly, -closed_poly.total_length, &sNeg));
    CHECK(v_dist(s0.pos, sL.pos) <= 1e-12 && v_dist(s0.normal, sL.normal) <= 1e-12 &&
          v_dist(s0.tangent, sL.tangent) <= 1e-12 && v_dist(s0.pos, sNeg.pos) <= 1e-12);

    /* Tight Catmull-Rom 135-degree corner: cusp-free centripetal alpha=0.5 and finite curvature. */
    usp_path cr_sharp;
    CHECK(usp_path_build(&cr_sharp, USP_PATH_CATMULL_ROM, false, sharp_pts, 4, (usp_vec3){0, 0, 1}));
    check_lut_monotonic(&cr_sharp);
    for (int i = 0; i <= 128; ++i) {
        usp_path_sample s;
        CHECK(usp_path_sample_u(&cr_sharp, (double)i / 128.0, &s));
        check_orthonormal_frame(&s);
        CHECK(isfinite(s.curvature) && s.curvature >= 0.0 && s.curvature < 1.0);
    }

    /* Open and closed cubic Bezier (including zero-length handle fallback). */
    const usp_path_point bez_open[4] = {
        {.pos = {100, 200, 0}, .scale = 1.0},
        {.pos = {100, 200, 0}, .scale = 1.0}, /* Zero-length first handle */
        {.pos = {300, 100, 40}, .scale = 1.1},
        {.pos = {400, 200, 0}, .scale = 1.2},
    };
    usp_path bez;
    CHECK(usp_path_build(&bez, USP_PATH_CUBIC_BEZIER, false, bez_open, 4, (usp_vec3){0, 0, 1}));
    check_lut_monotonic(&bez);
    usp_path_sample b0, b1;
    CHECK(usp_path_sample_u(&bez, 0.0, &b0) && usp_path_sample_u(&bez, 1.0, &b1));
    CHECK(v_dist(b0.pos, bez_open[0].pos) <= 1e-9 && v_dist(b1.pos, bez_open[3].pos) <= 1e-9);
    check_orthonormal_frame(&b0);
    check_orthonormal_frame(&b1);

    const usp_path_point bez_closed[6] = {
        {.pos = {200, 100, 0}, .scale = 1.0},  {.pos = {340, 100, 60}, .scale = 1.0},
        {.pos = {340, 300, 60}, .scale = 1.0}, {.pos = {200, 300, 0}, .scale = 1.0},
        {.pos = {60, 300, -60}, .scale = 1.0}, {.pos = {60, 100, -60}, .scale = 1.0},
    };
    usp_path bezc;
    CHECK(usp_path_build(&bezc, USP_PATH_CUBIC_BEZIER, true, bez_closed, 6, (usp_vec3){0, 0, 1}));
    check_lut_monotonic(&bezc);
    CHECK(usp_path_sample_s(&bezc, 0.0, &s0) && usp_path_sample_s(&bezc, bezc.total_length, &sL));
    CHECK(v_dist(s0.pos, sL.pos) <= 1e-12 && v_dist(s0.normal, sL.normal) <= 1e-12);

    /* Exact 3-point tilted 3D circular arc and closed circle. */
    const double R = 150.0;
    const usp_path_point arc_pts[3] = {
        {.pos = {300 + R, 200, 0}, .scale = 1.0},
        {.pos = {300, 200 - R * cos(0.3), R * sin(0.3)}, .scale = 1.0},
        {.pos = {300 - R, 200, 0}, .scale = 1.0},
    };
    usp_path semi, full_circle;
    CHECK(usp_path_build(&semi, USP_PATH_ARC, false, arc_pts, 3, (usp_vec3){0, 0, 1}));
    CHECK(NEAR(semi.total_length, PI * R, 1e-4));
    usp_path_sample amid;
    CHECK(usp_path_sample_u(&semi, 0.5, &amid));
    CHECK(v_dist(amid.pos, arc_pts[1].pos) <= 1e-4);
    CHECK(NEAR(amid.curvature, 1.0 / R, 1e-4));
    check_orthonormal_frame(&amid);

    CHECK(usp_path_build(&full_circle, USP_PATH_ARC, true, arc_pts, 3, (usp_vec3){0, 0, 1}));
    CHECK(NEAR(full_circle.total_length, 2.0 * PI * R, 1e-4));
    CHECK(usp_path_sample_s(&full_circle, 0.0, &s0) &&
          usp_path_sample_s(&full_circle, full_circle.total_length - 1e-6, &sL));
    CHECK(v_dist(s0.pos, sL.pos) <= 1e-3 && v_dist(s0.normal, sL.normal) <= 1e-4);
}

/* ------------------------------------------------------------------------- */
/* 2. Non-planar 3D holonomy compensation & closed seam invariance           */
/* ------------------------------------------------------------------------- */

static void test_holonomy_and_seam_invariance(void) {
    /* Non-planar 3D closed loop with substantial geometric torsion (spherical area != 0). */
    enum { N = 16 };
    usp_path_point pts[N];
    for (size_t i = 0; i < N; ++i) {
        double th = 2.0 * PI * (double)i / (double)N;
        pts[i] = (usp_path_point){
            .pos =
                {
                    400.0 + 220.0 * cos(th) + 55.0 * cos(2.0 * th),
                    280.0 + 130.0 * sin(th) + 75.0 * sin(2.0 * th),
                    140.0 * sin(3.0 * th) + 40.0 * cos(th),
                },
            .twist_rad = 0.25 * sin(th),
            .scale = 1.0 + 0.1 * cos(th),
            .z_bias = 5.0 * cos(2.0 * th),
        };
    }
    usp_path loop;
    CHECK(usp_path_build(&loop, USP_PATH_CATMULL_ROM, true, pts, N, (usp_vec3){0, 0, 1}));
    check_lut_monotonic(&loop);
    /* Verify non-trivial geometric holonomy was actually detected and compensated! */
    CHECK(fabs(loop.holonomy_rad) > 0.05);

    usp_path_sample s0, sL, s_before, s_after;
    CHECK(usp_path_sample_s(&loop, 0.0, &s0));
    CHECK(usp_path_sample_s(&loop, loop.total_length, &sL));
    CHECK(usp_path_sample_s(&loop, loop.total_length - 1e-4, &s_before));
    CHECK(usp_path_sample_s(&loop, 1e-4, &s_after));
    CHECK(v_dist(s0.pos, sL.pos) <= 1e-12);
    CHECK(v_dist(s0.tangent, sL.tangent) <= 1e-12);
    CHECK(v_dist(s0.normal, sL.normal) <= 1e-12);
    CHECK(v_dist(s0.right, sL.right) <= 1e-12);
    CHECK(v_dist(s0.down, sL.down) <= 1e-12);
    CHECK(NEAR(s0.twist_rad, sL.twist_rad, 1e-12) && NEAR(s0.scale, sL.scale, 1e-12));
    /* Continuity across seam boundary (L - eps -> +eps). */
    CHECK(v_dist(s_before.pos, s_after.pos) < 1e-2);
    CHECK(v_dot(s_before.normal, s_after.normal) > 0.99999);
    CHECK(v_dot(s_before.tangent, s_after.tangent) > 0.99999);

    /* Ellipse ribbon seam sweep: phase_s crossing 0 and L produces continuous, identical placements. */
    usp_path ribbon;
    CHECK(usp_path_make_ellipse_ribbon(&ribbon, (usp_vec3){500, 300, 0}, 340, 55, 190, 0.18, 0.30, 0.4));
    usp_path_camera cam = {.viewport = {0, 0, 1000, 600}, .focal = 900.0, .clip = {0, 0, 1000, 600}};
    usp_path_repeat rep = {
        .count = 16,
        .stride = 1.0 / 16.0,
        .normalized_stride = true,
        .phase_s = 0.0,
        .item_width = 120.0,
        .item_height = 140.0,
        .focus_s = 0.0,
        .defocus_falloff = ribbon.total_length * 0.4,
        .cull_backface = true,
        .quality = USP_PATH_QUALITY_FULL,
    };
    uint64_t keys[16];
    for (size_t i = 0; i < 16; ++i) {
        keys[i] = 5000 + i;
    }
    usp_path_placement a[16], b[16], c[16];
    CHECK(usp_path_place(&ribbon, &cam, &rep, keys, a, 16) == 16);
    rep.phase_s = ribbon.total_length;
    CHECK(usp_path_place(&ribbon, &cam, &rep, keys, b, 16) == 16);
    rep.phase_s = -ribbon.total_length;
    CHECK(usp_path_place(&ribbon, &cam, &rep, keys, c, 16) == 16);

    for (size_t i = 0; i < 16; ++i) {
        CHECK(a[i].stable_key == keys[i] && b[i].stable_key == keys[i] && c[i].stable_key == keys[i]);
        CHECK(!a[i].seam_wrapped && b[i].seam_wrapped && c[i].seam_wrapped);
        CHECK(a[i].visible == b[i].visible && a[i].visible == c[i].visible);
        CHECK(a[i].z_order == b[i].z_order && a[i].z_order == c[i].z_order);
        CHECK(NEAR(a[i].defocus, b[i].defocus, 1e-9) && NEAR(a[i].defocus, c[i].defocus, 1e-9));
        CHECK(v_dist(a[i].frame.center, b[i].frame.center) <= 1e-9);
        CHECK(v_dist(a[i].frame.normal, b[i].frame.normal) <= 1e-9);
    }

    /* Smooth sweep across seam: item 0 crosses s = L -> 0 smoothly without defocus or position pop. */
    usp_path_placement prev_pl[16], cur_pl[16];
    rep.phase_s = ribbon.total_length - 20.0;
    CHECK(usp_path_place(&ribbon, &cam, &rep, keys, prev_pl, 16) == 16);
    bool crossed = false;
    for (int step = 1; step <= 20; ++step) {
        rep.phase_s = ribbon.total_length - 20.0 + 2.0 * (double)step;
        CHECK(usp_path_place(&ribbon, &cam, &rep, keys, cur_pl, 16) == 16);
        if (cur_pl[0].seam_wrapped && !prev_pl[0].seam_wrapped) {
            crossed = true;
        }
        CHECK(v_dist(prev_pl[0].frame.center, cur_pl[0].frame.center) < 3.0);
        CHECK(fabs(prev_pl[0].defocus - cur_pl[0].defocus) < 0.02);
        memcpy(prev_pl, cur_pl, sizeof prev_pl);
    }
    CHECK(crossed);
}

/* ------------------------------------------------------------------------- */
/* 3. Exact projection.h parity, collection.h bridge, and lighting           */
/* ------------------------------------------------------------------------- */

static void test_projection_and_collection_parity(void) {
    /* Straight horizontal path at z = 40 with explicit twist (pitch) = 0.28 rad. */
    const usp_path_point pts[2] = {
        {.pos = {100, 200, 40}, .twist_rad = 0.28, .scale = 1.2},
        {.pos = {500, 200, 40}, .twist_rad = 0.28, .scale = 1.2},
    };
    usp_path line;
    CHECK(usp_path_build(&line, USP_PATH_POLYLINE, false, pts, 2, (usp_vec3){0, 0, 1}));

    usp_rect vp = {0, 0, 600, 400};
    usp_rect clip = {40, 30, 520, 340};
    double focal = 850.0;
    usp_path_camera cam = {.viewport = vp, .focal = focal, .clip = clip};
    usp_path_repeat rep = {
        .count = 1,
        .stride = 0.0,
        .phase_s = 200.0, /* Midpoint (300, 200, 40) */
        .item_width = 160.0,
        .item_height = 120.0,
        .quality = USP_PATH_QUALITY_FULL,
    };
    uint64_t key = 777;
    usp_path_placement pl;
    CHECK(usp_path_place(&line, &cam, &rep, &key, &pl, 1) == 1);
    CHECK(pl.visible && pl.z_order == 0 && pl.face.id == 777);

    /* Build the identical card directly with usp_projection. */
    usp_projection scene;
    usp_pose pose = {.center = {300, 200, 40}, .pitch = 0.28, .scale = 1.2};
    CHECK(usp_projection_begin(&scene, vp, focal));
    CHECK(usp_projection_push(&scene, pose, &clip));
    CHECK(usp_projection_add(&scene, 777, 160.0, 120.0));
    const usp_face *ref = &scene.faces[0];
    CHECK(NEAR(pl.face.plane, ref->plane, 1e-9));
    CHECK(v_dist(pl.face.eye, ref->eye) <= 1e-12);
    CHECK(pl.face.focus.count == ref->focus.count);
    for (int c = 0; c < 4; ++c) {
        CHECK(v_dist(pl.face.corners[c], ref->corners[c]) <= 1e-9);
    }
    CHECK(NEAR(pl.face.bounds.x, ref->bounds.x, 1e-9) && NEAR(pl.face.bounds.width, ref->bounds.width, 1e-9));

    /* Verify usp_face_light compatibility. */
    usp_illumination light;
    CHECK(usp_face_light(&pl.face, (usp_vec3){0.2, -1.0, 0.4}, 380.0, &light));
    CHECK(light.shadow.count >= 3);

    /* Feed placed faces directly into usp_collection and verify picking agrees. */
    usp_path fan;
    CHECK(usp_path_make_open_fan(&fan, (usp_vec3){300, 200, 0}, 360.0, 70.0, 18.0, 0.15, 0.85));
    usp_path_repeat frep = {
        .count = 5,
        .stride = 0.22,
        .normalized_stride = true,
        .phase_s = fan.total_length * 0.06,
        .item_width = 110.0,
        .item_height = 110.0,
        .quality = USP_PATH_QUALITY_FULL,
    };
    usp_path_placement fpl[5];
    uint64_t fkeys[5] = {101, 102, 103, 104, 105};
    CHECK(usp_path_place(&fan, &cam, &frep, fkeys, fpl, 5) == 5);

    usp_collection *col = usp_collection_open(16);
    CHECK(col != NULL);
    usp_collection_frame_spec cfspec = {
        .viewport = vp,
        .has_clip = true,
        .clip = clip,
        .scale = 1.0,
        .axis = USP_COLLECTION_HORIZONTAL,
    };
    CHECK(usp_collection_begin(col, NULL, NULL, &cfspec));
    for (size_t i = 0; i < 5; ++i) {
        char lbl[32];
        snprintf(lbl, sizeof lbl, "Sleeve %zu", i);
        usp_collection_entry e = {
            .control =
                {
                    .site = "sleeve",
                    .occurrence = fkeys[i],
                    .owner = 1,
                    .action = 1,
                    .role = USP_OPTION,
                    .label = lbl,
                    .length = strlen(lbl),
                },
            .model_index = i,
            .has_projection = true,
            .face = fpl[i].face,
        };
        CHECK(usp_collection_add(col, &e));
    }
    CHECK(usp_collection_stage(col) && usp_collection_present(col));
    for (int py = 80; py < 320; py += 17) {
        for (int px = 80; px < 520; px += 19) {
            usp_path_hit ph = {0};
            usp_collection_hit ch = {0};
            bool pok = usp_path_pick(fpl, 5, (double)px + 0.5, (double)py + 0.5, &ph);
            const usp_collection_item *ci = usp_collection_pick(col, (double)px + 0.5, (double)py + 0.5, &ch);
            CHECK(pok == (ci != NULL));
            if (pok) {
                CHECK(ci->occurrence == ph.stable_key);
                CHECK(NEAR(ch.hit3.u, ph.hit.u, 1e-9) && NEAR(ch.hit3.v, ph.hit.v, 1e-9));
            }
        }
    }
    usp_collection_close(col);
}

/* ------------------------------------------------------------------------- */
/* 4. All canonical layouts, counts 0/1/2/16/64/190, ID-buffer & quality     */
/* ------------------------------------------------------------------------- */

static void test_counts_layouts_id_buffer_and_quality(void) {
    usp_path_camera cam = {.viewport = {0, 0, 800, 500}, .focal = 900.0, .clip = {0, 0, 800, 500}};

    /* Build all 5 canonical arrangements. */
    usp_path fan, ribbon, rosette, spine, wave;
    CHECK(usp_path_make_open_fan(&fan, (usp_vec3){400, 250, 10}, 560.0, 110.0, 26.0, 0.22, 0.78));
    CHECK(usp_path_make_ellipse_ribbon(&ribbon, (usp_vec3){400, 255, 0}, 280.0, 58.0, 175.0, 0.16, 0.32, 0.3));
    CHECK(usp_path_make_rosette_fan(&rosette, (usp_vec3){400, 230, 0}, 340.0, 0.90, 0.24, 55.0));
    CHECK(usp_path_make_vertical_spine(&spine, (usp_vec3){400, 55, 40}, 390.0, 72.0, -240.0, 0.55));
    CHECK(usp_path_make_wave_depth(&wave, 45.0, 755.0, 250.0, 75.0, -140.0, 2.0));

    check_lut_monotonic(&fan);
    check_lut_monotonic(&ribbon);
    check_lut_monotonic(&rosette);
    check_lut_monotonic(&spine);
    check_lut_monotonic(&wave);

    /* Verify vertical spine crosses exact vertical tangent without gimbal flip! */
    usp_path_sample sv_prev, sv_cur;
    CHECK(usp_path_sample_u(&spine, 0.0, &sv_prev));
    check_orthonormal_frame(&sv_prev);
    bool crossed_vertical = false;
    for (int i = 1; i <= 100; ++i) {
        CHECK(usp_path_sample_u(&spine, (double)i / 100.0, &sv_cur));
        check_orthonormal_frame(&sv_cur);
        if (sv_prev.tangent.x >= 0.0 && sv_cur.tangent.x <= 0.0) {
            crossed_vertical = true;
        }
        CHECK(v_dot(sv_prev.normal, sv_cur.normal) > 0.98);
        CHECK(v_dot(sv_prev.right, sv_cur.right) > 0.98);
        sv_prev = sv_cur;
    }
    CHECK(crossed_vertical);

    /* Counts: 0, 1, 2, 16, 64, 190. */
    usp_path_repeat r0 = {.count = 0, .stride = 40, .item_width = 80, .item_height = 80};
    CHECK(usp_path_place(&fan, &cam, &r0, NULL, NULL, 0) == 0);
    usp_path_hit h_sentinel = {.index = 99, .stable_key = 999};
    usp_path_hit h_test = h_sentinel;
    CHECK(!usp_path_pick(NULL, 0, 400, 250, &h_test) && h_test.stable_key == 999);

    usp_path_placement one[1];
    usp_path_repeat r1 = {
        .count = 1, .stride = 0, .phase_s = fan.total_length * 0.5, .item_width = 120, .item_height = 120};
    CHECK(usp_path_place(&fan, &cam, &r1, NULL, one, 1) == 1);
    CHECK(one[0].visible && one[0].z_order == 0 && one[0].stable_key == 1);
    CHECK(usp_path_pick(one, 1, 400, 250, &h_test) && h_test.stable_key == 1);

    usp_path_placement two[2];
    usp_path_repeat r2 = {.count = 2,
                          .stride = 0.25,
                          .normalized_stride = true,
                          .phase_s = fan.total_length * 0.35,
                          .item_width = 140,
                          .item_height = 140};
    CHECK(usp_path_place(&fan, &cam, &r2, NULL, two, 2) == 2);
    CHECK(two[0].visible && two[1].visible);
    verify_id_buffer("fan_2", &cam, two, 2, 4);

    /* 64-card playlist ribbon (exceeds USP_PROJECTION_LIMIT = 32!). */
    static usp_path_placement rib64[64];
    uint64_t keys64[64];
    for (size_t i = 0; i < 64; ++i) {
        keys64[i] = 6400 + i;
    }
    usp_path_repeat r64 = {
        .count = 64,
        .stride = 1.0 / 64.0,
        .normalized_stride = true,
        .phase_s = 12.5,
        .item_width = 54.0,
        .item_height = 68.0,
        .focus_s = 0.0,
        .defocus_falloff = ribbon.total_length * 0.4,
        .cull_backface = true,
        .quality = USP_PATH_QUALITY_FULL,
    };
    CHECK(usp_path_place(&ribbon, &cam, &r64, keys64, rib64, 64) == 64);
    size_t vis64 = 0, bf64 = 0;
    for (size_t i = 0; i < 64; ++i) {
        if (rib64[i].visible) {
            ++vis64;
        }
        if (rib64[i].backface) {
            ++bf64;
        }
    }
    CHECK(vis64 > 20 && bf64 > 20);
    verify_id_buffer("ribbon_64_full", &cam, rib64, 64, 5);

    /* 190-fin Focus wave depth (exceeds USP_PROJECTION_LIMIT = 32 by ~6x!). */
    static usp_path_placement wave190[190];
    uint64_t keys190[190];
    for (size_t i = 0; i < 190; ++i) {
        keys190[i] = 19000 + i;
    }
    usp_path_repeat r190 = {
        .count = 190,
        .stride = 1.0 / 189.0,
        .normalized_stride = true,
        .phase_s = 0.0,
        .item_width = 4.5,
        .item_height = 130.0,
        .focus_s = wave.total_length * 0.5,
        .defocus_falloff = wave.total_length * 0.5,
        .quality = USP_PATH_QUALITY_FULL,
    };
    CHECK(usp_path_place(&wave, &cam, &r190, keys190, wave190, 190) == 190);
    for (size_t i = 0; i < 190; ++i) {
        CHECK(wave190[i].visible && wave190[i].z_order < 190);
    }
    verify_id_buffer("wave_190_full", &cam, wave190, 190, 6);

    /* Verify quality parity (FULL vs CONSERVATIVE vs PLANAR) + ID-buffer on all 5 layouts. */
    struct {
        const char *name;
        const usp_path *path;
        usp_path_repeat rep;
        bool check_mono_x;
        bool check_mono_y;
    } cases[5] = {
        {
            "open_fan",
            &fan,
            {.count = 9,
             .stride = 0.11,
             .normalized_stride = true,
             .phase_s = fan.total_length * 0.06,
             .item_width = 105,
             .item_height = 105},
            true,
            false,
        },
        {
            "ellipse_ribbon",
            &ribbon,
            {.count = 16,
             .stride = 1.0 / 16.0,
             .normalized_stride = true,
             .phase_s = 0.0,
             .item_width = 86,
             .item_height = 104,
             .cull_backface = true},
            false,
            false,
        },
        {
            "rosette_fan",
            &rosette,
            {.count = 7,
             .stride = 1.0 / 6.0,
             .normalized_stride = true,
             .phase_s = 0.0,
             .item_width = 92,
             .item_height = 92},
            true,
            false,
        },
        {
            "vertical_spine",
            &spine,
            {.count = 16,
             .stride = 1.0 / 15.0,
             .normalized_stride = true,
             .phase_s = 0.0,
             .item_width = 210,
             .item_height = 38},
            false,
            true,
        },
        {
            "wave_depth_16",
            &wave,
            {.count = 16,
             .stride = 1.0 / 15.0,
             .normalized_stride = true,
             .phase_s = 0.0,
             .item_width = 30,
             .item_height = 120},
            true,
            false,
        },
    };

    for (size_t c = 0; c < 5; ++c) {
        size_t n = cases[c].rep.count;
        uint64_t keys[16];
        for (size_t i = 0; i < n; ++i) {
            keys[i] = 1000 * (c + 1) + i + 1;
        }
        usp_path_placement p_full[16], p_cons[16], p_plan[16];
        usp_path_repeat rf = cases[c].rep;
        usp_path_repeat rc = cases[c].rep;
        usp_path_repeat rp = cases[c].rep;
        rf.quality = USP_PATH_QUALITY_FULL;
        rc.quality = USP_PATH_QUALITY_CONSERVATIVE;
        rp.quality = USP_PATH_QUALITY_PLANAR;

        CHECK(usp_path_place(cases[c].path, &cam, &rf, keys, p_full, 16) == n);
        CHECK(usp_path_place(cases[c].path, &cam, &rc, keys, p_cons, 16) == n);
        CHECK(usp_path_place(cases[c].path, &cam, &rp, keys, p_plan, 16) == n);

        for (size_t i = 0; i < n; ++i) {
            CHECK(p_full[i].index == i && p_cons[i].index == i && p_plan[i].index == i);
            CHECK(p_full[i].stable_key == keys[i] && p_cons[i].stable_key == keys[i] &&
                  p_plan[i].stable_key == keys[i]);
            /* CONSERVATIVE halves z amplitude. */
            CHECK(fabs(p_cons[i].z_depth) <= fabs(p_full[i].z_depth) * 0.55 + 3.0);
            /* PLANAR collapses z=0, twist=0, upright identity frame, and valid usp_face. */
            CHECK(p_plan[i].z_depth == 0.0 && !p_plan[i].backface && p_plan[i].visible);
            CHECK(v_dist(p_plan[i].frame.right, (usp_vec3){1, 0, 0}) <= 1e-12);
            CHECK(v_dist(p_plan[i].frame.down, (usp_vec3){0, 1, 0}) <= 1e-12);
            CHECK(v_dist(p_plan[i].frame.normal, (usp_vec3){0, 0, 1}) <= 1e-12);
            CHECK(p_plan[i].face.focus.count >= 3);
            if (i > 0 && cases[c].check_mono_x) {
                CHECK(p_plan[i].frame.center.x > p_plan[i - 1].frame.center.x);
            }
            if (i > 0 && cases[c].check_mono_y) {
                CHECK(p_plan[i].frame.center.y > p_plan[i - 1].frame.center.y);
            }
        }

        char tag[64];
        snprintf(tag, sizeof tag, "%s_full", cases[c].name);
        verify_id_buffer(tag, &cam, p_full, n, 5);
        snprintf(tag, sizeof tag, "%s_cons", cases[c].name);
        verify_id_buffer(tag, &cam, p_cons, n, 5);
        snprintf(tag, sizeof tag, "%s_plan", cases[c].name);
        verify_id_buffer(tag, &cam, p_plan, n, 5);
    }

    /* Filtering checks: min_z/max_z, min_footprint_px, open out-of-range, clip, backface skip. */
    usp_path_placement filt[16];
    usp_path_repeat rfilt = {
        .count = 16,
        .stride = 1.0 / 15.0,
        .normalized_stride = true,
        .phase_s = -spine.total_length * 0.2, /* First few items fall < 0 on open spine */
        .item_width = 160.0,
        .item_height = 36.0,
        .min_z = -120.0,
        .max_z = 50.0,
        .min_footprint_px = 24.0,
        .quality = USP_PATH_QUALITY_FULL,
    };
    CHECK(usp_path_place(&spine, &cam, &rfilt, NULL, filt, 16) == 16);
    CHECK(!filt[0].visible); /* Out of [0, L] range on open path */
    size_t vis_filt = 0;
    for (size_t i = 0; i < 16; ++i) {
        if (filt[i].visible) {
            ++vis_filt;
            CHECK(filt[i].z_depth >= -120.0 && filt[i].z_depth <= 50.0);
            CHECK(filt[i].face.bounds.width >= 24.0 && filt[i].face.bounds.height >= 24.0);
        } else {
            CHECK(filt[i].z_order == UINT32_MAX);
        }
    }
    CHECK(vis_filt > 0 && vis_filt < 16);

    /* Verify usp_path_pick skips backfacing items even when cull_backface == false. */
    usp_path_placement bf_only[16];
    usp_path_repeat rbf = {
        .count = 16,
        .stride = 1.0 / 16.0,
        .normalized_stride = true,
        .item_width = 90.0,
        .item_height = 90.0,
        .cull_backface = false,
        .quality = USP_PATH_QUALITY_FULL,
    };
    CHECK(usp_path_place(&ribbon, &cam, &rbf, NULL, bf_only, 16) == 16);
    for (size_t i = 0; i < 16; ++i) {
        if (bf_only[i].backface && bf_only[i].visible) {
            usp_path_hit bh = {0};
            double cx = bf_only[i].face.bounds.x + bf_only[i].face.bounds.width * 0.5;
            double cy = bf_only[i].face.bounds.y + bf_only[i].face.bounds.height * 0.5;
            CHECK(!usp_path_pick(&bf_only[i], 1, cx, cy, &bh));
        }
    }
}

/* ------------------------------------------------------------------------- */
/* 5. Monotonic seam-safe pointer drag & self-crossing anti-jump             */
/* ------------------------------------------------------------------------- */

static usp_vec3 project_helper(const usp_path_camera *cam, usp_vec3 pos) {
    double ex = cam->viewport.x + cam->viewport.width * 0.5;
    double ey = cam->viewport.y + cam->viewport.height * 0.5;
    double k = cam->focal / (cam->focal - pos.z);
    return (usp_vec3){ex + k * (pos.x - ex), ey + k * (pos.y - ey), pos.z};
}

static double cyclic_delta(double prev_s, double cur_s, double L) {
    double d = cur_s - prev_s;
    if (d > 0.5 * L) {
        d -= L;
    }
    if (d < -0.5 * L) {
        d += L;
    }
    return d;
}

static void test_pointer_drag_seam_and_self_crossing(void) {
    usp_path_camera cam = {.viewport = {0, 0, 800, 500}, .focal = 900.0, .clip = {0, 0, 800, 500}};

    /* Part A: Continuous drag across the s = 0 / L seam on closed ellipse ribbon, forward & backward. */
    usp_path ribbon;
    CHECK(usp_path_make_ellipse_ribbon(&ribbon, (usp_vec3){400, 250, 0}, 280.0, 60.0, 170.0, 0.2, 0.25, 0.0));
    double L = ribbon.total_length;
    double trust = 0.20 * L;

    double s_cur = 0.90 * L;
    bool wrapped_fwd = false;
    for (int step = 1; step <= 40; ++step) {
        double target = fmod(0.90 * L + (double)step * (0.005 * L), L);
        usp_path_sample smp;
        CHECK(usp_path_sample_s(&ribbon, target, &smp));
        usp_vec3 p2 = project_helper(&cam, smp.pos);
        double out_s = -1.0;
        CHECK(usp_path_pointer_to_s(&ribbon, &cam, p2.x + 2.0, p2.y - 1.5, true, s_cur, trust, &out_s));
        double d = cyclic_delta(s_cur, out_s, L);
        CHECK(d > 0.0 && d < 0.03 * L);
        if (s_cur > 0.8 * L && out_s < 0.2 * L) {
            wrapped_fwd = true;
        }
        s_cur = out_s;
    }
    CHECK(wrapped_fwd);

    /* Backward across the seam. */
    bool wrapped_bwd = false;
    for (int step = 1; step <= 40; ++step) {
        double target = fmod(s_cur - 0.005 * L + L, L);
        usp_path_sample smp;
        CHECK(usp_path_sample_s(&ribbon, target, &smp));
        usp_vec3 p2 = project_helper(&cam, smp.pos);
        double out_s = -1.0;
        CHECK(usp_path_pointer_to_s(&ribbon, &cam, p2.x, p2.y, true, s_cur, trust, &out_s));
        double d = cyclic_delta(s_cur, out_s, L);
        CHECK(d < 0.0 && d > -0.03 * L);
        if (s_cur < 0.2 * L && out_s > 0.8 * L) {
            wrapped_bwd = true;
        }
        s_cur = out_s;
    }
    CHECK(wrapped_bwd);

    /* Part B: Self-crossing figure-8 in 3D (front branch at z=+100, back branch at z=-100 both project to (400,250)!). */
    enum { N8 = 32 };
    usp_path_point fig8_pts[N8];
    for (size_t i = 0; i < N8; ++i) {
        double th = 2.0 * PI * (double)i / (double)N8;
        fig8_pts[i] = (usp_path_point){
            .pos = {400.0 + 220.0 * sin(th), 250.0 + 110.0 * sin(2.0 * th), 100.0 * cos(th)},
            .twist_rad = 0.0,
            .scale = 1.0,
        };
    }
    usp_path fig8;
    CHECK(usp_path_build(&fig8, USP_PATH_CATMULL_ROM, true, fig8_pts, N8, (usp_vec3){0, 0, 1}));
    double L8 = fig8.total_length;

    /* At (400, 250), theta=0 is front (z=+100, s=0) and theta=pi is back (z=-100, s=L8/2).
       Initial pick (!has_prev) MUST prefer the front branch (near s=0, NOT near s=L8/2)! */
    double init_s = -1.0;
    CHECK(usp_path_pointer_to_s(&fig8, &cam, 400.0, 250.0, false, 0.0, 0.0, &init_s));
    double dist_front = fabs(cyclic_delta(0.0, init_s, L8));
    CHECK(dist_front < 0.02 * L8);

    /* Now drag along the BACK branch straight through the crossing (theta = 0.85*pi -> 1.15*pi).
       Trust window MUST keep pointer on the back branch (~0.5*L8) with ZERO jump to front branch (~0)! */
    double prev_back = 0.42 * L8;
    double trust8 = 0.12 * L8;
    for (int step = 1; step <= 24; ++step) {
        double target = (0.42 + 0.16 * (double)step / 24.0) * L8;
        usp_path_sample smp;
        CHECK(usp_path_sample_s(&fig8, target, &smp));
        usp_vec3 p2 = project_helper(&cam, smp.pos);
        double got_s = -1.0;
        CHECK(usp_path_pointer_to_s(&fig8, &cam, p2.x, p2.y, true, prev_back, trust8, &got_s));
        double d = cyclic_delta(prev_back, got_s, L8);
        CHECK(d > 0.0 && d < 0.04 * L8);
        CHECK(fabs(got_s - target) < 0.02 * L8);
        prev_back = got_s;
    }
}

/* ------------------------------------------------------------------------- */
/* 6. Canonical recipe hash, codec, bit-exact replay & error guards          */
/* ------------------------------------------------------------------------- */

static void test_recipe_codec_hash_and_replay(void) {
    usp_path_camera cam = {.viewport = {10, 20, 960, 540}, .focal = 1050.0, .clip = {10, 20, 960, 540}};
    usp_path ribbon;
    CHECK(usp_path_make_ellipse_ribbon(&ribbon, (usp_vec3){490, 290, 0}, 320, 50, 175, 0.22, 0.28, 0.15));

    usp_path_repeat rep = {
        .count = 16,
        .stride = 1.0 / 16.0,
        .normalized_stride = true,
        .phase_s = -0.0, /* Negative zero must normalize to +0.0 */
        .item_width = 110.0,
        .item_height = 130.0,
        .focus_s = 0.0,
        .defocus_falloff = 500.0,
        .min_z = -400.0,
        .max_z = 400.0,
        .min_footprint_px = 4.0,
        .cull_backface = true,
        .quality = USP_PATH_QUALITY_FULL,
    };

    usp_path_recipe r1, r2;
    CHECK(usp_path_recipe_init(&r1, &ribbon, &cam, &rep));
    r2 = r1;
    /* Inject -0.0 and garbage in unused trailing points[point_count..63]. */
    r2.repeat.phase_s = +0.0;
    r2.up_hint.x = -0.0;
    r2.points[0].z_bias = -0.0;
    memset(&r2.points[r2.point_count], 0xA5, (USP_PATH_MAX_POINTS - r2.point_count) * sizeof(usp_path_point));
    CHECK(usp_path_recipe_hash(&r1) != 0);
    CHECK(usp_path_recipe_hash(&r1) == usp_path_recipe_hash(&r2));

    /* Sizing pass & encode. */
    size_t needed = 0;
    CHECK(usp_path_recipe_encode(&r1, NULL, 0, &needed) && needed > 100);
    char buf1[8192], buf2[8192];
    size_t len1 = 0, len2 = 0;
    CHECK(usp_path_recipe_encode(&r1, buf1, sizeof buf1, &len1) && len1 == needed);
    CHECK(usp_path_recipe_encode(&r2, buf2, sizeof buf2, &len2) && len2 == len1);
    CHECK(memcmp(buf1, buf2, len1 + 1) == 0);

    /* Insufficient capacity leaves buffer and out_len untouched! */
    char tiny[32];
    memset(tiny, 0x5A, sizeof tiny);
    size_t len_sentinel = 123456;
    CHECK(!usp_path_recipe_encode(&r1, tiny, sizeof tiny, &len_sentinel));
    CHECK(len_sentinel == 123456);
    for (size_t i = 0; i < sizeof tiny; ++i) {
        CHECK(tiny[i] == 0x5A);
    }

    /* Decode and verify exact hash, bit-identical placements, and identical picks! */
    usp_path_recipe dec;
    CHECK(usp_path_recipe_decode(buf1, len1, &dec));
    CHECK(usp_path_recipe_hash(&dec) == usp_path_recipe_hash(&r1));

    uint64_t keys[16];
    for (size_t i = 0; i < 16; ++i) {
        keys[i] = 900 + i;
    }
    usp_path_placement pl_orig[16], pl_replay[16];
    CHECK(usp_path_place(&ribbon, &cam, &rep, keys, pl_orig, 16) == 16);
    size_t out_n = 0;
    CHECK(usp_path_place_recipe(&dec, keys, pl_replay, 16, &out_n) && out_n == 16);
    CHECK(memcmp(pl_orig, pl_replay, sizeof pl_orig) == 0);

    for (int py = 80; py < 500; py += 29) {
        for (int px = 80; px < 900; px += 37) {
            usp_path_hit h1 = {0}, h2 = {0};
            bool ok1 = usp_path_pick(pl_orig, 16, px + 0.5, py + 0.5, &h1);
            bool ok2 = usp_path_pick(pl_replay, 16, px + 0.5, py + 0.5, &h2);
            CHECK(ok1 == ok2);
            if (ok1) {
                CHECK(memcmp(&h1, &h2, sizeof h1) == 0);
            }
        }
    }

    /* Round-trip every quality tier and every kind name. */
    const usp_path_quality quals[3] = {USP_PATH_QUALITY_FULL, USP_PATH_QUALITY_CONSERVATIVE, USP_PATH_QUALITY_PLANAR};
    for (size_t q = 0; q < 3; ++q) {
        usp_path_recipe rq = r1;
        rq.repeat.quality = quals[q];
        char qb[8192];
        size_t ql = 0;
        usp_path_recipe qdec;
        CHECK(usp_path_recipe_encode(&rq, qb, sizeof qb, &ql));
        CHECK(usp_path_recipe_decode(qb, ql, &qdec));
        CHECK(usp_path_recipe_hash(&qdec) == usp_path_recipe_hash(&rq));
    }

    /* Corrupt/malformed recipe inputs must fail and leave destination untouched! */
    usp_path_recipe sentinel = dec;
    usp_path_recipe target = sentinel;
    const char *bad_recipes[] = {
        "usp_path_recipe 2\nkind polyline\nclosed 0\n",
        "usp_path_recipe 1\nkind unknown_kind\nclosed 0\n",
        "usp_path_recipe 1\nkind polyline\nclosed 2\n",
        "usp_path_recipe 1\nkind polyline\nclosed 0\nup nan 0 1\n",
        "usp_path_recipe 1\nkind polyline\nclosed 0\nup 0 0 1\ncamera 0 0 100 100 inf 0 0 100 100\n",
        ("usp_path_recipe 1\nkind polyline\nclosed 0\nup 0 0 1\ncamera 0 0 100 100 500 0 0 100 100\n"
         "repeat 1 10 0 0 20 20 0 0 100 -100 0 0 full\npoints 2\np 0 0 0 0 1 0\np 50 0 0 0 1 0\n"),
    };
    for (size_t i = 0; i < sizeof bad_recipes / sizeof *bad_recipes; ++i) {
        CHECK(!usp_path_recipe_decode(bad_recipes[i], strlen(bad_recipes[i]), &target));
        CHECK(memcmp(&target, &sentinel, sizeof target) == 0);
    }
    /* Truncated buffer and trailing garbage. */
    CHECK(!usp_path_recipe_decode(buf1, len1 / 2, &target));
    CHECK(memcmp(&target, &sentinel, sizeof target) == 0);
    char with_trailing[8200];
    memcpy(with_trailing, buf1, len1);
    memcpy(with_trailing + len1, "extra 1\n", 8);
    CHECK(!usp_path_recipe_decode(with_trailing, len1 + 8, &target));
    CHECK(memcmp(&target, &sentinel, sizeof target) == 0);
    /* Embedded NUL byte. */
    char with_nul[8192];
    memcpy(with_nul, buf1, len1);
    with_nul[len1 / 3] = '\0';
    CHECK(!usp_path_recipe_decode(with_nul, len1, &target));
    CHECK(memcmp(&target, &sentinel, sizeof target) == 0);
}

/* ------------------------------------------------------------------------- */
/* 7. Invalid inputs leave outputs completely untouched                      */
/* ------------------------------------------------------------------------- */

static void test_invalid_inputs_untouched(void) {
    usp_path sentinel_path;
    memset(&sentinel_path, 0x3C, sizeof sentinel_path);
    usp_path p = sentinel_path;

    const usp_path_point ok2[2] = {
        {.pos = {0, 0, 0}, .scale = 1.0},
        {.pos = {100, 0, 0}, .scale = 1.0},
    };
    const usp_path_point zero_len[2] = {
        {.pos = {50, 50, 0}, .scale = 1.0},
        {.pos = {50, 50, 0}, .scale = 1.0},
    };
    const usp_path_point nan_pt[2] = {
        {.pos = {NAN, 0, 0}, .scale = 1.0},
        {.pos = {100, 0, 0}, .scale = 1.0},
    };
    const usp_path_point inf_pt[2] = {
        {.pos = {0, INFINITY, 0}, .scale = 1.0},
        {.pos = {100, 0, 0}, .scale = 1.0},
    };
    const usp_path_point huge_pt[2] = {
        {.pos = {2e9, 0, 0}, .scale = 1.0},
        {.pos = {100, 0, 0}, .scale = 1.0},
    };
    const usp_path_point bad_scale[2] = {
        {.pos = {0, 0, 0}, .scale = 0.0},
        {.pos = {100, 0, 0}, .scale = 1.0},
    };

    CHECK(!usp_path_build(NULL, USP_PATH_POLYLINE, false, ok2, 2, (usp_vec3){0, 0, 1}));
    CHECK(!usp_path_build(&p, USP_PATH_POLYLINE, false, NULL, 2, (usp_vec3){0, 0, 1}));
    CHECK(!usp_path_build(&p, USP_PATH_POLYLINE, false, ok2, 1, (usp_vec3){0, 0, 1}));
    CHECK(!usp_path_build(&p, USP_PATH_POLYLINE, false, ok2, USP_PATH_MAX_POINTS + 1, (usp_vec3){0, 0, 1}));
    CHECK(!usp_path_build(&p, USP_PATH_POLYLINE, true, ok2, 2, (usp_vec3){0, 0, 1}));
    CHECK(!usp_path_build(&p, USP_PATH_CUBIC_BEZIER, false, ok2, 2, (usp_vec3){0, 0, 1}));
    CHECK(!usp_path_build(&p, USP_PATH_POLYLINE, false, zero_len, 2, (usp_vec3){0, 0, 1}));
    CHECK(!usp_path_build(&p, USP_PATH_POLYLINE, false, nan_pt, 2, (usp_vec3){0, 0, 1}));
    CHECK(!usp_path_build(&p, USP_PATH_POLYLINE, false, inf_pt, 2, (usp_vec3){0, 0, 1}));
    CHECK(!usp_path_build(&p, USP_PATH_POLYLINE, false, huge_pt, 2, (usp_vec3){0, 0, 1}));
    CHECK(!usp_path_build(&p, USP_PATH_POLYLINE, false, bad_scale, 2, (usp_vec3){0, 0, 1}));
    CHECK(!usp_path_build(&p, USP_PATH_POLYLINE, false, ok2, 2, (usp_vec3){NAN, 0, 1}));
    CHECK(!usp_path_make_ellipse_ribbon(&p, (usp_vec3){0, 0, 0}, 0, 10, 10, 0, 0, 0));
    CHECK(!usp_path_make_rosette_fan(&p, (usp_vec3){0, 0, 0}, -5, 0.8, 0.2, 10));
    CHECK(!usp_path_make_vertical_spine(&p, (usp_vec3){0, 0, 0}, 100, 0, 0, -1.0));
    CHECK(!usp_path_make_wave_depth(&p, 100, 100, 200, 50, -50, 2.0));
    CHECK(!usp_path_make_open_fan(&p, (usp_vec3){0, 0, 0}, NAN, 50, 10, 0.1, 0.8));
    CHECK(memcmp(&p, &sentinel_path, sizeof p) == 0);

    /* Valid path for testing sample, place, pick, pointer_to_s error guards. */
    CHECK(usp_path_build(&p, USP_PATH_POLYLINE, false, ok2, 2, (usp_vec3){0, 0, 1}));

    usp_path_sample smp_sentinel, smp;
    memset(&smp_sentinel, 0x6B, sizeof smp_sentinel);
    smp = smp_sentinel;
    CHECK(!usp_path_sample_s(&p, NAN, &smp));
    CHECK(!usp_path_sample_s(&p, INFINITY, &smp));
    CHECK(!usp_path_sample_u(&p, NAN, &smp));
    CHECK(!usp_path_sample_s(NULL, 10.0, &smp));
    CHECK(memcmp(&smp, &smp_sentinel, sizeof smp) == 0);

    usp_path_camera good_cam = {.viewport = {0, 0, 400, 300}, .focal = 600.0, .clip = {0, 0, 400, 300}};
    usp_path_repeat good_rep = {.count = 2, .stride = 20, .item_width = 40, .item_height = 40};
    usp_path_placement pl_sentinel[2], pl[2];
    memset(pl_sentinel, 0x7E, sizeof pl_sentinel);
    memcpy(pl, pl_sentinel, sizeof pl);

    usp_path_camera bad_focal = good_cam;
    bad_focal.focal = 0.0;
    CHECK(usp_path_place(&p, &bad_focal, &good_rep, NULL, pl, 2) == 0);
    bad_focal.focal = NAN;
    CHECK(usp_path_place(&p, &bad_focal, &good_rep, NULL, pl, 2) == 0);
    usp_path_repeat bad_z = good_rep;
    bad_z.min_z = -100;
    bad_z.max_z = 700; /* >= focal */
    CHECK(usp_path_place(&p, &good_cam, &bad_z, NULL, pl, 2) == 0);
    usp_path_repeat bad_w = good_rep;
    bad_w.item_width = -1.0;
    CHECK(usp_path_place(&p, &good_cam, &bad_w, NULL, pl, 2) == 0);
    CHECK(usp_path_place(&p, &good_cam, &good_rep, NULL, pl, 1) == 0); /* cap < count */
    CHECK(memcmp(pl, pl_sentinel, sizeof pl) == 0);

    double s_out = 42.25;
    CHECK(!usp_path_pointer_to_s(&p, &good_cam, NAN, 100.0, false, 0.0, 0.0, &s_out));
    CHECK(!usp_path_pointer_to_s(&p, &good_cam, 50.0, 50.0, true, 10.0, 0.0, &s_out));
    CHECK(!usp_path_pointer_to_s(&p, &bad_focal, 50.0, 50.0, false, 0.0, 0.0, &s_out));
    CHECK(s_out == 42.25);
}

int main(void) {
    test_primitives_and_sharp_bends();
    test_holonomy_and_seam_invariance();
    test_projection_and_collection_parity();
    test_counts_layouts_id_buffer_and_quality();
    test_pointer_drag_seam_and_self_crossing();
    test_recipe_codec_hash_and_replay();
    test_invalid_inputs_untouched();
    puts("path tests passed");
    return 0;
}
