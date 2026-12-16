#include "tuning.h"
#include "presentation.h"
#include "platter.h"
#include "timeline.h"
#include "carousel.h"
#include "input.h"
#include "gw_snapshot.h"
#include <ushpar/quality.h>
#include <string.h>
#include "art.h"
#include "labels.h"
#include "profile.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct comparison {
    bool was_frozen, ready, redraw;
    gw_program before;
    gw_carousel carousel;
    gw_box area, displayed;
    int w, h;
    uint8_t *surface, *scratch, *atlas;
    gw_labels *labels;
    gw_frame frame;
    gw_viscous spring;
    usp_palette palette;
    gw_gpu *gpu;
    float angle, velocity, lift;
} comparison;
struct gw_scene {
    gw_view *views;
    bool released, initialized, solo;
    gw_art *art;
    usp_palette palette;
    float art_meta[4];
    uint64_t palette_revision, solver_steps;
    gw_frame frame;
    gw_tick tick;
    double clock, speed, rpm, spread;
    gw_viscous spring;
    gw_timeline *history;
    gw_platter motor;
    gw_platter_sample pose;
};

struct gw_view {
    gw_scene *scene;
    gw_view *next;
    gw_viewport viewport;
    gw_focus_hints focus;
    gw_optical_tuning optical;
    bool recording, staged;
    uint64_t generation, shown_art;
    gw_frame shown;
    gw_tick shown_tick;
    gw_layout published;
    gw_input prior;
    gw_platter_sample frozen_pose;
    float frozen_bands[GW_BANDS];
    SDL_Window *window;
    gw_gpu *gpu;
    gw_labels *labels;
    gw_input input;
    gw_platter platter;
    gw_carousel carousel;
    gw_program *owned;
    const gw_program *program;
    usp_evaluation runtime;
    usp_expr_value sampled[USP_SIGNALS];
    bool sampled_ready;
    SDL_Keycode repeat_key;
    double parameters[USP_PARAMS];
    comparison *split;
    float requested_scale;
    usp_error fault;
    bool legacy, edited, active;
    usp_quality quality;
    double refresh_hz;
    float optical_scale;
    gw_style style;
    bool reduced, initialized, captured;
    gw_layout layout;
    gw_viscous spring;
    double stamp;
    SDL_Renderer *renderer;
    SDL_Texture *stream;
    uint8_t *soft;
    int w, h;
    gw_uniforms last;
    gw_material material;
    bool valid, retry, frozen, overlay_visible, hit, arranging;
    void (*decorate)(void *user, int width, int height);
    void *user;
    double clock;
    float hover, press, push, impulse;
    uint64_t cards[GW_NEXT];
    const uint8_t *overlay;
    int ow, oh;
    uint8_t *combined;
    size_t capacity;
    uint64_t upload, last_label, last_overlay, next_overlay;
};
static void capture(gw_view *v) {
    bool active = v->input.held >= 0 || gw_platter_captured(&v->platter);
    if (!v->window || v->captured == active) {
        return;
    }
    if (SDL_CaptureMouse(active) || !active) {
        v->captured = active;
    }
}

gw_scene *gw_scene_open(bool synchronous_art) {
    gw_scene *s = calloc(1, sizeof *s);
    if (!s) {
        return NULL;
    }
    s->art = gw_art_open(synchronous_art);
    if (!s->art) {
        free(s);
        return NULL;
    }
    s->speed = 1;
    s->rpm = 33.333f;
    s->spread = 1;
    s->palette = usp_palette_default();
    return s;
}

void gw_scene_close(gw_scene *s) {
    if (!s) {
        return;
    }
    s->released = true;
    if (!s->views) {
        gw_art_close(s->art);
        free(s->history);
        free(s);
    }
}

void gw_close(gw_view *v) {
    if (!v) {
        return;
    }
    if (v->staged) {
        gw_finish(v, false);
    }
    if (v->captured) {
        SDL_CaptureMouse(false);
    }
    gw_compare(v, NULL);
    gw_scene *s = v->scene;
    gw_motion_history(v, false);
    gw_view **link = &s->views;
    while (*link != v) {
        link = &(*link)->next;
    }
    *link = v->next;
    if (s->released) {
        gw_scene_close(s);
    }
    gw_labels_close(v->labels);
    gw_gpu_close(v->gpu);
    if (v->stream) {
        SDL_DestroyTexture(v->stream);
    }
    if (v->renderer) {
        SDL_DestroyRenderer(v->renderer);
    }
    free(v->owned);
    free(v->combined);
    free(v->soft);
    free(v);
}

static bool fallback(gw_view *v) {
    if (!v->window) {
        return true;
    }
    v->renderer = SDL_CreateRenderer(v->window, NULL);
    if (v->renderer) {
        SDL_SetRenderVSync(v->renderer, 1);
    }
    return v->renderer != NULL;
}

static gw_view *create(gw_scene *s, SDL_Window *win, gw_style style, bool reduced, bool software, const gw_host *host) {
    if (!s || s->released || !gw_builtin(style)) {
        return NULL;
    }
    gw_view *v = calloc(1, sizeof *v);
    if (!v) {
        return NULL;
    }
    v->scene = s;
    v->next = s->views;
    s->views = v;
    v->window = win;
    if (host) {
        v->decorate = host->decorate;
        v->user = host->user;
    }
    v->material = GW_DEFAULT_MATERIAL;
    v->focus = (gw_focus_hints){
        .focus_t = 0.0f,
        .focal_u = 0.5f,
        .focal_v = 0.42f,
        .horizon_y = 0.52f,
        .chroma_sat = 0.5f,
        .abstract_fallback = false,
    };
    v->optical = (gw_optical_tuning){
        .caustic_gain = 1.0f,
        .caustic_sharpness = 1.0f,
        .water_amp = 1.0f,
        .obsidian_contrast = 1.0f,
        .env_exposure = 1.0f,
        .taper_override = -1.0f,
    };
    v->optical_scale = 1;
    v->refresh_hz = 60;
    usp_quality_init(&v->quality, NULL);
    v->impulse = 100;
    gw_input_reset(&v->input);
    gw_select(v, style, reduced);
    v->labels = host ? gw_labels_with_fonts(host->faces, host->face_count) : gw_labels_open();
    if (!v->labels) {
        gw_close(v);
        return NULL;
    }
    if (!software) {
        v->gpu = win ? gw_gpu_open_live(win, host ? host->device : NULL, host ? host->pool : NULL, gw_software)
                     : gw_gpu_open_on(NULL, host ? host->device : NULL);
        if (!v->gpu) {
            fprintf(stderr, "Glasswave Vulkan unavailable: %s\n", SDL_GetError());
        }
    }
    if (!v->gpu && !fallback(v)) {
        gw_close(v);
        return NULL;
    }
    return v;
}
gw_view *gw_project(gw_scene *s, SDL_Window *win, gw_style style, bool reduced, const gw_host *host) {
    return create(s, win, style, reduced, !host || !host->device, host);
}

static gw_view *single(SDL_Window *win, gw_style style, bool reduced, bool software, const gw_host *host) {
    gw_scene *s = gw_scene_open(!win);
    gw_view *v = create(s, win, style, reduced, software, host);
    if (v) {
        s->solo = true;
    }
    gw_scene_close(s);
    return v;
}

gw_view *gw_open(SDL_Window *win, gw_style style, bool reduced, bool software) {
    return single(win, style, reduced, software, NULL);
}
gw_view *gw_open_on(SDL_Window *win, gw_style style, bool reduced, const gw_host *host) {
    return single(win, style, reduced, !host || !host->device, host);
}
const char *gw_driver(const gw_view *v) {
    return v && gw_gpu_ready(v->gpu) ? "vulkan" : "cpu";
}
gw_style gw_current_style(const gw_view *v) {
    return v->style;
}
bool gw_reduced(const gw_view *v) {
    return v->reduced;
}
bool gw_art_waiting(const gw_view *v) {
    return v && v->viewport.visible &&
           (v->retry || gw_art_pending(v->scene->art) || gw_gpu_redraw(v->gpu) ||
            (v->valid && v->shown_art != gw_art_revision(v->scene->art)));
}
bool gw_submitted(const gw_view *v) {
    return v && v->valid;
}
const gw_layout *gw_controls(const gw_view *v) {
    return v->arranging ? &v->layout : &v->published;
}
const gw_input *gw_selection(const gw_view *v) {
    return v->staged && !v->arranging ? &v->prior : &v->input;
}

static void reset_motion(gw_scene *s) {
    gw_viscous_reset(&s->spring);
    if (s->history) {
        gw_timeline_clear(s->history);
    }
}

