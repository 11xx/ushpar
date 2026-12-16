#ifndef USP_PATH_H
#define USP_PATH_H

#include <ushpar/projection.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Bounded procedural 3D path placement for repeated projected surfaces.
   Coordinate conventions match projection.h: +x right, +y down, +z toward
   the eye, with the eye at viewport center (cx, cy, focal) and z = 0 mapping
   one unit to one pixel. All operations use caller-owned memory, perform zero
   heap allocation, require finite inputs within documented bounds, and leave
   outputs untouched on failure. */

enum {
    USP_PATH_MAX_POINTS = 64,
    USP_PATH_LUT_SAMPLES = 256,
    USP_PATH_RECIPE_VER = 1,
};

typedef enum usp_path_kind {
    USP_PATH_POLYLINE = 0,
    USP_PATH_CATMULL_ROM, /* Centripetal (alpha = 0.5) Catmull-Rom spline */
    USP_PATH_CUBIC_BEZIER, /* Piecewise cubic Bezier (open: 3k+1 pts; closed: 3k pts) */
    USP_PATH_ARC, /* Exact 3-point circular arc or multi-point curved arc */
    USP_PATH_ELLIPSE_RIBBON, /* Closed tilted elliptical loop with smooth twist */
    USP_PATH_ROSETTE_FAN, /* Compact radial/fanned card arc */
    USP_PATH_VERTICAL_SPINE, /* Depth- and scale-graded vertical spine (down follows tangent) */
    USP_PATH_WAVE_DEPTH, /* Depth-varying horizontal curve */
} usp_path_kind;

typedef enum usp_path_quality {
    USP_PATH_QUALITY_FULL = 0, /* Full 3D curve, twist, perspective, and defocus */
    USP_PATH_QUALITY_CONSERVATIVE, /* Reduced twist (+/-0.25 rad), halved z amplitude, coarser LUT */
    USP_PATH_QUALITY_PLANAR, /* Flat z = 0, twist = 0 fallback preserving order and identity */
} usp_path_quality;

typedef struct usp_path_point {
    usp_vec3 pos; /* World/viewport units; effective z = pos.z + z_bias */
    double twist_rad; /* Explicit roll about curve tangent (radians) */
    double scale; /* Local item scale multiplier (> 0) */
    double z_bias; /* Optional per-control-point depth nudge */
} usp_path_point;

typedef struct usp_path_sample {
    usp_vec3 pos, tangent, right, down, normal;
    double s; /* Cumulative arc length in [0, total_length] ([0, L) when closed) */
    double u; /* Normalized arc position in [0, 1] ([0, 1) when closed) */
    double curvature;
    double twist_rad;
    double scale;
} usp_path_sample;

typedef struct usp_path {
    usp_path_kind kind;
    bool closed;
    size_t point_count;
    usp_path_point points[USP_PATH_MAX_POINTS];
    usp_vec3 up_hint;
    double total_length;
    double holonomy_rad; /* Closed-loop residual roll distributed over [0, L) */
    double lut_s[USP_PATH_LUT_SAMPLES + 1]; /* Monotonic cumulative arc-length LUT */
    usp_vec3 lut_pos[USP_PATH_LUT_SAMPLES + 1];
    usp_vec3 lut_tan[USP_PATH_LUT_SAMPLES + 1];
    usp_vec3 lut_nrm[USP_PATH_LUT_SAMPLES + 1]; /* Rotation-minimizing Bishop frame normal */
    double lut_twist[USP_PATH_LUT_SAMPLES + 1];
    double lut_scale[USP_PATH_LUT_SAMPLES + 1];
} usp_path;

typedef struct usp_path_camera {
    usp_rect viewport;
    double focal; /* Must be in [1e-3, 1e9]; eye = (viewport.x + w/2, viewport.y + h/2, focal) */
    usp_rect clip; /* Intersected with viewport; set equal to viewport for unclipped rendering */
} usp_path_camera;

typedef struct usp_path_repeat {
    size_t count;
    double stride; /* Arc-length spacing (px) when !normalized_stride, else delta-u */
    bool normalized_stride;
    double phase_s; /* Scroll/orbit offset in arc-length units */
    double item_width, item_height;
    double focus_s; /* Arc-length focal center for defocus attenuation */
    double defocus_falloff; /* 0 disables defocus; else clamp(dist_s / falloff, 0, 1) */
    double min_z, max_z; /* Depth cull bounds (< camera.focal); both 0 disables depth cull */
    double min_footprint_px; /* Cull when clipped screen bounds width or height < threshold */
    bool cull_backface;
    usp_path_quality quality;
} usp_path_repeat;

