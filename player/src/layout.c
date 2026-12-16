#include "scene.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static float clamp_f(float v, float lo, float hi) {
    return fminf(hi, fmaxf(lo, v));
}

static float finite_f(float v, float fallback) {
    return isfinite(v) ? v : fallback;
}

static float lerp_f(float a, float b, float t) {
    return a + (b - a) * t;
}

static gw_box box(float x, float y, float w, float h) {
    return (gw_box){x, y, w, h};
}

static gw_box centered(float x, float y, float w, float h) {
    return box(x - w * .5f, y - h * .5f, w, h);
}

static gw_box lerp_box(gw_box a, gw_box b, float t) {
    return box(lerp_f(a.x, b.x, t), lerp_f(a.y, b.y, t), lerp_f(a.w, b.w, t), lerp_f(a.h, b.h, t));
}

static void add(gw_layout *l, gw_box rect, gw_action action, int slot, bool enabled, const char *name) {
    if (l->n >= GW_MAX_CONTROLS) {
        return;
    }
    gw_control *b = &l->control[l->n++];
    *b = (gw_control){.rect = rect, .slot = slot, .action = action, .enabled = enabled};
    snprintf(b->name, sizeof b->name, "%s", name);
}

void gw_layout_build(gw_layout *l, const gw_frame *f, int width, int height, gw_style style, bool reduced) {
    float w = (float)width, h = (float)height;
    bool portrait = w < 1.08f * h, glass = style == GW_GLASS;
    float s = portrait ? fminf(w / 716, h / 1130) : fminf(w / 1260, h / 941);
    *l = (gw_layout){.width = w, .height = h, .scale = s, .portrait = portrait};
    l->title_size = l->byline_size = 1;
    l->card_spacing = l->card_defocus = 1;
    static const char *const titles[GW_STYLES] = {"Glasswave", "Sleeve", "Groove", "Aurora"};
    snprintf(l->design, sizeof l->design, "%s", titles[(unsigned)style < GW_STYLES ? style : GW_GLASS]);
    float margin = portrait ? 35 * s : fmaxf(40 * s, w * .025f);
    float rail = fminf(w - 2 * margin, 1860 * s), left = (w - rail) * .5f;
    float bar = (portrait ? 56 : 36) * s, hit = (portrait ? 78 : 54) * s;
#ifndef GW_SINGLE_STYLE
    float switch_x = portrait || style == GW_AURORA || style == GW_GROOVE ? left + 128 * s : w * .5f;
    add(l, centered(switch_x, bar, (portrait ? 252 : 258) * s, hit), GW_SWITCH, 0, true, "Choose design");
#endif
    {
        l->volume = portrait ? box(w - left - 316 * s, bar - 2 * s, 119 * s, 4 * s)
                             : box(w - left - 380 * s, bar - 2 * s, 202 * s, 4 * s);
        add(l, centered(l->volume.x + l->volume.w * .5f, bar, l->volume.w + 22 * s, hit), GW_VOLUME, 0, f->can_volume,
            "Volume");
    }
    add(l, centered(w - left - 1.7f * hit, bar, hit, hit), GW_MOTION, 0, true,
        reduced ? "Resume motion" : "Reduce motion");
    add(l, centered(w - left - .45f * hit, bar, hit, hit), GW_EXIT, 0, true, "Leave Now Playing");

    float foot_h = s * (portrait ? 251 : 229);
    if (portrait && h > s * 1340) {
        foot_h = 285 * s;
    }
    float foot = h - foot_h;
    l->footer = box(left, foot, rail, foot_h);
    float floor = foot - s * (portrait ? 244 : 207);
    float top = s * (portrait ? 123 : 75);
    float space = floor - top;
    float art_side;
    bool split = !portrait && !glass && style != GW_AURORA;
    float transport_center = .5f * w;
    float x0 = left + (portrait ? 14 : 28) * s;
    float x1 = w - x0;
    if (glass) {
        if (portrait) {
            art_side = fminf(267 * s, space * .328f);
            l->artwork = centered(w * .5f, top + .5f * art_side, art_side, art_side);
            float ty = top + art_side + 15 * s;
            l->hero = box(left, ty, rail, 77 * s);
            l->byline = box(left, ty + 78 * s, rail, 50 * s);
            top = ty + 135 * s;
        } else {
            art_side = fminf(171 * s, space * .40f);
            float start = w * .5f - 370 * s;
            l->artwork = box(start, top, art_side, art_side);
            float tx = start + art_side + 38 * s;
            float tw = w - left - tx - 126 * s;
            l->hero = box(tx, top + 1 * s, tw, art_side * .596f);
            l->byline = box(tx + 3 * s, top + art_side * .574f, tw - 3 * s, art_side * .33f);
            top += art_side * .85f;
        }
        float fieldH = floor - top;
        l->line = top + fieldH * .516f;
        l->radius = fminf(.366f * fieldH, 107 * s);
        l->wave = box(0, top, w, fieldH);
    } else if (style == GW_AURORA) {
        float extent = fminf(space - (portrait ? 178 : 144) * s, rail * .74f);
        art_side = fminf(extent, (portrait ? 485 : 357) * s);
        float ty = top + fmaxf(0, (space - art_side - (portrait ? 174 : 142) * s) * .5f);
        l->artwork = centered(w * .5f, ty + art_side * .5f, art_side, art_side);
        ty += art_side + 14 * s;
        l->hero = box(left, ty, rail, 70 * s);
        l->byline = box(left, ty + 71 * s, rail, 40 * s);
        l->wave = box(left, floor - 24 * s, rail, 48 * s);
        l->line = floor;
    } else if (split) {
        float extent = foot - top;
        art_side = fminf(extent * (style == GW_GROOVE ? .935f : .865f), rail * .445f);
        l->artwork = centered(left + .252f * rail, top + extent * .494f, art_side, art_side);
        x0 = left + rail * .532f;
        x1 = w - left - rail * .035f;
        transport_center = (x0 + x1) * .5f;
        float ty = top + extent * .145f;
        l->hero = box(x0, ty, x1 - x0, 134 * s);
        l->byline = box(x0 + 2 * s, ty + 133 * s, x1 - x0 - 2 * s, 55 * s);
        floor = top + extent * .54f;
        l->wave = box(x0 - 12 * s, floor - 24 * s, x1 - x0 + 24 * s, 52 * s);
        l->line = floor;
    } else {
        float edge = fminf(space - (portrait ? 174 : 148) * s, rail * .84f);
        art_side = fminf(edge, (portrait ? 568 : 476) * s);
        float y = top + fmaxf(0, (space - edge - (portrait ? 174 : 148) * s) * .5f);
        y += fmaxf(0, edge - art_side) * .5f;
        l->artwork = centered(w * .5f, y + art_side * .5f, art_side, art_side);
        float ty = y + art_side + 14 * s;
        l->hero = box(left, ty, rail, 74 * s);
        l->byline = box(left, ty + 76 * s, rail, 42 * s);
        l->wave = box(left, floor - 27 * s, rail, 54 * s);
        l->line = floor;
    }
    float buttonY = (floor + foot) * .5f + 5 * s;
    float keyD = (portrait ? 165 : split ? 123 : 149) * s;
    l->dial = centered(transport_center, buttonY, keyD, keyD);
    l->track = box(x0, floor - 1.5f * s, x1 - x0, 3 * s);
    bool active = f->connected && f->count > 0;
    float likeX =
        glass && !portrait ? fminf(w - left - hit * .5f, l->hero.x + l->hero.w + 34 * s) : w - left - hit * .5f;
    float likeY = l->byline.y + l->byline.h * .5f;
    if (f->can_like) {
        if (split) {
            likeX = x1 - hit * .5f;
            l->byline.w -= hit;
        } else if (portrait) {
            l->byline.x += hit;
            l->byline.w -= 2 * hit;
        }
        add(l, centered(likeX, likeY, hit, hit), GW_LIKE, 0, active, f->liked ? "Unlike" : "Like");
    }
    float seekTop = glass ? l->wave.y : floor - 26 * s;
    add(l, split ? l->wave : box(0, seekTop, w, floor + 22 * s - seekTop), GW_SEEK, 0,
        active && f->can_seek && f->duration > 0, "Seek");
    float far = fminf((split ? x1 - x0 : rail) * .424f, 323 * s), near = fminf(far * .56f, 180 * s);
    float transportHit = fminf((portrait ? 85 : 74) * s, far - near - 3 * s);
    add(l, centered(transport_center - far, buttonY, transportHit, transportHit), GW_SHUFFLE, 0,
        active && !f->no_shuffle, f->shuffle ? "Shuffle off" : "Shuffle on");
    add(l, centered(transport_center - near, buttonY, transportHit, transportHit), GW_PREVIOUS, 0, active,
        "Previous track");
    add(l, l->dial, GW_TOGGLE, 0, active || (f->connected && f->can_start),
        f->playing     ? "Pause"
        : f->can_start ? "Play queue"
                       : "Play");
    add(l, centered(transport_center + near, buttonY, transportHit, transportHit), GW_FORWARD, 0, active, "Next track");
    add(l, centered(transport_center + far, buttonY, transportHit, transportHit), GW_REPEAT, 0, active && !f->no_repeat,
        f->repeat == 0   ? "Repeat all"
        : f->repeat == 1 ? "Repeat one"
                         : "Repeat off");
    float heading = (portrait ? 72 : 50) * s;
    add(l, box(w - left - 200 * s, foot, 200 * s, heading), GW_QUEUE, 0, true, "Open queue");
    int cols = portrait ? 3 : (rail / s < 1430 ? 4 : 5);
    float stride = rail / (float)cols;
    l->visible = f->count > cols ? cols : f->count > 0 ? f->count - 1 : 0;
    for (int i = 0; i < l->visible; i++) {
        float x = left + (float)i * stride, y = foot + heading;
        float side = fminf(foot_h - heading - 34 * s, stride * (portrait ? .67f : .422f));
        l->cards[i] = box(x, y, stride, foot_h - heading - 8 * s);
        l->covers[i] = box(x + (portrait ? (stride - side) * .5f : 0), y + 6 * s, side, side);
        char name[320];
        snprintf(name, sizeof name, "Play %s", f->tracks[i + 1].title);
        add(l, l->cards[i], GW_PLAY, i + 1, active && f->tracks[i + 1].id[0], name);
    }
}