static void reset_inspection(gw_view *v) {
    gw_viscous_reset(&v->spring);
    memset(v->frozen_bands, 0, sizeof v->frozen_bands);
    v->frozen_pose = (gw_platter_sample){0};
    if (v->scene->solo) {
        reset_motion(v->scene);
    }
}

static void select_style(gw_view *v, gw_style style, bool reduced) {
    if (v->style != style || v->reduced != reduced) {
        gw_cancel_input(v);
        reset_inspection(v);
        v->valid = false;
        v->style = style;
        v->reduced = reduced;
        usp_quality_note_discontinuity(&v->quality);
    }
}
void gw_preserve_parameters(const gw_view *v, const gw_program *p, double values[USP_PARAMS]) {
    if (!p || !values || p->param_count > USP_PARAMS) {
        return;
    }
    const gw_program *old = v ? v->program : NULL;
    bool related = old && !strcmp(old->manifest.id, p->manifest.id);
    for (int k = 0; k < p->param_count; k++) {
        const usp_param *a = p->params + k;
        values[k] = a->value;
        const usp_site *s = p->sites + a->site;
        if (!related || strcmp(s->kind, "knob") || strcmp(a->name, "angle")) {
            continue;
        }
        int index = usp_find_site(old, s->name);
        int j = usp_find_param(old, index, "angle");
        if (j >= 0 && !strcmp(old->sites[index].kind, "knob") && old->params[j].value == a->value) {
            values[k] = v->parameters[j];
        }
    }
}
bool gw_preflight(const gw_view *v, const gw_program *p, usp_error *error) {
    if (!v || !gw_validate(p, NULL, error)) {
        return false;
    }
    if (!v->sampled_ready) {
        return true;
    }
    double values[USP_PARAMS];
    gw_preserve_parameters(v, p, values);
    usp_values checked;
    return usp_evaluate(p, values, v->sampled, &checked, error);
}
static void bind_program(gw_view *v, const gw_program *p) {
    double values[USP_PARAMS];
    gw_preserve_parameters(v, p, values);
    memcpy(v->parameters, values, p->param_count * sizeof *values);
    v->runtime = (usp_evaluation){0};
    if (v->split) {
        v->split->redraw = true;
    }
}
bool gw_adjust(gw_view *v, const char *site, double value) {
    const gw_program *p = v ? v->program : NULL;
    int i = usp_find_site(p, site);
    int j = usp_find_param(p, i, "angle");
    if (j < 0 || strcmp(p->sites[i].kind, "knob") || !isfinite(value) || value < 0 || value > 1) {
        return false;
    }
    v->parameters[j] = value;
    v->layout.adjustments[i] = (float)value;
    if (v->scene->solo && v->valid) {
        v->published.adjustments[i] = (float)value;
    }
    v->edited = true;
    if (v->split) {
        v->split->redraw = true;
    }
    return true;
}
void gw_select(gw_view *v, gw_style style, bool reduced) {
    if (!v || !gw_builtin(style)) {
        return;
    }
    if (v->style != style || !v->program) {
        gw_compare(v, NULL);
        bind_program(v, gw_builtin(style));
        v->program = gw_builtin(style);
        v->legacy = false;
    }
    select_style(v, style, reduced);
}
bool gw_activate(gw_view *v, const gw_program *p, usp_error *err) {
    if (!v) {
        return false;
    }
    const gw_program *next = p ? p : gw_builtin(v->style);
    if (!gw_validate(next, NULL, err)) {
        return false;
    }
    gw_style style = gw_program_style(next);
    if (p && p != gw_builtin(style)) {
        if (!v->owned) {
            v->owned = malloc(sizeof *p);
            if (!v->owned) {
                if (err) {
                    SDL_strlcpy(err->message, "Insufficient memory for this design", sizeof err->message);
                }
                return false;
            }
        }
        bind_program(v, p);
        if (p != v->owned) {
            *v->owned = *p;
        }
        next = v->owned;
    } else {
        bind_program(v, next);
    }
    gw_cancel_input(v);
    select_style(v, style, v->reduced);
    v->program = next;
    v->legacy = false;
    v->edited = true;
    v->fault = (usp_error){0};
    return true;
}
const gw_program *gw_active(const gw_view *v) {
    return v ? v->program : NULL;
}
double gw_time(const gw_view *v) {
    return v ? v->clock : 0;
}
bool gw_motion_history(gw_view *v, bool enabled) {
    if (!v || v->staged) {
        return false;
    }
    if (enabled == v->recording) {
        return true;
    }
    gw_scene *s = v->scene;
    if (enabled && !s->history) {
        s->history = calloc(1, sizeof *s->history);
        if (!s->history) {
            return false;
        }
    }
    v->recording = enabled;
    if (!enabled) {
        reset_inspection(v);
        v->edited = true;
        for (gw_view *other = s->views; other; other = other->next) {
            if (other->recording) {
                return true;
            }
        }
        free(s->history);
        s->history = NULL;
    }
    return true;
}

void gw_set_time(gw_view *v, double seconds) {
    if (v && isfinite(seconds)) {
        gw_freeze(v, true);
        v->clock = fmin(1e9, fmax(0, seconds));
        if (v->scene->solo) {
            v->scene->clock = v->clock;
        }
        gw_timeline *t = v->scene->history;
        if (v->recording && t->count) {
            gw_timeline_restore(t, v->clock, &v->spring);
            memcpy(v->frozen_bands, t->samples[t->selected].bands, sizeof v->frozen_bands);
        }
        v->edited = true;
    }
}

void gw_freeze(gw_view *v, bool freeze) {
    if (!v || v->frozen == freeze) {
        return;
    }
    if (v->input.held >= 0 || v->platter.held || usp_gesture_needs_frame(&v->platter.gesture)) {
        gw_cancel_input(v);
    }
    if (freeze) {
        if (v->valid && v->style == GW_GROOVE) {
            const float *pose = v->last.params[120];
            v->frozen_pose = (gw_platter_sample){.angle = pose[0], .velocity = pose[1], .lift = pose[2]};
        }
    } else if (v->recording) {
        reset_inspection(v);
        v->edited = true;
    }
    v->frozen = freeze;
}
bool gw_frozen(const gw_view *v) {
    return v && v->frozen;
}
const usp_values *gw_evaluated(const gw_view *v) {
    return v && (v->arranging || (v->valid && !v->edited)) && !v->fault.message[0] ? &v->runtime.values : NULL;
}
const usp_error *gw_fault(const gw_view *v) {
    return v && v->fault.message[0] ? &v->fault : NULL;
}
bool gw_last_snapshot(const gw_view *v, gw_snapshot *out) {
    if (!v || !out || !v->valid || v->shown_art != gw_art_revision(v->scene->art) || v->edited || v->fault.message[0]) {
        return false;
    }
    *out = (gw_snapshot){&v->last,
                         gw_art_pixels(v->scene->art),
                         gw_labels_pixels(v->labels),
                         gw_art_revision(v->scene->art),
                         gw_labels_revision(v->labels),
                         v->clock,
                         gw_gpu_ready(v->gpu) ? gw_gpu_device(v->gpu) : NULL};
    return true;
}
void gw_timing(gw_view *v, double refresh_hz, bool active) {
    if (!v) {
        return;
    }
    if (active != v->active) {
        usp_quality_note_discontinuity(&v->quality);
    }
    v->active = active;
    v->refresh_hz = isfinite(refresh_hz) && refresh_hz >= 20 && refresh_hz <= 1000 ? refresh_hz : 60;
}
void gw_quality(gw_view *v, float scale) {
    if (!v || !(scale == 0 || scale == .5f || scale == .75f || scale == 1.f)) {
        return;
    }
    v->requested_scale = scale;
    usp_quality_set_forced(&v->quality, scale != 0,
                           scale == .5f    ? USP_QUALITY_HALF
                           : scale == .75f ? USP_QUALITY_THREE_QUARTER
                                           : USP_QUALITY_FULL);
}
float gw_current_scale(const gw_view *v) {
    return v && gw_gpu_ready(v->gpu) ? v->optical_scale : 1.f;
}
static void resolution(gw_view *v, const gw_frame *f, int w, double time, gw_evaluation e) {
    usp_quality_tier low = w < 1140 ? USP_QUALITY_THREE_QUARTER : USP_QUALITY_HALF;
    int policy = (int)roundf(gw_scalar(e, "scene", "quality", 0));
    if (policy == 2 && low < USP_QUALITY_THREE_QUARTER) {
        low = USP_QUALITY_THREE_QUARTER;
    }
    usp_quality_tier high = policy == 3 ? USP_QUALITY_HALF : policy == 2 ? USP_QUALITY_THREE_QUARTER : USP_QUALITY_FULL;
    if (policy == 1) {
        low = USP_QUALITY_FULL;
    }
    if (low > high) {
        low = high;
    }
    usp_quality_set_bounds(&v->quality, low, high);
    usp_quality_scene scene = {.refresh_hz = v->refresh_hz,
                               .dirty = true,
                               .ambient = !v->frozen,
                               .playing = f->playing,
                               .reduced_motion = v->reduced};
    usp_quality_decision d = usp_quality_plan(&v->quality, time, &scene);
    if (d.optical_scale != v->optical_scale && gw_gpu_set_scale(v->gpu, d.optical_scale)) {
        v->optical_scale = d.optical_scale;
    }
}
static void record_timing(gw_view *v, double start) {
    if (!v->active || !v->window) {
        return;
    }
    double now = SDL_GetTicksNS() * 1e-6;
    usp_quality_sample s = {.timestamp_ms = now, .work_ms = now - start, .timing = USP_QUALITY_TIMING_SUBMIT};
    if (v->overlay_visible || v->frozen) {
        s.flags = USP_QUALITY_SAMPLE_STALL;
    }
    usp_quality_record(&v->quality, &s);
}
static double interaction_time(const gw_view *v) {
    return v->window ? SDL_GetTicksNS() * 1e-9 : v->scene->tick.now_sec;
}
static double event_time(const gw_view *v, const SDL_Event *e) {
    double now = interaction_time(v);
    if (!v->window || !e->common.timestamp) {
        return now;
    }
    return fmin(now, fmax(v->platter.stamp, e->common.timestamp * 1e-9));
}
bool gw_animating(const gw_view *v) {
    return v && v->viewport.visible && !v->frozen &&
           (gw_carousel_moving(&v->carousel) || (v->style == GW_GROOVE && gw_platter_needs_frame(&v->platter)));
}
static bool same_subject(const gw_frame *a, const gw_frame *b) {
    return a->epoch == b->epoch && a->connected == b->connected && !!a->count == !!b->count &&
           (!a->count || !strncmp(a->tracks[0].id, b->tracks[0].id, sizeof a->tracks[0].id));
}

