#include "paint.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <umber/cpu.h>

#include "desk.h"

#ifndef NOTO_DIR
#define NOTO_DIR "/usr/share/fonts/noto"
#endif

enum {
    MAX_COMMANDS = 512,
    BACKGROUND = 0x101519,
    INK = 0xf1f5f6,
    SOFT = 0xb8c3c8,
    DIM = 0x9aaab3,
    PANEL = 0x1c2329,
    EDGE = 0x35414a,
    SANS = 0,
    MONO = 1,
};

struct desk_paint {
    umber_cpu *cpu;
    uint8_t *pixels;
    size_t capacity;
    umber_command commands[MAX_COMMANDS];
    int32_t clips[4 * DESK_CAPACITY];
    char percentages[DESK_CAPACITY][16];
    uint32_t count;
    uint16_t clip;
    bool failed;
};

desk_paint *desk_paint_open(void) {
    static const umber_face faces[] = {
        {.path = NOTO_DIR "/NotoSans-Regular.ttf", .weight = 400, .family = SANS},
        {.path = NOTO_DIR "/NotoSans-SemiBold.ttf", .weight = 600, .family = SANS},
        {.path = NOTO_DIR "/NotoSansMono-Medium.ttf", .weight = 500, .family = MONO},
    };
    desk_paint *p = calloc(1, sizeof *p);
    if (!p) {
        return NULL;
    }
    char why[192] = {0};
    p->cpu = umber_cpu_open(faces, (int)(sizeof faces / sizeof *faces), why, sizeof why);
    if (!p->cpu) {
        fprintf(stderr, "Sound desk fonts: %s\n", why);
        desk_paint_close(p);
        return NULL;
    }
    umber_cpu_set_text_quarter(p->cpu, true);
    return p;
}

void desk_paint_close(desk_paint *p) {
    if (p) {
        umber_cpu_close(p->cpu);
        free(p->pixels);
        free(p);
    }
}

static uint32_t rgba(uint32_t rgb) {
    return 0xff000000u | (rgb >> 16) | (rgb & 0x00ff00u) | ((rgb & 255u) << 16);
}

static uint32_t accent(const usp_node *n) {
    return (uint32_t)lround(255 * n->tint.r) << 16 | (uint32_t)lround(255 * n->tint.g) << 8 |
           (uint32_t)lround(255 * n->tint.b);
}

static uint32_t mix(uint32_t a, uint32_t b, unsigned percent) {
    uint32_t result = 0;
    for (unsigned bit = 0; bit < 24; bit += 8) {
        unsigned x = (a >> bit) & 255u;
        unsigned y = (b >> bit) & 255u;
        result |= ((x * (100 - percent) + y * percent) / 100) << bit;
    }
    return result;
}

static void submit(desk_paint *p, umber_command cmd) {
    if (p->count == MAX_COMMANDS) {
        p->failed = true;
        return;
    }
    cmd.clip = p->clip;
    p->commands[p->count++] = cmd;
}

static void box(desk_paint *p, double x, double y, double w, double h, float radius, float stroke, uint32_t color) {
    submit(p, (umber_command){
                  .kind = stroke > 0 ? UMBER_BORDER : UMBER_FILL,
                  .x = (float)x,
                  .y = (float)y,
                  .w = (float)w,
                  .h = (float)h,
                  .radii = {radius, radius, radius, radius},
                  .p = {stroke},
                  .colour = rgba(color),
              });
}

static void text(desk_paint *p, const char *str, double x, double y, float size, int weight, float align,
                 uint32_t color) {
    uint32_t family = weight == 500 ? MONO : SANS;
    uint32_t len = (uint32_t)strlen(str);
    umber_text_caret_rect end;
    if (!umber_cpu_text_caret(p->cpu, str, len, size, weight, family, len, &end)) {
        p->failed = true;
        return;
    }
    submit(p, (umber_command){
                  .kind = UMBER_TEXT,
                  .x = (float)x - align * end.x,
                  .y = (float)y - 20,
                  .w = end.x + 2,
                  .h = 40,
                  .colour = rgba(color),
                  .p = {size, (float)weight, 1},
                  .text = str,
                  .length = len,
                  .ref = family,
              });
}

