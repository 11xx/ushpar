#ifndef PRISM_H
#define PRISM_H
#include <ushpar/projection.h>
#include <ushpar/registry.h>
#include <ushpar/gesture.h>
#include <umber/cpu.h>
#include "gallery.h"

enum { PRISM_COUNT = 6, PRISM_SIZE = 512, PRISM_LIGHT = 7, PRISM_PREV, PRISM_NEXT, PRISM_DOT };
typedef struct sleeve {
    const char *album;
    const char *artist;
    int family;
} sleeve;
typedef struct prism_frame {
    int width, height;
    double floor_y, size, unit;
    usp_projection scene;
    usp_illumination lamps[PRISM_COUNT];
    prism_card cards[PRISM_COUNT];
    bool cached[PRISM_COUNT];
    prism_light light;
    usp_rect slider, prev, next, points[PRISM_COUNT];
} prism_frame;
typedef struct prism {
    usp_program program;
    usp_evaluation eval;
    usp_instance album, lamp;
    usp_surface *surface;
    usp_spring cursor, zoom;
    double yaw, depth, spread, level;
    int hover, held;
    bool reduced, keyboard;
    umber_cpu *type;
    uint8_t *screen, *ink;
    size_t capacity;
    uint8_t art[PRISM_COUNT][PRISM_SIZE * PRISM_SIZE * 4];
} prism;

extern const sleeve prism_titles[PRISM_COUNT];
void prism_load(usp_program *p);
bool prism_open(prism *app);
void prism_close(prism *app);
bool prism_draw(prism *app, prism_frame *frame, int width, int height);
int prism_pick(const prism_frame *frame, double x, double y);
int prism_index(double cursor);
bool prism_caption(prism *app, const prism_frame *frame);
/* A failed patch needs a full redraw before presenting. */
bool prism_swap_hover(prism *app, prism_frame *frame, int previous, int next, usp_rect *damage);
void prism_paint(prism *app, const prism_frame *frame);
#endif