static bool same_targets(const gw_frame *a, const gw_frame *b) {
    if (!same_subject(a, b) || a->revision != b->revision || a->count != b->count || a->can_seek != b->can_seek ||
        (a->can_seek && a->duration != b->duration) || a->can_volume != b->can_volume || a->can_move != b->can_move ||
        a->can_like != b->can_like || a->no_repeat != b->no_repeat || a->no_shuffle != b->no_shuffle ||
        a->can_start != b->can_start) {
        return false;
    }
    for (int i = 1; i < a->count; ++i) {
        if (strncmp(a->tracks[i].id, b->tracks[i].id, sizeof a->tracks[i].id)) {
            return false;
        }
    }
    return true;
}

static bool interacting(const gw_view *v) {
    return v->input.held >= 0 || v->platter.held || usp_gesture_needs_frame(&v->platter.gesture);
}

bool gw_advance(gw_view *v, const gw_frame *f, gw_intent *out) {
    if (!out) {
        return false;
    }
    *out = (gw_intent){0};
    if (!v || !v->valid || v->frozen || v->style != GW_GROOVE) {
        return false;
    }
    if (!v->scene->solo && !f) {
        f = &v->scene->frame;
    }
    if (!f || !same_targets(f, &v->shown)) {
        gw_cancel_input(v);
        return false;
    }
    gw_platter_step(&v->platter, &v->layout, f, interaction_time(v), v->reduced, out);
    capture(v);
    return out->action != GW_NONE;
}
bool gw_event(gw_view *v, const gw_frame *f, const SDL_Event *e, gw_intent *out) {
    if (!v || !e || !out || (!f && v->scene->solo)) {
        return false;
    }
    *out = (gw_intent){0};
    if (!v->valid || v->staged) {
        if (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat && (e->key.key == SDLK_F11 || e->key.key == SDLK_ESCAPE)) {
            out->action = GW_EXIT;
            return true;
        }
        return false;
    }
    if (!v->scene->solo) {
        if (f && !same_targets(f, &v->shown)) {
            gw_cancel_input(v);
            return false;
        }
        f = &v->shown;
    }
    if (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN || e->type == SDL_EVENT_FINGER_DOWN) {
        for (gw_view *other = v->scene->views; other; other = other->next) {
            if (other != v && interacting(other)) {
                return false;
            }
        }
    }
    /* Repeats belong to the surface that handled the initial key press.
       Modal tools consume keys directly and cancel the view on entry. */
    if (e->type == SDL_EVENT_KEY_DOWN) {
        if (e->key.repeat && e->key.key != v->repeat_key) {
            return false;
        }
        if (!e->key.repeat) {
            v->repeat_key = e->key.key;
        }
    } else if ((e->type == SDL_EVENT_KEY_UP && e->key.key == v->repeat_key) || e->type == SDL_EVENT_WINDOW_FOCUS_LOST ||
               e->type == SDL_EVENT_WINDOW_HIDDEN || e->type == SDL_EVENT_WINDOW_MINIMIZED) {
        v->repeat_key = 0;
    }
    float sx = 1, sy = 1;
    if (!v->window) {
        sx = sy = v->viewport.scale;
    } else {
        int w = 0, h = 0;
        if (SDL_GetWindowSize(v->window, &w, &h) && w > 0 && h > 0) {
            sx = v->layout.width / w;
            sy = v->layout.height / h;
        }
    }
    if (v->style == GW_GROOVE && v->valid && !v->frozen && v->input.held < 0 &&
        gw_platter_event(&v->platter, &v->layout, f, e, sx, sy, event_time(v, e), v->reduced, out)) {
        v->input.hover = -1;
        capture(v);
        return true;
    }
    const float *state = v->last.params[GW_STATE];
    gw_slider_positions sliders = {.progress = state[0], .volume = state[1]};
    if (e->type == SDL_EVENT_MOUSE_WHEEL && v->valid && v->layout.carousel && !v->frozen && v->input.held < 0 &&
        !gw_platter_captured(&v->platter)) {
        int index = gw_input_pick(&v->layout, sliders, e->wheel.mouse_x * sx, e->wheel.mouse_y * sy);
        if ((index < 0 || v->layout.control[index].action != GW_ADJUST) &&
            gw_carousel_wheel(&v->carousel, &v->layout, f, e, sx, sy)) {
            v->input.keyboard = false;
            v->input.hover = -1;
            return true;
        }
    }
    bool changed = gw_input_event_at(&v->input, &v->layout, f, sliders, e, sx, sy, out);
    if (out && out->action == GW_ADJUST) {
        if ((unsigned)out->slot < v->program->site_count) {
            gw_adjust(v, v->program->sites[out->slot].name, out->value);
        }
        *out = (gw_intent){0};
    }
    if ((v->input.held >= 0 && v->input.held_action == GW_TOGGLE && e->type == SDL_EVENT_MOUSE_BUTTON_DOWN) ||
        (out && out->action == GW_TOGGLE && e->type == SDL_EVENT_KEY_DOWN)) {
        v->hit = true;
    }
    capture(v);
    return changed;
}
void gw_cancel_input(gw_view *v) {
    v->repeat_key = 0;
    v->platter = (gw_platter){0};
    bool repeating = v->input.adjustment_repeat;
    gw_input_reset(&v->input);
    v->input.adjustment_repeat = repeating;
    capture(v);
    v->hover = v->press = v->push = 0;
    v->hit = false;
    v->impulse = 100;
}
void gw_tune(gw_view *v, const gw_material *m, bool frozen) {
    v->legacy = m != NULL;
    v->material = m ? *m : GW_DEFAULT_MATERIAL;
    gw_freeze(v, frozen);
}
void gw_overlay(gw_view *v, const uint8_t *rgba, int w, int h, uint64_t revision) {
    v->overlay = rgba;
    v->ow = w;
    v->oh = h;
    v->next_overlay = revision;
}
static void destroy_split(comparison *s) {
    if (!s) {
        return;
    }
    gw_labels_close(s->labels);
    gw_gpu_close(s->gpu);
    free(s->scratch);
    free(s->surface);
    free(s->atlas);
    free(s);
}

bool gw_comparing(const gw_view *v) {
    return v && v->split;
}
bool gw_compare(gw_view *v, const gw_program *before) {
    if (!v) {
        return false;
    }
    if (!before) {
        if (v->split) {
            gw_freeze(v, v->split->was_frozen);
            destroy_split(v->split);
            v->split = NULL;
            v->last_label = UINT64_MAX;
        }
        return true;
    }
    if (!gw_validate(before, NULL, NULL) || gw_program_style(before) != v->style) {
        return false;
    }
    comparison *s = calloc(1, sizeof *s);
    if (!s) {
        return false;
    }
    s->before = *before;
    s->atlas = malloc(GW_ART_W * GW_ART_H * 4);
    s->labels = gw_labels_open();
    if (gw_gpu_ready(v->gpu)) {
        s->gpu = gw_gpu_open_replay(v->gpu);
    }
    if (!s->atlas || !s->labels || (gw_gpu_ready(v->gpu) && !s->gpu)) {
        destroy_split(s);
        return false;
    }
    s->was_frozen = v->split ? v->split->was_frozen : v->frozen;
    destroy_split(v->split);
    v->split = s;
    gw_cancel_input(v);
    gw_freeze(v, true);
    return true;
}

