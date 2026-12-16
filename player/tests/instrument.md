# Instrument Play Button Optics & Verification Specification

Procedural material library specification for `instrumentFace(vec2 p, vec3 bg, vec4 box, float material, float hover, float held, float press, vec2 pointer)` in `player/shaders/instrument.glsl`.

## Integration Contract

Include `instrument.glsl` in `player/shaders/glass.frag` directly after `#include "environment.glsl"`. It depends exclusively on uniforms and helpers provided by `bindings.glsl` and `environment.glsl` (including `objects.glsl`), with no dependency on `groove.glsl` or `orbit.glsl`. All private symbols use the `inst` prefix.

Invoke `instrumentFace` only when `params[136].w >= .5`:

- `p`: native physical pixel coordinate (`gl_FragCoord.xy`, top-left origin, `+y` downward).
- `bg`: pre-tonemap linear RGB backdrop at `p`.
- `box`: button bounding rectangle `vec4(x, y, w, h)` in native pixels (`playBox`).
- `material`: rounded material index (`clamp(int(floor(material + .5)), 1, 3)`):
  - `1`: **Brushed Titanium** (default Groove) — concentric satin-turned titanium dish (`r = 0..0.782`), recessed dark anodized V-cut groove (`r = 0.782..0.876`), textured 128-flute diamond-cut outer chamfer bevel (`r = 0.876..0.988`), and dark perimeter bezel lip (`r = 0.988..1.0`).
  - `2`: **Soft Ivory Porcelain Enamel** — warm milk-ivory cushioned dome (`r = 0..0.934`) with subsurface wrap shading, clear vitreous glaze coat (`IOR 1.52`, `F0 = 0.043`), dark hairline seating seam (`r = 0.933`), and fine brushed platinum-champagne bezel collar (`r = 0.934..1.0`).
  - `3`: **Dark Luminous Crystal** (default Aurora) — deep smoky amethyst-obsidian cabochon core (`IOR 1.62` Snell refraction and Beer-Lambert transmission of `bg`), outer-skirt optical lensing caustics (`r = 0.46..0.93`), 28-facet cut rim bevel (`r = 0.80..1.0`) with dual-tone royal purple and burnished gold optical rings, steady specular-gated facet sparkles, crisp 4-point diamond star glints across the rim edge, and a restrained dual-tone outer aura (`r = 0.94..1.44`).
- `hover`, `held`, `press`: interaction state scalars in `[0, 1]`.
- `pointer`: native pixel pointer coordinates (`params[66].xy`).

Returns pre-tonemap linear RGB (`>= 0`). Outside `1.5 * radius` (or when `min(box.z, box.w) <= 1.0`), returns `bg` unmodified.

## Lighting, Reactivity, and Anti-Aliasing

All three materials share a coherent three-point studio rig anchored to `params[124].x` (`lightYaw`) and `params[124].y` (`lightElev`, defaulting to `0.74 rad` when `<= 0.001`), matching the turntable lighting azimuths:

1. **Key softbox**: azimuth `lightYaw - 2.28 rad`, elevation `lightElev`, tinted by `mix(pearl, keyRgb, 0.28)`. Drives primary specular reflectance and directional cast shadow projection.
2. **Warm rim strip**: azimuth `lightYaw + 1.08 rad`, elevation `0.62 * lightElev`, linear `params[122].rgb`.
3. **Cool fill strip**: azimuth `lightYaw - 0.58 rad`, elevation `0.74 * lightElev`, linear `params[123].rgb`.

When `params[137].z == 0.`, the rig falls back cleanly to `copper`, `ice`, `pearl`, `yaw = 0`, `elev = 0.74`, `roughness = 1`, `depth = 1`, and `intensity = 1`.

