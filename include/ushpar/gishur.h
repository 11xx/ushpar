#ifndef USP_GISHUR_H
#define USP_GISHUR_H

#include <gishur.h>
#include <ushpar/collection.h>
#include <ushpar/surface.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Each item pairs one unique Gishur layout ID with a surface control.
   Items follow paint and tab order. Layout-only containers need no item.
   Use one thread per context and surface. Distances use logical units. */
typedef struct usp_gishur_item {
    gishur_id id;
    usp_control control;
} usp_gishur_item;

/* Pairs one unique Gishur layout ID with a collection entry.
   Set bypass_layout only for off-screen pinned items omitted from the layout
   tree (entry.pinned must be true; their clip is forced empty). */
typedef struct usp_gishur_collection_item {
    gishur_id id;
    bool bypass_layout;
    usp_collection_entry entry;
} usp_gishur_collection_item;

/* Make a fit-sized declaration borrowing the label through the solve.
   Advance revision when the label or its measurement inputs change.
   Failure leaves out unchanged. */
bool usp_gishur_text(const usp_gishur_item *item, gishur_node_idx parent, gishur_rev revision, uint32_t style_id,
                     gishur_decl *out);

bool usp_gishur_collection_text(const usp_gishur_collection_item *item, gishur_node_idx parent, gishur_rev revision,
                                uint32_t style_id, gishur_decl *out);

/* Replace a complete surface from a committed layout and evaluated values.
   Inputs are borrowed for this call. Items may be NULL when count is zero.
   Failure preserves the published surface. The Gishur frame is read-only. */
bool usp_gishur_publish(usp_surface *surface, const usp_program *program, const usp_values *values,
                        const gishur_ctx *ctx, const usp_gishur_item *items, size_t count);

/* Stage a complete surface candidate from a committed layout with explicit
   display scale. Does not replace the presented surface until
   usp_surface_present succeeds. */
bool usp_gishur_stage(usp_surface *surface, const usp_program *program, const usp_values *values, const gishur_ctx *ctx,
                      const usp_gishur_item *items, size_t count, double scale);

/* Stage a bounded collection window from a committed Gishur layout.
   Applies measured boxes and visible clip rects without mutating the presented
   collection until usp_collection_present succeeds. program and values may both
   be NULL; handoff may be NULL. */
bool usp_gishur_collection_stage(usp_collection *collection, const usp_program *program, const usp_values *values,
                                 const usp_collection_frame_spec *spec, const usp_collection_handoff *handoff,
                                 const gishur_ctx *ctx, const usp_gishur_collection_item *items, size_t count);

#ifdef __cplusplus
}
#endif

#endif
