#include "prism.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct labels {
    umber_cpu *type;
    umber_command cmd[8];
    uint32_t count;
} labels;

static bool word(labels *l, const char *text, double x, double y, double size, int weight, int font, uint32_t color,
                 bool center) {
    uint32_t len = (uint32_t)strlen(text);
    umber_text_caret_rect end;
    if (!umber_cpu_text_caret(l->type, text, len, (float)size, weight, (uint32_t)font, len, &end)) {
        return false;
    }
    l->cmd[l->count++] = (umber_command){
        .kind = UMBER_TEXT,
        .x = (float)x - (center ? end.x * .5f : 0),
        .y = (float)(y - size),
        .w = end.x + 2,
        .h = (float)(2 * size),
        .colour = color,
        .p = {(float)size, (float)weight, 1},
        .text = text,
        .length = len,
        .ref = (uint32_t)font,
    };
    return true;
}

static void mark(prism *a, const prism_frame *f, double x, double y, double r, double t, double slant, uint32_t rgb) {
    double extent = r + fabs(t) + 2;
    int left = (int)fmax(0, x - extent), right = (int)fmin(f->width, x + extent + 1);
    int top = (int)fmax(0, y - extent), bottom = (int)fmin(f->height, y + extent + 1);
    for (int j = top; j < bottom; j++) {
        for (int i = left; i < right; i++) {
            double dx = i + .5 - x, dy = j + .5 - y;
            double d = slant != 0 ? fabs(dx + slant * (fabs(dy) - r * .5)) - .95 * f->unit : hypot(dx, dy) - r;
            double alpha = fmin(1, .5 - (t != 0 ? fabs(d + t * .5) - t * .5 : d));
            if (alpha <= 0 || (slant != 0 && fabs(dy) > r)) {
                continue;
            }
            uint8_t *p = a->screen + ((size_t)j * (size_t)f->width + (size_t)i) * 4;
            for (int c = 0; c < 3; c++) {
                double target = (rgb >> (16 - 8 * c)) & 255;
                p[c] = (uint8_t)(p[c] + (target - p[c]) * alpha);
            }
        }
    }
}

static void glyphs(prism *a, const prism_frame *f, int active) {
    double s = f->unit;
    const usp_node *node = usp_surface_focused(a->surface);
    int focus = a->keyboard && node ? (int)node->action : 0;
    for (int i = 0; i < 2; i++) {
        int id = i ? PRISM_NEXT : PRISM_PREV;
        usp_rect b = i ? f->next : f->prev;
        double x = b.x + b.width * .5, y = b.y + b.height * .5;
        bool lit = a->hover == id || focus == id;
        mark(a, f, x, y, (a->held == id ? 21 : 24) * s, lit ? 2 : 1, 0, lit ? 0xffcb82 : 0x786e64);
        mark(a, f, x + (i ? 1 : -1) * s, y, 8 * s, 0, i ? .94 : -.94, 0xfff2e0);
    }
    double y = f->slider.y + f->slider.height * .5;
    double x = f->slider.x;
    double k = x + a->level * f->slider.width;
    for (int j = (int)y - 1; j <= (int)y; j++) {
        for (int i = (int)x; i < x + f->slider.width && j >= 0 && j < f->height && i < f->width; i++) {
            if (i < 0) {
                continue;
            }
            uint8_t *p = a->screen + ((size_t)j * (size_t)f->width + (size_t)i) * 4;
            p[0] = i < k ? 248 : 105;
            p[1] = i < k ? 198 : 99;
            p[2] = i < k ? 119 : 93;
        }
    }
    double radius = (focus == PRISM_LIGHT || a->hover == PRISM_LIGHT ? 12 : 10) * s;
    for (int j = (int)fmax(0, y - radius - 1); j <= y + radius + 1 && j < f->height; j++) {
        for (int i = (int)fmax(0, k - radius - 1); i <= k + radius + 1 && i < f->width; i++) {
            double nx = (i + .5 - k) / radius, ny = (j + .5 - y) / radius;
            double r2 = nx * nx + ny * ny;
            if (r2 > 1) {
                continue;
            }
            double nz = sqrt(1 - r2), edge = pow(1 - nz, 2);
            double glint = pow(fmax(0, .90 * nz + .4 * nx * f->light.x - .39 * ny), 30);
            double ring = exp(-90 * (nz - .33) * (nz - .33));
            uint8_t *p = a->screen + ((size_t)j * (size_t)f->width + (size_t)i) * 4;
            for (int c = 0; c < 3; c++) {
                double color = (.40 + .24 * ny + .19 * nz) * f->light.warm[c] + glint * 1.8 + ring * .69 + edge * .27;
                p[c] = (uint8_t)(255 * fmin(1, color));
            }
        }
    }
    mark(a, f, x - 26 * s, y, 6 * s, 1.6 * s, 0, 0xffdcac);
    for (int i = 0; i < 8; i++) {
        mark(a, f, x - 26 * s + 10 * s * cos(.785398 * i), y + 10 * s * sin(.785398 * i), 1.3 * s, 0, 0, 0xffdcac);
    }
    for (int i = 0; i < PRISM_COUNT; i++) {
        usp_rect b = f->points[i];
        bool lit = focus == PRISM_DOT + i || a->hover == PRISM_DOT + i;
        mark(a, f, b.x + .5 * b.width, b.y + .5 * b.height,
             (active == i ? 4.2
              : lit       ? 3.8
                          : 2.7) *
                 s,
             0, 0,
             active == i ? 0xffd18c
             : lit       ? 0xffead8
                         : 0x85796e);
    }
}

bool prism_caption(prism *a, const prism_frame *f) {
    int active = prism_index(a->cursor.value);
    const sleeve *item = &prism_titles[active];
    double u = f->unit, mid = f->prev.y + f->prev.height * .5;
    double size = fmin(52 * u, f->width * .056);
    char counter[40];
    snprintf(counter, sizeof counter, "%02d   /   %02d", active + 1, PRISM_COUNT);
    labels l = {.type = a->type};
    if (!word(&l, "Albums", 44 * u, 49 * u, 26 * u, 600, 0, 0xffe7f2ff, false) ||
        !word(&l, counter, 161 * u, 51 * u, 15 * u, 400, 0, 0xffa7bdce, false) ||
        !word(&l, item->album, f->width * .5, mid - .32 * size, size, 400, 14, 0xffe6f3ff, true) ||
        !word(&l, item->artist, f->width * .5, mid + .68 * size, fmin(21 * u, .039 * f->width), 400, 0, 0xffb6c8d5,
              true)) {
        return false;
    }
    umber_frame frame = {.commands = l.cmd, .count = l.count};
    if (!umber_cpu_draw(a->type, &frame, a->ink, f->width, f->height)) {
        return false;
    }
    size_t n = (size_t)f->width * (size_t)f->height;
    for (size_t i = 0; i < n; i++) {
        uint8_t *p = a->screen + 4 * i;
        uint8_t *q = a->ink + 4 * i;
        if (q[3]) {
            for (int c = 0; c < 3; c++) {
                p[c] = (uint8_t)(q[c] + (p[c] * (255 - q[3]) + 127) / 255);
            }
            /* Reserve nontransparent text pixels in the alternate shading buffer. */
            q[3] = 255;
        }
    }
    glyphs(a, f, active);
    return true;
}