static void title(desk_paint *p, const usp_node *n) {
    usp_rect r = n->rect;
    static const int bars[] = {12, 27, 40, 21, 32, 13};
    for (size_t i = 0; i < sizeof bars / sizeof *bars; ++i) {
        box(p, r.x + 7 * (double)i, r.y + (r.height - bars[i]) / 2, 4, bars[i], 2, 0,
            mix(accent(n), 0xffc388, (unsigned)i * 19));
    }
    text(p, n->label, r.x + 54, r.y + 19, 24, 600, 0, INK);
    text(p, "LOCAL SIMULATION", r.x + 55, r.y + 45, 12, 500, 0, DIM);
}

static void panel(desk_paint *p, const usp_node *n) {
    usp_rect r = n->rect;
    uint32_t color = accent(n);
    bool muted = strstr(n->label, "muted") != NULL;
    bool output = !strcmp(n->site, "output");
    submit(p, (umber_command){
                  .kind = UMBER_GRADIENT,
                  .x = (float)r.x,
                  .y = (float)r.y,
                  .w = (float)r.width,
                  .h = (float)r.height,
                  .radii = {22, 22, 22, 22},
                  .p = {90},
                  .colour = rgba(mix(PANEL, color, 5)),
                  .colour2 = rgba(PANEL),
              });
    box(p, r.x, r.y, r.width, r.height, 22, 1, EDGE);
    text(p, n->label, r.x + 24, r.y + 39, 24, 600, 0, INK);
    double start = r.x + (muted ? 204 : 132);
    double length = r.x + r.width - 24 - start;
    int bars = (int)fmin(length / 4, 80);
    for (int i = 0; i < bars; ++i) {
        double pos = (i + .5) / bars;
        double phase = output ? 2.7 : .5;
        double wave = sin(pos * 8.2 + phase) * sin(pos * 13.1 + .2) * sin(pos * 3.14);
        double h = muted ? 3 : 3 + fabs(wave) * (30 + 10 * sin(i * 15.1));
        box(p, start + pos * length - 1, r.y + 39 - h / 2, 2.5, h, 1.25f, 0,
            mix(PANEL, color, (unsigned)(40 + fmin(60, h * 2))));
    }
    box(p, r.x + 24, r.y + 342, r.width - 48, 1, 0, 0, EDGE);
}

static void reset(desk_paint *p, const usp_node *n) {
    usp_rect r = n->rect;
    box(p, r.x, r.y, r.width, r.height, 14, 0, n->pressed ? EDGE : PANEL);
    box(p, r.x, r.y, r.width, r.height, 14, 1, EDGE);
    submit(p, (umber_command){
                  .kind = UMBER_ARC,
                  .x = (float)r.x + 15,
                  .y = (float)r.y + 16,
                  .w = 16,
                  .h = 16,
                  .p = {2, .43f, .95f},
                  .colour = rgba(SOFT),
              });
    box(p, r.x + 13, r.y + 16, 2, 8, 1, 0, SOFT);
    box(p, r.x + 13, r.y + 22, 8, 2, 1, 0, SOFT);
    text(p, n->label, r.x + 39, r.y + 24, 15, 600, 0, INK);
}

static void option(desk_paint *p, const usp_node *n) {
    usp_rect r = n->rect;
    uint32_t color = accent(n);
    if (n->action == DESK_CHANNEL) {
        box(p, r.x, r.y, r.width, r.height, 12, 0, n->pressed ? DIM : n->selected ? INK : PANEL);
        text(p, n->label, r.x + r.width / 2, r.y + 24, 16, 600, .5f, n->selected ? BACKGROUND : SOFT);
        return;
    }
    static const char *const interfaces[2][DESK_DEVICES] = {
        {"USB", "WIRELESS", "BUILT IN"},
        {"LINE", "USB", "HDMI"},
    };
    const char *port = interfaces[n->action == DESK_SINK][n->occurrence];
    uint32_t bg = n->selected ? mix(PANEL, color, 13) : mix(PANEL, BACKGROUND, 45);
    box(p, r.x, r.y, r.width, r.height, 11, 0, n->pressed ? mix(bg, color, 22) : bg);
    if (n->selected) {
        box(p, r.x, r.y, r.width, r.height, 11, 1, mix(PANEL, color, 60));
        box(p, r.x + 18, r.y + 20, 8, 8, 4, 0, color);
    }
    box(p, r.x + 13, r.y + 15, 18, 18, 9, 2, n->selected ? color : DIM);
    text(p, n->label, r.x + 44, r.y + 24, 16, n->selected ? 600 : 400, 0, n->selected ? INK : SOFT);
    text(p, port, r.x + r.width - 15, r.y + 24, 12, 500, 1, n->selected ? color : DIM);
}