void gw_compare_area(gw_view *v, gw_box area) {
    if (v && v->split) {
        v->split->area = area;
    }
}

static float clamp_focus(float v, float lo, float hi, float fallback) {
    return isfinite(v) ? fminf(hi, fmaxf(lo, v)) : fallback;
}

static bool effective_focus(const gw_view *v, gw_focus_hints *out) {
    if (!v || !out || v->style != GW_GLASS || v->viewport.placement == GW_INSET || v->viewport.placement == GW_DOCK) {
        return false;
    }
    float ft = clamp_focus(v->focus.focus_t, 0.0f, 1.0f, 0.0f);
    if (v->reduced) {
        ft = ft >= 0.5f ? 1.0f : 0.0f;
    }
    if (ft <= 0.0f) {
        return false;
    }
    *out = v->focus;
    out->focus_t = ft;
    return true;
}

void gw_set_focus(gw_view *view, const gw_focus_hints *hints) {
    if (!view) {
        return;
    }
    gw_focus_hints next = {
        .focus_t = 0.0f,
        .focal_u = 0.5f,
        .focal_v = 0.42f,
        .horizon_y = 0.52f,
        .chroma_sat = 0.5f,
        .abstract_fallback = false,
    };
    if (hints) {
        next.focus_t = clamp_focus(hints->focus_t, 0.0f, 1.0f, 0.0f);
        next.focal_u = clamp_focus(hints->focal_u, 0.0f, 1.0f, 0.5f);
        next.focal_v = clamp_focus(hints->focal_v, 0.0f, 1.0f, 0.42f);
        next.horizon_y = clamp_focus(hints->horizon_y, 0.15f, 0.80f, 0.52f);
        next.chroma_sat = clamp_focus(hints->chroma_sat, 0.0f, 1.0f, 0.5f);
        next.abstract_fallback = hints->abstract_fallback;
    }
    if (memcmp(&view->focus, &next, sizeof next) != 0) {
        view->focus = next;
        view->edited = true;
        if (view->split) {
            view->split->redraw = true;
        }
    }
}

void gw_set_optical_tuning(gw_view *view, const gw_optical_tuning *tuning) {
    if (!view) {
        return;
    }
    gw_optical_tuning next = {
        .caustic_gain = 1.0f,
        .caustic_sharpness = 1.0f,
        .water_amp = 1.0f,
        .obsidian_contrast = 1.0f,
        .env_exposure = 1.0f,
        .taper_override = -1.0f,
    };
    if (tuning) {
        next.caustic_gain = clamp_focus(tuning->caustic_gain, 0.0f, 2.0f, 1.0f);
        next.caustic_sharpness = clamp_focus(tuning->caustic_sharpness, 0.5f, 2.0f, 1.0f);
        next.water_amp = clamp_focus(tuning->water_amp, 0.0f, 2.0f, 1.0f);
        next.obsidian_contrast = clamp_focus(tuning->obsidian_contrast, 0.5f, 2.0f, 1.0f);
        next.env_exposure = clamp_focus(tuning->env_exposure, 0.25f, 2.0f, 1.0f);
        next.taper_override = isfinite(tuning->taper_override) && tuning->taper_override >= 0.0f
                                  ? clamp_focus(tuning->taper_override, 0.0f, 1.0f, -1.0f)
                                  : -1.0f;
    }
    if (memcmp(&view->optical, &next, sizeof next) != 0) {
        view->optical = next;
        view->edited = true;
        if (view->split) {
            view->split->redraw = true;
        }
    }
}

bool gw_get_optical_tuning(const gw_view *view, gw_optical_tuning *out) {
    if (!view || !out) {
        return false;
    }
    *out = view->optical;
    return true;
}

bool gw_read_timings(const gw_view *view, gw_frame_timings *out) {
    if (!view || !out) {
        return false;
    }
    memset(out, 0, sizeof *out);
    if (!view->gpu) {
        return true;
    }
    gw_gpu_stats st = {0};
    if (!gw_gpu_read_stats(view->gpu, &st)) {
        return false;
    }
    out->draws = st.draws;
    out->aot_bakes = st.aot_bakes;
    out->art_bakes = st.art_bakes;
    out->caustic_passes = st.caustic_passes;
    out->last_aot_bake_ms = st.last_aot_bake_ms;
    out->last_art_bake_ms = st.last_art_bake_ms;
    out->last_caustic_ms = st.last_caustic_ms;
    out->last_draw_ms = st.last_draw_ms;
    return true;
}

static bool split_frame(const gw_view *v, const gw_program *p, int w, int h) {
    comparison *s = v->split;
    gw_layout l;
    gw_input input;
    gw_input_reset(&input);
    gw_layout_build(&l, &s->frame, w, h, v->style, v->reduced);
    usp_evaluation plan = {0};
    if (!gw_update_values(p, &l, &s->frame, &input, v->clock, v->reduced, &s->palette, &plan,
                          p == v->program ? v->parameters : NULL, NULL)) {
        return false;
    }
    gw_evaluation e = {p, &plan.values};
    gw_arrange(&l, e);
    gw_carousel c = s->carousel;
    gw_carousel_apply(&c, &l, &s->frame, &input, 0, v->reduced);
    gw_focus_hints eff_focus;
    bool has_focus = effective_focus(v, &eff_focus);
    float prog = s->frame.duration > 0 ? (float)fmax(0., fmin(1., s->frame.elapsed / s->frame.duration)) : 0.0f;
    if (has_focus) {
        gw_layout_apply_focus(&l, &s->frame, v->style, &eff_focus, prog);
    }
    gw_uniforms u;
    gw_uniform_frame(&u, &l, &s->frame, &input, v->style, v->reduced, v->clock, &s->spring, e, NULL);
    if (has_focus) {
        gw_apply_focus_uniforms(&u, &l, &s->frame, &eff_focus, prog, false);
    }
    if (l.carousel) {
        gw_carousel_uniforms(&c, &u);
    }
    if (v->style == GW_GROOVE) {
        u.params[120][0] = s->angle;
        u.params[120][1] = s->velocity;
        u.params[120][2] = s->lift;
    }
    if (!gw_labels_draw(s->labels, &l, &s->frame, &input, v->style, v->reduced)) {
        return false;
    }
    const uint8_t *labels = gw_labels_pixels(s->labels);
    if (!s->gpu) {
        return gw_software(w, h, &u, labels, s->atlas, s->scratch);
    }
    return gw_gpu_set_scale(s->gpu, gw_current_scale(v)) &&
           gw_gpu_draw(s->gpu, w, h, &u, labels, gw_labels_revision(s->labels), s->atlas, 1, s->scratch);
}

static bool render_comparison(gw_view *v, const gw_frame *f, int w, int h) {
    comparison *s = v->split;
    if (!s) {
        return true;
    }
    if (!s->ready) {
        s->frame = *f;
        for (int i = 0; i < GW_TRACKS; i++) {
            s->frame.tracks[i].rgba = NULL;
        }
        memcpy(s->atlas, gw_art_pixels(v->scene->art), GW_ART_W * GW_ART_H * 4);
        s->spring = v->spring;
        s->carousel = v->carousel;
        s->palette = v->scene->palette;
        s->angle = v->last.params[120][0];
        s->velocity = v->last.params[120][1];
        s->lift = v->last.params[120][2];
        s->ready = true;
    }
    gw_box r = s->area;
    if (!(r.x >= 0 && r.y >= 0 && r.w >= 4 && r.h >= 2 && r.x + r.w <= w + 1 && r.y + r.h <= h + 1)) {
        r = (gw_box){0, 0, w, h};
    }
    bool refresh = s->w != w || s->h != h || memcmp(&s->displayed, &r, sizeof r) != 0;
    if (!refresh && !s->redraw) {
        return true;
    }
    int gap = (int)fmax(1, round(r.w * .009));
    double fit = fmin((.5 * r.w - gap) / w, (double)r.h / h);
    int pw = (int)fmax(1, floor(fit * w)), ph = (int)fmax(1, floor(fit * h));
    if (refresh) {
        if (w > 33554432 / h) {
            return false;
        }
        free(s->surface);
        free(s->scratch);
        s->surface = malloc((size_t)w * h * 4);
        s->scratch = malloc((size_t)pw * ph * 4);
        if (!s->surface || !s->scratch) {
            return false;
        }
        for (int i = 0; i < w * h; i++) {
            memcpy(s->surface + 4 * i, "\x0b\x0d\x11\xff", 4);
        }
    }
    for (int side = refresh ? 0 : 1; side < 2; side++) {
        int x = (int)(r.x + (.25 + .5 * side) * r.w - .5 * pw);
        int y = (int)(r.y + .5 * r.h - .5 * ph);
        const gw_program *p = side == 0 ? &s->before : v->program;
        if (!split_frame(v, p, pw, ph) || x < 0 || y < 0 || x + pw > w || y + ph > h) {
            return false;
        }
        for (int row = 0; row < ph; row++) {
            memcpy(s->surface + ((size_t)(row + y) * w + x) * 4, s->scratch + (size_t)row * pw * 4, (size_t)pw * 4);
        }
    }
    s->w = w;
    s->h = h;
    s->displayed = r;
    s->redraw = false;
    v->last_label = UINT64_MAX;
    return true;
}

