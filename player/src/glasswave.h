#ifndef GLASSWAVE_H
#define GLASSWAVE_H

#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <ushpar/player_contract.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { GW_NEXT = 5, GW_TRACKS = 6, GW_BANDS = 32 };

/* Slots are the current occurrence followed by up to five upcoming occurrences.
 * Text is UTF-8. Images are borrowed, tightly packed straight RGBA8, valid until
 * gw_scene_tick or gw_draw returns. A nonzero revision permits cache reuse
 * with null pixels. Missing pixels on a cache miss request a seeded print. */
typedef struct gw_track {
    char id[128], title[256], artist[192], album[192];
    uint64_t seed, image_revision;
    const uint8_t *rgba;
    int width, height;
    int family;
} gw_track;
typedef struct gw_frame {
    gw_track tracks[GW_TRACKS];
    int count;
    uint64_t revision, epoch;
    double elapsed, duration;
    float volume;
    bool connected, playing, shuffle, liked, can_like, can_seek, can_move, can_volume;
    int repeat;
    bool no_shuffle, no_repeat, can_start, queue_pending;
    float bands[GW_BANDS];
} gw_frame;

typedef enum gw_action {
    GW_NONE,
    GW_EXIT,
    GW_SWITCH,
    GW_MOTION,
    GW_QUEUE,
    GW_VOLUME,
    GW_LIKE,
    GW_SHUFFLE,
    GW_PREVIOUS,
    GW_TOGGLE,
    GW_FORWARD,
    GW_REPEAT,
    GW_SEEK,
    GW_PLAY,
    GW_MOVE,
    GW_ADJUST,
} gw_action;
typedef struct gw_intent {
    gw_action action;
    int slot, target; /* GW_MOVE places the source at the target's current visible index. */
    double
        value; /* GW_SEEK/GW_VOLUME use 0..1. GW_SWITCH uses a gw_style, GW_STYLES cycles and -1 requests the chooser. */
} gw_intent;
typedef struct gw_box {
    float x, y, w, h;
} gw_box;
typedef struct gw_control {
    gw_box rect;
    gw_action action;
    int slot;
    bool enabled;
    char name[320];
} gw_control;
enum { GW_MAX_CONTROLS = 24 };
typedef struct gw_layout {
    gw_box artwork, hero, byline, wave, track, dial, volume, footer, cards[GW_NEXT], covers[GW_NEXT];
    float width, height, scale, line, radius;
    bool portrait;
    char design[128];
    float title_size, byline_size, cover_turn;
    int visible, n;
    gw_control control[GW_MAX_CONTROLS];
    float adjustments[48];
    char adjustment_ids[48][41];
    bool carousel;
    float card_spacing, card_defocus;
    int play_finish;
    float focus_t, focus_horizon_y, focus_waterline_y, focus_chrome_fade, focus_shelf_fade;
    float focus_path_a[4], focus_path_b[4], focus_path_c[4];
    float focus_lens[4];
    bool focus_abstract;
} gw_layout;
typedef struct gw_input {
    int hover, focus, held, target; /* indices in control[], or -1 */
    float x, y, start_x, start_y;
    bool drag, keyboard;
    double preview;
    uint64_t revision, epoch;
    char id[128];
    SDL_MouseID pointer;
    gw_action held_action, focus_action;
    int held_slot, held_visible;
    bool held_can_move;
    float held_width, held_height;
    gw_box held_rect, held_track, held_cards[GW_NEXT];
    char queue_ids[GW_NEXT][128];
    uint64_t focus_epoch;
    char focus_id[128];
    int focus_slot;
    uint64_t touch_id, finger_id;
    bool adjustment_repeat;
} gw_input;
void gw_input_reset(gw_input *input);
/* Reconcile a held press and keyboard focus after each frame or layout change.
 * Returns true if the visual state changed. */
bool gw_input_validate(gw_input *input, const gw_layout *layout, const gw_frame *frame);
/* Window-local pointer coordinates are scaled to physical pixels by sx/sy.
 * Returns true when visual state changed or an intent was emitted. */
bool gw_input_event(gw_input *input, const gw_layout *layout, const gw_frame *frame, const SDL_Event *e, float sx,
                    float sy, gw_intent *out);

typedef struct gw_view gw_view;
/* Host owns the SDL video subsystem and the window. NULL selects offscreen. */
gw_view *gw_open(SDL_Window *win, gw_style style, bool reduced, bool software);
struct umber_face;
/* The host keeps the Vulkan device until all its presentation workers retire.
 * Face descriptors are borrowed during open. Null selects desktop discovery. */
struct gw_gpu_pool;
typedef struct gw_host {
    SDL_GPUDevice *device;
    struct gw_gpu_pool *pool;
    const struct umber_face *faces;
    size_t face_count;
    /* Optional editor pass after layout and before composition. The host
     * may resolve anchors and submit an overlay for this exact frame. */
    void (*decorate)(void *user, int width, int height);
    void *user;
} gw_host;
gw_view *gw_open_on(SDL_Window *win, gw_style style, bool reduced, const gw_host *host);
/* One host thread owns the scene and all its projections. Each projection
 * retains the scene until gw_close. Release the host reference once. */
