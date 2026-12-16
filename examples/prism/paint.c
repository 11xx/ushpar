#include "prism.h"
#include <math.h>
#include <string.h>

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
        double glow = limit(1 - fabs(best.u - .5 - .40 * card->light[0]) * 3);
        double t = limit((best.u - .09) / .82);
        t *= t * (3 - 2 * t);
        for (int c = 0; c < 3; c++) {
            double rim = (1 - t) * f->light.warm[c] + t * f->light.cool[c];
            double light = .91 * sample[c] + band * (35 + 190 * rim) * (.3 + 1.2 * glow);
            pix[c] = (uint8_t)fmin(255, dim * pix[c] + tint * light);
        }
    } else if (dim < 1) {
        for (int c = 0; c < 3; c++) {
            pix[c] = (uint8_t)(dim * pix[c]);
        }
    }
}

static double shade(uint8_t *pix, const prism_card *card, const prism_frame *f, usp_hit3 best) {
    prism_glass(pix, card, &f->light, (float)best.u, (float)best.v);
    double border = fmin(fmin(best.u, 1 - best.u), fmin(best.v, 1 - best.v));
    if (border < card->pixel * 1.4) {
        double coverage = limit(.5 + border / card->pixel);
        for (int c = 0; c < 3; c++) {
            pix[c] = (uint8_t)(pix[c] * coverage);
        }
    }
    return border;
}

/* For a stable shelf only two glass appearances are needed. After text
   composition, unused ink pixels can hold the alternate RGB and owner ID.
   A fresh full draw resets both this storage and the flags. */
static bool toggle(prism *a, prism_frame *f, int id, float hover, usp_rect *damage) {
    const usp_face *q = NULL;
    for (size_t i = 0; i < f->scene.count; i++) {
        if (f->scene.faces[i].id == (uint64_t)id) {
            q = &f->scene.faces[i];
            break;
        }
    }
    if (!q || !q->focus.count || q->bounds.y < f->slider.y + f->slider.height ||
        q->bounds.y + q->bounds.height > f->prev.y) {
        return false;
    }
    int left = (int)floor(q->bounds.x), right = (int)fmin(f->width, ceil(q->bounds.x + q->bounds.width));
    int top = (int)floor(q->bounds.y), bottom = (int)fmin(f->height, ceil(q->bounds.y + q->bounds.height));
    prism_card *card = &f->cards[id - 1];
    card->hover = hover;
    bool cached = f->cached[id - 1];
    for (int j = top; j < bottom; j++) {
        size_t offset = ((size_t)j * (size_t)f->width + (size_t)left) * 4;
        uint8_t *other = a->ink + offset, *shown = a->screen + offset;
        for (int x = left; x < right; x++, other += 4, shown += 4) {
            if (!cached) {
                usp_hit3 hit;
                if (!usp_projection_pick(&f->scene, x + .5, j + .5, &hit) || hit.id != (uint64_t)id) {
                    continue;
                }
                if (other[3] == 255) {
                    return false;
                }
                shade(other, card, f, hit);
                other[3] = (uint8_t)id;
            }
            if (other[3] == id) {
                uint8_t rgb[3];
                memcpy(rgb, shown, 3);
                memcpy(shown, other, 3);
                memcpy(other, rgb, 3);
            }
        }
    }
    if (damage->width > 0) {
        left = (int)fmin(left, damage->x);
        right = (int)fmax(right, damage->x + damage->width);
        top = (int)fmin(top, damage->y);
        bottom = (int)fmax(bottom, damage->y + damage->height);
    }
    *damage = (usp_rect){left, top, right - left, bottom - top};
    f->cached[id - 1] = true;
    return true;
}

bool prism_swap_hover(prism *a, prism_frame *f, int previous, int next, usp_rect *damage) {
    *damage = (usp_rect){0};
    return previous != next && previous >= 0 && previous <= PRISM_COUNT && next >= 0 && next <= PRISM_COUNT &&
           (!previous || toggle(a, f, previous, 0, damage)) && (!next || toggle(a, f, next, .58f, damage));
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
            double border = shade(pix, card, f, best);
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