static float focus_sky_horizon(float horizon_y) {
    return clamp_f(horizon_y * 0.72f, 0.24f, 0.42f);
}

static void focus_project_point(const gw_layout *l, float px, float py, float pz, float tx, float ty, float tz,
                                float u_flat, gw_focus_point *out) {
    float ft = clamp_f(l->focus_t, 0.0f, 1.0f);
    float cx = 0.5f * l->width;
    float cy = focus_sky_horizon(l->focus_horizon_y) * l->height;
    float z_near = l->focus_path_b[0];
    float z_far = l->focus_path_b[1];
    float focal = fmaxf(1.0f, l->focus_path_b[2]);
    float y_tilt = l->focus_path_b[3];
    float scale_near = l->focus_path_c[0];
    float scale_far = l->focus_path_c[1];

    float denom = fmaxf(1.0f, focal - pz);
    float k = focal / denom;
    float z_span = fmaxf(1.0f, z_near - z_far);
    float z_norm = clamp_f((pz - z_far) / z_span, 0.0f, 1.0f);
    float fx = cx + k * (px - cx);
    float fy = cy + k * (py - cy) + (z_norm - 0.5f) * y_tilt;
    float fscale = lerp_f(scale_far, scale_near, z_norm);

    float dk = k * tz / denom;
    float dsx = k * tx + dk * (px - cx);
    float dsy = k * ty + dk * (py - cy) + (tz / z_span) * y_tilt;
    float fslope = fabsf(dsx) > 1e-3f ? clamp_f(dsy / dsx, -0.45f, 0.45f) : 0.0f;

    float flat_x = l->track.x + u_flat * l->track.w;
    float flat_y = l->line;
    out->x = lerp_f(flat_x, fx, ft);
    out->y = lerp_f(flat_y, fy, ft);
    out->z = pz * ft;
    out->z_norm = lerp_f(0.5f, z_norm, ft);
    out->scale = lerp_f(1.0f, fscale, ft);
    out->slope = fslope * ft;
}