typedef struct gw_scene gw_scene;
typedef struct gw_tick {
    uint64_t sequence, owner, seek_generation;
    double now_sec;
} gw_tick;

typedef enum gw_placement { GW_FULL, GW_INSET, GW_DOCK, GW_FOCUS_VIEW } gw_placement;
/* The entire target is a rectangular clip in physical pixels. For an
 * embedded target the host translates input into local coordinates. */
typedef struct gw_viewport {
    gw_placement placement;
    uint64_t route;
    int width, height;
    float scale;
    bool visible, suppress_analysis;
    bool hide_chrome; /* Suppress standalone top-bar chrome when embedded under a host shell bar. */
} gw_viewport;

typedef struct gw_focus_hints {
    float focus_t; /* [0, 1] continuous expansion from Listen (0) to Focus (1) */
    float focal_u; /* [0, 1] host artwork focal point X */
    float focal_v; /* [0, 1] host artwork focal point Y */
    float horizon_y; /* [0, 1] normalized horizon line Y (default ~0.52) */
    float chroma_sat; /* [0, 1] host artwork mean saturation */
    bool abstract_fallback; /* true for portrait / monochrome / text-heavy / missing art */
} gw_focus_hints;

typedef struct gw_optical_tuning {
    float caustic_gain; /* [0, 2], default 1.0 */
    float caustic_sharpness; /* [0.5, 2.0], default 1.0 */
    float water_amp; /* [0, 2], default 1.0 */
    float obsidian_contrast; /* [0.5, 2.0], default 1.0 */
    float env_exposure; /* [0.25, 2.0], default 1.0 */
    float taper_override; /* < 0 uses placement default (0 FULL/FOCUS, 1 DOCK/INSET); [0, 1] overrides */
} gw_optical_tuning;

typedef struct gw_frame_timings {
    uint64_t draws, aot_bakes, art_bakes, caustic_passes;
    double last_aot_bake_ms, last_art_bake_ms, last_caustic_ms, last_draw_ms;
} gw_frame_timings;

gw_scene *gw_scene_open(bool synchronous_art);
void gw_scene_close(gw_scene *scene);
gw_view *gw_project(gw_scene *scene, SDL_Window *win, gw_style style, bool reduced, const gw_host *host);
bool gw_place(gw_view *view, gw_viewport viewport);
void gw_set_focus(gw_view *view, const gw_focus_hints *hints);
void gw_set_optical_tuning(gw_view *view, const gw_optical_tuning *tuning);
bool gw_get_optical_tuning(const gw_view *view, gw_optical_tuning *out);
bool gw_read_timings(const gw_view *view, gw_frame_timings *out);
/* Set the shared ambient multiplier and physical record speed before a tick.
 * Defaults are 1 and 33.333 RPM. Neither depends on viewport expressions. */
bool gw_scene_rates(gw_scene *scene, double motion, double rpm);
/* Set the shared coupled wave propagation spread in [0, 2] before a tick.
 * Default is 1. Zero disables lateral propagation between neighboring mounts. */
bool gw_scene_wave(gw_scene *scene, double spread);
/* Strictly increasing sequence, including equal-time discontinuities.
 * Rejected ticks leave the current sample intact. */
bool gw_scene_tick(gw_scene *scene, gw_tick tick, const gw_frame *frame);
bool gw_scene_demand(const gw_scene *scene);
/* Render the latest tick. Check gw_submitted after success for a skipped
 * swapchain. Offscreen output is tightly packed width * height * 4 RGBA8. */
bool gw_present(gw_view *view, uint8_t *rgba);
/* Embedded hosts stage into a private target, then acknowledge the outer
 * submission before the next tick or any further mutation of that view. */
bool gw_stage(gw_view *view, uint8_t *rgba);
bool gw_finish(gw_view *view, bool submitted);
uint64_t gw_presented_generation(const gw_view *view);
/* Borrow both records together. Copy before the next attempt, input
 * invalidation or close. A slow projection can show an older sequence. */
const gw_frame *gw_shown(const gw_view *view);
const gw_tick *gw_shown_tick(const gw_view *view);
bool gw_transfer_focus(gw_view *from, gw_view *to);
void gw_close(gw_view *v);
const char *gw_driver(const gw_view *v);
gw_style gw_current_style(const gw_view *v);
bool gw_reduced(const gw_view *v);
bool gw_art_waiting(const gw_view *v);
/* Only publish input geometry and snapshot the frame after a submitted draw.
 * Window submissions indicate renderer handoff, without scanout confirmation. */
bool gw_submitted(const gw_view *v);
const gw_layout *gw_controls(const gw_view *v);
const gw_input *gw_selection(const gw_view *v);
/* For gw_project views, pass NULL to use the submitted frame for events
 * and the latest tick for coast validation. */
bool gw_event(gw_view *v, const gw_frame *f, const SDL_Event *e, gw_intent *out);
/* A platter may finish a coast between pointer events. Collect the
 * validated seek on the host's update tick with the current frame. */
bool gw_advance(gw_view *v, const gw_frame *frame, gw_intent *out);
bool gw_animating(const gw_view *v);
void gw_select(gw_view *v, gw_style style, bool reduced);
bool gw_draw(gw_view *v, const gw_frame *f, int w, int h, double now_sec, uint8_t *capture);

#ifdef __cplusplus
}
#endif
#endif
