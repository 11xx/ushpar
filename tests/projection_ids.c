#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <ushpar/projection.h>

static const double UV_TOL = 1e-6, Z_TOL = 1e-5, EDGE_AMB = 1e-8, DEPTH_AMB = 1e-7;
typedef unsigned long long ull;
typedef struct {
    uint64_t id;
    double dx, dy, dz, yaw, pitch, roll, scale, w, h;
    usp_rect clip;
} face_spec;
typedef struct {
    const char *name;
    int width, height;
    double focal;
    size_t off, count;
} scene_spec;
typedef struct {
    uint64_t id;
    double z, u, v;
    size_t owner;
    bool ambig;
} px_cell;

static double edge2(usp_vec3 a, usp_vec3 b, double x, double y) {
    return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
}

static bool same_plane(const usp_face *a, const usp_face *b) {
    usp_vec3 n1 = a->frame.normal, n2 = b->frame.normal, c1 = a->frame.center, c2 = b->frame.center;
    double l1 = sqrt(n1.x * n1.x + n1.y * n1.y + n1.z * n1.z), l2 = sqrt(n2.x * n2.x + n2.y * n2.y + n2.z * n2.z);
    if (l1 <= 1e-12 || l2 <= 1e-12) {
        return false;
    }
    double dot = (n1.x * n2.x + n1.y * n2.y + n1.z * n2.z) / (l1 * l2);
    double sep = (n1.x * (c2.x - c1.x) + n1.y * (c2.y - c1.y) + n1.z * (c2.z - c1.z)) / l1;
    return fabs(fabs(dot) - 1.0) < 1e-12 && fabs(sep) < 1e-9;
}

