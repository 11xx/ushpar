# Authoring a player scene

The `player` surface combines a native arrangement with named components.
Begin with a copy of a [built-in design](../designs), choose a distinct ID
and title, then change the positions, material values and bindings. Preview
both a wide and a tall viewport. `ushpar check` verifies the schema. Only
a rendered frame can show whether two labels overlap at a particular size.

## Anatomy

The following ten sites supply the stable names for transport, artwork and
metadata. The scene also determines which optical assembly is available.

| Site | Kind | Properties |
| --- | --- | --- |
| scene | glasswave, groove, aurora or sleeve | motion, response, yaw, elevation, intensity, saturation, roughness, depth, quality, key, fill, light_yaw, light_elev, light_r, light_g, light_b, highlight_gain, env_angle, env_blur, env_parallax, horizon, crop_u0, crop_v0, crop_scale, art_present, feature_mask |
| cover | platter for Groove, print elsewhere | edge, tint, turn and geometry. The platter also uses brush, grooves, lamp, wear, rpm, gearing and friction. |
| backdrop | silk for Aurora, haze or studio elsewhere | The silk reads relief, twist, light and dust. |
| play | sphere or disc | amber, material and geometry |
| volume | bead | edge, tint and geometry |
| title, byline | text | geometry |
| timeline | ruler | geometry |
| queue | strip | mode, spacing, focus, edge and tint |
| transport | controls | spread |

Glasswave requires `water pool` with water, reflection, caustics,
surface_mode, waterline, depth, meniscus, absorb_r, absorb_g, absorb_b,
scatter, caustic_spread, caustic_min, caustic_max, caustic_gain and
submerge_refract; `wave fins` with bend, glow, ambient, direct, coupling,
spread, chroma, thickness and density; and `lens crystal` with lens, ior,
dispersion, entry_exit, env_reflect, focal_x, focal_y, tint_r, tint_g,
tint_b and transmit_gain.
The seek target follows the host transport. Aurora requires `orbit halo`
with radius, intensity and density. The other scenes omit these assemblies.
Native code supplies the object shapes, drawing order, hit regions, input
semantics and the finite collection of shaders. Some properties have a
visible effect only on their associated material and rendering backend.

Optional sites can declare up to four viewer knobs and four additional
crystals. Give each a different name outside the reserved roles. Use
descriptive words separated by underscores for control names. Declare
`require knobs` and `require crystal` when those capabilities are essential.

## Position and units

- `cx` and `cy` give center coordinates in physical pixels, with the origin
  at top left. Missing coordinates retain the arrangement's center.
- `size` gives width or diameter in pixels. `scale` multiplies dimensions
  and is limited to 0.5–2. `title` and `byline` also use it for text size.
- `x` and `y` shift the center in design units. The layout multiplies
  them by `dp`. Use `bind size = dp * 94` for a responsive diameter.
- `turn` rotates the cover clockwise in degrees. For a knob or crystal,
  `bind mount = 1` makes `cx`, `cy` and `size` fractions of the cover.
  The mount follows the cover's rotation. The x and y shifts apply last
  in screen axes. [Groove](../designs/groove.ush) mounts its lamp dial this way.
- The portrait arrangement is active when width is less than 1.08 times
  height. The player bounds element rectangles to the viewport.

The following properties allow parameters and the viewport inputs
`width`, `height`, `dp`, `portrait` and `reduced` only. They are
`x`, `y`, `scale`, `size`, `cx`, `cy`, `turn`, `spread`, `mount`,
`motion`, `rpm`, `gearing`, `friction`, `mode`, `spacing`, `focus`,
`quality` and `material`. Audio and ambient motion can shade a target
without shifting the pointer's hit area on each beat.

## Tune the response

A scalar can be a bounded parameter or an expression. Gains generally run
from 0 to 2, with 1 as the reference value. Start from the design's declared
range. Use these discrete settings and units for the special cases.