static void slider(desk_paint *p, const usp_node *n) {
    usp_rect r = n->rect;
    char *percent = p->percentages[p->clip - 1];
    int len = snprintf(percent, sizeof p->percentages[0], "%d%%", n->preview);
    if (len <= 0 || (size_t)len >= sizeof p->percentages[0]) {
        p->failed = true;
        return;
    }
    uint32_t color = n->disabled ? DIM : accent(n);
    text(p, n->label, r.x + 8, r.y + 16, 16, 600, 0, n->disabled ? DIM : INK);
    text(p, percent, r.x + r.width - 8, r.y + 16, 17, 500, 1, color);
    double knob = fmax(13, fmin(r.width - 13, r.width * n->preview / n->maximum));
    box(p, r.x + 10, r.y + 46, r.width - 20, 8, 4, 0, EDGE);
    box(p, r.x + 10, r.y + 46, knob - 10, 8, 4, 0, color);
    double radius = n->pressed ? 12 : 10;
    box(p, r.x + knob - radius, r.y + 50 - radius, radius * 2, radius * 2, (float)radius, 0, color);
    box(p, r.x + knob - 4, r.y + 46, 8, 8, 4, 0, PANEL);
}

static void toggle(desk_paint *p, const usp_node *n) {
    usp_rect r = n->rect;
    uint32_t color = n->occurrence == 0 ? 0xffa0a0 : accent(n);
    text(p, n->label, r.x + 8, r.y + 26, 16, 400, 0, INK);
    double x = r.x + r.width - 52;
    box(p, x, r.y + 14, 44, 24, 12, 0, n->selected ? color : 0x485862);
    box(p, x + (n->selected ? 23 : 3), r.y + 17, 18, 18, 9, 0, n->selected ? PANEL : INK);
    if (n->pressed) {
        box(p, x - 3, r.y + 11, 50, 30, 15, 2, color);
    }
}

static void emit(desk_paint *p, const usp_node *n) {
    switch (n->role) {
    case USP_LABEL:
        if (!strcmp(n->site, "title")) {
            title(p, n);
        } else {
            panel(p, n);
        }
        break;
    case USP_BUTTON:
        reset(p, n);
        break;
    case USP_SWITCH:
        toggle(p, n);
        break;
    case USP_OPTION:
        option(p, n);
        break;
    case USP_SLIDER:
        slider(p, n);
        break;
    }
    if (n->focused) {
        usp_rect r = n->rect;
        box(p, r.x, r.y, r.width, r.height, 12, 2, 0xc8dfff);
    }
}

uint8_t *desk_pixels(desk_paint *p, const usp_surface *s, int width, int height) {
    size_t count = usp_surface_count(s);
    if (count > DESK_CAPACITY || width < 1 || height < 1 || width > DESK_MAX_EXTENT || height > DESK_MAX_EXTENT) {
        return NULL;
    }
    size_t bytes = (size_t)width * (size_t)height * 4;
    if (p->capacity < bytes) {
        uint8_t *pixels = realloc(p->pixels, bytes);
        if (!pixels) {
            return NULL;
        }
        p->pixels = pixels;
        p->capacity = bytes;
    }
    p->count = 0;
    p->failed = false;
    for (size_t i = 0; i < count; ++i) {
        const usp_node *n = usp_surface_at(s, i);
        usp_rect c = n->clip;
        if (c.width == 0) {
            continue;
        }
        int32_t *clip = &p->clips[4 * i];
        clip[0] = (int32_t)floor(c.x);
        clip[1] = (int32_t)floor(c.y);
        clip[2] = (int32_t)ceil(c.x + c.width) - clip[0];
        clip[3] = (int32_t)ceil(c.y + c.height) - clip[1];
        p->clip = (uint16_t)(i + 1);
        emit(p, n);
    }
    umber_frame frame = {
        .commands = p->commands,
        .count = p->count,
        .clips = p->clips,
        .clip_count = (uint32_t)count,
        .clear = rgba(BACKGROUND),
    };
    return !p->failed && umber_cpu_draw(p->cpu, &frame, p->pixels, width, height) ? p->pixels : NULL;
}
