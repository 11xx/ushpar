#ifndef USP_PROJECTION_H
#define USP_PROJECTION_H

#include <ushpar/surface.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Screen right and down are +x and +y. The eye lies at viewport center,
   z = focal. A unit at z = 0 maps to one native pixel. Angles are radians.
   A pose first scales, then rolls about Z, pitches about X and yaws about Y,
   then translates in the parent frame. Clips are absolute screen rectangles. */

enum { USP_PROJECTION_DEPTH = 12, USP_PROJECTION_LIMIT = 32, USP_OUTLINE_LIMIT = 8 };

typedef struct usp_vec3 {
    double x, y, z;
} usp_vec3;
typedef struct usp_pose {
    usp_vec3 center;
    double yaw, pitch, roll, scale;
} usp_pose;
typedef struct usp_frame3 {
    usp_vec3 center, right, down, normal;
    double scale;
    usp_rect clip;
} usp_frame3;
typedef struct usp_outline {
    usp_vec3 points[USP_OUTLINE_LIMIT];
    size_t count;
} usp_outline;
typedef struct usp_face {
    uint64_t id;
    usp_frame3 frame;
    double width, height;
    usp_vec3 corners[4]; /* Screen x,y and world z in TL,TR,BR,BL order */
    usp_rect bounds;
    usp_outline focus;
    usp_vec3 eye;
    double plane;
} usp_face;
typedef struct usp_projection {
    usp_vec3 eye;
    usp_frame3 stack[USP_PROJECTION_DEPTH + 1];
    size_t depth, count;
    usp_face faces[USP_PROJECTION_LIMIT];
} usp_projection;
typedef struct usp_hit3 {
    uint64_t id;
    double u, v, z;
} usp_hit3;

/* The root origin is (0,0,0). Each quad is centered on the current frame.
   Keep the last presented scene intact while preparing its replacement.
   IDs are unique and nonzero. Failed operations leave outputs unchanged. */
bool usp_projection_begin(usp_projection *scene, usp_rect viewport, double focal);
bool usp_projection_push(usp_projection *scene, usp_pose pose, const usp_rect *clip);
bool usp_projection_pop(usp_projection *scene);
bool usp_projection_add(usp_projection *scene, uint64_t id, double width, double height);
bool usp_face_hit(const usp_face *face, double x, double y, usp_hit3 *hit);
bool usp_projection_pick(const usp_projection *scene, double x, double y, usp_hit3 *hit);

/* Direction points from the surface to the lamp. The receiver is a
   horizontal plane at floor_y, below every corner. */
typedef struct usp_illumination {
    usp_vec3 key, eye;
    usp_face reflection;
    usp_outline shadow;
} usp_illumination;
bool usp_face_light(const usp_face *face, usp_vec3 direction, double floor_y, usp_illumination *out);

#ifdef __cplusplus
}
#endif
#endif
