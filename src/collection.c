#include <ushpar/collection.h>

#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "text.h"

#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif
#ifdef __FAST_MATH__
#error "Collection requires finite checks"
#endif

typedef struct col_frame {
    usp_collection_item *items;
    uint16_t *visible_order;
    uint16_t *index;
    size_t count;
    size_t visible_count;
    usp_rect viewport;
    usp_rect clip;
    double scale;
    usp_collection_axis axis;
    double scroll_offset;
} col_frame;

typedef struct stored_handoff {
    usp_handoff_policy policy;
    bool virtualize_offscreen;
    char target_site[USP_NAME];
    uint64_t target_owner;
    uint64_t target_occurrence;
} stored_handoff;

struct usp_collection {
    col_frame live, next;
    size_t capacity;
    const usp_program *program;
    const usp_values *values;
    bool building;
    bool staged;
    stored_handoff handoff;
    uint64_t serial;
    uint64_t presented_generation;
    size_t focus;
    size_t capture;
    usp_input_kind capture_kind;
    uint64_t capture_id;
    double down_x, down_y;
    usp_rect dirty;
    usp_collection_stats stats;
    usp_collection_handoff_event last_handoff;
    bool slot_ever_used[USP_COLLECTION_CAPACITY];
};

static_assert(USP_COLLECTION_CAPACITY <= UINT16_MAX, "one-based collection index");
static_assert(_Alignof(usp_collection) >= _Alignof(usp_collection_item), "item array alignment");
static_assert(_Alignof(usp_collection_item) >= _Alignof(uint16_t), "index array alignment");

static const char *const ROLE_NAMES[] = {
    [USP_LABEL] = "label",   [USP_BUTTON] = "button", [USP_SWITCH] = "switch",
    [USP_OPTION] = "option", [USP_SLIDER] = "slider",
};
static_assert(sizeof ROLE_NAMES / sizeof *ROLE_NAMES == USP_SLIDER + 1, "role names");

static bool valid_clip(usp_rect r) {
    return fabs(r.x) <= 1e9 && fabs(r.y) <= 1e9 && r.width >= 0 && r.height >= 0 && r.width <= 1e9 && r.height <= 1e9;
}

static bool valid_box(usp_rect r) {
    return valid_clip(r) && r.width >= 1e-6 && r.height >= 1e-6;
}

static bool valid_viewport(usp_rect r) {
    return fabs(r.x) <= 1e6 && fabs(r.y) <= 1e6 && r.width >= 1e-6 && r.height >= 1e-6 && r.width <= 1e6 &&
           r.height <= 1e6;
}

static bool valid_tint(usp_expr_rgb tint) {
    return tint.r >= 0 && tint.r <= 1 && tint.g >= 0 && tint.g <= 1 && tint.b >= 0 && tint.b <= 1;
}

