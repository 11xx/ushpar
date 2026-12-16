#ifndef GW_ANDROID_OFFSCREEN_H
#define GW_ANDROID_OFFSCREEN_H

#include "gpu.h"

struct ANativeWindow;
typedef struct demo_gpu demo_gpu;

/* Single worker, synchronous completion. Frames and the RGBA8 atlas are
 * borrowed for the draw. An offscreen target requires a readback buffer.
 * With a cpu out-parameter a software Vulkan adapter returns NULL and sets
 * *cpu to true. Pass NULL to force Vulkan, including emulators. */
demo_gpu *demo_gpu_open(uint32_t width, uint32_t height, bool *cpu);
/* Android borrows the native window for creation. Host checks pass NULL to
 * request a headless surface. Surface draws take NULL for rgba. */
demo_gpu *demo_gpu_open_surface(uint32_t width, uint32_t height, struct ANativeWindow *window, bool *cpu);
void demo_gpu_close(demo_gpu *g);
bool demo_gpu_resize_surface(demo_gpu *g, uint32_t width, uint32_t height);
bool demo_gpu_draw(demo_gpu *g, const gw_uniforms *scene, const uint8_t *atlas, uint64_t revision, uint8_t *rgba);
/* A cancelled draw may skip presentation. The next draw reuses its image. */
bool demo_gpu_present(demo_gpu *g);

#endif