static const uint8_t *compose(gw_view *v, int w, int h, const SDL_Rect **dirty) {
    const uint8_t *base = v->split ? v->split->surface : gw_labels_pixels(v->labels);
    const uint8_t *ui = v->overlay;
    v->overlay = NULL;
    uint64_t label = gw_labels_revision(v->labels);
    bool active = ui && v->ow == w && v->oh == h;
    bool changed = v->overlay_visible != active || (active && v->last_overlay != v->next_overlay);
    *dirty = changed || active || v->split ? NULL : gw_labels_dirty(v->labels);
    if (changed || v->last_label != label) {
        if (active) {
            size_t count = (size_t)w * h * 4;
            if (v->capacity < count) {
                uint8_t *image = realloc(v->combined, count);
                if (!image) {
                    return NULL;
                }
                v->combined = image;
                v->capacity = count;
            }
            memcpy(v->combined, base, count);
            for (size_t i = 0; i < count; i += 4) {
                unsigned inv = 255 - ui[i + 3];
                if (inv == 255) {
                    continue;
                }
                for (int j = 0; j < 4; ++j) {
                    unsigned c = ui[i + j] + (base[i + j] * inv + 127) / 255;
                    v->combined[i + j] = (uint8_t)(c > 255 ? 255 : c);
                }
            }
        }
        v->overlay_visible = active;
        v->last_overlay = v->next_overlay;
        v->last_label = label;
        ++v->upload;
    }
    return active ? v->combined : base;
}

bool gw_capture(gw_view *v, uint8_t *rgba, int w, int h) {
    if (!v || !rgba || !v->valid || v->shown_art != gw_art_revision(v->scene->art) || v->edited ||
        v->layout.width != w || v->layout.height != h) {
        return false;
    }
    const uint8_t *base = gw_labels_pixels(v->labels), *art = gw_art_pixels(v->scene->art);
    return v->gpu ? gw_gpu_capture(v->gpu, w, h, &v->last, base, art, rgba)
                  : gw_software(w, h, &v->last, base, art, rgba);
}

static float ease(float value, float target, double step, float rate) {
    return target + (value - target) * (float)exp(-rate * step);
}
static void gestures(gw_view *v, gw_uniforms *u, double dt) {
    const gw_layout *l = &v->layout;
    const gw_input *i = &v->input;
    const gw_control *hot =
        i->hover >= 0 && i->hover < l->n && l->control[i->hover].enabled ? &l->control[i->hover] : NULL;
    const gw_control *held = i->held >= 0 && i->held < l->n ? &l->control[i->held] : NULL;
    if (v->hit) {
        v->impulse = 0;
        v->push = .68f;
        v->hit = false;
    }
    if (!v->frozen) {
        v->impulse = fminf(100.f, v->impulse + (float)dt);
    }
    float target = held && held->action == GW_TOGGLE;
    v->hover = v->reduced ? !!hot : ease(v->hover, !!hot, dt, 24);
    v->press = v->reduced ? !!held : ease(v->press, !!held, dt, 35);
    v->push = v->reduced ? target : ease(v->push, target, dt, target ? 46 : 15);
    u->params[GW_POINTER][0] = i->x;
    u->params[GW_POINTER][1] = i->y;
    u->params[GW_POINTER][2] = hot ? hot->action : GW_NONE;
    u->params[GW_POINTER][3] = held ? held->action : GW_NONE;
    u->params[GW_CONTACT][0] = v->hover;
    u->params[GW_CONTACT][1] = v->press;
    u->params[GW_CONTACT][2] = v->push;
    u->params[GW_CONTACT][3] = v->reduced ? 100 : v->impulse;
    u->params[GW_SLOTS][0] = hot ? hot->slot : -1;
    u->params[GW_SLOTS][1] = held ? held->slot : -1;
    for (int j = 0; j < (int)u->params[140][1]; j++) {
        float *q = u->params[150 + 2 * j];
        q[1] = hot && hot->action == GW_ADJUST && q[3] == hot->slot ? v->hover : 0;
        q[2] = held && held->action == GW_ADJUST && q[3] == held->slot ? v->press : 0;
    }
}
// Authored sites remain stable across resizes. A repeated card follows its
// occurrence through reordering and disappears when that occurrence leaves.
static uint64_t card_id(const char *key) {
    uint64_t id = 14695981039346656037ULL;
    while (*key) {
        id = (id ^ (uint8_t)*key++) * 1099511628211ULL;
    }
    return id | (1ULL << 63);
}
static uint64_t custom_id(const char *name) {
    return (card_id(name) & ((UINT64_C(1) << 62) - 1)) | (UINT64_C(1) << 62);
}
static bool custom_target(const gw_view *v, uint64_t id, float x, float y, gw_target *out) {
    const gw_uniforms *u = &v->last;
    /* Knob coordinates are resolved by the same picker as pointer input. */
    for (int type = id ? 1 : 0; type >= 0; type--) {
        for (int i = (int)u->params[140][type] - 1; i >= 0; i--) {
            int row = (type ? 149 : 141) + 2 * i;
            const float *q = u->params[row];
            int site = (int)u->params[row + 1][3];
            if ((unsigned)site >= v->program->site_count) {
                continue;
            }
            const char *name = v->program->sites[site].name;
            uint64_t tag = custom_id(name);
            float r = q[2] * .5f;
            if (id ? id != tag : hypotf(x - q[0], y - q[1]) > r) {
                continue;
            }
            *out = (gw_target){tag, type ? GW_BEAD : GW_CRYSTAL, {q[0] - r, q[1] - r, q[2], q[2]}, ""};
            SDL_strlcpy(out->label, name, sizeof out->label);
            return true;
        }
    }
    return false;
}
static bool locate(const gw_view *v, uint64_t id, float x, float y, gw_target *out) {
    if (!v || !out || (!v->valid && !v->arranging)) {
        return false;
    }
    const gw_layout *l = &v->layout;
    if (!id) {
        const float *state = v->last.params[GW_STATE];
        gw_slider_positions sliders = {.progress = state[0], .volume = state[1]};
        int index = gw_input_pick(l, sliders, x, y);
        if (index >= 0) {
            const gw_control *c = &l->control[index];
            if (c->action == GW_ADJUST) {
                id = custom_id(l->adjustment_ids[c->slot]);
            } else if (c->action == GW_PLAY) {
                id = v->cards[c->slot - 1];
            } else {
                id = c->action;
            }
        }
    }
    if (custom_target(v, id, x, y, out)) {
        return true;
    }
    gw_target list[GW_MAX_CONTROLS + 12];
    int n = 0;
    if (v->style == GW_GLASS) {
        float lx = v->last.params[GW_LENS][0];
        float ly = l->focus_t > 0.0f ? v->last.params[GW_LENS][1] : l->line;
        float r = l->focus_t > 0.0f ? v->last.params[GW_LENS][2] : l->radius;
        if (id || hypotf(x - lx, y - ly) <= r) {
            list[n++] = (gw_target){100, GW_CRYSTAL, {lx - r, ly - r, r * 2, r * 2}, "Seek crystal"};
        }
    }
    for (int j = 0; j < l->n; j++) {
        const gw_control *c = l->control + j;
        if (c->action == GW_ADJUST) {
            continue;
        }
        if (c->action == GW_SEEK && v->style == GW_GLASS) {
            continue;
        }
        gw_target t = {(uint64_t)c->action, GW_BUTTON, c->rect, ""};
        const char *label = c->name;
        if (c->action == GW_PLAY) {
            t.id = v->cards[c->slot - 1];
            if (!t.id) {
                continue;
            }
            t.kind = GW_COVER;
            label = "Queue sleeve";
        } else if (c->action == GW_TOGGLE) {
            t.kind = GW_ORB;
            label = "Play orb";
        } else if (c->action == GW_VOLUME) {
            t.kind = GW_BEAD;
            label = "Volume bead";
        }
        SDL_strlcpy(t.label, label, sizeof t.label);
        list[n++] = t;
    }
    if (v->style == GW_GROOVE) {
        list[n++] = (gw_target){101, GW_COVER, l->artwork, "Turntable"};
    } else if (id == 101 || l->focus_t <= 0.5f) {
        list[n++] = (gw_target){101, GW_COVER, l->artwork, "Current sleeve"};
    }
    if (v->style == GW_AURORA) {
        float r = .705f * l->artwork.w * v->last.params[134][2];
        float cx = l->artwork.x + .5f * l->artwork.w, cy = l->artwork.y + .5f * l->artwork.h;
        if (id || fabsf(hypotf(x - cx, y - cy) - r) < 8 * l->scale) {
            list[n++] = (gw_target){107, GW_WAVE, {cx - r, cy - r, 2 * r, 2 * r}, "Orbit"};
        }
    }
    list[n++] = (gw_target){102, GW_LABEL, l->hero, "Title"};
    list[n++] = (gw_target){103, GW_LABEL, l->byline, "Byline"};
    if (v->style == GW_GLASS) {
        float ground = l->track.y - .185f * l->wave.h;
        list[n++] = (gw_target){104, GW_WATER, {0, ground, l->width, l->footer.y - ground}, "Water"};
        list[n++] = (gw_target){105, GW_WAVE, l->wave, "Glass fins"};
    }
    if (v->style == GW_GLASS) {
        gw_box rail = l->track;
        rail.y -= 9 * l->scale;
        rail.h += 18 * l->scale;
        if (id == GW_SEEK || (!id && y >= rail.y && y < rail.y + rail.h && x >= rail.x && x < rail.x + rail.w)) {
            *out = (gw_target){GW_SEEK, GW_BUTTON, rail, "Timeline"};
            return true;
        }
    }
    if (id == 108) {
        list[n++] = (gw_target){108, GW_BACKGROUND, {0, 0, l->width, l->height}, "Scene"};
    }
    list[n++] = (gw_target){106, GW_BACKGROUND, {0, 0, l->width, l->height}, "Backdrop"};
    for (int j = 0; j < n; j++) {
        gw_box b = list[j].box;
        if (!id && list[j].id == 101 && l->cover_turn != 0) {
            float a = l->cover_turn * (float)(SDL_PI_D / 180.), dx = x - b.x - b.w * .5f, dy = y - b.y - b.h * .5f;
            if (fabsf(dx * cosf(a) + dy * sinf(a)) > b.w * .5f || fabsf(dy * cosf(a) - dx * sinf(a)) > b.h * .5f) {
                continue;
            }
            *out = list[j];
            return true;
        }
        if (id ? list[j].id == id : (x >= b.x && y >= b.y && x < b.x + b.w && y < b.y + b.h)) {
            *out = list[j];
            return true;
        }
    }
    return false;
}
bool gw_pick(const gw_view *v, float x, float y, gw_target *out) {
    return v && x >= 0 && y >= 0 && x < v->layout.width && y < v->layout.height && locate(v, 0, x, y, out);
}
bool gw_resolve(const gw_view *v, uint64_t id, gw_target *out) {
    return id && locate(v, id, 0, 0, out);
}