| Property | Meaning |
| --- | --- |
| scene.quality | 0 automatic, 1 native, 2 three-quarter, 3 half. The desktop preview can override this choice. |
| scene.motion, scene.response | Ambient time multiplier and master wave response gain. The scene clock is separate from elapsed playback. |
| wave.ambient, wave.direct, wave.coupling, wave.spread | Independent gains (0–2) for continuous ambient twist, localized log-frequency drive (`40 * 400^u` Hz), delayed neighbor wave strength and neighbor propagation spread. |
| wave.chroma, wave.thickness, wave.density | Fin color saturation (0–2), glass half-width multiplier (0.25–2) and filtered visual fin density multiplier (0.5–2). Lamp intensity stays steady regardless of audio level unless explicitly bound. |
| scene.yaw, scene.elevation | Lamp angles in degrees. The trigonometry functions in expressions use radians. |
| scene.light_yaw, scene.light_elev, scene.light_r/g/b, scene.highlight_gain | Shared directional key light azimuth/elevation (degrees), highlight RGB override (0–2) and specular gain (0–2) applied coherently across water, fins, lens and controls. |
| scene.env_angle, scene.env_blur, scene.env_parallax, scene.horizon, scene.crop_u0/v0/scale, scene.art_present, scene.feature_mask | Environment dome rotation (degrees), 4-tap softness (0–1), far-field parallax (0–1), horizon Y (0–1), artwork crop window, artwork vs abstract dome switch and 5-bit optical feature mask (0–31). |
| water.surface_mode, water.waterline, water.depth, water.meniscus, water.absorb_r/g/b, water.scatter, water.submerge_refract | Continuous blend from glossy obsidian floor (0) to visible wavy waterline (1), waterline Y (0.05–0.95), depth (0.05–4), meniscus gain (0–2), Beer-Lambert absorption RGB (0–4), scatter density (0–2) and submerged fin refraction (0–2). |
| water.caustic_min, water.caustic_max, water.caustic_spread, water.caustic_gain | Strictly bounded normalized Y receiver band for caustics, spread (0–2) and gain (0–2). Caustic energy is zero outside `[caustic_min, caustic_max]`. |
| lens.ior, lens.dispersion, lens.entry_exit, lens.env_reflect, lens.focal_x/y, lens.tint_r/g/b, lens.transmit_gain | Two-surface lens refraction index (1.0–1.8), RGB chromatic dispersion (0–2), entry/exit split (0–1), Fresnel environment reflection gain (0–2), focal offset (-0.5–0.5), deliberate transmission tint RGB (0–2) and transmission gain (0–2). |
| scene.key, scene.fill | RGB bindings for the two light colors. Use the cover palette directly or mix with a constant. |
| play.material | 0 default glass or plain disc, 1 titanium, 2 porcelain, 3 dark crystal |
| queue.mode | 0 strip, 1 carousel. Spacing ranges from 0.7 to 1.35. Focus controls defocus on receding cards. |
| cover.rpm, cover.gearing, cover.friction | 8–78 revolutions per minute, 1–30 seconds per turn of the scrub gesture, 3–18 inverse seconds of coast damping |
| transport.spread | Distance of the transport controls from their center, scaled by 0.86–1.1 |

A knob requires `param angle <default> 0 1`. It also accepts `brush` and
geometry. Viewer interaction changes the live angle. A source edit changes
the initial value for future viewers. Crystals support `lens`, `rim`,
`dispersion`, `tint` and geometry. They magnify the scene below the
foreground controls. Labels and transport retain their native coordinates.

[Orrery](../examples/orrery.ush) uses the same normalized dial input for
a curved path, the studio lighting and the twist of an Aurora sheet.

```text
site convergence knob
  param angle .38 0 1
  bind cx = width * (portrait ? .15 : .125)
  bind cy = height * (portrait ? .30 : .43)
  bind size = dp * 94

site perihelion crystal
  bind lens = 1.26 + .34 * bass
  bind cx = width * (portrait ? mix(.85,.57,convergence.angle) : mix(.86,.57,convergence.angle))
  bind cy = height * (portrait ? .28 : .32) - dp * 78 * sin(pi * convergence.angle)
  bind size = dp * (portrait ? 115 : 170)
```

## Player signals

| Inputs | Type and source |
| --- | --- |
| width, height, dp | Scalar viewport dimensions and design scale |
| portrait, reduced, playing, has_spectrum | Boolean layout, motion and playback flags. Spectrum requires nonzero audible power. |
| position, volume | Scalars in the range 0–1 |
| elapsed, duration, clock | Seconds of playback, track length and local scene time. Reduced motion supplies zero for the scene clock. |
| bass, mid, treble, power | Root mean square of bands 0–8, 9–22, 23–31 and all 32 normalized bands. Zero when paused, disconnected or in reduced motion. |
| hover, press | Global scalar flags for any hovered or held control |
| dusk, warm, cool, glint | Linear RGB values drawn from the current artwork palette |

See the [expression reference](expressions.md) for type rules. Use
`ushpar inspect` to find each input and source span. The [player](player.md)
can render a specific viewport and knob value without a window.
