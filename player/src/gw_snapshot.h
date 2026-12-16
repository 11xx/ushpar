#ifndef GW_SNAPSHOT_H
#define GW_SNAPSHOT_H
#include "gw_program.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Borrowed through the next accepted tick, history change or scene close.
 * Frame image pointers are always null. */
typedef struct gw_sample {
    gw_tick tick;
    const gw_frame *frame;
    const gw_viscous *wave;
    const usp_palette *palette;
    uint64_t solver_steps, art_revision;
    size_t history_count;
    double clock, angle, velocity, lift;
} gw_sample;
bool gw_scene_sample(const gw_scene *scene, gw_sample *out);

typedef struct gw_snapshot {
    const gw_uniforms *uniforms;
    const uint8_t *atlas, *labels;
    uint64_t art_revision, label_revision;
    double clock;
    SDL_GPUDevice *device;
} gw_snapshot;
bool gw_last_snapshot(const gw_view *, gw_snapshot *out);

#ifdef __cplusplus
}
#endif
#endif