typedef struct usp_path_placement {
    size_t index; /* Caller ordinal in [0, count) */
    uint64_t stable_key; /* Preserved across phase scroll, quality fallback, and seam wrap */
    double s, u;
    usp_frame3 frame;
    usp_face face; /* Exact projection.h face (corners, bounds, focus outline, eye, plane) */
    double z_depth; /* Projected center z used for deterministic sorting */
    double defocus; /* [0, 1] focal attenuation */
    uint32_t z_order; /* Back-to-front draw rank in [0, visible_count); UINT32_MAX if hidden */
    bool visible, clipped, backface, seam_wrapped;
} usp_path_placement;

typedef struct usp_path_hit {
    size_t index;
    uint64_t stable_key;
    double s, u_arc;
    usp_hit3 hit; /* Exact local quad (id, u, v, z) from usp_face_hit() */
} usp_path_hit;

/* Pure POD serializable frame recipe carrying all inputs with zero hidden state. */
typedef struct usp_path_recipe {
    uint32_t version;
    usp_path_kind kind;
    bool closed;
    uint32_t point_count;
    usp_path_point points[USP_PATH_MAX_POINTS];
    usp_vec3 up_hint;
    usp_path_camera camera;
    usp_path_repeat repeat;
} usp_path_recipe;

/* Build an arc-length parameterized path with double-reflection Bishop frames.
   up_hint sets the preferred initial surface normal (zero vector defaults to +z).
   Closed loops distribute residual holonomy uniformly so sample(0) == sample(L). */
bool usp_path_build(usp_path *out, usp_path_kind kind, bool closed, const usp_path_point *pts, size_t n,
                    usp_vec3 up_hint);

/* Deterministic preset builders emitting control points and building the LUT. */
bool usp_path_make_ellipse_ribbon(usp_path *out, usp_vec3 center, double rx, double ry, double rz, double tilt_x,
                                  double twist_amp, double phase_twist);
bool usp_path_make_rosette_fan(usp_path *out, usp_vec3 center, double radius, double arc_span_rad, double max_tilt_rad,
                               double z_crown);
bool usp_path_make_vertical_spine(usp_path *out, usp_vec3 top, double height, double bow_x, double depth_z,
                                  double scale_far);
bool usp_path_make_wave_depth(usp_path *out, double x0, double x1, double base_y, double z_near, double z_far,
                              double undulations);
bool usp_path_make_open_fan(usp_path *out, usp_vec3 center, double span_x, double depth_z, double arc_y,
                            double twist_amp, double scale_edge);

/* Evaluate the path at arc-length s or normalized coordinate u = s / total_length.
   Closed paths wrap modulo total_length; open paths clamp to [0, total_length]. */
bool usp_path_sample_s(const usp_path *p, double s, usp_path_sample *out);
bool usp_path_sample_u(const usp_path *p, double u, usp_path_sample *out);

/* Project rep->count repeated items into caller-owned out[0..cap-1].
   Returns rep->count on success, or 0 on error (leaving out untouched) or when
   rep->count == 0. When stable_keys_opt is NULL, keys default to index + 1. */
size_t usp_path_place(const usp_path *p, const usp_path_camera *cam, const usp_path_repeat *rep,
                      const uint64_t *stable_keys_opt, usp_path_placement *out, size_t cap);

/* Exact inverse quad hit-test over placed items. Skips hidden and backfacing
   items, uses usp_face_hit() for perspective-correct UVs and depth, and selects
   the frontmost hit (breaking coplanar depth ties by descending z_order). */
bool usp_path_pick(const usp_path_placement *items, size_t count, double px, double py, usp_path_hit *out);

/* Project a screen pointer (px, py) to the nearest arc-length position on p.
   When has_prev is true, restricts the search to [prev_s - trust_window_s,
   prev_s + trust_window_s] (wrapping modulo L on closed paths) to prevent
   jumps across self-crossings and track continuous drags across the seam. */
bool usp_path_pointer_to_s(const usp_path *p, const usp_path_camera *cam, double px, double py, bool has_prev,
                           double prev_s, double trust_window_s, double *out_s);

/* Canonical POD recipe helpers, FNV-1a64 hashing, text codec, and replay. */
bool usp_path_recipe_init(usp_path_recipe *out, const usp_path *p, const usp_path_camera *cam,
                          const usp_path_repeat *rep);
uint64_t usp_path_recipe_hash(const usp_path_recipe *r);
bool usp_path_recipe_encode(const usp_path_recipe *r, char *buf, size_t cap, size_t *out_len);
bool usp_path_recipe_decode(const char *buf, size_t len, usp_path_recipe *out);
bool usp_path_place_recipe(const usp_path_recipe *r, const uint64_t *keys, usp_path_placement *out, size_t cap,
                           size_t *out_count);

#ifdef __cplusplus
}
#endif

#endif
