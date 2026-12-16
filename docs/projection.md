# Projected regions

A projected region is a group of flat objects in a shared three-dimensional
coordinate system. A point on one sleeve can sit behind a second print and in
front of a third. The closest object can change across a single pair of faces.

The [projection API](../include/ushpar/projection.h) ships in the core
`ushpar` archive. It uses caller-owned memory and C math. It works without
a GPU, a source compiler or a window.

## Try Prism

```sh
make -j3 prism
examples/prism/build/prism
examples/prism/build/prism --size 720x1280 --light .82 --position 3 --shot build/prism.png
```

The installed command is `ushpar-prism`. The example depends on SDL3, libpng,
Umber CPU, HarfBuzz, FreeType, Noto Sans and Noto Serif Display. Set
`NOTO_DIR` at build time to select the font directory. OpenMP enables parallel
scanlines when supported. Set `PARALLEL=` to build a serial renderer.

Prism is a standalone album selector with six synthetic prints. It reads no
music library and issues no playback commands.

| Input | Result |
| --- | --- |
| Click a side sleeve, arrow button or dot | Bring that album forward |
| Wheel or Left and Right | Move one album at a time |
| Click the selected sleeve or press Space without a focused control | Toggle close-up |
| Drag the light in the upper right | Move the key across the glass and floor |
| Tab or Shift+Tab followed by Enter | Focus a control and activate it |
| Left, Right, Home and End on the light | Adjust the light or reach an endpoint |
| R or `--reduced` | Toggle or start with immediate transitions |
| Escape | Cancel a press, leave close-up or exit |

`--position` takes a zero-based position between 0 and 6, including fractions
for intermediate stills. Position 6 wraps to the first album. `--light` takes
0 through 1. Use `--zoom` for a closer view. The [shelf document](../examples/prism/shelf.ush)
controls spread, depth and yaw. Rebuild after editing. The compact document
is bound through the [component registry](registry.md) at startup.

## Place a group

Start a fresh scene for each candidate frame. The viewport and clip rectangles
use native coordinates. The origin is (0,0,0), positive x points right, positive
y points down and positive z points toward the eye. The eye is centered on
the viewport at z equal to the focal distance. A unit at z zero is one pixel.

```c
#include <ushpar/projection.h>

bool place_print(usp_projection *scene) {
    usp_rect viewport = {0, 0, 960, 600};
    usp_pose mount = {.center = {480, 270, 0}, .yaw = .42, .scale = 1};
    return usp_projection_begin(scene, viewport, 1200) &&
           usp_projection_push(scene, mount, NULL) &&
           usp_projection_add(scene, 1, 320, 320) &&
           usp_projection_pop(scene);
}
```

Push combines the local pose with the parent. Scale applies uniformly. Roll,
pitch and yaw use radians and apply in that order. The center is in the
parent frame. An optional clip intersects the inherited screen clip. Push
up to 12 levels and add up to 32 centered faces with unique nonzero IDs.
The stored dimensions include all ancestor scales. The current frame at
insertion is copied into the face. A later pop cannot change it.

Coordinates and focal distances are bounded by 10⁹. The minimum focal
distance is 0.001, cumulative scales range from 10⁻⁸ to 10⁸, and face sides
must measure at least 10⁻⁶ after scaling. An eye-plane crossing or a corner
within one millionth of the focal distance from the eye plane rejects the
face. Fully clipped faces have empty focus geometry. Edge-on planes through
the eye cannot be picked. Check every operation before publishing. A failed
operation leaves its destination intact. Keep the last presented scene
available for input until a replacement has actually reached the window.

## Share projection between painting and input

For each point, `usp_projection_pick` casts a ray through the screen plane.
Intersecting it with the face plane and measuring the intersection along
the local axes gives perspective-correct UVs and world depth. The nearest
hit wins. At equal depth the later insertion wins. UV and clip ranges are
half-open. Both sides of a face are pickable. A miss preserves the output.
`usp_face_hit` performs the same calculation for one face.

Use the original projected corners for triangle rendering. Use the clipped
focus polygon for a separate outline and its tight bounds for native layout
or accessibility. Clip intersections preserve reciprocal eye distance.
Clipping handles the viewport and ancestor rectangles. For mutual occlusion,
mask a focus stroke by the winning ID at each pixel. Keep text in screen
space. Prism publishes album names and native bounds through a control
surface and resolves pointer hits from the projection. A bounding rectangle
alone can include another album or empty space.

## Schedule visible changes

Prism picks against the presented shelf on every pointer event. With the
shelf at rest, moving inside one sleeve or across empty space leaves the
visible state unchanged. The window can wait for input without rebuilding
the scene. Slider drags use the continuous light value. Moving springs and
window damage request frames independently of pointer motion.

For a change of hovered sleeve alone, the projected bounds limit the search
and the nearest hit determines which pixels belong to the sleeve. Prism
stores their alternate glass colors in unused text buffer pixels. A full
draw discards these colors. An overlap with text or controls requires a full
draw. Materials that follow the pointer within a target must include that
position in their redraw decision.

## Light and receiver

`usp_face_light` transforms the unit eye and key directions into the face's
local coordinates. Supply a world direction toward the lamp with negative y
and a receiver plane at or below the lowest corner. The function projects a
cast shadow along the opposite direction and reflects the world geometry
about the receiver before projecting it. A mirrored ray hit therefore
recovers coordinates on the same print. The returned geometry is independent
of the shading technique. Keep decorative reflections out of the pick list.

Prism uses a procedural glass bevel, sampled artwork, a directional studio
background and a rippled reflection. It approximates the reflected print and
contact lighting in software. The reflected rim blends warm and cool light
in the local coordinates of the sleeve. It does not solve full light transport.

Run `make check-sdk` for transform, clipping, lighting and independent
triangle raster tests. Run `make check-prism` for the native consumer.