static const struct {
    uint64_t id;
    const char *site;
} sites[] = {{100, "lens"},
             {101, "cover"},
             {102, "title"},
             {103, "byline"},
             {104, "water"},
             {105, "wave"},
             {106, "backdrop"},
             {107, "orbit"},
             {108, "scene"},
             {GW_VOLUME, "volume"},
             {GW_TOGGLE, "play"},
             {GW_SEEK, "timeline"},
             {GW_PREVIOUS, "transport"}};
const char *gw_target_site(const gw_target *t) {
    if (!t) {
        return NULL;
    }
    if (t->id >> 63) {
        return "queue";
    }
    if (t->id >> 62) {
        return t->label;
    }
    for (size_t i = 0; i < sizeof sites / sizeof *sites; i++) {
        if (sites[i].id == t->id) {
            return sites[i].site;
        }
    }
    if (t->id == GW_REPEAT || t->id == GW_FORWARD || t->id == GW_SHUFFLE) {
        return "transport";
    }
    if (t->id == GW_QUEUE) {
        return "queue";
    }
    return "scene";
}
bool gw_site_target(const gw_view *v, const char *site, gw_target *out) {
    if (!v || !site || !out) {
        return false;
    }
    if (gw_resolve(v, custom_id(site), out)) {
        return true;
    }
    if (!strcmp(site, "queue")) {
        if (v->layout.visible && v->cards[0] && gw_resolve(v, v->cards[0], out)) {
            return true;
        }
        return gw_resolve(v, GW_QUEUE, out);
    }
    for (size_t i = 0; i < sizeof sites / sizeof *sites; i++) {
        if (!strcmp(site, sites[i].site)) {
            return gw_resolve(v, sites[i].id, out);
        }
    }
    return false;
}

static bool software_draw(const uint8_t *pixels, gw_view *v, int w, int h, const gw_uniforms *scene, uint8_t *out) {
    if (!out && (v->w != w || v->h != h)) {
        uint8_t *soft = realloc(v->soft, (size_t)w * h * 4);
        if (!soft) {
            return false;
        }
        v->soft = soft;
        if (v->stream) {
            SDL_DestroyTexture(v->stream);
        }
        v->stream = NULL;
        v->w = w;
        v->h = h;
    }
    if (!out) {
        out = v->soft;
    }
    if (!gw_software(w, h, scene, pixels, gw_art_pixels(v->scene->art), out)) {
        return false;
    }
    if (!v->window) {
        return true;
    }
    if (!v->stream) {
        v->stream = SDL_CreateTexture(v->renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, w, h);
        if (!v->stream) {
            return false;
        }
    }
    return SDL_UpdateTexture(v->stream, NULL, out, w * 4) && SDL_RenderTexture(v->renderer, v->stream, NULL, NULL) &&
           SDL_RenderPresent(v->renderer);
}
static bool eligible(const gw_view *v) {
    return v->viewport.visible && !v->viewport.suppress_analysis && !v->frozen && !v->reduced && v->style != GW_SLEEVE;
}

bool gw_scene_demand(const gw_scene *s) {
    if (!s || !s->frame.connected || !s->frame.count || !s->frame.playing) {
        return false;
    }
    for (const gw_view *v = s->views; v; v = v->next) {
        if (eligible(v)) {
            return true;
        }
    }
    return false;
}

bool gw_scene_rates(gw_scene *s, double motion, double rpm) {
    if (!s || !(motion >= 0 && motion <= 2 && rpm >= 8 && rpm <= 78)) {
        return false;
    }
    s->speed = motion;
    s->rpm = rpm;
    return true;
}

bool gw_scene_wave(gw_scene *s, double spread) {
    if (!s || !(spread >= 0 && spread <= 2)) {
        return false;
    }
    s->spread = spread;
    return true;
}

bool gw_scene_sample(const gw_scene *s, gw_sample *out) {
    if (!s || !out || !s->initialized) {
        return false;
    }
    *out = (gw_sample){
        .tick = s->tick,
        .frame = &s->frame,
        .wave = &s->spring,
        .palette = &s->palette,
        .solver_steps = s->solver_steps,
        .art_revision = gw_art_revision(s->art),
        .history_count = s->history ? s->history->count : 0,
        .clock = s->clock,
        .angle = s->pose.angle,
        .velocity = s->pose.velocity,
        .lift = s->pose.lift,
    };
    return true;
}

