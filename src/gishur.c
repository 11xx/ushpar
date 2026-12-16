#include <ushpar/gishur.h>

#include <assert.h>
#include <math.h>

#include "text.h"

static bool make_text(gishur_id id, const usp_control *c, gishur_node_idx parent, gishur_rev revision,
                      uint32_t style_id, gishur_decl *out) {
    if (!c || !out || !c->label || !c->length || c->length >= USP_SURFACE_LABEL ||
        usp_text_valid_prefix(c->label, c->length, false) != c->length) {
        return false;
    }
    gishur_decl d = gishur_decl_default(id, parent);
    d.rev = revision;
    d.flags |= GISHUR_DECL_HAS_TEXT;
    d.text = (gishur_text_spec){
        .utf8 = c->label,
        .len = (uint32_t)c->length,
        .style_id = style_id,
    };
    *out = d;
    return true;
}

bool usp_gishur_text(const usp_gishur_item *item, gishur_node_idx parent, gishur_rev revision, uint32_t style_id,
                     gishur_decl *out) {
    return item && make_text(item->id, &item->control, parent, revision, style_id, out);
}

bool usp_gishur_collection_text(const usp_gishur_collection_item *item, gishur_node_idx parent, gishur_rev revision,
                                uint32_t style_id, gishur_decl *out) {
    return item && make_text(item->id, &item->entry.control, parent, revision, style_id, out);
}

enum { INDEX_SIZE = 2 * USP_SURFACE_CAPACITY };
static_assert(USP_SURFACE_CAPACITY <= UINT16_MAX, "one-based item index");
static_assert((size_t)USP_COLLECTION_CAPACITY == (size_t)USP_SURFACE_CAPACITY, "shared capacity limit");

/* At most half the entries are occupied. Zero marks an empty bucket. */
static size_t bucket_items(const uint16_t *index, const usp_gishur_item *items, gishur_id id) {
    size_t pos = usp_hash(&id.value, sizeof id.value) % INDEX_SIZE;
    while (index[pos] && !gishur_id_equal(items[index[pos] - 1].id, id)) {
        pos = (pos + 1) % INDEX_SIZE;
    }
    return pos;
}

static bool resolve_items(const gishur_frame *frame, const usp_gishur_item *items, size_t count,
                          gishur_node_idx *indices) {
    uint16_t index[INDEX_SIZE] = {0};
    for (size_t i = 0; i < count; ++i) {
        size_t pos = bucket_items(index, items, items[i].id);
        if (index[pos]) {
            return false;
        }
        index[pos] = (uint16_t)(i + 1);
        indices[i] = gishur_node_idx_invalid();
    }
    size_t matched = 0;
    for (uint32_t i = 0; i < frame->node_count; ++i) {
        uint16_t entry = index[bucket_items(index, items, frame->ids[i])];
        if (!entry) {
            continue;
        }
        if (gishur_node_idx_is_valid(indices[entry - 1])) {
            return false;
        }
        indices[entry - 1] = gishur_node_idx_make(i);
        ++matched;
    }
    return matched == count;
}

static bool place_surface_items(usp_surface *surface, const usp_program *program, const usp_values *values,
                                const gishur_ctx *ctx, const usp_gishur_item *items, size_t count, bool has_scale,
                                double scale) {
    if (!surface || !ctx || (count && !items) || count > USP_SURFACE_CAPACITY) {
        return false;
    }
    gishur_frame frame = gishur_committed_frame(ctx);
    gishur_node_idx indices[USP_SURFACE_CAPACITY];
    if (count > frame.node_count || (count && !resolve_items(&frame, items, count, indices)) ||
        !usp_surface_begin(surface, program, values, frame.viewport_width, frame.viewport_height)) {
        return false;
    }
    if (has_scale && !usp_surface_set_scale(surface, scale)) {
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        gishur_box box = frame.boxes[indices[i].value];
        usp_rect rect = {.x = box.x, .y = box.y, .width = box.width, .height = box.height};
        gishur_rect visible;
        usp_rect clip = {0};
        if (gishur_ctx_node_visible_rect(ctx, indices[i], NULL, &visible)) {
            clip = (usp_rect){.x = visible.x, .y = visible.y, .width = visible.width, .height = visible.height};
        }
        if (!usp_surface_place(surface, items[i].control, rect, clip)) {
            return false;
        }
    }
    return true;
}

bool usp_gishur_publish(usp_surface *surface, const usp_program *program, const usp_values *values,
                        const gishur_ctx *ctx, const usp_gishur_item *items, size_t count) {
    return place_surface_items(surface, program, values, ctx, items, count, false, 1.0) && usp_surface_commit(surface);
}

