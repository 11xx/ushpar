#ifndef USP_COLLECTION_H
#define USP_COLLECTION_H

#include <ushpar/projection.h>
#include <ushpar/surface.h>

#ifdef __cplusplus
extern "C" {
#endif

/* One thread per collection. Input pointers are borrowed for the call except
   program and values, borrowed from begin through stage/discard or the next
   begin. Item pointers remain valid until the next mutation. Coordinates use
   caller units, positive right and down. Rectangles exclude the right and
   bottom edges. A failed or discarded candidate leaves the presented frame,
   focus, capture and presented_generation intact. Close accepts NULL. */

enum {
    USP_COLLECTION_CAPACITY = USP_SURFACE_CAPACITY,
};

typedef struct usp_collection usp_collection;

typedef enum usp_collection_axis {
    USP_COLLECTION_VERTICAL,
    USP_COLLECTION_HORIZONTAL,
} usp_collection_axis;

typedef enum usp_input_kind {
    USP_INPUT_NONE,
    USP_INPUT_POINTER,
    USP_INPUT_TOUCH,
} usp_input_kind;

typedef enum usp_nav_direction {
    USP_NAV_PREV,
    USP_NAV_NEXT,
    USP_NAV_FIRST,
    USP_NAV_LAST,
} usp_nav_direction;

typedef enum usp_handoff_policy {
    USP_HANDOFF_CLEAR,
    USP_HANDOFF_TARGET,
    USP_HANDOFF_NEAREST,
} usp_handoff_policy;

typedef enum usp_handoff_reason {
    USP_HANDOFF_NONE,
    USP_HANDOFF_VIRTUALIZED,
    USP_HANDOFF_REMOVED,
    USP_HANDOFF_OWNER_CHANGED,
    USP_HANDOFF_DISABLED,
    USP_HANDOFF_HIDDEN,
} usp_handoff_reason;

/* Specification for computing a bounded visible and overscan model slice.
   Zero SDK data fetching: measure is an optional synchronous extent lookup.
   When measure is NULL, estimated_extent and gap are used in O(1). */
typedef struct usp_collection_window_spec {
    size_t total_count;
    double scroll_offset;
    double viewport_extent;
    double overscan_before;
    double overscan_after;
    double estimated_extent;
    double gap;
    size_t anchor_index;
    double anchor_offset;
    size_t max_items;
} usp_collection_window_spec;

typedef bool (*usp_collection_extent_fn)(void *user_data, size_t model_index, double *extent_out);

/* Planned model range and hints for focused or captured items outside it. */
typedef struct usp_collection_window {
    size_t start;
    size_t count;
    double start_offset;
    double end_offset;
    size_t visible_start;
    size_t visible_count;
    bool has_pinned_focus;
    size_t pinned_focus_index;
    uint64_t pinned_focus_owner;
    uint64_t pinned_focus_occurrence;
    bool has_pinned_capture;
    size_t pinned_capture_index;
    uint64_t pinned_capture_owner;
    uint64_t pinned_capture_occurrence;
} usp_collection_window;

/* Frame-wide viewport, optional clip, display scale and scroll position. */
typedef struct usp_collection_frame_spec {
    usp_rect viewport;
    bool has_clip;
    usp_rect clip;
    double scale;
    usp_collection_axis axis;
    double scroll_offset;
} usp_collection_frame_spec;

/* Optional explicit focus handoff directive applied when presenting a candidate. */
typedef struct usp_collection_handoff {
    usp_handoff_policy policy;
    bool virtualize_offscreen;
    const char *target_site;
    uint64_t target_owner;
    uint64_t target_occurrence;
} usp_collection_handoff;

/* Recorded outcome of the latest focus transition at presentation. */
typedef struct usp_collection_handoff_event {
    usp_handoff_reason reason;
    uint64_t presented_generation;
    bool had_previous;
    char from_site[USP_NAME];
    uint64_t from_owner;
    uint64_t from_occurrence;
    bool has_target;
    char to_site[USP_NAME];
    uint64_t to_owner;
    uint64_t to_occurrence;
} usp_collection_handoff_event;

/* Input descriptor for one retained item in a candidate frame.
   Subject identity is (control.site, control.owner, control.occurrence).
   Borrowed artwork handles require picture_generation != 0 when picture_handle != 0,
   and picture_generation == 0 when picture_handle == 0.
   semantic_role optionally carries host or registry role metadata (NULL defaults
   to the core control role name). When has_projection is true, face supplies
   exact perspective bounds, clipped focus outline and inverse hit picking. */
typedef struct usp_collection_entry {
    usp_control control;
    size_t model_index;
    usp_rect rect;
    bool has_clip;
    usp_rect clip;
    bool has_tint;
    usp_expr_rgb tint;
    int32_t z_order;
    bool pinned;
    const char *semantic_role;
    uint32_t contract_version;
    uint64_t picture_handle;
    uint64_t picture_generation;
    bool has_projection;
    usp_face face;
} usp_collection_entry;

/* Retained item in a presented or staged frame. */
typedef struct usp_collection_item {
    char site[USP_NAME];
    uint64_t owner;
    uint64_t occurrence;
    size_t model_index;
    uint32_t action;
    usp_role role;
    char semantic_role[USP_NAME];
    uint32_t contract_version;
    char label[USP_SURFACE_LABEL];
    bool disabled, selected;
    int value, maximum, preview;
    uint64_t picture_handle;
    uint64_t picture_generation;
    usp_rect rect, clip;
    usp_expr_rgb tint;
    int32_t z_order;
    bool has_projection;
    usp_face face;
    bool visible;
    bool pinned;
    bool focused;
    bool pressed;
    uint32_t storage_slot;
    uint64_t token;
    uint64_t presented_generation;
} usp_collection_item;

typedef struct usp_collection_hit {
    const usp_collection_item *item;
    size_t logical_index;
    size_t visible_index;
    bool projected;
    usp_hit3 hit3;
} usp_collection_hit;

typedef struct usp_collection_stats {
    size_t capacity;
    size_t current_retained;
    size_t current_visible;
    size_t max_retained;
    size_t peak_slots_used;
    uint64_t slot_recycles;
    uint64_t presented_frames;
    uint64_t discarded_candidates;
    uint64_t captures_cancelled;
} usp_collection_stats;

/* One bounded allocation with no per-record growth. Capacity in 1..USP_COLLECTION_CAPACITY. */
usp_collection *usp_collection_open(size_t capacity);
void usp_collection_close(usp_collection *collection);

/* Plan a bounded visible + overscan window over an arbitrarily large host model. */
bool usp_collection_plan_window(const usp_collection *collection, const usp_collection_window_spec *spec,
                                usp_collection_extent_fn measure, void *user_data, usp_collection_window *out);

/* Candidate build -> stage -> present / discard lifecycle.
   program and values may both be NULL when no Ushpar site bindings are needed,
   or both non-NULL and borrowed through stage/discard. */
bool usp_collection_begin(usp_collection *collection, const usp_program *program, const usp_values *values,
                          const usp_collection_frame_spec *spec);
bool usp_collection_set_handoff(usp_collection *collection, const usp_collection_handoff *handoff);
bool usp_collection_add(usp_collection *collection, const usp_collection_entry *entry);
bool usp_collection_stage(usp_collection *collection);
void usp_collection_discard(usp_collection *collection);
bool usp_collection_present(usp_collection *collection);

/* Inspect a staged candidate prior to presenting. Returns 0/NULL when unstaged. */
bool usp_collection_has_staged(const usp_collection *collection);
size_t usp_collection_staged_count(const usp_collection *collection);
const usp_collection_item *usp_collection_staged_at(const usp_collection *collection, size_t logical_index);
size_t usp_collection_staged_visible_count(const usp_collection *collection);
const usp_collection_item *usp_collection_staged_visible_at(const usp_collection *collection, size_t visible_index);
usp_rect usp_collection_staged_dirty(const usp_collection *collection);

/* Append staged or presented items into an active usp_surface candidate frame. */
bool usp_collection_append_surface(const usp_collection *collection, usp_surface *surface, bool from_staged);

/* Query the currently presented frame only. */
uint64_t usp_collection_presented_generation(const usp_collection *collection);
size_t usp_collection_count(const usp_collection *collection);
const usp_collection_item *usp_collection_at(const usp_collection *collection, size_t logical_index);
size_t usp_collection_visible_count(const usp_collection *collection);
const usp_collection_item *usp_collection_visible_at(const usp_collection *collection, size_t visible_index);
const usp_collection_item *usp_collection_find(const usp_collection *collection, const char *site, uint64_t owner,
                                               uint64_t occurrence);
const usp_collection_item *usp_collection_pick(const usp_collection *collection, double x, double y,
                                               usp_collection_hit *out);
usp_rect usp_collection_dirty(const usp_collection *collection);
void usp_collection_clear_dirty(usp_collection *collection);
usp_collection_stats usp_collection_stats_snapshot(const usp_collection *collection);
usp_collection_handoff_event usp_collection_last_handoff(const usp_collection *collection);

/* Focus, keyboard, pointer, touch and cancellation on the presented frame. */
const usp_collection_item *usp_collection_focused(const usp_collection *collection);
const usp_collection_item *usp_collection_captured(const usp_collection *collection);
const usp_collection_item *usp_collection_focus_subject(usp_collection *collection, const char *site, uint64_t owner,
                                                        uint64_t occurrence);
void usp_collection_blur(usp_collection *collection);
const usp_collection_item *usp_collection_tab(usp_collection *collection, bool backward);
const usp_collection_item *usp_collection_navigate(usp_collection *collection, usp_nav_direction direction);
usp_command usp_collection_invoke(usp_collection *collection, uint64_t token, usp_request request);
usp_command usp_collection_pointer(usp_collection *collection, usp_pointer_phase phase, uint64_t pointer_id, double x,
                                   double y);
usp_command usp_collection_touch(usp_collection *collection, usp_pointer_phase phase, uint64_t touch_id, double x,
                                 double y);
void usp_collection_cancel(usp_collection *collection);

#ifdef __cplusplus
}
#endif

#endif