static void compute_art_meta(const uint8_t *atlas, float out[4]) {
    if (!atlas) {
        out[0] = 0.18f;
        out[1] = 0.5f;
        out[2] = 0.42f;
        out[3] = 0.0f;
        return;
    }
    double sum_l = 0.0, sum_w = 0.0, wx = 0.0, wy = 0.0;
    int bright_px = 0, total = 0;
    const int step = GW_ART_SIDE / 16 > 0 ? GW_ART_SIDE / 16 : 1;
    for (int y = step / 2; y < GW_ART_SIDE; y += step) {
        float v = ((float)y + 0.5f) / (float)GW_ART_SIDE;
        for (int x = step / 2; x < GW_ART_SIDE; x += step) {
            float u = ((float)x + 0.5f) / (float)GW_ART_SIDE;
            const uint8_t *px = atlas + ((size_t)y * (size_t)GW_ART_W + (size_t)x) * 4u;
            float r = (float)px[0] / 255.0f;
            float g = (float)px[1] / 255.0f;
            float b = (float)px[2] / 255.0f;
            float lr = r * r, lg = g * g, lb = b * b;
            float lum = 0.2126f * lr + 0.7152f * lg + 0.0722f * lb;
            float mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b));
            float sat = mx > 1e-4f ? (mx - mn) / mx : 0.0f;
            sum_l += lum;
            if (lum > 0.36f) {
                ++bright_px;
            }
            /* Weight focal hotspot toward luminous saturated features near upper-center. */
            float w = (0.04f + lum * (0.65f + 1.35f * sat)) * (1.15f - 0.35f * fabsf(v - 0.38f));
            wx += (double)u * (double)w;
            wy += (double)v * (double)w;
            sum_w += (double)w;
            ++total;
        }
    }
    float mean_l = total > 0 ? (float)(sum_l / (double)total) : 0.18f;
    float bright_frac = total > 0 ? (float)bright_px / (float)total : 0.0f;
    out[0] = clamp_focus(mean_l, 0.0f, 1.0f, 0.18f);
    out[1] = sum_w > 1e-6 ? clamp_focus((float)(wx / sum_w), 0.15f, 0.85f, 0.5f) : 0.5f;
    out[2] = sum_w > 1e-6 ? clamp_focus((float)(wy / sum_w), 0.15f, 0.78f, 0.42f) : 0.42f;
    out[3] = clamp_focus((mean_l - 0.22f) * 2.2f + bright_frac * 0.45f, 0.0f, 1.0f, 0.0f);
}

static void interrupt_view(gw_view *v, bool keep_focus) {
    gw_input previous = v->input;
    gw_cancel_input(v);
    if (keep_focus && previous.keyboard && previous.focus >= 0) {
        v->input.keyboard = true;
        v->input.focus = previous.focus;
        v->input.focus_action = previous.focus_action;
        v->input.focus_epoch = previous.focus_epoch;
        v->input.focus_slot = previous.focus_slot;
        memcpy(v->input.focus_id, previous.focus_id, sizeof previous.focus_id);
    }
    v->valid = false;
}

bool gw_scene_tick(gw_scene *s, gw_tick tick, const gw_frame *f) {
    if (!s || !f || f->count < 0 || f->count > GW_TRACKS || !isfinite(tick.now_sec) ||
        (s->initialized && tick.sequence <= s->tick.sequence)) {
        return SDL_SetError("Invalid Glasswave tick");
    }
    for (int i = 0; i < f->count; ++i) {
        const gw_track *track = &f->tracks[i];
        if (!memchr(track->id, 0, sizeof track->id) || !memchr(track->title, 0, sizeof track->title) ||
            !memchr(track->artist, 0, sizeof track->artist) || !memchr(track->album, 0, sizeof track->album)) {
            return SDL_SetError("Unterminated Glasswave track text");
        }
        if (!s->solo) {
            if (!track->id[0]) {
                return SDL_SetError("Missing Glasswave occurrence");
            }
            for (int j = 0; j < i; ++j) {
                if (!strcmp(track->id, f->tracks[j].id)) {
                    return SDL_SetError("Duplicate Glasswave occurrence");
                }
            }
        }
    }
    bool live = false, animate = false;
    for (gw_view *v = s->views; v; v = v->next) {
        if (v->staged) {
            return SDL_SetError("Unacknowledged Glasswave projection");
        }
        live |= v->viewport.visible && !v->frozen;
        animate |= eligible(v);
    }
    if (!gw_art_ingest(s->art, tick.owner, f)) {
        return SDL_SetError("Could not prepare cover images");
    }
    uint64_t revision = gw_art_revision(s->art);
    if (s->palette_revision != revision || !!s->frame.count != !!f->count) {
        if (!f->count ||
            !usp_palette_from_rgba(gw_art_pixels(s->art), GW_ART_SIDE, GW_ART_SIDE, GW_ART_W * 4, &s->palette)) {
            s->palette = usp_palette_default();
            compute_art_meta(NULL, s->art_meta);
        } else {
            compute_art_meta(gw_art_pixels(s->art), s->art_meta);
        }
        s->palette_revision = revision;
    }

    double step = tick.now_sec - s->tick.now_sec;
    double change = f->elapsed - s->frame.elapsed;
    bool replacement = tick.owner != s->tick.owner || !same_subject(f, &s->frame);
    bool seek = replacement || tick.seek_generation != s->tick.seek_generation || !isfinite(change) ||
                fabs(change) > step + .5 || change < -.5;
    bool reset = !s->initialized || seek || step < 0 || (live && step > .5);
    if (s->initialized && (seek || !same_targets(f, &s->frame))) {
        for (gw_view *v = s->views; v; v = v->next) {
            interrupt_view(v, !replacement);
            if (seek) {
                reset_inspection(v);
            }
        }
    }
    if (live) {
        s->clock += (s->initialized ? fmax(0, step) : tick.now_sec) * s->speed;
    }
    if (reset) {
        reset_motion(s);
        step = 0;
    }
    if (!s->initialized || seek) {
        s->motor = (gw_platter){0};
    }
    s->frame = *f;
    for (int i = 0; i < GW_TRACKS; ++i) {
        s->frame.tracks[i].rgba = NULL;
    }
    s->tick = tick;
    s->initialized = true;
    if (animate) {
        const float *bands = gw_scene_demand(s) ? f->bands : NULL;
        if (s->history) {
            gw_timeline_record(s->history, &s->spring, s->clock, step, bands, (float)s->spread);
        }
        gw_viscous_step_spread(&s->spring, step, bands, (float)s->spread);
        ++s->solver_steps;
    }
    gw_platter_tune(&s->motor, s->rpm, 5, 7);
    if (!live && s->motor.started) {
        s->motor.stamp = tick.now_sec;
    }
    /* The scene motor has no pointer target. Each hand drives a private preview. */
    s->pose = gw_platter_drive(&s->motor, f, tick.now_sec);
    return true;
}

bool gw_place(gw_view *v, gw_viewport p) {
    if (!v || v->staged || (unsigned)p.placement > GW_FOCUS_VIEW ||
        (p.visible &&
         (p.width < 1 || p.height < 1 || p.width > 16384 || p.height > 16384 || !isfinite(p.scale) || p.scale <= 0))) {
        return false;
    }
    gw_viewport old = v->viewport;
    if (old.visible && (!p.visible || old.route != p.route || old.placement != p.placement || old.width != p.width ||
                        old.height != p.height || old.scale != p.scale || old.hide_chrome != p.hide_chrome)) {
        interrupt_view(v, p.visible);
        usp_quality_note_discontinuity(&v->quality);
    }
    if (old.placement == GW_FOCUS_VIEW && p.placement != GW_FOCUS_VIEW && v->focus.focus_t != 0.0f) {
        v->focus.focus_t = 0.0f;
        v->edited = true;
    }
    v->viewport = p;
    return true;
}