bool usp_gishur_stage(usp_surface *surface, const usp_program *program, const usp_values *values, const gishur_ctx *ctx,
                      const usp_gishur_item *items, size_t count, double scale) {
    return place_surface_items(surface, program, values, ctx, items, count, true, scale) && usp_surface_stage(surface);
}

static size_t bucket_collection(const uint16_t *index, const usp_gishur_collection_item *items, gishur_id id) {
    size_t pos = usp_hash(&id.value, sizeof id.value) % INDEX_SIZE;
    while (index[pos] && !gishur_id_equal(items[index[pos] - 1].id, id)) {
        pos = (pos + 1) % INDEX_SIZE;
    }
    return pos;
}

static bool resolve_collection(const gishur_frame *frame, const usp_gishur_collection_item *items, size_t count,
                               gishur_node_idx *indices) {
    uint16_t index[INDEX_SIZE] = {0};
    size_t expected = 0;
    for (size_t i = 0; i < count; ++i) {
        indices[i] = gishur_node_idx_invalid();
        if (items[i].bypass_layout) {
            if (!items[i].entry.pinned) {
                return false;
            }
            continue;
        }
        size_t pos = bucket_collection(index, items, items[i].id);
        if (index[pos]) {
            return false;
        }
        index[pos] = (uint16_t)(i + 1);
        ++expected;
    }
    if (expected > frame->node_count) {
        return false;
    }
    size_t matched = 0;
    for (uint32_t i = 0; i < frame->node_count; ++i) {
        uint16_t entry = index[bucket_collection(index, items, frame->ids[i])];
        if (!entry) {
            continue;
        }
        if (gishur_node_idx_is_valid(indices[entry - 1])) {
            return false;
        }
        indices[entry - 1] = gishur_node_idx_make(i);
        ++matched;
    }
    return matched == expected;
}

static usp_rect intersect_clip(usp_rect a, usp_rect b) {
    double x = fmax(a.x, b.x);
    double y = fmax(a.y, b.y);
    double w = fmin(a.x + a.width, b.x + b.width) - x;
    double h = fmin(a.y + a.height, b.y + b.height) - y;
    if (!(w > 0 && h > 0)) {
        return (usp_rect){0};
    }
    return (usp_rect){.x = x, .y = y, .width = w, .height = h};
}

bool usp_gishur_collection_stage(usp_collection *collection, const usp_program *program, const usp_values *values,
                                 const usp_collection_frame_spec *spec, const usp_collection_handoff *handoff,
                                 const gishur_ctx *ctx, const usp_gishur_collection_item *items, size_t count) {
    if (!collection || !spec || !ctx || (count && !items) || count > USP_COLLECTION_CAPACITY) {
        return false;
    }
    gishur_frame frame = gishur_committed_frame(ctx);
    gishur_node_idx indices[USP_COLLECTION_CAPACITY];
    if (count && !resolve_collection(&frame, items, count, indices)) {
        return false;
    }
    if (!usp_collection_begin(collection, program, values, spec)) {
        return false;
    }
    if (handoff && !usp_collection_set_handoff(collection, handoff)) {
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        usp_collection_entry entry = items[i].entry;
        if (items[i].bypass_layout) {
            entry.has_clip = true;
            entry.clip = (usp_rect){0};
        } else {
            gishur_box box = frame.boxes[indices[i].value];
            entry.rect = (usp_rect){.x = box.x, .y = box.y, .width = box.width, .height = box.height};
            gishur_rect visible;
            usp_rect gclip = {0};
            if (gishur_ctx_node_visible_rect(ctx, indices[i], NULL, &visible)) {
                gclip = (usp_rect){.x = visible.x, .y = visible.y, .width = visible.width, .height = visible.height};
            }
            if (entry.has_clip) {
                if (!(fabs(entry.clip.x) <= 1e9 && fabs(entry.clip.y) <= 1e9 && entry.clip.width >= 0 &&
                      entry.clip.height >= 0 && entry.clip.width <= 1e9 && entry.clip.height <= 1e9)) {
                    usp_collection_discard(collection);
                    return false;
                }
                entry.clip = intersect_clip(entry.clip, gclip);
            } else {
                entry.has_clip = true;
                entry.clip = gclip;
            }
        }
        if (!usp_collection_add(collection, &entry)) {
            return false;
        }
    }
    return usp_collection_stage(collection);
}