bool gw_focus_path_build(const gw_layout *l, usp_path *path_out, usp_path_camera *cam_out) {
    if (!l || !path_out || l->focus_t <= 0.0f || l->width < 1.0f || l->height < 1.0f) {
        return false;
    }
    double x0 = (double)l->focus_path_a[0];
    double x1 = (double)l->focus_path_a[1];
    double base_y = (double)l->focus_path_a[2] * (double)l->height;
    double und = (double)l->focus_path_a[3];
    double z_near = (double)l->focus_path_b[0];
    double z_far = (double)l->focus_path_b[1];
    if (!usp_path_make_wave_depth(path_out, x0, x1, base_y, z_near, z_far, und)) {
        return false;
    }
    if (cam_out) {
        double focal = l->focus_path_b[2] > 1.0f ? (double)l->focus_path_b[2] : (double)fmaxf(l->width, l->height);
        usp_rect vp = {0.0, 0.0, (double)l->width, (double)l->height};
        *cam_out = (usp_path_camera){.viewport = vp, .focal = focal, .clip = vp};
    }
    return true;
}

static bool sample_path_u(const usp_path *path, const gw_layout *l, float u, gw_focus_point *out) {
    float uc = clamp_f(u, 0.0f, 1.0f);
    usp_path_sample s;
    if (!usp_path_sample_u(path, (double)uc, &s)) {
        return false;
    }
    focus_project_point(l, (float)s.pos.x, (float)s.pos.y, (float)s.pos.z, (float)s.tangent.x, (float)s.tangent.y,
                        (float)s.tangent.z, uc, out);
    return true;
}

bool gw_focus_sample_u(const gw_layout *l, float u, gw_focus_point *out) {
    if (!l || !out) {
        return false;
    }
    if (l->focus_t <= 0.0f) {
        float uc = clamp_f(u, 0.0f, 1.0f);
        *out = (gw_focus_point){
            .x = l->track.x + uc * l->track.w,
            .y = l->line,
            .z = 0.0f,
            .z_norm = 0.5f,
            .scale = 1.0f,
            .slope = 0.0f,
        };
        return true;
    }
    usp_path path;
    if (!gw_focus_path_build(l, &path, NULL)) {
        return false;
    }
    return sample_path_u(&path, l, u, out);
}

