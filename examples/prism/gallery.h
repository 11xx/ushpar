#ifndef PRISM_GALLERY_H
#define PRISM_GALLERY_H
#include <stdint.h>
typedef struct prism_light {
    float x, y, z; /* unit vector to key in world frame with y down and z toward camera */
    float warm[3], cool[3]; /* linear RGB */
} prism_light;
typedef struct prism_card {
    const uint8_t *print; /* square, tightly packed opaque sRGB RGBA8 */
    int side;
    float light[3]; /* unit direction to key expressed in card tangent space, +z toward camera */
    float eye[3]; /* unit direction to viewer in card space */
    float pixel; /* approximate width of one screen pixel in UV */
    float hover; /* 0..1 */
    float blur; /* 0..1 */
} prism_card;
void prism_glass(uint8_t rgba[4], const prism_card *card, const prism_light *rig, float u, float v);
/* Draws into transparent-free RGBA8. Floor y is under the covers, reflections added by host later. */
void prism_room(uint8_t *rgba, int width, int height, int floor_y, const prism_light *rig);
#endif
