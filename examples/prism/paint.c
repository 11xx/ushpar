#include "prism.h"
#include <math.h>

static double limit(double value) {
    return fmax(0, fmin(1, value));
}

static bool shadow(const usp_outline *poly, double x, double y) {
    bool inside = false;
    for (size_t i = 0; i < poly->count; i++) {
        usp_vec3 a = poly->points[i], b = poly->points[(i + 1) % poly->count];
        if ((a.y > y) != (b.y > y) && x < a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y)) {
            inside = !inside;
        }
    }
    return inside;
}

static void floor_pixel(const prism_frame *f, uint8_t *pix, double x, double y, double wave) {
    double h = (y - f->floor_y) / f->size;
    double dim = 1;
    usp_hit3 best = {0};
    const prism_card *card = NULL;
    double ripple = wave * (.5 + 9 * fabs(h)) * f->unit;
    for (size_t i = 0; i < f->scene.count; i++) {
        const usp_illumination *l = &f->lamps[i];
        if (h < .07 && shadow(&l->shadow, x, y)) {
            dim *= .46;
        }
        usp_hit3 r;
        if (usp_face_hit(&l->reflection, x + ripple * .65, y + ripple, &r) && (!card || r.z >= best.z)) {
            card = &f->cards[r.id - 1];
            best = r;
        }
    }
    double tint = 0;
    const uint8_t *sample = NULL;
    if (card) {
        double depth = 1 - best.v;
        int side = card->side;
        int sx = (int)(limit((best.u - .03) / .94) * (side - 1)), sy = (int)(limit((best.v - .03) / .94) * (side - 1));
        sample = card->print + ((size_t)sy * (size_t)side + (size_t)sx) * 4;
        tint = (.44 + .15 * wave) * exp(-9.5 * depth) * limit((.42 - h) * 12);
        double border = fmin(depth, fmin(best.u, 1 - best.u));
        double band = limit(1 - fabs(border - .022) * 46);
        for (int c = 0; c < 3; c++) {
            double rim = best.u < .5 ? f->light.warm[c] : f->light.cool[c];
            double glow = limit(1 - fabs(best.u - .5 - .40 * card->light[0]) * 3);
            double light = .91 * sample[c] + band * (35 + 190 * rim) * (.3 + 1.2 * glow);
            pix[c] = (uint8_t)fmin(255, dim * pix[c] + tint * light);
        }
    } else if (dim < 1) {
        for (int c = 0; c < 3; c++) {
            pix[c] = (uint8_t)(dim * pix[c]);
        }
    }
}

static void row(const prism_frame *f, int j, uint8_t *pix, uint64_t focus) {
    double y = j + .5;
    if (y > f->floor_y + .42 * f->size || y < f->floor_y - 1.3 * f->size) {
        return;
    }
    double wave = sin(.52 * y / f->unit) + .4 * sin(1.68 * y / f->unit);
    for (int i = 0; i < f->width; i++, pix += 4) {
        double x = i + .5;
        usp_hit3 best = {0};
        if (usp_projection_pick(&f->scene, x, y, &best)) {
            const prism_card *card = &f->cards[best.id - 1];
            prism_glass(pix, card, &f->light, (float)best.u, (float)best.v);
            double border = fmin(fmin(best.u, 1 - best.u), fmin(best.v, 1 - best.v));
            if (border < card->pixel * 1.4) {
                double coverage = limit(.5 + border / card->pixel);
                for (int c = 0; c < 3; c++) {
                    pix[c] = (uint8_t)(pix[c] * coverage);
                }
            }
            if (best.id == focus && border < card->pixel * 3.2) {
                pix[0] = 255;
                pix[1] = 215;
                pix[2] = 127;
            }
        } else if (y >= f->height * .5) {
            double roll = wave * sin(.019 * x / f->unit + .62 * y / f->unit);
            floor_pixel(f, pix, x, y, roll);
        }
    }
}

void prism_paint(prism *a, const prism_frame *f) {
    prism_room(a->screen, f->width, f->height, (int)(f->height * .562), &f->light);
    const usp_node *node = usp_surface_focused(a->surface);
    uint64_t focus = a->keyboard && node ? node->action : 0;
#ifdef _OPENMP
#pragma omp parallel for schedule(dynamic, 4) num_threads(6)
#endif
    for (int j = 0; j < f->height; j++) {
        row(f, j, a->screen + (size_t)j * (size_t)f->width * 4, focus);
    }
}
