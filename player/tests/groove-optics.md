# Groove Turntable Optics Recipe

Procedural surface specification for `grooveSurface(vec2 p, vec3 bg)` in `shaders/groove.glsl`.

## Spatial Layout

All geometry is normalized to the square hero art box `params[4]` (`side = min(w, h)`, top-left origin, `+y` downward) and contained within the plinth footprint (`[-0.490, +0.490]` with corner radius `0.056`). Only soft ambient and directional cast shadow extends beyond the plinth edge, clamping out cleanly at `max(|qx|, |qy|) = 0.60`.

- **Platter and record center**: `(-0.015, +0.012)` — virtually centered while reserving clean upper-right clearance for the tonearm gimbal and counterweight.
- **Platter well**: recessed circular channel (`r = 0.449..0.458`) milled into the dark anodized plinth.
- **Machined platter skirt**: `r = 0.422..0.449` with outer chamfer, recessed strobe slope carrying two concentric staggered rows of diamond-cut bosses (`72` primary at `r = 0.4362`, `108` secondary at `r = 0.4424`) rotating with `diskAngle`, and a damped matte vulcanized-rubber mat lip (`r = 0.419..0.4242`).
- **Vinyl record**: exact radius `0.420 * side`, partitioned into outer bevel (`0.414..0.420`), lead-in mirror band (`0.404..0.414`), five micro-groove tracks separated by four glossy quiet-groove dividers (`0.184..0.404`), and mirror-black lead-out lacquer with spiral thread and lock groove (`0.155..0.184`).
- **Die-cut rotating label**: `r = 0.155`, sampling `printAt(0, uv)` rotated by `-diskAngle`, shaded as matte cardstock with subtle fiber grain and stamper pressing rings (`r = 0.145`, `r = 0.074`).
- **Record stabilizer weight and spindle**: `r = 0.044` dark-titanium knurled puck (`48` rotating flutes), rubber grip waist (`0.025..0.033`), recessed collar, and polished chrome tapered spindle pin (`r = 0.011`).
- **Upper-right articulated tonearm**: pivot gimbal at `(+0.372, -0.340)`, three-piece cylindrical counterweight extending rearward (`[-0.104, -0.055]` in arm-local coordinates), tapered chrome shaft with `22°` J-bend into a knurled bayonet collar, anodized obsidian headshell with twin gold cartridge screws, curved chrome finger lift, copper moving-coil cartridge nose, anti-skate micro-dial, and fixed plinth rest cradle at `(+0.401, -0.201)` aligned with the parked arm angle.
- **Corner instruments**: upper-left recessed dual-needle tungsten-backlit VU meter (`(-0.378, -0.398)`, driven by `params[127].xy`), lower-left knurled rotary speed/spin knob with status jewel (`(-0.394, +0.394)`), and lower-right chamfered strobe prism hood (`(+0.396, +0.396)`) projecting a narrow amber fan beam inward onto the strobe markings.

## Lighting and Material Model

All shading operates in pre-tonemap linear RGB under a coherent three-point studio rig anchored to `lightYaw` (`params[124].x`) and `lightElev` (`params[124].y`, defaulting to `0.78 rad` when `<= 0.001`):

1. **Key softbox**: azimuth `lightYaw - 2.28 rad`, elevation `lightElev`, warm champagne-pearl tint (`mix(pearl, warmLamp, 0.30)`). Drives primary anisotropic reflections and directional cast shadows.
2. **Warm rim strip**: azimuth `lightYaw + 1.08 rad`, elevation `0.62 * lightElev`, linear `warmLamp` (`params[122].rgb`) scaled by `lampGain` (`params[121].z`). Supplies bronze-copper reflections along the opposing platter arc and vinyl bowtie.
3. **Cool fill strip**: azimuth `lightYaw - 0.58 rad`, elevation `0.74 * lightElev`, linear `coolLamp` (`params[123].rgb`). Provides metallic warm/cool edge separation.

Surface reflectance uses an analytical Ward-Duer anisotropic specular lobe paired with Schlick metallic Fresnel and a stretched three-tap studio environment lookup:

- **Turned circular hardware** (platter, strobe bosses, weight, turret, corner knob) uses circumferential tangents to produce radial starburst highlights.
- **Milled plinth** uses horizontal tangents with dual-scale brushed aluminum grain (`brushedRelief = params[121].x`) and subtle chamfer burnishing (`wear = params[121].w`).
- **Vinyl grooves** combine circumferential anisotropy with anti-aliased multi-scale radial normal perturbation (`grooveDef = params[121].y`) damped smoothly by pixel pitch `1 / side` to avoid moire at compact sizes. The eight music bands (`params[125..126]`) gently modulate per-band pressing density without strobing or luminance flashing.
- **Chamfer edge glints** use Gaussian falloff (`grEdgeGlint`) rather than wide-tailed Lorentzians so specular hairlines stay crisp without blooming across recessed shadow wells.

## Articulation and Shadows

Tonearm angle solves the law of cosines from pivot `(+0.372, -0.340)` to groove radius `mix(0.394, 0.188, state.x)` with effective length `0.5364` and J-bend offset `0.112 rad`, swinging smoothly to the parked cradle (`1.478 rad`) as `needleLift` (`params[120].z`) rises past `0.36`.

Cast shadows use a two-pass height-aware projection along the key light vector: a coarse lookup estimates local arm elevation, and a second evaluation at that exact height tightens contact shadow penumbra directly under the lowered headshell while keeping the elevated shaft shadow softer and further displaced. Raising `needleLift` lifts and softens the headshell shadow continuously.

## Uniform Contract

| Slot | Components | Default | Role |
| --- | --- | --- | --- |
| `params[120]` | `(diskAngle, angularVel, needleLift, musicEnergy)` | `(0, 0, 0, 0)` | Platter angle (rad), spin rate (rad/s), arm cue lift (`0..1`), smooth level (`0..1`) |
| `params[121]` | `(brushedRelief, grooveDef, lampGain, wear)` | `(1, 1, 1, 1)` | Material multipliers (`0..2`) |
| `params[122]` | `(warmR, warmG, warmB, globalGain)` | `(1, 0.48, 0.14, 1)` | Warm studio lamp linear RGB and overall gain |
| `params[123]` | `(coolR, coolG, coolB, artBleed)` | `(0.2, 0.55, 1, 1)` | Cool fill lamp linear RGB and album-art reflection bleed |
| `params[124]` | `(lightYaw, lightElev, roughMult, depthMult)` | `(0, 0.78, 1, 1)` | Studio light azimuth/elevation (rad), roughness and relief multipliers |
| `params[125..126]` | `8 bands` | `0..1` | Smooth spatial pressing density across outer-to-inner vinyl tracks |
| `params[127]` | `(vuL, vuR, -, -)` | `(0, 0, 0, 0)` | Latched stereo VU needle deflections (`0..1`) |