static bool valid_vec3(usp_vec3 v) {
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static bool valid_face(const usp_face *f) {
    if (!f->id || f->focus.count > USP_OUTLINE_LIMIT || !valid_vec3(f->eye) || !(f->eye.z >= 1e-3 && f->eye.z <= 1e9) ||
        !isfinite(f->plane) || !(f->width >= 1e-6 && f->width <= 1e9 && f->height >= 1e-6 && f->height <= 1e9) ||
        !valid_vec3(f->frame.center) || !valid_vec3(f->frame.right) || !valid_vec3(f->frame.down) ||
        !valid_vec3(f->frame.normal) || !(f->frame.scale >= 1e-8 && f->frame.scale <= 1e8) ||
        !valid_clip(f->frame.clip) || !valid_clip(f->bounds)) {
        return false;
    }
    for (int i = 0; i < 4; ++i) {
        if (!valid_vec3(f->corners[i])) {
            return false;
        }
    }
    for (size_t i = 0; i < f->focus.count; ++i) {
        if (!valid_vec3(f->focus.points[i])) {
            return false;
        }
    }
    return f->focus.count == 0 || f->focus.count >= 3;
}

static bool equal_rect(usp_rect a, usp_rect b) {
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

static bool equal_vec3(usp_vec3 a, usp_vec3 b) {
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

static bool same_face_geom(const usp_face *a, const usp_face *b) {
    if (a->id != b->id || a->width != b->width || a->height != b->height || a->plane != b->plane ||
        !equal_vec3(a->eye, b->eye) || !equal_rect(a->frame.clip, b->frame.clip) || !equal_rect(a->bounds, b->bounds) ||
        a->focus.count != b->focus.count) {
        return false;
    }
    for (int i = 0; i < 4; ++i) {
        if (!equal_vec3(a->corners[i], b->corners[i])) {
            return false;
        }
    }
    return true;
}

static usp_rect intersect_rect(usp_rect a, usp_rect b) {
    double x = fmax(a.x, b.x);
    double y = fmax(a.y, b.y);
    double w = fmin(a.x + a.width, b.x + b.width) - x;
    double h = fmin(a.y + a.height, b.y + b.height) - y;
    if (!(w > 0 && h > 0)) {
        return (usp_rect){0};
    }
    return (usp_rect){.x = x, .y = y, .width = w, .height = h};
}

static usp_rect union_rect(usp_rect a, usp_rect b) {
    if (!(b.width > 0 && b.height > 0)) {
        return a;
    }
    if (!(a.width > 0 && a.height > 0)) {
        return b;
    }
    double x = fmin(a.x, b.x);
    double y = fmin(a.y, b.y);
    return (usp_rect){
        .x = x,
        .y = y,
        .width = fmax(a.x + a.width, b.x + b.width) - x,
        .height = fmax(a.y + a.height, b.y + b.height) - y,
    };
}

static void invalidate(usp_collection *c, usp_rect r) {
    c->dirty = union_rect(c->dirty, r);
}

static bool inside_rect(usp_rect r, double x, double y) {
    return r.width > 0 && r.height > 0 && x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height;
}

static bool valid_name(const char *s, size_t *len_out) {
    if (!s || !s[0]) {
        return false;
    }
    size_t len = 0;
    while (len < USP_NAME && s[len]) {
        ++len;
    }
    if (!len || len >= USP_NAME || usp_text_valid_prefix(s, len, false) != len) {
        return false;
    }
    if (len_out) {
        *len_out = len;
    }
    return true;
}

static bool valid_control_shape(usp_control ctrl) {
    if ((unsigned)ctrl.role > USP_SLIDER || (ctrl.role == USP_LABEL) != (ctrl.action == 0) ||
        (ctrl.selected && ctrl.role != USP_SWITCH && ctrl.role != USP_OPTION)) {
        return false;
    }
    if (ctrl.role == USP_SLIDER) {
        return ctrl.maximum > 0 && ctrl.value >= 0 && ctrl.value <= ctrl.maximum;
    }
    return !ctrl.maximum && !ctrl.value;
}

static size_t bucket(const col_frame *f, const char *site, uint64_t owner, uint64_t occurrence, size_t capacity) {
    uint64_t h_site = usp_hash(site, strlen(site));
    uint64_t h_owner = usp_hash(&owner, sizeof owner) * 11400714819323198485ULL;
    uint64_t h_occ = usp_hash(&occurrence, sizeof occurrence);
    size_t pos = (size_t)((h_site ^ h_owner ^ h_occ) % (2 * capacity));
    while (f->index[pos]) {
        const usp_collection_item *it = &f->items[f->index[pos] - 1];
        if (it->owner == owner && it->occurrence == occurrence && !strcmp(it->site, site)) {
            break;
        }
        pos = (pos + 1) % (2 * capacity);
    }
    return pos;
}

static size_t find_index(const col_frame *f, const char *site, uint64_t owner, uint64_t occurrence, size_t capacity) {
    if (!f->count || !site || !site[0]) {
        return SIZE_MAX;
    }
    size_t entry = f->index[bucket(f, site, owner, occurrence, capacity)];
    return entry ? entry - 1 : SIZE_MAX;
}

static bool eligible_visible(const usp_collection_item *it) {
    return it->role != USP_LABEL && !it->disabled && it->visible;
}

/* Strict total order for painter's order:
   1. z_order ascending
   2. projected items before flat items within the same z_order
   3. projected items sorted by center.z ascending (farther from eye first)
   4. logical_index ascending (stable tie-break) */
static bool paint_before(const col_frame *f, uint16_t a, uint16_t b) {
    const usp_collection_item *ia = &f->items[a];
    const usp_collection_item *ib = &f->items[b];
    if (ia->z_order != ib->z_order) {
        return ia->z_order < ib->z_order;
    }
    int ga = ia->has_projection ? 0 : 1;
    int gb = ib->has_projection ? 0 : 1;
    if (ga != gb) {
        return ga < gb;
    }
    if (ia->has_projection && ia->face.frame.center.z != ib->face.frame.center.z) {
        return ia->face.frame.center.z < ib->face.frame.center.z;
    }
    return a < b;
}

static void build_visible_order(col_frame *f) {
    size_t n = 0;
    for (size_t i = 0; i < f->count; ++i) {
        if (f->items[i].visible) {
            f->visible_order[n++] = (uint16_t)i;
        }
    }
    f->visible_count = n;
    if (n <= 1) {
        return;
    }
    uint16_t tmp[USP_COLLECTION_CAPACITY];
    for (size_t width = 1; width < n; width *= 2) {
        for (size_t left = 0; left < n; left += 2 * width) {
            size_t mid = left + width < n ? left + width : n;
            size_t right = left + 2 * width < n ? left + 2 * width : n;
            size_t i = left, j = mid, k = left;
            while (i < mid && j < right) {
                if (!paint_before(f, f->visible_order[j], f->visible_order[i])) {
                    tmp[k++] = f->visible_order[i++];
                } else {
                    tmp[k++] = f->visible_order[j++];
                }
            }
            while (i < mid) {
                tmp[k++] = f->visible_order[i++];
            }
            while (j < right) {
                tmp[k++] = f->visible_order[j++];
            }
            memcpy(f->visible_order + left, tmp + left, (right - left) * sizeof *tmp);
        }
    }
}

/* Reverse hit picking across z_order bands.
   Within each z_order band:
   - Flat items (drawn last in that band) are checked in reverse paint order.
   - Projected items in that band are checked with exact perspective usp_face_hit,
     selecting the nearest hit to the eye (matching usp_projection_pick). */
static size_t pick_frame(const col_frame *f, double x, double y, usp_collection_hit *out) {
    if (!f->visible_count || !isfinite(x) || !isfinite(y)) {
        return SIZE_MAX;
    }
    size_t band_end = f->visible_count;
    while (band_end > 0) {
        int32_t band_z = f->items[f->visible_order[band_end - 1]].z_order;
        size_t band_start = band_end - 1;
        while (band_start > 0 && f->items[f->visible_order[band_start - 1]].z_order == band_z) {
            --band_start;
        }
        /* Flat items sit at the top of the band (after projected items). */
        size_t proj_end = band_end;
        while (proj_end > band_start && !f->items[f->visible_order[proj_end - 1]].has_projection) {
            --proj_end;
            size_t idx = f->visible_order[proj_end];
            const usp_collection_item *it = &f->items[idx];
            if (it->role != USP_LABEL && inside_rect(it->clip, x, y)) {
                if (out) {
                    *out = (usp_collection_hit){
                        .item = it,
                        .logical_index = idx,
                        .visible_index = proj_end,
                        .projected = false,
                    };
                }
                return idx;
            }
        }
        /* Projected items in [band_start, proj_end): exact nearest-z pick. */
        bool found = false;
        size_t best_idx = SIZE_MAX;
        size_t best_vis = 0;
        usp_hit3 best_hit = {0};
        for (size_t v = band_start; v < proj_end; ++v) {
            size_t idx = f->visible_order[v];
            const usp_collection_item *it = &f->items[idx];
            usp_hit3 h;
            if (it->role != USP_LABEL && inside_rect(it->clip, x, y) && usp_face_hit(&it->face, x, y, &h)) {
                if (!found || h.z >= best_hit.z - 16 * DBL_EPSILON * it->face.eye.z) {
                    found = true;
                    best_idx = idx;
                    best_vis = v;
                    best_hit = h;
                }
            }
        }
        if (found) {
            if (out) {
                *out = (usp_collection_hit){
                    .item = &f->items[best_idx],
                    .logical_index = best_idx,
                    .visible_index = best_vis,
                    .projected = true,
                    .hit3 = best_hit,
                };
            }
            return best_idx;
        }
        band_end = band_start;
    }
    return SIZE_MAX;
}

static bool reject(usp_collection *c) {
    if (c) {
        c->program = NULL;
        c->values = NULL;
        c->building = false;
        c->staged = false;
    }
    return false;
}

usp_collection *usp_collection_open(size_t capacity) {
    /* Each frame holds capacity items, capacity visible_order entries and 2*capacity hash buckets. */
    size_t stride = sizeof(usp_collection_item) + 3 * sizeof(uint16_t);
    if (!capacity || capacity > USP_COLLECTION_CAPACITY ||
        capacity > (SIZE_MAX - sizeof(usp_collection)) / (2 * stride)) {
        return NULL;
    }
    unsigned char *storage = calloc(1, sizeof(usp_collection) + 2 * capacity * stride);
    usp_collection *c = (void *)storage;
    if (!c) {
        return NULL;
    }
    c->capacity = capacity;
    c->live.items = (void *)(storage + sizeof *c);
    c->next.items = c->live.items + capacity;
    uint16_t *tables = (void *)(storage + sizeof *c + 2 * capacity * sizeof(usp_collection_item));
    c->live.visible_order = tables;
    c->next.visible_order = tables + capacity;
    c->live.index = tables + 2 * capacity;
    c->next.index = tables + 4 * capacity;
    c->focus = SIZE_MAX;
    c->capture = SIZE_MAX;
    c->stats.capacity = capacity;
    return c;
}

void usp_collection_close(usp_collection *c) {
    free(c);
}

static bool measure_item(usp_collection_extent_fn measure, void *user_data, size_t idx, double *ext_out) {
    double ext = NAN;
    if (!measure(user_data, idx, &ext) || !(ext >= 1e-6 && ext <= 1e9)) {
        return false;
    }
    *ext_out = ext;
    return true;
}

bool usp_collection_plan_window(const usp_collection *c, const usp_collection_window_spec *spec,
                                usp_collection_extent_fn measure, void *user_data, usp_collection_window *out) {
    if (!spec || !out || !(spec->scroll_offset >= 0 && spec->scroll_offset <= 1e12) ||
        !(spec->viewport_extent >= 1e-6 && spec->viewport_extent <= 1e9) ||
        !(spec->overscan_before >= 0 && spec->overscan_before <= 1e9) ||
        !(spec->overscan_after >= 0 && spec->overscan_after <= 1e9) || !(spec->gap >= 0 && spec->gap <= 1e6) ||
        !(spec->anchor_offset >= 0 && spec->anchor_offset <= 1e12)) {
        return false;
    }
    if (!measure && !(spec->estimated_extent >= 1e-6 && spec->estimated_extent <= 1e9)) {
        return false;
    }
    size_t limit = spec->max_items;
    if (!limit) {
        limit = c ? c->capacity : USP_COLLECTION_CAPACITY;
    }
    if (c && limit > c->capacity) {
        limit = c->capacity;
    }
    if (!limit || limit > USP_COLLECTION_CAPACITY) {
        return false;
    }
    usp_collection_window win = {0};
    const usp_collection_item *foc = usp_collection_focused(c);
    const usp_collection_item *cap = usp_collection_captured(c);
    if (spec->total_count == 0) {
        if (foc) {
            win.has_pinned_focus = true;
            win.pinned_focus_index = foc->model_index;
            win.pinned_focus_owner = foc->owner;
            win.pinned_focus_occurrence = foc->occurrence;
        }
        if (cap) {
            win.has_pinned_capture = true;
            win.pinned_capture_index = cap->model_index;
            win.pinned_capture_owner = cap->owner;
            win.pinned_capture_occurrence = cap->occurrence;
        }
        *out = win;
        return true;
    }
    if (spec->anchor_index >= spec->total_count) {
        return false;
    }
    double vis_lo = spec->scroll_offset;
    double vis_hi = spec->scroll_offset + spec->viewport_extent;
    double target_lo = fmax(0.0, vis_lo - spec->overscan_before);
    double target_hi = vis_hi + spec->overscan_after;
    double end_hist[3] = {0, 0, 0};

    if (!measure) {
        double stride = spec->estimated_extent + spec->gap;
        double first_d = floor(target_lo / stride);
        size_t first = first_d >= (double)spec->total_count ? spec->total_count : (size_t)first_d;
        if (first < spec->total_count && (double)first * stride + spec->estimated_extent <= target_lo) {
            ++first;
        }
        win.start = first;
        win.start_offset = (double)first * stride;
        win.visible_start = first;
        bool vis_set = false;
        for (size_t i = first; i < spec->total_count && win.count < limit; ++i) {
            double start_off = (double)i * stride;
            double end_off = start_off + spec->estimated_extent;
            if (start_off >= target_hi) {
                break;
            }
            if (end_off > target_lo) {
                end_hist[0] = end_hist[1];
                end_hist[1] = end_hist[2];
                end_hist[2] = end_off;
                ++win.count;
                if (start_off < vis_hi && end_off > vis_lo) {
                    if (!vis_set) {
                        win.visible_start = i;
                        vis_set = true;
                    }
                    ++win.visible_count;
                }
            }
        }
        win.end_offset = win.count ? end_hist[2] : win.start_offset;
    } else {
        size_t idx = spec->anchor_index;
        double off = spec->anchor_offset;
        if (off > target_lo && idx > 0) {
            while (idx > 0 && off > target_lo) {
                --idx;
                double ext;
                if (!measure_item(measure, user_data, idx, &ext)) {
                    return false;
                }
                off -= ext + spec->gap;
                if (off < 0) {
                    if (off > -1e-6) {
                        off = 0;
                    } else {
                        return false;
                    }
                }
            }
        } else {
            while (idx < spec->total_count) {
                double ext;
                if (!measure_item(measure, user_data, idx, &ext)) {
                    return false;
                }
                if (off + ext > target_lo) {
                    break;
                }
                off += ext + spec->gap;
                ++idx;
            }
        }
        win.start = idx;
        win.start_offset = off;
        win.visible_start = idx;
        bool win_set = false;
        bool vis_set = false;
        while (idx < spec->total_count && win.count < limit) {
            double ext;
            if (!measure_item(measure, user_data, idx, &ext)) {
                return false;
            }
            if (off >= target_hi) {
                break;
            }
            double end_off = off + ext;
            if (end_off > target_lo) {
                if (!win_set) {
                    win.start = idx;
                    win.start_offset = off;
                    win_set = true;
                }
                end_hist[0] = end_hist[1];
                end_hist[1] = end_hist[2];
                end_hist[2] = end_off;
                ++win.count;
                if (off < vis_hi && end_off > vis_lo) {
                    if (!vis_set) {
                        win.visible_start = idx;
                        vis_set = true;
                    }
                    ++win.visible_count;
                }
            }
            off = end_off + spec->gap;
            ++idx;
        }
        if (!win_set) {
            win.start = idx;
            win.start_offset = off;
            win.visible_start = idx;
        }
        win.end_offset = win.count ? end_hist[2] : win.start_offset;
    }

    size_t needed_pinned = 0;
    if (foc) {
        bool in_win = win.count > 0 && foc->model_index >= win.start && foc->model_index < win.start + win.count;
        if (!in_win) {
            win.has_pinned_focus = true;
            win.pinned_focus_index = foc->model_index;
            win.pinned_focus_owner = foc->owner;
            win.pinned_focus_occurrence = foc->occurrence;
            ++needed_pinned;
        }
    }
    if (cap) {
        bool in_win = win.count > 0 && cap->model_index >= win.start && cap->model_index < win.start + win.count;
        if (!in_win) {
            win.has_pinned_capture = true;
            win.pinned_capture_index = cap->model_index;
            win.pinned_capture_owner = cap->owner;
            win.pinned_capture_occurrence = cap->occurrence;
            if (!foc || cap != foc) {
                ++needed_pinned;
            }
        }
    }
    /* Reserve room inside limit for pinned off-screen subjects if needed. */
    if (needed_pinned > 0 && win.count + needed_pinned > limit) {
        size_t max_win = limit > needed_pinned ? limit - needed_pinned : 0;
        size_t trim = win.count - max_win;
        win.count = max_win;
        if (win.count == 0) {
            win.end_offset = win.start_offset;
            win.visible_count = 0;
        } else if (trim == 1) {
            win.end_offset = end_hist[1];
        } else if (trim == 2) {
            win.end_offset = end_hist[0];
        }
        if (win.visible_count > 0 && win.visible_start + win.visible_count > win.start + win.count) {
            if (win.visible_start >= win.start + win.count) {
                win.visible_count = 0;
            } else {
                win.visible_count = (win.start + win.count) - win.visible_start;
            }
        }
        /* Re-check whether trimming pushed focus/capture out of the range. */
        if (foc && !win.has_pinned_focus &&
            (win.count == 0 || foc->model_index < win.start || foc->model_index >= win.start + win.count)) {
            win.has_pinned_focus = true;
            win.pinned_focus_index = foc->model_index;
            win.pinned_focus_owner = foc->owner;
            win.pinned_focus_occurrence = foc->occurrence;
        }
        if (cap && !win.has_pinned_capture &&
            (win.count == 0 || cap->model_index < win.start || cap->model_index >= win.start + win.count)) {
            win.has_pinned_capture = true;
            win.pinned_capture_index = cap->model_index;
            win.pinned_capture_owner = cap->owner;
            win.pinned_capture_occurrence = cap->occurrence;
        }
    }
    *out = win;
    return true;
}

bool usp_collection_begin(usp_collection *c, const usp_program *program, const usp_values *values,
                          const usp_collection_frame_spec *spec) {
    if (!c) {
        return false;
    }
    c->staged = false;
    c->building = false;
    if (!spec || ((program == NULL) != (values == NULL)) || !valid_viewport(spec->viewport) ||
        !(spec->scale >= 1e-6 && spec->scale <= 1e6) || (unsigned)spec->axis > USP_COLLECTION_HORIZONTAL ||
        !(spec->scroll_offset >= 0 && spec->scroll_offset <= 1e12)) {
        return reject(c);
    }
    if (program && (program->site_count > USP_SITES || program->binding_count > USP_BINDINGS)) {
        return reject(c);
    }
    usp_rect clip = spec->viewport;
    if (spec->has_clip) {
        if (!valid_clip(spec->clip)) {
            return reject(c);
        }
        clip = intersect_rect(clip, spec->clip);
    }
    memset(c->next.index, 0, 2 * c->capacity * sizeof *c->next.index);
    c->next.count = 0;
    c->next.visible_count = 0;
    c->next.viewport = spec->viewport;
    c->next.clip = clip;
    c->next.scale = spec->scale;
    c->next.axis = spec->axis;
    c->next.scroll_offset = spec->scroll_offset;
    c->handoff = (stored_handoff){.policy = USP_HANDOFF_CLEAR};
    c->program = program;
    c->values = values;
    c->building = true;
    return true;
}

bool usp_collection_set_handoff(usp_collection *c, const usp_collection_handoff *handoff) {
    if (!c || !c->building || !handoff || (unsigned)handoff->policy > USP_HANDOFF_NEAREST) {
        return reject(c);
    }
    stored_handoff h = {
        .policy = handoff->policy,
        .virtualize_offscreen = handoff->virtualize_offscreen,
        .target_owner = handoff->target_owner,
        .target_occurrence = handoff->target_occurrence,
    };
    if (handoff->policy == USP_HANDOFF_TARGET) {
        size_t len = 0;
        if (!valid_name(handoff->target_site, &len)) {
            return reject(c);
        }
        memcpy(h.target_site, handoff->target_site, len);
    }
    c->handoff = h;
    return true;
}

static bool apply_program_bindings(const usp_collection *c, int site, usp_collection_item *item) {
    for (size_t i = 0; i < c->program->binding_count; ++i) {
        const usp_binding *b = &c->program->bindings[i];
        if (b->site != site) {
            continue;
        }
        const usp_expr_value *v = &c->values->outputs[i];
        if (v->type != b->expr.type) {
            return false;
        }
        if (!strncmp(b->name, "enabled", USP_NAME)) {
            if (v->type != USP_EXPR_BOOL) {
                return false;
            }
            item->disabled |= !v->boolean;
        } else if (!strncmp(b->name, "tint", USP_NAME)) {
            if (v->type != USP_EXPR_RGB || !valid_tint(v->rgb)) {
                return false;
            }
            item->tint = v->rgb;
        } else if (v->type == USP_EXPR_SCALAR) {
            if (!isfinite(v->scalar)) {
                return false;
            }
        } else if (v->type == USP_EXPR_RGB) {
            if (!valid_tint(v->rgb)) {
                return false;
            }
        }
    }
    return true;
}

bool usp_collection_add(usp_collection *c, const usp_collection_entry *entry) {
    if (!c || !c->building || !entry || c->next.count >= c->capacity) {
        return reject(c);
    }
    const usp_control ctrl = entry->control;
    size_t site_len = 0;
    if (!valid_name(ctrl.site, &site_len) || !valid_control_shape(ctrl) || !ctrl.label || !ctrl.length ||
        ctrl.length >= USP_SURFACE_LABEL || usp_text_valid_prefix(ctrl.label, ctrl.length, false) != ctrl.length) {
        return reject(c);
    }
    /* Borrowed artwork handles must bind to an explicit nonzero picture_generation. */
    if ((entry->picture_handle != 0) != (entry->picture_generation != 0)) {
        return reject(c);
    }
    int site = -1;
    if (c->program) {
        site = usp_find_site(c->program, ctrl.site);
        if (site < 0 || strncmp(c->program->sites[site].kind, ROLE_NAMES[ctrl.role], USP_NAME) ||
            c->program->sites[site].name[USP_NAME - 1]) {
            return reject(c);
        }
    }
    size_t role_len = 0;
    const char *sem_role = entry->semantic_role ? entry->semantic_role : ROLE_NAMES[ctrl.role];
    if (!valid_name(sem_role, &role_len)) {
        return reject(c);
    }
    usp_collection_item item = {
        .owner = ctrl.owner,
        .occurrence = ctrl.occurrence,
        .model_index = entry->model_index,
        .action = ctrl.action,
        .role = ctrl.role,
        .contract_version = entry->contract_version,
        .disabled = ctrl.disabled,
        .selected = ctrl.selected,
        .value = ctrl.value,
        .maximum = ctrl.maximum,
        .preview = ctrl.value,
        .picture_handle = entry->picture_handle,
        .picture_generation = entry->picture_generation,
        .tint = entry->has_tint ? entry->tint : (usp_expr_rgb){.r = 1, .g = 1, .b = 1},
        .z_order = entry->z_order,
        .has_projection = entry->has_projection,
        .pinned = entry->pinned,
        .storage_slot = UINT32_MAX,
    };
    memcpy(item.site, ctrl.site, site_len);
    memcpy(item.semantic_role, sem_role, role_len);
    memcpy(item.label, ctrl.label, ctrl.length);

    if (!valid_tint(item.tint)) {
        return reject(c);
    }
    if (c->program && !apply_program_bindings(c, site, &item)) {
        return reject(c);
    }

    if (entry->has_projection) {
        if (!valid_face(&entry->face)) {
            return reject(c);
        }
        item.face = entry->face;
        bool explicit_rect =
            entry->rect.x != 0 || entry->rect.y != 0 || entry->rect.width != 0 || entry->rect.height != 0;
        usp_rect rect = explicit_rect ? entry->rect : entry->face.bounds;
        if (explicit_rect && !valid_box(rect)) {
            return reject(c);
        }
        item.rect = rect;
        if (entry->face.focus.count >= 3 && valid_box(entry->face.bounds)) {
            usp_rect clip = intersect_rect(c->next.clip, entry->face.bounds);
            clip = intersect_rect(clip, entry->face.frame.clip);
            if (entry->has_clip) {
                if (!valid_clip(entry->clip)) {
                    return reject(c);
                }
                clip = intersect_rect(clip, entry->clip);
            }
            item.clip = clip;
            item.visible = clip.width > 0 && clip.height > 0;
        } else {
            item.clip = (usp_rect){0};
            item.visible = false;
        }
    } else {
        if (!valid_box(entry->rect)) {
            return reject(c);
        }
        item.rect = entry->rect;
        usp_rect clip = intersect_rect(c->next.clip, item.rect);
        if (entry->has_clip) {
            if (!valid_clip(entry->clip)) {
                return reject(c);
            }
            clip = intersect_rect(clip, entry->clip);
        }
        item.clip = clip;
        item.visible = clip.width > 0 && clip.height > 0;
    }

    size_t pos = bucket(&c->next, item.site, item.owner, item.occurrence, c->capacity);
    if (c->next.index[pos]) {
        return reject(c);
    }
    c->next.items[c->next.count++] = item;
    c->next.index[pos] = (uint16_t)c->next.count;
    return true;
}

static bool same_subject_state(const usp_collection_item *old, const usp_collection_item *n) {
    return old->action == n->action && old->owner == n->owner && old->role == n->role && old->disabled == n->disabled &&
           old->maximum == n->maximum && old->value == n->value && old->selected == n->selected &&
           !strcmp(old->label, n->label);
}

static bool capture_compatible(const usp_collection *c, const usp_collection_item *old, const usp_collection_item *n,
                               size_t new_index) {
    if (c->next.scale != c->live.scale || !same_subject_state(old, n) || !old->visible || !n->visible ||
        old->has_projection != n->has_projection || !equal_rect(old->rect, n->rect) ||
        !equal_rect(old->clip, n->clip)) {
        return false;
    }
    if (n->has_projection && !same_face_geom(&old->face, &n->face)) {
        return false;
    }
    return pick_frame(&c->next, c->down_x, c->down_y, NULL) == new_index;
}

static bool focus_compatible(const usp_collection_item *old, const usp_collection_item *n, bool virtualize_offscreen) {
    if (old->action != n->action || old->owner != n->owner || old->role != n->role || n->role == USP_LABEL ||
        n->disabled) {
        return false;
    }
    return n->visible || (n->pinned && !virtualize_offscreen);
}

static size_t find_nearest_visible(const col_frame *f, size_t target_model_index) {
    size_t best = SIZE_MAX;
    size_t best_dist = SIZE_MAX;
    bool best_after = false;
    for (size_t i = 0; i < f->count; ++i) {
        const usp_collection_item *it = &f->items[i];
        if (!eligible_visible(it)) {
            continue;
        }
        bool after = it->model_index >= target_model_index;
        size_t dist = after ? it->model_index - target_model_index : target_model_index - it->model_index;
        if (best == SIZE_MAX || dist < best_dist || (dist == best_dist && after && !best_after)) {
            best = i;
            best_dist = dist;
            best_after = after;
        }
    }
    return best;
}

static bool has_owner_change_match(const col_frame *f, const usp_collection_item *old_item) {
    for (size_t i = 0; i < f->count; ++i) {
        const usp_collection_item *n = &f->items[i];
        if (n->occurrence == old_item->occurrence && n->owner != old_item->owner && !strcmp(n->site, old_item->site)) {
            return true;
        }
    }
    return false;
}

static size_t resolve_next_focus(const usp_collection *c, uint64_t next_gen, usp_collection_handoff_event *event_out) {
    usp_collection_handoff_event event = {.reason = USP_HANDOFF_NONE, .presented_generation = next_gen};
    size_t next_focus = SIZE_MAX;
    if (c->focus != SIZE_MAX) {
        const usp_collection_item *old_focus = &c->live.items[c->focus];
        size_t found = find_index(&c->next, old_focus->site, old_focus->owner, old_focus->occurrence, c->capacity);
        if (found != SIZE_MAX && focus_compatible(old_focus, &c->next.items[found], c->handoff.virtualize_offscreen)) {
            next_focus = found;
        } else {
            usp_handoff_reason reason = USP_HANDOFF_REMOVED;
            if (found != SIZE_MAX) {
                const usp_collection_item *n = &c->next.items[found];
                if (old_focus->action != n->action || old_focus->role != n->role) {
                    reason = USP_HANDOFF_REMOVED;
                } else if (n->disabled) {
                    reason = USP_HANDOFF_DISABLED;
                } else if (n->pinned && !n->visible && c->handoff.virtualize_offscreen) {
                    reason = USP_HANDOFF_VIRTUALIZED;
                } else {
                    reason = USP_HANDOFF_HIDDEN;
                }
            } else if (has_owner_change_match(&c->next, old_focus)) {
                reason = USP_HANDOFF_OWNER_CHANGED;
            }
            if (c->handoff.policy == USP_HANDOFF_TARGET) {
                size_t t = find_index(&c->next, c->handoff.target_site, c->handoff.target_owner,
                                      c->handoff.target_occurrence, c->capacity);
                if (t != SIZE_MAX && eligible_visible(&c->next.items[t])) {
                    next_focus = t;
                }
            } else if (c->handoff.policy == USP_HANDOFF_NEAREST) {
                next_focus = find_nearest_visible(&c->next, old_focus->model_index);
            }
            event.reason = reason;
            event.had_previous = true;
            memcpy(event.from_site, old_focus->site, sizeof event.from_site);
            event.from_owner = old_focus->owner;
            event.from_occurrence = old_focus->occurrence;
            if (next_focus != SIZE_MAX) {
                const usp_collection_item *target = &c->next.items[next_focus];
                event.has_target = true;
                memcpy(event.to_site, target->site, sizeof event.to_site);
                event.to_owner = target->owner;
                event.to_occurrence = target->occurrence;
            }
        }
    }
    if (event_out) {
        *event_out = event;
    }
    return next_focus;
}

bool usp_collection_stage(usp_collection *c) {
    if (!c || !c->building || UINT64_MAX - c->serial < c->next.count) {
        return reject(c);
    }
    c->building = false;
    c->program = NULL;
    c->values = NULL;
    build_visible_order(&c->next);

    /* Non-destructive visual preview of focus/capture against live state. */
    for (size_t i = 0; i < c->next.count; ++i) {
        usp_collection_item *n = &c->next.items[i];
        n->focused = false;
        n->pressed = false;
        n->preview = n->value;
        size_t prior = find_index(&c->live, n->site, n->owner, n->occurrence, c->capacity);
        if (prior == SIZE_MAX) {
            continue;
        }
        const usp_collection_item *old = &c->live.items[prior];
        if (prior == c->capture && capture_compatible(c, old, n, i)) {
            n->pressed = old->pressed;
            n->preview = old->preview;
        }
    }
    size_t preview_focus = resolve_next_focus(c, c->presented_generation + 1, NULL);
    if (preview_focus != SIZE_MAX) {
        c->next.items[preview_focus].focused = true;
    }
    c->staged = true;
    return true;
}

void usp_collection_discard(usp_collection *c) {
    if (!c) {
        return;
    }
    if (c->building || c->staged) {
        ++c->stats.discarded_candidates;
    }
    c->program = NULL;
    c->values = NULL;
    c->building = false;
    c->staged = false;
}

static bool same_visual(const usp_collection_item *a, const usp_collection_item *b) {
    if (a->owner != b->owner || a->occurrence != b->occurrence || strcmp(a->site, b->site) || a->action != b->action ||
        a->role != b->role || strcmp(a->semantic_role, b->semantic_role) ||
        a->contract_version != b->contract_version || strcmp(a->label, b->label) || a->disabled != b->disabled ||
        a->selected != b->selected || a->value != b->value || a->maximum != b->maximum || a->preview != b->preview ||
        a->picture_handle != b->picture_handle || a->picture_generation != b->picture_generation ||
        !equal_rect(a->rect, b->rect) || !equal_rect(a->clip, b->clip) || a->tint.r != b->tint.r ||
        a->tint.g != b->tint.g || a->tint.b != b->tint.b || a->z_order != b->z_order ||
        a->has_projection != b->has_projection || a->focused != b->focused || a->pressed != b->pressed) {
        return false;
    }
    if (a->has_projection && !same_face_geom(&a->face, &b->face)) {
        return false;
    }
    return true;
}

usp_rect usp_collection_staged_dirty(const usp_collection *c) {
    if (!c || !c->staged) {
        return (usp_rect){0};
    }
    if (!equal_rect(c->next.viewport, c->live.viewport) || !equal_rect(c->next.clip, c->live.clip) ||
        c->next.scale != c->live.scale) {
        return c->next.viewport;
    }
    usp_rect dirty = c->dirty;
    size_t max_vis = c->live.visible_count > c->next.visible_count ? c->live.visible_count : c->next.visible_count;
    for (size_t i = 0; i < max_vis; ++i) {
        const usp_collection_item *a = i < c->live.visible_count ? &c->live.items[c->live.visible_order[i]] : NULL;
        const usp_collection_item *b = i < c->next.visible_count ? &c->next.items[c->next.visible_order[i]] : NULL;
        if (a && b && same_visual(a, b)) {
            continue;
        }
        if (a) {
            dirty = union_rect(dirty, a->clip);
        }
        if (b) {
            dirty = union_rect(dirty, b->clip);
        }
    }
    return dirty;
}

bool usp_collection_present(usp_collection *c) {
    if (!c || !c->staged || UINT64_MAX - c->serial < c->next.count || c->presented_generation == UINT64_MAX) {
        return false;
    }
    uint64_t next_gen = c->presented_generation + 1;
    bool slot_used[USP_COLLECTION_CAPACITY] = {0};

    /* Pass 1: preserve storage slots for surviving logical subjects. */
    for (size_t i = 0; i < c->next.count; ++i) {
        usp_collection_item *n = &c->next.items[i];
        n->focused = false;
        n->pressed = false;
        n->preview = n->value;
        n->presented_generation = next_gen;
        size_t prior = find_index(&c->live, n->site, n->owner, n->occurrence, c->capacity);
        if (prior != SIZE_MAX) {
            uint32_t slot = c->live.items[prior].storage_slot;
            n->storage_slot = slot;
            if (slot < c->capacity) {
                slot_used[slot] = true;
            }
        } else {
            n->storage_slot = UINT32_MAX;
        }
    }

    /* Pass 2: assign free or recycled storage slots to newly entered subjects. */
    size_t cursor = 0;
    for (size_t i = 0; i < c->next.count; ++i) {
        usp_collection_item *n = &c->next.items[i];
        if (n->storage_slot != UINT32_MAX) {
            continue;
        }
        while (cursor < c->capacity && slot_used[cursor]) {
            ++cursor;
        }
        assert(cursor < c->capacity);
        n->storage_slot = (uint32_t)cursor;
        slot_used[cursor] = true;
        if (c->slot_ever_used[cursor]) {
            ++c->stats.slot_recycles;
        } else {
            c->slot_ever_used[cursor] = true;
            ++c->stats.peak_slots_used;
        }
    }

    /* Pass 3: reconcile tokens and active capture. */
    size_t next_capture = SIZE_MAX;
    for (size_t i = 0; i < c->next.count; ++i) {
        usp_collection_item *n = &c->next.items[i];
        size_t prior = find_index(&c->live, n->site, n->owner, n->occurrence, c->capacity);
        const usp_collection_item *old = prior != SIZE_MAX ? &c->live.items[prior] : NULL;
        bool token_ok = old && same_subject_state(old, n) && eligible_visible(old) == eligible_visible(n);
        if (!token_ok) {
            n->token = ++c->serial;
        } else {
            n->token = old->token;
            if (prior == c->capture && capture_compatible(c, old, n, i)) {
                next_capture = i;
                n->pressed = old->pressed;
                n->preview = old->preview;
            }
        }
    }
    if (c->capture != SIZE_MAX && next_capture == SIZE_MAX) {
        ++c->stats.captures_cancelled;
    }

    /* Pass 4: reconcile focus ownership and explicit handoff. */
    usp_collection_handoff_event event = {0};
    size_t next_focus = resolve_next_focus(c, next_gen, &event);
    if (next_focus != SIZE_MAX) {
        c->next.items[next_focus].focused = true;
    }

    c->focus = next_focus;
    c->capture = next_capture;
    if (next_capture == SIZE_MAX) {
        c->capture_kind = USP_INPUT_NONE;
    }
    c->presented_generation = next_gen;
    c->last_handoff = event;
    c->dirty = (usp_rect){0};
    c->staged = false;
    c->stats.current_retained = c->next.count;
    c->stats.current_visible = c->next.visible_count;
    if (c->next.count > c->stats.max_retained) {
        c->stats.max_retained = c->next.count;
    }
    ++c->stats.presented_frames;

    col_frame old_frame = c->live;
    c->live = c->next;
    c->next = old_frame;
    return true;
}

bool usp_collection_has_staged(const usp_collection *c) {
    return c && c->staged;
}

size_t usp_collection_staged_count(const usp_collection *c) {
    return c && c->staged ? c->next.count : 0;
}

const usp_collection_item *usp_collection_staged_at(const usp_collection *c, size_t logical_index) {
    return c && c->staged && logical_index < c->next.count ? &c->next.items[logical_index] : NULL;
}

size_t usp_collection_staged_visible_count(const usp_collection *c) {
    return c && c->staged ? c->next.visible_count : 0;
}

const usp_collection_item *usp_collection_staged_visible_at(const usp_collection *c, size_t visible_index) {
    return c && c->staged && visible_index < c->next.visible_count
               ? &c->next.items[c->next.visible_order[visible_index]]
               : NULL;
}

static double clamp_surface_coord(double v) {
    if (v < -1e6) {
        return -1e6;
    }
    if (v > 1e6) {
        return 1e6;
    }
    return v;
}

static double clamp_surface_dim(double v) {
    if (!(v >= 1e-6)) {
        return 1.0;
    }
    if (v > 1e6) {
        return 1e6;
    }
    return v;
}

bool usp_collection_append_surface(const usp_collection *c, usp_surface *surface, bool from_staged) {
    if (!c || !surface) {
        return false;
    }
    if (from_staged && !c->staged) {
        return false;
    }
    const col_frame *f = from_staged ? &c->next : &c->live;
    for (size_t i = 0; i < f->count; ++i) {
        const usp_collection_item *it = &f->items[i];
        usp_control ctrl = {
            .site = it->site,
            .ordinal = (uint32_t)(it->model_index > UINT32_MAX ? UINT32_MAX : it->model_index),
            .occurrence = it->occurrence,
            .owner = it->owner,
            .action = it->action,
            .role = it->role,
            .label = it->label,
            .length = strlen(it->label),
            .disabled = it->disabled,
            .selected = it->selected,
            .value = it->value,
            .maximum = it->maximum,
        };
        usp_rect rect = it->rect;
        usp_rect clip = it->visible ? it->clip : (usp_rect){0};
        if (!it->visible) {
            rect = (usp_rect){
                .x = clamp_surface_coord(rect.x),
                .y = clamp_surface_coord(rect.y),
                .width = clamp_surface_dim(rect.width),
                .height = clamp_surface_dim(rect.height),
            };
        }
        if (!usp_surface_place(surface, ctrl, rect, clip)) {
            return false;
        }
    }
    return true;
}

uint64_t usp_collection_presented_generation(const usp_collection *c) {
    return c ? c->presented_generation : 0;
}

size_t usp_collection_count(const usp_collection *c) {
    return c ? c->live.count : 0;
}

const usp_collection_item *usp_collection_at(const usp_collection *c, size_t logical_index) {
    return c && logical_index < c->live.count ? &c->live.items[logical_index] : NULL;
}

size_t usp_collection_visible_count(const usp_collection *c) {
    return c ? c->live.visible_count : 0;
}

const usp_collection_item *usp_collection_visible_at(const usp_collection *c, size_t visible_index) {
    return c && visible_index < c->live.visible_count ? &c->live.items[c->live.visible_order[visible_index]] : NULL;
}

const usp_collection_item *usp_collection_find(const usp_collection *c, const char *site, uint64_t owner,
                                               uint64_t occurrence) {
    if (!c || !site || !site[0]) {
        return NULL;
    }
    size_t idx = find_index(&c->live, site, owner, occurrence, c->capacity);
    return idx != SIZE_MAX ? &c->live.items[idx] : NULL;
}

const usp_collection_item *usp_collection_pick(const usp_collection *c, double x, double y, usp_collection_hit *out) {
    if (!c) {
        return NULL;
    }
    size_t idx = pick_frame(&c->live, x, y, out);
    return idx != SIZE_MAX ? &c->live.items[idx] : NULL;
}

usp_rect usp_collection_dirty(const usp_collection *c) {
    return c ? c->dirty : (usp_rect){0};
}

void usp_collection_clear_dirty(usp_collection *c) {
    if (c) {
        c->dirty = (usp_rect){0};
    }
}

usp_collection_stats usp_collection_stats_snapshot(const usp_collection *c) {
    return c ? c->stats : (usp_collection_stats){0};
}

usp_collection_handoff_event usp_collection_last_handoff(const usp_collection *c) {
    return c ? c->last_handoff : (usp_collection_handoff_event){0};
}

const usp_collection_item *usp_collection_focused(const usp_collection *c) {
    return c && c->focus < c->live.count ? &c->live.items[c->focus] : NULL;
}

const usp_collection_item *usp_collection_captured(const usp_collection *c) {
    return c && c->capture < c->live.count ? &c->live.items[c->capture] : NULL;
}

static void focus_at(usp_collection *c, size_t index) {
    if (c->focus == index) {
        return;
    }
    if (c->focus != SIZE_MAX) {
        c->live.items[c->focus].focused = false;
        invalidate(c, c->live.items[c->focus].clip);
    }
    c->focus = index;
    c->live.items[index].focused = true;
    invalidate(c, c->live.items[index].clip);
}

void usp_collection_cancel(usp_collection *c) {
    if (!c || c->capture == SIZE_MAX) {
        return;
    }
    usp_collection_item *n = &c->live.items[c->capture];
    n->pressed = false;
    n->preview = n->value;
    invalidate(c, n->clip);
    c->capture = SIZE_MAX;
    c->capture_kind = USP_INPUT_NONE;
    ++c->stats.captures_cancelled;
}

const usp_collection_item *usp_collection_focus_subject(usp_collection *c, const char *site, uint64_t owner,
                                                        uint64_t occurrence) {
    if (!c || !site || !site[0]) {
        return NULL;
    }
    size_t idx = find_index(&c->live, site, owner, occurrence, c->capacity);
    if (idx == SIZE_MAX) {
        return NULL;
    }
    const usp_collection_item *it = &c->live.items[idx];
    if (it->role == USP_LABEL || it->disabled || (!it->visible && !it->pinned)) {
        return NULL;
    }
    usp_collection_cancel(c);
    focus_at(c, idx);
    return &c->live.items[idx];
}

void usp_collection_blur(usp_collection *c) {
    if (!c) {
        return;
    }
    usp_collection_cancel(c);
    if (c->focus != SIZE_MAX) {
        c->live.items[c->focus].focused = false;
        invalidate(c, c->live.items[c->focus].clip);
        c->focus = SIZE_MAX;
    }
}

const usp_collection_item *usp_collection_tab(usp_collection *c, bool backward) {
    if (!c) {
        return NULL;
    }
    usp_collection_cancel(c);
    size_t count = c->live.count;
    if (!count) {
        return NULL;
    }
    /* When focus is pinned off-screen, advance relative to its model_index. */
    if (c->focus != SIZE_MAX && !c->live.items[c->focus].visible) {
        size_t origin = c->live.items[c->focus].model_index;
        size_t chosen = SIZE_MAX;
        if (!backward) {
            for (size_t i = 0; i < count; ++i) {
                if (eligible_visible(&c->live.items[i]) && c->live.items[i].model_index > origin) {
                    chosen = i;
                    break;
                }
            }
            if (chosen == SIZE_MAX) {
                for (size_t i = 0; i < count; ++i) {
                    if (eligible_visible(&c->live.items[i])) {
                        chosen = i;
                        break;
                    }
                }
            }
        } else {
            for (size_t i = count; i-- > 0;) {
                if (eligible_visible(&c->live.items[i]) && c->live.items[i].model_index < origin) {
                    chosen = i;
                    break;
                }
            }
            if (chosen == SIZE_MAX) {
                for (size_t i = count; i-- > 0;) {
                    if (eligible_visible(&c->live.items[i])) {
                        chosen = i;
                        break;
                    }
                }
            }
        }
        if (chosen != SIZE_MAX) {
            focus_at(c, chosen);
            return &c->live.items[chosen];
        }
        return NULL;
    }

    size_t i = c->focus == SIZE_MAX ? (backward ? 0 : count) : c->focus;
    for (size_t j = 0; j < count; ++j) {
        if (backward) {
            i = i ? i - 1 : count - 1;
        } else {
            i = i + 1 >= count ? 0 : i + 1;
        }
        if (eligible_visible(&c->live.items[i])) {
            focus_at(c, i);
            return &c->live.items[i];
        }
    }
    return NULL;
}

const usp_collection_item *usp_collection_navigate(usp_collection *c, usp_nav_direction direction) {
    if (!c || (unsigned)direction > USP_NAV_LAST) {
        return NULL;
    }
    usp_collection_cancel(c);
    size_t count = c->live.count;
    if (!count) {
        return NULL;
    }
    size_t chosen = SIZE_MAX;
    switch (direction) {
    case USP_NAV_FIRST:
        for (size_t i = 0; i < count; ++i) {
            if (eligible_visible(&c->live.items[i])) {
                chosen = i;
                break;
            }
        }
        break;
    case USP_NAV_LAST:
        for (size_t i = count; i-- > 0;) {
            if (eligible_visible(&c->live.items[i])) {
                chosen = i;
                break;
            }
        }
        break;
    case USP_NAV_NEXT:
        if (c->focus == SIZE_MAX) {
            return usp_collection_navigate(c, USP_NAV_FIRST);
        }
        if (!c->live.items[c->focus].visible) {
            size_t origin = c->live.items[c->focus].model_index;
            for (size_t i = 0; i < count; ++i) {
                if (eligible_visible(&c->live.items[i]) && c->live.items[i].model_index > origin) {
                    chosen = i;
                    break;
                }
            }
            if (chosen == SIZE_MAX) {
                return usp_collection_navigate(c, USP_NAV_LAST);
            }
        } else {
            for (size_t i = c->focus + 1; i < count; ++i) {
                if (eligible_visible(&c->live.items[i])) {
                    chosen = i;
                    break;
                }
            }
            if (chosen == SIZE_MAX) {
                chosen = c->focus;
            }
        }
        break;
    case USP_NAV_PREV:
        if (c->focus == SIZE_MAX) {
            return usp_collection_navigate(c, USP_NAV_LAST);
        }
        if (!c->live.items[c->focus].visible) {
            size_t origin = c->live.items[c->focus].model_index;
            for (size_t i = count; i-- > 0;) {
                if (eligible_visible(&c->live.items[i]) && c->live.items[i].model_index < origin) {
                    chosen = i;
                    break;
                }
            }
            if (chosen == SIZE_MAX) {
                return usp_collection_navigate(c, USP_NAV_FIRST);
            }
        } else {
            for (size_t i = c->focus; i-- > 0;) {
                if (eligible_visible(&c->live.items[i])) {
                    chosen = i;
                    break;
                }
            }
            if (chosen == SIZE_MAX) {
                chosen = c->focus;
            }
        }
        break;
    }
    if (chosen == SIZE_MAX) {
        return NULL;
    }
    focus_at(c, chosen);
    return &c->live.items[chosen];
}

static usp_command make_command(const usp_collection_item *n, int value, uint64_t presented_generation) {
    usp_command result = {
        .action = n->action,
        .owner = n->owner,
        .occurrence = n->occurrence,
        .presented_generation = presented_generation,
    };
    switch (n->role) {
    case USP_LABEL:
        break;
    case USP_BUTTON:
        result.effect = USP_ACTIVATED;
        break;
    case USP_SWITCH:
        result.effect = USP_TOGGLED;
        result.selected = !n->selected;
        break;
    case USP_OPTION:
        result.effect = USP_SELECTED;
        result.selected = true;
        break;
    case USP_SLIDER:
        result.effect = USP_VALUE_SET;
        result.value = value;
        break;
    }
    return result;
}

usp_command usp_collection_invoke(usp_collection *c, uint64_t token, usp_request request) {
    if (!c || !token) {
        return (usp_command){0};
    }
    for (size_t i = 0; i < c->live.count; ++i) {
        const usp_collection_item *n = &c->live.items[i];
        if (n->token != token || !eligible_visible(n)) {
            continue;
        }
        bool slider_request = request != USP_ACTIVATE;
        if (slider_request != (n->role == USP_SLIDER) || (unsigned)request > USP_MAXIMUM) {
            break;
        }
        usp_collection_cancel(c);
        focus_at(c, i);
        int value = n->value;
        switch (request) {
        case USP_ACTIVATE:
            break;
        case USP_DECREASE:
            value -= value > 0;
            break;
        case USP_INCREASE:
            value += value < n->maximum;
            break;
        case USP_MINIMUM:
            value = 0;
            break;
        case USP_MAXIMUM:
            value = n->maximum;
            break;
        }
        return make_command(n, value, c->presented_generation);
    }
    return (usp_command){0};
}

static usp_command route_contact(usp_collection *c, usp_input_kind kind, usp_pointer_phase phase, uint64_t contact_id,
                                 double x, double y) {
    usp_command out = {0};
    if (!c) {
        return out;
    }
    if (c->capture != SIZE_MAX && (kind != c->capture_kind || contact_id != c->capture_id)) {
        return out;
    }
    if ((unsigned)phase >= USP_CANCEL || !isfinite(x) || !isfinite(y)) {
        usp_collection_cancel(c);
        return out;
    }
    usp_collection_hit hit_info = {0};
    size_t hit = pick_frame(&c->live, x, y, &hit_info);
    if (phase == USP_DOWN) {
        usp_collection_cancel(c);
        if (hit == SIZE_MAX || !eligible_visible(&c->live.items[hit])) {
            return out;
        }
        focus_at(c, hit);
        c->capture = hit;
        c->capture_kind = kind;
        c->capture_id = contact_id;
        c->down_x = x;
        c->down_y = y;
    }
    if (c->capture == SIZE_MAX) {
        return out;
    }
    usp_collection_item *n = &c->live.items[c->capture];
    bool pressed = hit == c->capture;
    int preview = n->value;
    if (pressed && n->role == USP_SLIDER) {
        double fraction = hit_info.projected ? hit_info.hit3.u : (x - n->rect.x) / n->rect.width;
        preview = (int)round(fmin(1.0, fmax(0.0, fraction)) * n->maximum);
    }
    if (phase == USP_UP) {
        if (pressed) {
            out = make_command(n, preview, c->presented_generation);
            n->pressed = false;
            n->preview = n->value;
            invalidate(c, n->clip);
            c->capture = SIZE_MAX;
            c->capture_kind = USP_INPUT_NONE;
        } else {
            usp_collection_cancel(c);
        }
    } else if (pressed != n->pressed || preview != n->preview) {
        n->pressed = pressed;
        n->preview = preview;
        invalidate(c, n->clip);
    }
    return out;
}

usp_command usp_collection_pointer(usp_collection *c, usp_pointer_phase phase, uint64_t pointer_id, double x,
                                   double y) {
    return route_contact(c, USP_INPUT_POINTER, phase, pointer_id, x, y);
}

usp_command usp_collection_touch(usp_collection *c, usp_pointer_phase phase, uint64_t touch_id, double x, double y) {
    return route_contact(c, USP_INPUT_TOUCH, phase, touch_id, x, y);
}
