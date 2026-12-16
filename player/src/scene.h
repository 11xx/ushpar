#ifndef GW_SCENE_H
#define GW_SCENE_H
#include "glasswave.h"
#include "gpu.h"
#include <ushpar/path.h>

#ifdef __cplusplus
extern "C" {
#endif

enum gw_param {
    GW_SIZE = 0, /* width, height in physical pixels, scale, ambient radians */
    GW_STATE, /* position fraction, volume fraction, playing, gw_style */
    GW_WAVE_BOX,
    GW_TRACK_BOX,
    GW_MAIN_ART,
    GW_PLAY_BOX,
    GW_VOLUME_BOX,
    GW_FOOTER_BOX,
    GW_INFO, /* wave center y, lens radius, visible upcoming count, portrait */
    GW_DRAG, /* x/y pixel offset of dragged cover, slot number 1..5, target slot */
    GW_COVERS, /* five consecutive boxes */
    GW_HOVER = 15,
    GW_FOCUS,
    GW_FLAGS, /* total track count incl current, connected, reduced motion, seekable */
    GW_LENS, /* x, y, radius, seek drag active */
    GW_ACCENT, /* RGB, power */
    GW_PRESS, /* xywh of active pointer press */
    GW_DROP, /* destination card */
    GW_AVAILABLE, /* can play or resume */
    GW_FOLD = 24, /* two tables of 20 optical nodes */
    GW_SURFACE = 64, /* water displacement, reflection, caustics, motion rate */
    GW_MATERIAL, /* amber, bevel, tint, magnification */
    GW_POINTER, /* x, y, hover and press action */
    GW_CONTACT, /* hover, press, spring displacement, wake age */
    GW_SLOTS, /* hover slot, press slot, volume enabled */
    GW_VOLUME_MATERIAL = 70, /* edge, tint, authored, unused */
    GW_MODES = 72, /* wave vector xy, phase, amplitude */
    GW_WAVE_OPTICS = 164, /* fin thickness, fin density, fin chroma, authored flag */
    GW_ENV_LIGHT = 165, /* shared key light direction xyz, authored flag */
    GW_ENV_COLOR = 166, /* shared highlight RGB override, highlight gain */
    GW_ENV_ARTWORK = 167, /* distant artwork env crop u0/v0/scale, focal parallax */
    GW_ENV_HORIZON = 168, /* horizon y norm, env angle rad, env blur mix, art present */
    GW_WATER_SURFACE = 169, /* surface mode [0=obsidian,1=waterline], waterline y norm, depth, meniscus */
    GW_WATER_ABSORB = 170, /* Beer-Lambert absorption RGB, deep scatter density */
    GW_WATER_CAUSTIC = 171, /* bounded caustic receiver min_y/max_y, spread, gain */
    GW_LENS_OPTICS = 172, /* refraction IOR, RGB dispersion, entry/exit ratio, env reflection gain */
    GW_LENS_TINT = 173, /* transmitted glass tint RGB override, transmission gain */
    GW_OPTICS_OVERRIDES = 174, /* lens focal offset xy, submerged fin refraction, feature_mask [0..31] */
    GW_FOCUS_STATE = 175, /* focus_t, horizon_y, waterline_y, abstract_mode */
    GW_FOCUS_FOCAL = 176, /* focal_u, focal_v, crop_scale, chroma_sat */
    GW_FOCUS_PATH_A = 177, /* wave-depth path x0, x1, base_y_norm, undulations */
    GW_FOCUS_PATH_B = 178, /* wave-depth path z_near, z_far, focal_px, depth_y_tilt */
    GW_FOCUS_PATH_C = 179, /* wave-depth path scale_near, scale_far, phase_rad, crossing_guard */
    GW_FOCUS_LENS = 180, /* curved-path seek lens x, y, z_depth_norm, radius */
    GW_FOCUS_CHROME = 181, /* chrome_fade, shelf_fade, control_scale, minimal_mode */
    GW_WAVE_GEOM = 182, /* taper_strength [0..1], taper_span, dock_mode [0|1], caustic_gain [0..2] */
    GW_OPTICAL_EXT = 183, /* water_amp [0..2], caustic_sharpness [0.5..2], obsidian_contrast [0.5..2], env_exposure */
    GW_ART_META = 184 /* mean_luma, focal_u, focal_v, bright_key */
};
typedef struct gw_focus_point {
    float x, y, z, z_norm, scale, slope;
} gw_focus_point;
/* All boxes are x,y,w,h in output pixels. Fins are three rows in order, front first.
 * Each contains center y, vertical radius and horizontal radius in physical pixels, and signed dx/dy. */
void gw_layout_build(gw_layout *l, const gw_frame *f, int w, int h, gw_style style, bool reduced);
void gw_layout_apply_dock(gw_layout *l, const gw_frame *f, gw_style style);
void gw_layout_apply_focus(gw_layout *l, const gw_frame *f, gw_style style, const gw_focus_hints *hints, float progress);
void gw_focus_lens_update(gw_layout *l, float progress);
bool gw_focus_path_build(const gw_layout *l, usp_path *path_out, usp_path_camera *cam_out);
bool gw_focus_sample_u(const gw_layout *l, float u, gw_focus_point *out);
bool gw_focus_pick_u(const gw_layout *l, float px, float py, bool has_prev, float prev_u, float *out_u,
                     float *out_dist_px);
void gw_apply_focus_uniforms(gw_uniforms *u, const gw_layout *l, const gw_frame *f, const gw_focus_hints *hints,
                             float progress, bool seeking);
void gw_apply_optical_uniforms(gw_uniforms *u, const gw_layout *l, gw_placement placement,
                               const gw_optical_tuning *tuning);
bool gw_software(int w, int h, const gw_uniforms *u, const uint8_t *overlay, const uint8_t *atlas, uint8_t *out);

#ifdef __cplusplus
}
#endif
#endif