static bool tri_eval(const usp_vec3 c[4], const double qv[4], int i0, int i1, int i2, int dslot, double focal, double x,
                     double y, double *oz, double *ou, double *ov) {
    static const double uv[4] = {0.0, 1.0, 1.0, 0.0}, vv[4] = {0.0, 0.0, 1.0, 1.0};
    double area = edge2(c[i0], c[i1], c[i2].x, c[i2].y);
    if (fabs(area) <= 1e-12) {
        return false;
    }
    double b0 = edge2(c[i1], c[i2], x, y) / area, b1 = edge2(c[i2], c[i0], x, y) / area;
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

static bool raster_face(const usp_projection *scene, size_t fi, int w, int h, double focal, px_cell *buf) {
    const usp_face *f = &scene->faces[fi];
    const usp_vec3 *c = f->corners;
    double qv[4], elen[4], minx = c[0].x, maxx = c[0].x, miny = c[0].y, maxy = c[0].y;
    for (int k = 0; k < 4; k++) {
        if (focal - c[k].z <= 1e-3) {
            return false;
        }
        qv[k] = 1.0 / (focal - c[k].z);
        usp_vec3 n = c[(k + 1) & 3];
        elen[k] = sqrt((n.x - c[k].x) * (n.x - c[k].x) + (n.y - c[k].y) * (n.y - c[k].y));
        minx = fmin(minx, c[k].x);
        maxx = fmax(maxx, c[k].x);
        miny = fmin(miny, c[k].y);
        maxy = fmax(maxy, c[k].y);
    }
    double area = edge2(c[0], c[1], c[2].x, c[2].y) + edge2(c[0], c[2], c[3].x, c[3].y);
    if (fabs(area) <= 1e-12) {
        return true;
    }
    double sgn = area > 0.0 ? 1.0 : -1.0;
    usp_rect cl = f->frame.clip;
    int x0 = (int)floor(fmax(0.0, minx - 1.0)), x1 = (int)ceil(fmin((double)w, maxx + 1.0));
    int y0 = (int)floor(fmax(0.0, miny - 1.0)), y1 = (int)ceil(fmin((double)h, maxy + 1.0));
    for (int py = y0; py < y1; py++) {
        double y = (double)py + 0.5;
        if (y < cl.y || y >= cl.y + cl.height) {
            continue;
        }
        for (int px = x0; px < x1; px++) {
            double x = (double)px + 0.5;
            if (x < cl.x || x >= cl.x + cl.width) {
                continue;
            }
            px_cell *cell = &buf[(size_t)py * (size_t)w + (size_t)px];
            double mind = 1e300;
            for (int k = 0; k < 4; k++) {
                mind = elen[k] > 1e-12 ? fmin(mind, sgn * edge2(c[k], c[(k + 1) & 3], x, y) / elen[k]) : mind;
            }
            cell->ambig = cell->ambig || fabs(mind) <= EDGE_AMB;
            double z = 0.0, u = 0.0, v = 0.0;
            if (!tri_eval(c, qv, 0, 1, 2, 1, focal, x, y, &z, &u, &v) &&
                !tri_eval(c, qv, 0, 2, 3, 2, focal, x, y, &z, &u, &v)) {
                continue;
            }
            if (cell->id != 0 && z < cell->z - DEPTH_AMB) {
                continue;
            }
            if (cell->id != 0 && fabs(z - cell->z) <= DEPTH_AMB && !same_plane(&scene->faces[cell->owner], f)) {
                cell->ambig = true;
                continue;
            }
            *cell = (px_cell){f->id, z, u, v, fi, cell->ambig};
        }
    }
    return true;
}

static bool run_scene(const scene_spec *sc, const face_spec *all, uint64_t tot[5]) {
    usp_projection scene;
    usp_rect vp = {0.0, 0.0, (double)sc->width, (double)sc->height};
    if (!usp_projection_begin(&scene, vp, sc->focal)) {
        fprintf(stderr, "%s: begin failed\n", sc->name);
        return false;
    }
    usp_vec3 b = scene.stack[0].center;
    double ox = vp.width * 0.5 - b.x, oy = vp.height * 0.5 - b.y;
    for (size_t i = 0; i < sc->count; i++) {
        const face_spec *s = &all[sc->off + i];
        usp_pose p = {{ox + s->dx, oy + s->dy, s->dz - b.z}, s->yaw, s->pitch, s->roll, s->scale};
        if (!usp_projection_push(&scene, p, s->clip.width > 0.0 ? &s->clip : NULL) ||
            !usp_projection_add(&scene, s->id, s->w, s->h) || !usp_projection_pop(&scene)) {
            fprintf(stderr, "%s: add %llu failed\n", sc->name, (ull)s->id);
            return false;
        }
    }
    px_cell *buf = calloc((size_t)sc->width * (size_t)sc->height, sizeof(*buf));
    bool ok = buf != NULL && scene.count == sc->count;
    for (size_t fi = 0; ok && fi < scene.count; fi++) {
        ok = raster_face(&scene, fi, sc->width, sc->height, sc->focal, buf);
    }
    uint64_t c[5] = {0, 0, 0, 0, 0};
    for (int py = 0; ok && py < sc->height; py++) {
        for (int px = 0; px < sc->width; px++) {
            const px_cell *exp = &buf[(size_t)py * (size_t)sc->width + (size_t)px];
            if (exp->ambig) {
                c[3]++;
                continue;
            }
            c[0]++;
            usp_hit3 got = {0, 0.0, 0.0, 0.0};
            bool gok = usp_projection_pick(&scene, (double)px + 0.5, (double)py + 0.5, &got);
            bool eok = exp->id != 0;
            c[eok ? 1 : 2]++;
            if ((gok != eok) || (eok && (got.id != exp->id || fabs(got.z - exp->z) > Z_TOL ||
                                         fabs(got.u - exp->u) > UV_TOL || fabs(got.v - exp->v) > UV_TOL))) {
                if (c[4] < 5) {
                    fprintf(stderr, "%s (%d,%d): exp(%d,%llu,%.5f,%.5f,%.5f) got(%d,%llu,%.5f,%.5f,%.5f)\n", sc->name,
                            px, py, eok, (ull)exp->id, exp->z, exp->u, exp->v, gok, (ull)got.id, got.z, got.u, got.v);
                }
                c[4]++;
            }
        }
    }
    printf("case %-16s %dx%d faces=%zu checked=%llu hits=%llu misses=%llu skipped=%llu mismatches=%llu\n", sc->name,
           sc->width, sc->height, scene.count, (ull)c[0], (ull)c[1], (ull)c[2], (ull)c[3], (ull)c[4]);
    free(buf);
    for (int k = 0; k < 5; k++) {
        tot[k] += c[k];
    }
    return ok && c[1] > 0 && c[2] > 0 && c[3] <= 64 && c[4] == 0;
}

int main(void) {
    static const face_spec faces[] = {
        {1, -15, 0, 10, 0.58, 0.14, 0.05, 1.0, 280, 220, {210.5, 155.5, 185.0, 160.0}},
        {2, 15, 4, 10, -0.62, -0.11, -0.04, 1.0, 280, 220, {250.0, 165.0, 170.0, 175.0}},
        {3, -35, 85, 95, 0.0, 0.0, 0.22, 1.0, 150, 90, {0, 0, 0, 0}},
        {4, 25, 90, 95, 0.0, 0.0, 0.0, 1.0, 150, 90, {0, 0, 0, 0}},
        {10, -210, 0, -25, 0.68, 0.05, 0.0, 1.0, 210, 210, {0, 0, 0, 0}},
        {11, -75, -8, 35, 0.42, -0.04, 0.03, 1.18, 210, 210, {0, 0, 0, 0}},
        {12, 75, 8, 65, -0.35, 0.06, -0.03, 1.0, 210, 210, {0, 0, 0, 0}},
        {13, 210, 0, -25, -0.68, -0.05, 0.0, 0.82, 210, 210, {0, 0, 0, 0}},
        {14, -355, 10, -45, 1.48, 0.11, 0.04, 1.0, 240, 220, {0, 0, 0, 0}},
        {15, 345, -12, -20, 2.55, 0.15, -0.08, 1.0, 190, 180, {0, 0, 0, 0}},
        {20, 0, -95, 0, 0.0, 0.0, 0.0, 1.0, 180, 120, {0, 0, 0, 0}},
        {21, -14, 10, 20, 0.0, 0.0, 0.0, 1.0, 170, 130, {45.5, 175.5, 125.0, 90.0}},
        {22, 22, 45, 20, 0.0, 0.0, 0.0, 1.0, 150, 110, {0, 0, 0, 0}},
        {23, 0, 120, 45, 0.0, 0.0, 0.0, 1.15, 140, 95, {0, 0, 0, 0}},
        {30, -30, -130, 10, 0.64, 0.18, -0.06, 1.0, 220, 190, {0, 0, 0, 0}},
        {31, 30, -90, 12, -0.58, -0.15, 0.05, 0.92, 220, 190, {145.0, 165.0, 130.0, 130.0}},
        {32, 0, 55, 40, 0.32, -0.42, 0.11, 1.22, 210, 170, {0, 0, 0, 0}},
        {33, 10, 165, -10, -0.22, 1.46, 0.03, 1.0, 210, 200, {0, 0, 0, 0}},
        {40, 0, -220, -25, 0.0, 0.0, 0.0, 1.0, 400, 240, {100.5, 140.5, 340.0, 190.0}},
        {41, 0, -180, 30, 0.0, 0.0, 0.0, 1.12, 320, 200, {0, 0, 0, 0}},
        {42, -45, 95, 15, 0.68, 0.22, -0.07, 1.0, 340, 260, {0, 0, 0, 0}},
        {43, 45, 105, 15, -0.65, -0.19, 0.09, 1.0, 340, 260, {0, 0, 0, 0}},
        {44, -15, 305, -35, 1.66, -0.14, 0.05, 0.95, 300, 190, {0, 0, 0, 0}},
    };
    static const scene_spec scenes[] = {
        {"intersect_clip", 640, 480, 1050.0, 0, 4},    {"albums_grazing", 900, 540, 1450.0, 4, 6},
        {"portrait_240x420", 240, 420, 720.0, 10, 4},  {"portrait_360x640", 360, 640, 1020.0, 14, 4},
        {"portrait_540x900", 540, 900, 1480.0, 18, 5},
    };
    uint64_t tot[5] = {0, 0, 0, 0, 0};
    bool ok = true;
    for (size_t i = 0; i < sizeof(scenes) / sizeof(scenes[0]); i++) {
        ok = run_scene(&scenes[i], faces, tot) && ok;
    }
    printf("total: cases=%zu checked=%llu hits=%llu misses=%llu skipped=%llu mismatches=%llu\n",
           sizeof(scenes) / sizeof(scenes[0]), (ull)tot[0], (ull)tot[1], (ull)tot[2], (ull)tot[3], (ull)tot[4]);
    return ok ? 0 : 1;
}
