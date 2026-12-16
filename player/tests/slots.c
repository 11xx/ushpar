#include "gpu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    enum { W = GW_PARAMS + GW_LAYERS * GW_FINS };
    if (!SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "offscreen", SDL_HINT_OVERRIDE) || !SDL_Init(SDL_INIT_VIDEO)) {
        return 1;
    }
    gw_gpu *gpu = gw_gpu_open(NULL);
    uint8_t *art = calloc((size_t)GW_ART_W * GW_ART_H, 4);
    uint8_t overlay[4 * W] = {0}, expected[4 * W], out[4 * W];
    gw_uniforms u;
    for (int i = 0; i < W; i++) {
        int j = i - GW_PARAMS;
        float *dst = i < GW_PARAMS ? u.params[i] : u.fins[j / GW_FINS][j % GW_FINS];
        for (int k = 0; k < 4; k++) {
            expected[4 * i + k] = (uint8_t)(1 + (i * 47 + k * 31) % 251);
            dst[k] = expected[4 * i + k] / 255.f;
        }
    }
    bool ok = gpu && art && gw_gpu_draw(gpu, W, 1, &u, overlay, 1, art, 1, out);
    if (!ok) {
        fprintf(stderr, "GPU binding probe failed: %s\n", SDL_GetError());
    }
    gw_gpu_close(gpu);
    SDL_Quit();
    free(art);
    if (!ok) {
        return 1;
    }
    for (int i = 0; i < W; i++) {
        if (memcmp(out + i * 4, expected + i * 4, 4)) {
            fprintf(stderr, "Lost uniform vector %d of %d\n", i, W);
            return 1;
        }
    }
    printf("All %d scene vectors and %d fin vectors reached the fragment stage.\n", GW_PARAMS, GW_LAYERS * GW_FINS);
    return 0;
}
