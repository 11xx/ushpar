#ifndef DESK_PAINT_H
#define DESK_PAINT_H

#include <ushpar/surface.h>

typedef struct desk_paint desk_paint;

desk_paint *desk_paint_open(void);
void desk_paint_close(desk_paint *paint);
uint8_t *desk_pixels(desk_paint *paint, const usp_surface *surface, int width, int height);

#endif