- **Pointer & press response**: pointer offset within the button footprint (`clamp((pointer - center) / radius, -1.25, 1.25)` weighted by `hover` and `held`/`press`) gently tilts the effective view and crystal rim highlight directions. Active press (`dep = sat(max(held, press * 0.85))`) depresses the button into its housing (`2.4%` scale contraction, `1.6%` vertical travel), tightens and shortens the directional cast shadow, and deepens groove/seam occlusion while keeping the central overlay glyph aligned.
- **No flashing**: all textures, facets, and rim sparkles are spatially deterministic and driven solely by geometry, studio lighting, and pointer/press state, with zero audio-driven strobing or time-dependent flicker.
- **Scale stability**: normalized pixel pitch `px = 1 / radius` smoothly damps high-frequency lathe lines, diamond-cut flutes, and crystal micro-facets (`smoothstep(0.036, 0.010, px)`) and scales Gaussian catchlight hairlines (`instEdge`) with energy conservation so compact buttons (`<= 68 px`) render cleanly without moire or subpixel shimmer.

## Central Glyph Contrast Invariant

The play/pause glyph is rendered by the separate native overlay centered inside `box` (extending to roughly `r <= 0.48` of radius), using dark ink (`#090506`) for materials `1` and `2` and light ink (`cream` / white) for material `3`.

- **Materials 1 & 2**: the central cap/crown (`r <= 0.54`) avoids dark specular voids or high-frequency noise, maintaining high luminance and WCAG 2.1 contrast well above `7:1` against dark ink across resting, hovered, and pressed states.
- **Material 3**: Beer-Lambert absorption and a calm center reflection mask (`smoothstep(0.54, 0.88, r)`) keep the inner crystal core deep obsidian-amethyst, maintaining WCAG 2.1 contrast well above `8:1` against white ink across resting, hovered, and pressed states while concentrating lensing fire and sparkle along the outer skirt and rim.

## Uniform Contract

| Slot | Components | Default | Role |
| --- | --- | --- | --- |
| `params[121]` | `(relief, -, lampGain, -)` | `(1, 1, 1, 1)` | Surface brush/flute relief (`x`) and rim lamp gain (`z`) |
| `params[122]` | `(keyR, keyG, keyB, intensity)` | `(copper, 1)` | Studio key light linear RGB and global intensity multiplier |
| `params[123]` | `(fillR, fillG, fillB, bleed)` | `(ice, 1)` | Studio fill light linear RGB and ambient/art color bleed |
| `params[124]` | `(yaw, elev, roughMult, depthMult)` | `(0, 0.74, 1, 1)` | Studio light azimuth/elevation (rad), roughness, and relief depth |
| `params[129..131]` | `dusk`, `warm`, `cool` | Art palette | Subtle ambient tinting and crystal dusk/purple/gold harmony |
| `params[136].w` | `material` | `0` (inactive) | Material selector (`>= 0.5` activates; rounded to `1`, `2`, `3`) |
| `params[137].z` | `opticsReady` | `0` or `1` | Enables scene optics slots when `> 0.` |

## Verification Checklist

1. **Shader compilation**: compile `glass.frag` with `glslangValidator -V --spirv-val` both standalone and with `-DGW_RESOLVE=1`; confirm zero errors or warnings.
2. **Material identity & contrast**: render materials `1`, `2`, and `3` over representative backdrops with both pause and play glyph overlays; confirm central glyph zone (`r <= 0.48`) achieves `>= 7:1` contrast (dark glyph on `1`/`2`, light glyph on `3`) in resting and pressed states.
3. **Interactive & optical reactivity**: verify measurable, smooth visual shifts across `hover`, `pointer` offset, `held`/`press`, `lightYaw`, `roughness`, `intensity`, `key`/`fill` tint, `bg` ambient, and fallback mode (`params[137].z == 0.`).
4. **Rounding & resolve parity**: verify fractional `material` values round cleanly (`m +/- 0.35` produces bit-identical output to `m`) and `GW_RESOLVE=1` at reduced backdrop scales (`0.75`, `0.5`) preserves crisp native button silhouettes.
5. **Compact scale & performance**: render at portrait mobile resolution (`720x1280`) and compact `68 px` button diameter to confirm zero moire/aliasing, and benchmark full-frame Vulkan render cost.