static bool render(gw_view *v, uint8_t *out) {
    const gw_scene *s = v->scene;
    const gw_frame *f = &s->frame;
    int w = v->viewport.width, h = v->viewport.height;
    double now = s->tick.now_sec;
    double begin = SDL_GetTicksNS() * 1e-6;
    bool resized = v->layout.width != w || v->layout.height != h;
    if (resized || v->edited) {
        usp_quality_note_discontinuity(&v->quality);
    }
    gw_layout_build(&v->layout, f, w, h, v->style, v->reduced);
    double dt = v->initialized ? fmax(0, now - v->stamp) : 0;
    const gw_program *p = v->program;
    gw_frame preview;
    if (!v->frozen) {
        v->clock = s->clock;
        v->spring = s->spring;
        memcpy(v->frozen_bands, f->bands, sizeof v->frozen_bands);
    } else {
        preview = *f;
        memcpy(preview.bands, v->frozen_bands, sizeof preview.bands);
        f = &preview;
    }
    if (!gw_update_values(p, &v->layout, f, &v->input, v->clock, v->reduced, &v->scene->palette, &v->runtime,
                          v->parameters, &v->fault)) {
        p = gw_builtin(v->style);
        if (!gw_update_values(p, &v->layout, f, &v->input, v->clock, v->reduced, &v->scene->palette, &v->runtime,
                              p == v->program ? v->parameters : NULL, NULL)) {
            return false;
        }
    }
    memcpy(v->sampled, v->runtime.values.inputs, p->signal_count * sizeof *v->sampled);
    v->sampled_ready = true;
    gw_evaluation e = {p, &v->runtime.values};
    if (v->gpu) {
        resolution(v, f, w, begin, e);
    }
    gw_arrange(&v->layout, e);
    gw_carousel_apply(&v->carousel, &v->layout, f, &v->input, v->frozen ? 0 : dt, v->reduced);
    if (v->viewport.hide_chrome && v->viewport.placement == GW_FULL) {
        /* Host shell provides top navigation, volume, and expand chrome; suppress standalone top bar. */
        v->layout.volume = (gw_box){0};
        int kept = 0;
        for (int ci = 0; ci < v->layout.n; ++ci) {
            gw_action a = v->layout.control[ci].action;
            if (a == GW_SWITCH || a == GW_VOLUME || a == GW_MOTION || a == GW_EXIT) {
                continue;
            }
            v->layout.control[kept++] = v->layout.control[ci];
        }
        v->layout.n = kept;
    }
    if (v->viewport.placement == GW_DOCK) {
        gw_layout_apply_dock(&v->layout, f, v->style);
    }
    gw_focus_hints eff_focus;
    bool has_focus = effective_focus(v, &eff_focus);
    float base_prog = f->duration > 0 ? (float)fmax(0., fmin(1., f->elapsed / f->duration)) : 0.0f;
    if (has_focus) {
        gw_layout_apply_focus(&v->layout, f, v->style, &eff_focus, base_prog);
    }
    gw_input_validate(&v->input, &v->layout, f);
    bool seeking = v->input.held >= 0 && v->input.held < v->layout.n && v->layout.control[v->input.held].action == GW_SEEK;
    float disp_prog = seeking ? (float)fmax(0., fmin(1., v->input.preview)) : base_prog;
    if (has_focus && seeking) {
        gw_focus_lens_update(&v->layout, disp_prog);
    }
    gw_platter_sample pose = v->frozen ? v->frozen_pose : s->pose;
    if (v->style == GW_GROOVE) {
        double t = interaction_time(v);
        if (!v->platter.held && !usp_gesture_needs_frame(&v->platter.gesture)) {
            v->platter = s->motor;
            v->platter.stamp = t;
        }
        gw_platter_tune(&v->platter, s->rpm, gw_scalar(e, "cover", "gearing", 5), gw_scalar(e, "cover", "friction", 7));
        if (v->platter.held || usp_gesture_needs_frame(&v->platter.gesture) || v->reduced) {
            pose = gw_platter_step(&v->platter, &v->layout, f, t, v->reduced, NULL);
        }
        if (pose.preview) {
            preview = *f;
            preview.elapsed = pose.elapsed;
            f = &preview;
            if (gw_update_values(p, &v->layout, f, &v->input, v->clock, v->reduced, &v->scene->palette, &v->runtime,
                                 p == v->program ? v->parameters : NULL, NULL)) {
                e.v = &v->runtime.values;
            }
        }
    }
    gw_uniforms u;
    gw_uniform_frame(&u, &v->layout, f, &v->input, v->style, v->reduced, v->clock, &v->spring, e,
                     v->legacy ? &v->material : NULL);
    if (has_focus) {
        gw_apply_focus_uniforms(&u, &v->layout, f, &eff_focus, disp_prog, seeking);
    }
    gw_apply_optical_uniforms(&u, &v->layout, v->viewport.placement, &v->optical);
    memcpy(u.params[GW_ART_META], s->art_meta, sizeof u.params[GW_ART_META]);
    if (v->style == GW_GROOVE) {
        u.params[120][0] = (float)pose.angle;
        u.params[120][1] = (float)pose.velocity;
        u.params[120][2] = (float)pose.lift;
    }
    if (v->layout.carousel) {
        gw_carousel_uniforms(&v->carousel, &u);
    }
    gestures(v, &u, dt);
    if (!gw_labels_draw(v->labels, &v->layout, f, &v->input, v->style, v->reduced)) {
        return SDL_SetError("Could not prepare Glasswave labels or artwork");
    }
    v->last = u;
    v->edited = false;
    for (int j = 0; j < v->layout.visible; j++) {
        const char *id = f->tracks[j + 1].id;
        v->cards[j] = *id ? card_id(id) : 0;
    }
    if (v->decorate) {
        v->arranging = true;
        v->decorate(v->user, w, h);
        v->arranging = false;
    }
    if (!render_comparison(v, f, w, h)) {
        gw_compare(v, NULL);
    }
    const SDL_Rect *dirty;
    const uint8_t *pixels = compose(v, w, h, &dirty);
    if (!pixels) {
        return false;
    }
    if (v->gpu) {
        if (gw_gpu_draw_region(v->gpu, w, h, &u, pixels, v->upload, gw_art_pixels(v->scene->art),
                               gw_art_revision(v->scene->art), out, dirty)) {
            if (!gw_gpu_submitted(v->gpu)) {
                v->retry = true;
                return true;
            }
            if (gw_gpu_ready(v->gpu)) {
                record_timing(v, begin);
            }
            return true;
        }
        if (!v->window) {
            return false;
        }
        fprintf(stderr, "Glasswave presentation failed, switching to CPU: %s\n", SDL_GetError());
        /* The overlay may borrow the comparison surface through software_draw.
           Retire the dependent GPU first and redraw both halves on the CPU. */
        if (v->split) {
            gw_gpu_close(v->split->gpu);
            v->split->gpu = NULL;
            v->split->w = 0;
        }
        gw_gpu_close(v->gpu);
        v->gpu = NULL;
        if (!fallback(v)) {
            return false;
        }
    }
    return software_draw(pixels, v, w, h, &u, out);
}

uint64_t gw_presented_generation(const gw_view *v) {
    return v ? v->generation : 0;
}

const gw_frame *gw_shown(const gw_view *v) {
    return gw_submitted(v) ? &v->shown : NULL;
}

const gw_tick *gw_shown_tick(const gw_view *v) {
    return gw_submitted(v) ? &v->shown_tick : NULL;
}

bool gw_transfer_focus(gw_view *from, gw_view *to) {
    if (!from || !to || from == to || from->scene != to->scene || !from->valid || !to->valid || !from->input.keyboard ||
        from->input.focus < 0 || interacting(to)) {
        return false;
    }
    gw_input next = from->input;
    next.hover = -1;
    next.x = next.y = -1;
    gw_input_validate(&next, &to->layout, &to->shown);
    if (next.focus < 0) {
        return false;
    }
    gw_cancel_input(from);
    gw_cancel_input(to);
    to->input = next;
    return true;
}

bool gw_finish(gw_view *v, bool submitted) {
    if (!v || !v->staged) {
        return false;
    }
    v->staged = false;
    if (!submitted) {
        v->input = v->prior;
        interrupt_view(v, true);
        v->retry = true;
        return true;
    }
    v->published = v->layout;
    v->shown = v->scene->frame;
    v->shown_tick = v->scene->tick;
    v->shown_art = gw_art_revision(v->scene->art);
    ++v->generation;
    v->valid = true;
    capture(v);
    return true;
}

static bool attempt(gw_view *v, uint8_t *out, bool defer) {
    if (!v || v->staged || !v->scene->initialized || !v->viewport.visible || (v->window && out) ||
        (defer && (!out || v->window))) {
        return SDL_SetError("Invalid Glasswave presentation");
    }
    v->valid = false;
    v->retry = false;
    v->prior = v->input;
    v->staged = true;
    bool ok = render(v, out);
    v->stamp = v->scene->tick.now_sec;
    v->initialized = true;
    if (!ok || v->retry) {
        gw_finish(v, false);
        return ok;
    }
    return defer || gw_finish(v, true);
}

bool gw_stage(gw_view *v, uint8_t *rgba) {
    return attempt(v, rgba, true);
}

bool gw_present(gw_view *v, uint8_t *rgba) {
    return attempt(v, rgba, false);
}

bool gw_draw(gw_view *v, const gw_frame *f, int w, int h, double now, uint8_t *out) {
    if (!v || !v->scene->solo || !f || f->count < 0 || f->count > GW_TRACKS || !isfinite(now) || (v->window && out) ||
        !gw_place(v, (gw_viewport){.placement = v->viewport.placement, .width = w, .height = h, .scale = 1, .visible = true})) {
        return SDL_SetError("Invalid Glasswave frame");
    }
    const gw_program *p = v->program;
    gw_evaluation e = {p, v->runtime.program == p && v->runtime.ready ? &v->runtime.values : NULL};
    double speed = v->legacy ? v->material.motion : gw_scalar(e, "scene", "motion", 1);
    double spread = v->legacy ? v->material.spread : gw_scalar(e, "wave", "spread", 1);
    v->scene->speed = fmin(2, fmax(0, speed));
    v->scene->rpm = fmin(78, fmax(8, gw_scalar(e, "cover", "rpm", 33.333f)));
    v->scene->spread = fmin(2, fmax(0, spread));
    gw_tick tick = {.sequence = v->scene->tick.sequence + 1, .now_sec = now};
    return gw_scene_tick(v->scene, tick, f) && gw_present(v, out);
}