static float focus_invert_x_on_path(const usp_path *path, const gw_layout *l, const gw_focus_point *pts, int n_seg,
                                    float px) {
    if (px <= pts[0].x) {
        return 0.0f;
    }
    if (px >= pts[n_seg].x) {
        return 1.0f;
    }
    int lo = 0, hi = n_seg;
    while (lo + 1 < hi) {
        int mid = lo + (hi - lo) / 2;
        if (pts[mid].x <= px) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    float u0 = (float)lo / (float)n_seg;
    float u1 = (float)hi / (float)n_seg;
    for (int iter = 0; iter < 6; ++iter) {
        float um = 0.5f * (u0 + u1);
        gw_focus_point pm;
        if (!sample_path_u(path, l, um, &pm)) {
            break;
        }
        if (pm.x <= px) {
            u0 = um;
        } else {
            u1 = um;
        }
    }
    return 0.5f * (u0 + u1);
}

static float focus_nearest_window(const usp_path *path, const gw_layout *l, const gw_focus_point *pts, int n_seg,
                                  float px, float py, float u_lo, float u_hi, float *out_dist) {
    float best_u = clamp_f(0.5f * (u_lo + u_hi), 0.0f, 1.0f);
    float best_d2 = 1e30f;
    int i0 = (int)floorf(clamp_f(u_lo, 0.0f, 1.0f) * (float)n_seg);
    int i1 = (int)ceilf(clamp_f(u_hi, 0.0f, 1.0f) * (float)n_seg);
    if (i0 < 0) {
        i0 = 0;
    }
    if (i1 > n_seg) {
        i1 = n_seg;
    }
    if (i1 <= i0) {
        i1 = i0 < n_seg ? i0 + 1 : i0;
        if (i0 > 0 && i0 == i1) {
            i0 = i1 - 1;
        }
    }
    for (int i = i0; i < i1; ++i) {
        float ax = pts[i].x, ay = pts[i].y;
        float dx = pts[i + 1].x - ax, dy = pts[i + 1].y - ay;
        float len2 = dx * dx + dy * dy;
        float t = len2 > 1e-6f ? clamp_f(((px - ax) * dx + (py - ay) * dy) / len2, 0.0f, 1.0f) : 0.0f;
        float ux = ((float)i + t) / (float)n_seg;
        ux = clamp_f(ux, u_lo, u_hi);
        float qx = ax + t * dx, qy = ay + t * dy;
        float d2 = (px - qx) * (px - qx) + (py - qy) * (py - qy);
        if (d2 < best_d2) {
            best_d2 = d2;
            best_u = ux;
        }
    }
    /* Local golden-section refinement around best_u for sub-pixel accuracy on curved segments. */
    float span = 1.0f / (float)n_seg;
    float a = fmaxf(u_lo, best_u - span);
    float b = fminf(u_hi, best_u + span);
    const float inv_phi = 0.6180339887f;
    float c = b - (b - a) * inv_phi;
    float d = a + (b - a) * inv_phi;
    gw_focus_point pc, pd;
    if (sample_path_u(path, l, c, &pc) && sample_path_u(path, l, d, &pd)) {
        float fc = (px - pc.x) * (px - pc.x) + (py - pc.y) * (py - pc.y);
        float fd = (px - pd.x) * (px - pd.x) + (py - pd.y) * (py - pd.y);
        for (int k = 0; k < 6; ++k) {
            if (fc < fd) {
                b = d;
                d = c;
                fd = fc;
                c = b - (b - a) * inv_phi;
                if (!sample_path_u(path, l, c, &pc)) {
                    break;
                }
                fc = (px - pc.x) * (px - pc.x) + (py - pc.y) * (py - pc.y);
            } else {
                a = c;
                c = d;
                fc = fd;
                d = a + (b - a) * inv_phi;
                if (!sample_path_u(path, l, d, &pd)) {
                    break;
                }
                fd = (px - pd.x) * (px - pd.x) + (py - pd.y) * (py - pd.y);
            }
        }
        float um = 0.5f * (a + b);
        gw_focus_point pm;
        if (sample_path_u(path, l, um, &pm)) {
            float fm = (px - pm.x) * (px - pm.x) + (py - pm.y) * (py - pm.y);
            if (fm < best_d2) {
                best_d2 = fm;
                best_u = um;
            }
        }
    }
    if (out_dist) {
        *out_dist = sqrtf(fmaxf(0.0f, best_d2));
    }
    return clamp_f(best_u, 0.0f, 1.0f);
}

bool gw_focus_pick_u(const gw_layout *l, float px, float py, bool has_prev, float prev_u, float *out_u,
                     float *out_dist_px) {
    if (!l || !out_u || !isfinite(px) || !isfinite(py)) {
        return false;
    }
    if (l->focus_t <= 0.01f) {
        float u = l->track.w > 0.0f ? clamp_f((px - l->track.x) / l->track.w, 0.0f, 1.0f) : 0.0f;
        *out_u = u;
        if (out_dist_px) {
            float cx = l->track.x + u * l->track.w;
            *out_dist_px = hypotf(px - cx, py - l->line);
        }
        return true;
    }
    usp_path path;
    usp_path_camera cam;
    if (!gw_focus_path_build(l, &path, &cam)) {
        return false;
    }
    enum { N_SEG = 64 };
    gw_focus_point pts[N_SEG + 1];
    for (int i = 0; i <= N_SEG; ++i) {
        if (!sample_path_u(&path, l, (float)i / (float)N_SEG, &pts[i])) {
            return false;
        }
    }
    /* Crossing-safe pointer mapping: monotone X-inversion guarantees zero fold reversals while
       local trust-windowed curve projection tracks the exact 3D curve when dragging on the band. */
    float u_x = focus_invert_x_on_path(&path, l, pts, N_SEG, px);
    float guard = clamp_f(l->focus_path_c[3], 0.05f, 0.35f);
    double s_3d = 0.0;
    bool has_3d = usp_path_pointer_to_s(&path, &cam, (double)px, (double)py, has_prev,
                                        (double)clamp_f(prev_u, 0.0f, 1.0f) * path.total_length,
                                        (double)guard * path.total_length, &s_3d);
    (void)has_3d;

    float u_lo = fmaxf(0.0f, u_x - guard);
    float u_hi = fminf(1.0f, u_x + guard);
    if (has_prev) {
        float pu = clamp_f(prev_u, 0.0f, 1.0f);
        if (fabsf(u_x - pu) <= guard) {
            u_lo = fmaxf(0.0f, pu - guard);
            u_hi = fminf(1.0f, pu + guard);
        } else {
            u_lo = fmaxf(0.0f, u_x - 0.5f * guard);
            u_hi = fminf(1.0f, u_x + 0.5f * guard);
        }
    }
    float dist_local = 0.0f;
    float u_curve = focus_nearest_window(&path, l, pts, N_SEG, px, py, u_lo, u_hi, &dist_local);
    float band = fmaxf(44.0f * l->scale, 0.42f * l->wave.h);
    float far_t = clamp_f((dist_local - 0.65f * band) / fmaxf(1.0f, 0.75f * band), 0.0f, 1.0f);
    *out_u = clamp_f(lerp_f(u_curve, u_x, far_t), 0.0f, 1.0f);
    if (out_dist_px) {
        *out_dist_px = dist_local;
    }
    return true;
}

void gw_focus_lens_update(gw_layout *l, float progress) {
    if (!l || l->focus_t <= 0.0f) {
        return;
    }
    gw_focus_point pt;
    if (!gw_focus_sample_u(l, progress, &pt)) {
        return;
    }
    l->focus_lens[0] = pt.x;
    l->focus_lens[1] = pt.y;
    l->focus_lens[2] = pt.z_norm * 2.0f - 1.0f;
    l->focus_lens[3] = l->radius * pt.scale;
}

void gw_layout_apply_focus(gw_layout *l, const gw_frame *f, gw_style style, const gw_focus_hints *hints,
                           float progress) {
    if (!l || !f || !hints || style != GW_GLASS || !isfinite(hints->focus_t) || hints->focus_t <= 0.0f) {
        return;
    }
    float ft = clamp_f(hints->focus_t, 0.0f, 1.0f);
    float smooth_t = ft * ft * (3.0f - 2.0f * ft);
    float horizon_y = isfinite(hints->horizon_y) ? clamp_f(hints->horizon_y, 0.15f, 0.80f) : 0.52f;
    float waterline_y = clamp_f(horizon_y + 0.03f, 0.40f, 0.58f);
    float chrome_fade = clamp_f(1.0f - ft * 2.0f, 0.0f, 1.0f);
    float shelf_fade = clamp_f(1.0f - ft * 2.2f, 0.0f, 1.0f);
    bool minimal = ft > 0.5f;

    l->focus_t = ft;
    l->focus_horizon_y = horizon_y;
    l->focus_waterline_y = waterline_y;
    l->focus_chrome_fade = chrome_fade;
    l->focus_shelf_fade = shelf_fade;
    l->focus_abstract = hints->abstract_fallback || f->count == 0;

    float w = l->width, h = l->height, s = l->scale;
    float margin = l->portrait ? 35.0f * s : fmaxf(40.0f * s, w * 0.025f);
    float rail = fminf(w - 2.0f * margin, 1860.0f * s), left = (w - rail) * 0.5f;
    float bar = (l->portrait ? 56.0f : 36.0f) * s, hit = (l->portrait ? 78.0f : 54.0f) * s;

    /* Footer drops smoothly off the bottom so the ocean floor spans the full lower viewport. */
    float foot_y = lerp_f(l->footer.y, h, clamp_f(ft * 1.35f, 0.0f, 1.0f));
    l->footer = box(l->footer.x, foot_y, l->footer.w, fmaxf(0.0f, h - foot_y));

    /* Wave band & baseline sweep boldly across the full viewport (edge-to-edge, dramatic depth!). */
    float base_y_focus = clamp_f((waterline_y - 0.042f) * h, 0.36f * h, 0.54f * h);
    float wave_h_focus = fminf(0.44f * h, fmaxf(l->wave.h, 0.38f * h));
    float wave_y_focus = fmaxf(0.06f * h, base_y_focus - 0.56f * wave_h_focus);
    float radius_focus = fminf(0.34f * wave_h_focus, 114.0f * s);
    l->wave = lerp_box(l->wave, box(0.0f, wave_y_focus, w, wave_h_focus), smooth_t);
    l->line = lerp_f(l->line, base_y_focus, smooth_t);
    l->radius = lerp_f(l->radius, radius_focus, smooth_t);

    /* Time baseline sits cleanly below the curved wave/lens and above Title/Artist. */
    float x0_t = left + (l->portrait ? 14.0f : 28.0f) * s;
    float x1_t = w - x0_t;
    float track_y_focus = clamp_f(fmaxf(waterline_y * h + 0.085f * h, 0.625f * h), 0.54f * h, 0.660f * h);
    l->track = lerp_box(l->track, box(x0_t, track_y_focus, x1_t - x0_t, 3.0f * s), smooth_t);

    /* Title & Artist crossfade cleanly: Listen header lifts & fades out before t=0.5,
     * and centered Focus Title/Artist settles in below the wave after t=0.5 (never crossing the fins). */
    float title_w = fminf(rail * 0.78f, fmaxf(64.0f, w - 2.0f * left));
    float title_h = 68.0f * s;
    float byline_h = 36.0f * s;
    float title_y = fmaxf(track_y_focus + 44.0f * s, 0.692f * h);
    float byline_y = title_y + title_h + 2.0f * s;
    gw_box hero_focus = box(0.5f * (w - title_w), title_y, title_w, title_h);
    gw_box byline_focus = box(0.5f * (w - title_w), byline_y, title_w, byline_h);
    if (ft < 0.5f) {
        float lift = 18.0f * s * (ft * 2.0f);
        l->hero.y -= lift;
        l->byline.y -= lift;
    } else {
        float settle = 16.0f * s * (1.0f - (ft - 0.5f) * 2.0f);
        l->hero = box(hero_focus.x, hero_focus.y + settle, hero_focus.w, hero_focus.h);
        l->byline = box(byline_focus.x, byline_focus.y + settle, byline_focus.w, byline_focus.h);
    }
    l->title_size = lerp_f(l->title_size, 0.90f, smooth_t);
    l->byline_size = lerp_f(l->byline_size, 0.96f, smooth_t);

    /* Minimal transport chrome (Prev, Play/Pause orb, Next) anchors at bottom center. */
    float key_d_focus = (l->portrait ? 116.0f : 108.0f) * s;
    float btn_y_min = byline_y + byline_h + 0.5f * key_d_focus + 16.0f * s;
    float btn_y_max = h - 0.5f * key_d_focus - 20.0f * s;
    float btn_y_focus = clamp_f(0.905f * h, fminf(btn_y_min, btn_y_max), btn_y_max);
    gw_box dial_focus = centered(0.5f * w, btn_y_focus, key_d_focus, key_d_focus);
    l->dial = lerp_box(l->dial, dial_focus, smooth_t);

    float near_focus = fmaxf(key_d_focus * 0.85f + 24.0f * s, 118.0f * s);
    float tr_hit_focus = 64.0f * s;

    /* Straight horizontal Focus axis (ZERO Z-axis serpentine warp toward/away from camera).
     * The waveform runs cleanly edge-to-edge on a straight stage line while its 3D spiraling glass
     * fins rise and fall organically up and down across the ocean, matching 09-Focus.png & 01-Listen.png. */
    float focal = fmaxf(w, h) * 1.15f;
    l->focus_path_a[0] = 0.0f;
    l->focus_path_a[1] = w;
    l->focus_path_a[2] = base_y_focus / fmaxf(1.0f, h);
    l->focus_path_a[3] = 0.0f;
    l->focus_path_b[0] = 0.0f;
    l->focus_path_b[1] = 0.0f;
    l->focus_path_b[2] = focal;
    l->focus_path_b[3] = 0.0f;
    l->focus_path_c[0] = 1.0f;
    l->focus_path_c[1] = 1.0f;
    l->focus_path_c[2] = 0.0f;
    l->focus_path_c[3] = 0.14f;

    if (minimal) {
        l->visible = 0;
        l->volume = (gw_box){0};
    }

    int out_n = 0;
    for (int i = 0; i < l->n; ++i) {
        gw_control c = l->control[i];
        if (minimal && c.action != GW_EXIT && c.action != GW_SEEK && c.action != GW_PREVIOUS &&
            c.action != GW_TOGGLE && c.action != GW_FORWARD) {
            continue;
        }
        switch (c.action) {
        case GW_EXIT:
            if (minimal) {
                snprintf(c.name, sizeof c.name, "Exit Focus");
            }
            break;
        case GW_TOGGLE:
            c.rect = l->dial;
            break;
        case GW_PREVIOUS:
            c.rect = lerp_box(c.rect, centered(0.5f * w - near_focus, btn_y_focus, tr_hit_focus, tr_hit_focus),
                              smooth_t);
            break;
        case GW_FORWARD:
            c.rect = lerp_box(c.rect, centered(0.5f * w + near_focus, btn_y_focus, tr_hit_focus, tr_hit_focus),
                              smooth_t);
            break;
        case GW_SEEK: {
            float top = fmaxf(bar + 0.6f * hit, l->wave.y - 16.0f * s);
            float bot = fminf(l->hero.y - 6.0f * s, l->track.y + 22.0f * s);
            if (bot < top + 32.0f * s) {
                bot = top + 32.0f * s;
            }
            c.rect = lerp_box(c.rect, box(0.0f, top, w, bot - top), smooth_t);
            break;
        }
        default:
            break;
        }
        l->control[out_n++] = c;
    }
    l->n = out_n;
    gw_focus_lens_update(l, progress);
}

void gw_layout_apply_dock(gw_layout *l, const gw_frame *f, gw_style style) {
    if (!l || !f || style != GW_GLASS || l->width < 1.0f || l->height < 1.0f) {
        return;
    }
    float w = l->width, h = l->height;
    float s = fmaxf(0.25f, fminf(w / 720.0f, h / 110.0f));
    l->scale = s;
    l->portrait = false;
    l->visible = 0;
    l->artwork = (gw_box){0};
    l->hero = (gw_box){0};
    l->byline = (gw_box){0};
    l->dial = (gw_box){0};
    l->volume = (gw_box){0};
    l->footer = (gw_box){0.0f, h, w, 0.0f};
    memset(l->cards, 0, sizeof l->cards);
    memset(l->covers, 0, sizeof l->covers);

    float pad_x = clamp_f(w * 0.020f, 4.0f, 20.0f);
    float wave_h = fmaxf(14.0f, h * 0.94f);
    l->wave = box(0.0f, 0.0f, w, wave_h);
    l->line = h * 0.48f;
    l->radius = clamp_f(h * 0.38f, 10.0f, 52.0f);
    l->track = box(pad_x, fmaxf(l->line + 4.0f, h * 0.86f), fmaxf(8.0f, w - 2.0f * pad_x), 2.0f);

    bool active = f->connected && f->count > 0;
    bool has_seek = false;
    for (int i = 0; i < l->n; ++i) {
        if (l->control[i].action == GW_SEEK) {
            l->control[i].rect = box(0.0f, 0.0f, w, h);
            l->control[i].enabled = active && f->can_seek && f->duration > 0.0;
            has_seek = true;
        } else {
            /* Keep non-seek actions focus-transferable across projections with zero pointer hitboxes. */
            l->control[i].rect = (gw_box){0};
        }
    }
    if (!has_seek) {
        add(l, box(0.0f, 0.0f, w, h), GW_SEEK, 0, active && f->can_seek && f->duration > 0.0, "Seek");
    }
}

static void put_vec4(float dst[4], float x, float y, float z, float w) {
    dst[0] = x;
    dst[1] = y;
    dst[2] = z;
    dst[3] = w;
}

void gw_apply_optical_uniforms(gw_uniforms *u, const gw_layout *l, gw_placement placement,
                               const gw_optical_tuning *tuning) {
    if (!u || !l) {
        return;
    }
    float caustic_gain = tuning ? clamp_f(finite_f(tuning->caustic_gain, 1.0f), 0.0f, 2.0f) : 1.0f;
    float caustic_sharp = tuning ? clamp_f(finite_f(tuning->caustic_sharpness, 1.0f), 0.5f, 2.0f) : 1.0f;
    float water_amp = tuning ? clamp_f(finite_f(tuning->water_amp, 1.0f), 0.0f, 2.0f) : 1.0f;
    float obsidian_contrast = tuning ? clamp_f(finite_f(tuning->obsidian_contrast, 1.0f), 0.5f, 2.0f) : 1.0f;
    float env_exposure = tuning ? clamp_f(finite_f(tuning->env_exposure, 1.0f), 0.25f, 2.0f) : 1.0f;
    float default_taper = (placement == GW_DOCK) ? 1.0f : 0.0f;
    float taper = (tuning && isfinite(tuning->taper_override) && tuning->taper_override >= 0.0f)
                      ? clamp_f(tuning->taper_override, 0.0f, 1.0f)
                      : default_taper;
    float dock_mode = (placement == GW_DOCK) ? 1.0f : 0.0f;

    put_vec4(u->params[GW_WAVE_GEOM], taper, 0.24f, dock_mode, caustic_gain);
    put_vec4(u->params[GW_OPTICAL_EXT], water_amp, caustic_sharp, obsidian_contrast, env_exposure);

    /* Apply bounded spindle/cone taper directly to fin geometry so GPU, caustics, and CPU stay bit-locked. */
    if (taper > 1e-4f) {
        const float pi = 3.14159265358979323846f;
        for (int i = 0; i < GW_FINS; ++i) {
            float ui = ((float)i + 0.5f) / (float)GW_FINS;
            float s = sinf(pi * ui);
            if (s < 0.0f) {
                s = 0.0f;
            }
            /* Fuller sculpted middle + smooth conical spindle collapse in outer 14% ends (matches 03-Library dock!). */
            float tip_l = clamp_f(ui / 0.14f, 0.0f, 1.0f);
            float tip_r = clamp_f((1.0f - ui) / 0.14f, 0.0f, 1.0f);
            float tip_l_s = tip_l * tip_l * (3.0f - 2.0f * tip_l);
            float tip_r_s = tip_r * tip_r * (3.0f - 2.0f * tip_r);
            float spindle = powf(s, 0.50f) * tip_l_s * tip_r_s;
            float h_scale = lerp_f(1.0f, 0.03f + 0.97f * spindle, taper);
            float w_scale = lerp_f(1.0f, 0.48f + 0.52f * spindle, taper);
            float c_pull = (1.0f - spindle) * taper;
            for (int k = 0; k < GW_LAYERS; ++k) {
                float *fin = u->fins[k][i];
                fin[0] = lerp_f(fin[0], l->line, c_pull);
                fin[1] *= h_scale;
                fin[2] *= w_scale;
                fin[3] *= lerp_f(1.0f, 0.35f + 0.65f * spindle, taper);
            }
        }
    }
}

void gw_apply_focus_uniforms(gw_uniforms *u, const gw_layout *l, const gw_frame *f, const gw_focus_hints *hints,
                             float progress, bool seeking) {
    if (!u || !l || !f || !hints || l->focus_t <= 0.0f) {
        return;
    }
    float ft = clamp_f(l->focus_t, 0.0f, 1.0f);
    float focal_u = isfinite(hints->focal_u) ? clamp_f(hints->focal_u, 0.0f, 1.0f) : 0.5f;
    float focal_v = isfinite(hints->focal_v) ? clamp_f(hints->focal_v, 0.0f, 1.0f) : 0.42f;
    float horizon_y = l->focus_horizon_y;
    float sky_h = focus_sky_horizon(horizon_y);
    float waterline_y = l->focus_waterline_y;
    float chroma_sat = isfinite(hints->chroma_sat) ? clamp_f(hints->chroma_sat, 0.0f, 1.0f) : 0.5f;
    bool abstract_mode = l->focus_abstract || hints->abstract_fallback || f->count == 0;
    float crop_scale = lerp_f(1.0f, 0.82f, ft);
    float crop_u0 = clamp_f(focal_u - 0.5f * crop_scale, 0.0f, 1.0f - crop_scale);
    float crop_v0 = clamp_f(focal_v - 0.45f * crop_scale, 0.0f, 1.0f - crop_scale);

    /* 1. Pack dedicated Focus uniform slots params[175..181]. */
    put_vec4(u->params[GW_FOCUS_STATE], ft, horizon_y, waterline_y, abstract_mode ? 1.0f : 0.0f);
    put_vec4(u->params[GW_FOCUS_FOCAL], focal_u, focal_v, crop_scale, chroma_sat);
    memcpy(u->params[GW_FOCUS_PATH_A], l->focus_path_a, sizeof u->params[GW_FOCUS_PATH_A]);
    memcpy(u->params[GW_FOCUS_PATH_B], l->focus_path_b, sizeof u->params[GW_FOCUS_PATH_B]);
    memcpy(u->params[GW_FOCUS_PATH_C], l->focus_path_c, sizeof u->params[GW_FOCUS_PATH_C]);
    gw_focus_point lens_pt;
    if (gw_focus_sample_u(l, progress, &lens_pt)) {
        float lr = l->radius * lens_pt.scale;
        float lz = lens_pt.z_norm * 2.0f - 1.0f;
        put_vec4(u->params[GW_FOCUS_LENS], lens_pt.x, lens_pt.y, lz, lr);
        put_vec4(u->params[GW_LENS], lens_pt.x, lens_pt.y, lr, seeking ? 1.0f : 0.0f);
    }
    put_vec4(u->params[GW_FOCUS_CHROME], l->focus_chrome_fade, l->focus_shelf_fade, lerp_f(1.0f, 0.78f, ft),
             ft > 0.5f ? 1.0f : 0.0f);

    /* 2. Blend environment optics params[165..174] so Listen (obsidian, t=0) expands into
       Focus (visible waterline, horizon/focal parallax, two-surface lens, bounded caustics, t=1). */
    bool authored_env = u->params[GW_ENV_LIGHT][3] >= 0.5f;
    float base_lx = authored_env ? finite_f(u->params[GW_ENV_LIGHT][0], -0.495f) : -0.495f;
    float base_ly = authored_env ? finite_f(u->params[GW_ENV_LIGHT][1], -0.613f) : -0.613f;
    float base_lz = authored_env ? finite_f(u->params[GW_ENV_LIGHT][2], 0.616f) : 0.616f;
    float foc_lx = clamp_f((focal_u - 0.5f) * 1.35f, -0.78f, 0.78f);
    float foc_ly = clamp_f((focal_v - 0.85f) * 0.85f, -0.78f, -0.18f);
    float foc_lz = sqrtf(fmaxf(0.15f, 1.0f - foc_lx * foc_lx - foc_ly * foc_ly));
    float lx = lerp_f(base_lx, foc_lx, ft);
    float ly = lerp_f(base_ly, foc_ly, ft);
    float lz = lerp_f(base_lz, foc_lz, ft);
    float llen = sqrtf(lx * lx + ly * ly + lz * lz);
    if (llen > 1e-4f) {
        lx /= llen;
        ly /= llen;
        lz /= llen;
    }
    put_vec4(u->params[GW_ENV_LIGHT], lx, ly, lz, 1.0f);

    float p_glint[3] = {
        u->params[132][0] + u->params[132][1] + u->params[132][2] > 1e-4f ? u->params[132][0] : 0.98f,
        u->params[132][0] + u->params[132][1] + u->params[132][2] > 1e-4f ? u->params[132][1] : 0.88f,
        u->params[132][0] + u->params[132][1] + u->params[132][2] > 1e-4f ? u->params[132][2] : 0.74f,
    };
    float p_warm[3] = {
        u->params[130][0] + u->params[130][1] + u->params[130][2] > 1e-4f ? u->params[130][0] : 0.86f,
        u->params[130][0] + u->params[130][1] + u->params[130][2] > 1e-4f ? u->params[130][1] : 0.34f,
        u->params[130][0] + u->params[130][1] + u->params[130][2] > 1e-4f ? u->params[130][2] : 0.10f,
    };
    float b_lr = authored_env ? u->params[GW_ENV_COLOR][0] : 1.0f;
    float b_lg = authored_env ? u->params[GW_ENV_COLOR][1] : 0.93f;
    float b_lb = authored_env ? u->params[GW_ENV_COLOR][2] : 0.84f;
    float b_hg = authored_env ? u->params[GW_ENV_COLOR][3] : 0.90f;
    float target_lr = lerp_f(p_glint[0], p_warm[0], 0.30f * chroma_sat);
    float target_lg = lerp_f(p_glint[1], p_warm[1], 0.30f * chroma_sat);
    float target_lb = lerp_f(p_glint[2], p_warm[2], 0.30f * chroma_sat);
    put_vec4(u->params[GW_ENV_COLOR], clamp_f(lerp_f(b_lr, target_lr, ft * 0.75f), 0.15f, 2.0f),
             clamp_f(lerp_f(b_lg, target_lg, ft * 0.75f), 0.15f, 2.0f),
             clamp_f(lerp_f(b_lb, target_lb, ft * 0.75f), 0.15f, 2.0f), lerp_f(b_hg, 1.25f, ft));

    /* Distant parallax < 1 so near fins move faster than the distant horizon feature across seeks. */
    float b_par = authored_env ? u->params[GW_ENV_ARTWORK][3] : 0.45f;
    put_vec4(u->params[GW_ENV_ARTWORK], crop_u0, crop_v0, crop_scale, lerp_f(b_par, 0.22f, ft));

    float h_px = fmaxf(1.0f, l->height);
    float b_hor = authored_env ? u->params[GW_ENV_HORIZON][0] : clamp_f(l->line / h_px, 0.10f, 0.85f);
    float b_ang = authored_env ? u->params[GW_ENV_HORIZON][1] : 0.0f;
    float b_blur = authored_env ? u->params[GW_ENV_HORIZON][2] : 0.35f;
    put_vec4(u->params[GW_ENV_HORIZON], lerp_f(b_hor, sky_h, ft), b_ang, lerp_f(b_blur, 0.08f, ft),
             abstract_mode ? 0.0f : 1.0f);

    float b_sm = authored_env ? u->params[GW_WATER_SURFACE][0] : 0.0f;
    float b_wl = authored_env ? u->params[GW_WATER_SURFACE][1] : clamp_f(l->track.y / h_px, 0.15f, 0.90f);
    float b_wd = authored_env ? u->params[GW_WATER_SURFACE][2] : 0.90f;
    float b_men = authored_env ? u->params[GW_WATER_SURFACE][3] : 0.45f;
    float eff_wl = lerp_f(b_wl, waterline_y, ft);
    put_vec4(u->params[GW_WATER_SURFACE], lerp_f(b_sm, 1.0f, ft), eff_wl, lerp_f(b_wd, 1.35f, ft),
             lerp_f(b_men, 1.15f, ft));

    if (!authored_env) {
        put_vec4(u->params[GW_WATER_ABSORB], 0.85f, 0.38f, 0.22f, lerp_f(0.35f, 0.55f, ft));
    }
    float b_cmin = authored_env ? u->params[GW_WATER_CAUSTIC][0] : clamp_f((l->track.y - 0.12f * l->wave.h) / h_px, 0.05f, 0.90f);
    float b_cmax = authored_env ? u->params[GW_WATER_CAUSTIC][1] : clamp_f((l->footer.y - 4.0f * l->scale) / h_px, 0.40f, 0.98f);
    float b_csp = authored_env ? u->params[GW_WATER_CAUSTIC][2] : 1.0f;
    float b_cg = authored_env ? u->params[GW_WATER_CAUSTIC][3] : 1.0f;
    float foc_cmin = clamp_f(eff_wl + 0.005f, 0.15f, 0.88f);
    float foc_cmax = 0.985f;
    put_vec4(u->params[GW_WATER_CAUSTIC], lerp_f(b_cmin, foc_cmin, ft),
             fmaxf(lerp_f(b_cmin, foc_cmin, ft) + 0.04f, lerp_f(b_cmax, foc_cmax, ft)), lerp_f(b_csp, 1.08f, ft),
             lerp_f(b_cg, 1.32f, ft));

    float b_ior = authored_env ? u->params[GW_LENS_OPTICS][0] : 1.48f;
    float b_disp = authored_env ? u->params[GW_LENS_OPTICS][1] : 0.65f;
    float b_ee = authored_env ? u->params[GW_LENS_OPTICS][2] : 0.55f;
    float b_er = authored_env ? u->params[GW_LENS_OPTICS][3] : 0.90f;
    put_vec4(u->params[GW_LENS_OPTICS], b_ior, lerp_f(b_disp, 0.78f, ft), lerp_f(b_ee, 0.65f, ft),
             lerp_f(b_er, 1.35f, ft));
    if (!authored_env) {
        put_vec4(u->params[GW_LENS_TINT], 1.0f, 1.0f, 1.0f, 1.05f);
    }
    float b_fx = authored_env ? u->params[GW_OPTICS_OVERRIDES][0] : 0.0f;
    float b_fy = authored_env ? u->params[GW_OPTICS_OVERRIDES][1] : 0.0f;
    float b_sub = authored_env ? u->params[GW_OPTICS_OVERRIDES][2] : 0.85f;
    float b_mask = authored_env ? u->params[GW_OPTICS_OVERRIDES][3] : 31.0f;
    put_vec4(u->params[GW_OPTICS_OVERRIDES], b_fx, b_fy, lerp_f(b_sub, 1.30f, ft), b_mask);

    /* 3. Sculpt Focus 3D spiraling fin heights along the straight horizontal stage axis:
     * gentle dip under the centered artwork focal subject, lush rising vertical crests on the
     * left and right with crisp uniform fin rhythm (just like 01-Listen.png & 09-Focus.png). */
    float base_y = l->focus_path_a[2] * l->height;
    float wl_px = eff_wl * l->height;
    float y_min_clamp = 0.07f * l->height;
    float y_max_clamp = fminf(l->height - 24.0f * l->scale, wl_px + 0.14f * l->height);

    for (int i = 0; i < GW_FINS; ++i) {
        float fi = ((float)i + 0.5f) / (float)GW_FINS;
        float right_crest = expf(-((fi - 0.84f) * (fi - 0.84f)) / 0.024f) * ft;
        float left_crest = expf(-((fi - 0.16f) * (fi - 0.16f)) / 0.024f) * ft;
        float center_dip = expf(-((fi - 0.50f) * (fi - 0.50f)) / 0.028f) * ft;
        float amp_env = 1.0f + 0.44f * right_crest + 0.24f * left_crest - 0.30f * center_dip;
        float arch_y = (-0.115f * right_crest - 0.038f * left_crest + 0.036f * center_dip) * l->height;

        for (int k = 0; k < GW_LAYERS; ++k) {
            float *fin = u->fins[k][i];
            float dy_rel = fin[0] - l->line;
            float hh = fin[1] * amp_env;
            float hw = fin[2] * lerp_f(1.0f, 1.04f, ft);
            float bank_y = (float)(k - 1) * 3.0f * l->scale * ft;
            float target_y = base_y + dy_rel * amp_env + bank_y + arch_y;
            target_y = clamp_f(target_y, y_min_clamp + 0.25f * hh, y_max_clamp);
            fin[0] = lerp_f(fin[0], target_y, ft);
            fin[1] = hh;
            fin[2] = hw;
        }
    }
}
