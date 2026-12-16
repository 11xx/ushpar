// Unified Solstice Ocean & Dark Obsidian Water Plane + Real GPU HDR Caustics.
// Eliminates the Focus two-waters seam completely: ONE continuous perspective ocean plane
// runs from oceanHorizonPx() to bottom, using 4x rotated-grid supersampled 48-mode waves,
// true dielectric water Fresnel (IOR 1.333), hardware-rasterized refracted-grid HDR caustics
// (causticMap), and Tier 1 AOT spectral ray-traced sphere caustic footprints (aotCaustics).

// Integrate the curved bright fin rim over a projected footprint for mirror reflections.
vec3 reflectedBank(vec2 p, float width) {
    vec3 opt = waveOptics();
    float foot = waveFootprint();
    float count = round(190.0 * opt.y);
    float pitch = size.x / count;
    float rhoP = smoothstep(0.65 * foot, 1.8 * foot, pitch);
    float pr;
    float uPos = focusActive() ? focusScreenXToF(p.x, pr) : clamp(p.x / max(1.0, size.x), 0.0, 1.0);
    float j = clamp(uPos * 190.0 - 0.5, 0.0, 188.999);
    int i = int(j);
    vec3 dye = finChroma(colorAt(p.x), opt.z);
    vec3 light = vec3(0.0);
    float bodyGain = mix(0.68, 1.0, clamp(opt.x, 0.25, 1.0));
    for (int b = 2; b >= 0; b--) {
        vec4 a = mix(finAt(b, i), finAt(b, i + 1), fract(j));
        float radial = abs(p.y - a.x);
        float band = 1.0 - smoothstep(-width, width, radial - a.y);
        float cap = bell((radial - a.y) / width);
        float cut = (uPos * count - 0.5) - a.w * (p.y - a.x) * count / size.x;
        float side = 0.5 + 0.5 * rhoP * cos(cut * 6.2831853);
        float focus = bell((p.x - lens.x + size.x * 0.21) * 12.0 / size.x);
        float g = 0.22 + 0.56 * sq(sin(16.0 * p.x / size.x + 2.1 * float(b) + 0.16 * clockTime)) + focus;
        float key = 0.06 + 0.39 * cap + 0.14 * band * side;
        vec3 glass = mix(dye, pearl, 0.16 * cap) * (key * g * bodyGain);
        light = light * (1.0 - 0.52 * band) + glass * mix(0.44, 1.0, band);
    }
    return light;
}

// 4x rotated-grid supersampling over the unified 48-mode ocean wave field (Solstice anti-aliasing).
vec2 oceanFilteredSlope(vec2 p, out vec2 worldPos, out float vNorm, out float curvature) {
    float foot0;
    worldPos = oceanScreenToWorld(p, vNorm, foot0);
    const vec2 offs[4] = vec2[4](
        vec2(-0.375, -0.125),
        vec2( 0.125, -0.375),
        vec2( 0.375,  0.125),
        vec2(-0.125,  0.375)
    );
    vec2 gSum = vec2(0.0);
    float cSum = 0.0;
    for (int s = 0; s < 4; ++s) {
        vec2 ps = p + offs[s];
        float vn, fp;
        vec2 wp = oceanScreenToWorld(ps, vn, fp);
        float cv;
        gSum += oceanSlopeAt(ps, wp, fp, cv);
        cSum += cv;
    }
    curvature = cSum * 0.25;
    return gSum * 0.25;
}

// Two-scale silky HDR filter over the half-res refracted-grid caustic map:
// tight bilinear tent eliminates pixel stepping/dots + wide luminous bloom halo creates Cycles-grade glow!
vec3 sampleGpuCaustics(vec2 uv, vec2 grad, float sharpness) {
    vec2 warped = clamp(uv + grad * 0.0038, vec2(0.003), vec2(0.997));
    vec2 px = 1.0 / max(vec2(1.0), size * 0.5);
    vec2 r1 = px * mix(1.05, 0.72, clamp((sharpness - 0.5) / 1.5, 0.0, 1.0));
    vec2 r2 = px * 2.55;
    vec3 c0 = textureLod(causticMap, warped, 0.0).rgb;
    vec3 ring1 = 0.25 * (
        textureLod(causticMap, clamp(warped + vec2( r1.x,  r1.y), vec2(0.003), vec2(0.997)), 0.0).rgb +
        textureLod(causticMap, clamp(warped + vec2(-r1.x,  r1.y), vec2(0.003), vec2(0.997)), 0.0).rgb +
        textureLod(causticMap, clamp(warped + vec2( r1.x, -r1.y), vec2(0.003), vec2(0.997)), 0.0).rgb +
        textureLod(causticMap, clamp(warped + vec2(-r1.x, -r1.y), vec2(0.003), vec2(0.997)), 0.0).rgb);
    vec3 ring2 = 0.25 * (
        textureLod(causticMap, clamp(warped + vec2( r2.x,  0.0), vec2(0.003), vec2(0.997)), 0.0).rgb +
        textureLod(causticMap, clamp(warped + vec2(-r2.x,  0.0), vec2(0.003), vec2(0.997)), 0.0).rgb +
        textureLod(causticMap, clamp(warped + vec2( 0.0,  r2.y), vec2(0.003), vec2(0.997)), 0.0).rgb +
        textureLod(causticMap, clamp(warped + vec2( 0.0, -r2.y), vec2(0.003), vec2(0.997)), 0.0).rgb);
    vec3 core = 0.44 * c0 + 0.56 * ring1;
    vec3 halo = 0.50 * ring1 + 0.50 * ring2;
    return max(vec3(0.0), core * 0.84 + halo * 0.48);
}

// Sample Tier 1 AOT spectral ray-traced sphere caustic footprint (top half = Play Orb, bottom = Seek Sphere).
vec4 sampleAotSphere(vec2 q, bool isSeekSphere) {
    if (abs(q.x) >= 2.92 || abs(q.y) >= 2.92) {
        return vec4(0.0);
    }
    vec2 uv = q / 2.95 * 0.5 + 0.5;
    uv.y = isSeekSphere ? (0.5 + uv.y * 0.5) : (uv.y * 0.5);
    return textureLod(aotCaustics, clamp(uv, vec2(0.002), vec2(0.998)), 0.0);
}

vec3 reflectedFloor(vec2 p, vec3 bg) {
    float f = max(1.0, field.w);
    float ft = focusT();
    float dockMode = params[182].z;
    bool authored = envAuthored();
    float surfaceMode = authored ? envSurfaceMode() : ft;
    float horY = oceanHorizonPx();
    float footerY = (ft > 0.5 || dockMode > 0.5 || params[7].y <= 1.0) ? size.y : params[7].y;

    if (p.y < horY - 0.14 * f || p.y > footerY + 0.22 * f) {
        return bg;
    }

    float footCut = (ft > 0.5 || dockMode > 0.5 || params[7].y <= 1.0)
                        ? 1.0
                        : (1.0 - smoothstep(-0.05, 0.22, (p.y - footerY) / f));
    float openFocus = smoothstep(-1.8, 2.6, p.y - horY);
    float openListen = smoothstep(-0.06 * f, 0.08 * f, p.y - horY);
    float open = mix(openListen, openFocus, max(ft, surfaceMode)) * footCut;

    // Subtle waterline meniscus sparkle only around glass objects in Focus/waterline mode.
    vec3 meniscusAdd = vec3(0.0);
    if (ft > 0.01 && lens.z > 2.0) {
        float menY = lens.y + 0.88 * lens.z;
        float md = abs(p.y - menY) / max(1.5, 2.8 * unitPx);
        float lProx = bell((p.x - lens.x) / max(8.0, 1.35 * lens.z));
        vec3 menCol = mix(pearl, colorAt(lens.x), 0.45);
        meniscusAdd = menCol * bell(md) * lProx * 0.34 * ft * footCut;
    }
    if (open <= 1e-4) {
        return bg + meniscusAdd;
    }

    vec2 worldPos;
    float vNorm, curvature;
    vec2 grad = oceanFilteredSlope(p, worldPos, vNorm, curvature);

    // Unified perspective incident camera ray & true dielectric Fresnel (IOR = 1.333, F0 = 0.0204).
    float camH = mix(mix(2.25, 2.55, ft), 1.85, dockMode);
    vec3 N = normalize(vec3(-grad.x, 1.0, -grad.y));
    vec3 incident = normalize(vec3(worldPos.x, -camH, worldPos.y));
    vec3 reflected = reflect(incident, N);
    float cosTheta = sat(dot(-incident, N));
    float fresnel = 0.0204 + 0.9796 * pow5(1.0 - cosTheta);

    float refl = clamp(params[64].y, 0.0, 2.0);
    float obsidianContrast = params[183].z > 1e-4 ? clamp(params[183].z, 0.5, 2.0) : 1.0;
    float sharpness = params[183].y > 1e-4 ? clamp(params[183].y, 0.5, 2.0) : 1.0;
    float causticMaster = clamp(params[64].z, 0.0, 2.0) * (params[182].w > 1e-4 ? clamp(params[182].w, 0.0, 2.0) : 1.0);
    if (authored) {
        if (!envHas(8)) {
            causticMaster = 0.0;
        } else {
            float yNorm = p.y / max(1.0, size.y);
            float cBand = causticBandMask(yNorm, params[171].x, params[171].y);
            causticMaster *= clamp(params[171].w, 0.0, 2.0) * cBand;
        }
    }

    // 1. Deep obsidian ocean base (artistic contrast discipline: pitch-dark troughs so HDR caustics pop!).
    vec3 obsidianTrough = vec3(0.00055, 0.00145, 0.00295) / obsidianContrast;
    vec3 surface = mix(bg * 0.14, obsidianTrough, mix(0.84, 0.96, max(ft, surfaceMode)));

    // 2. Submerged refracted fin tails below the waterline in Focus & authored waterline mode (Snell bend + Beer-Lambert).
    float subMode = max(ft, surfaceMode);
    if (subMode > 0.01 && (!authored || envHas(4))) {
        float wlPx = envWaterlinePx(p.x);
        float relY = p.y - wlPx;
        if (relY > -2.0 && relY < 0.42 * f) {
            float subDepth = max(0.0, relY) / max(1.0, 0.35 * f);
            vec3 refrW = refract(incident, N, 1.0 / 1.333);
            float subGain = authored ? clamp(params[174].z, 0.0, 2.0) : 1.15;
            float bendPx = subGain * (10.0 + 36.0 * subDepth) * unitPx;
            vec2 subPt = vec2(p.x + (grad.x * 2.4 + (refrW.x - incident.x) * 3.6) * bendPx,
                              wlPx + max(0.0, relY) * 0.78 + grad.y * bendPx * 1.1);
            vec3 subFins = finsAtUnclipped(subPt, vec3(0.0));
            vec3 absorb = authored ? clamp(params[170].rgb, vec3(0.0), vec3(4.0)) : vec3(0.85, 0.38, 0.22);
            vec3 beer = exp(-absorb * (0.25 + 1.65 * subDepth));
            float subMask = smoothstep(-2.0, 3.0, relY) * (1.0 - smoothstep(0.24 * f, 0.42 * f, relY));
            surface += subFins * beer * (1.0 - 0.55 * fresnel) * 1.15 * subMode * subMask;
        }
    }

    // 3. Real-time hardware-rasterized refracted-grid HDR caustic webs (causticMap)!
    vec2 uv = p / max(vec2(1.0), size);
    if (causticMaster > 1e-5) {
        vec3 gpuCaustics = sampleGpuCaustics(uv, grad, sharpness);
        float transVis = (1.0 - 0.35 * fresnel);
        float distMask = smoothstep(0.0, mix(0.03, 0.09, ft), vNorm);
        // White-gold / ice-white hot ridge tint only on intense HDR caustic intersections.
        float cLum = dot(gpuCaustics, vec3(0.299, 0.587, 0.114));
        vec3 hotCaustic = gpuCaustics + pearl * max(0.0, cLum - 0.52) * 0.36;
        surface += hotCaustic * transVis * distMask * mix(1.05, 1.85, ft);
    }

    // 4. Unified Sky / Artwork Reflection + Glossy Sculpted Liquid-Wave Sheen from Overhead Waveform!
    float horizonY = clamp(params[168].x, 0.18, 0.55);
    float brightKey = clamp(params[184].w, 0.0, 1.0);
    float envExp = (params[183].w > 1e-4 ? clamp(params[183].w, 0.25, 2.0) : 1.0) * mix(1.12, 0.78, brightKey);
    if (ft > 0.01) {
        // Aspect-preserving reflection into the 1:1 baked artEnv sky, broken by dark ocean troughs!
        vec2 baseSkyUV = focusArtEnvUV(vec2(uv.x, horizonY), horizonY);
        float skyH = max(16.0, horizonY * size.y);
        float coverPx = skyH * 1.16;
        float refU = clamp(baseSkyUV.x + (reflected.x * 0.20 + grad.x * 0.52) * (size.x / coverPx) * 0.15, 0.004, 0.996);
        float refElev = clamp(max(0.0, reflected.y) * 1.40, 0.0, 1.0);
        float refV = clamp(1.0 - refElev * 0.92 + grad.y * 0.34, 0.004, 0.996);
        float mipLod = mix(0.10, 2.2, smoothstep(0.0, 0.72, vNorm));
        vec4 envTex = textureLod(artEnv, vec2(refU, refV), mipLod);
        vec3 skyRefl = (!focusAbstract() && (envTex.a > 1e-6 || dot(envTex.rgb, vec3(1.0)) > 1e-6))
                           ? envTex.rgb * envExp
                           : focusAbstractSky(vec2(uv.x, refV * horizonY));
        // Keep sun/sky reflection crisp near the horizon and broken by pitch-black troughs (NEVER a grey-brown fog slab!).
        float crestCatch = smoothstep(-0.04, 0.24, reflected.y + grad.y * 0.55);
        float horBoost = mix(1.32, 0.09, smoothstep(0.0, 0.30, vNorm));
        float envGain = authored ? clamp(params[172].w, 0.0, 2.0) : 1.0;
        surface += skyRefl * refl * envGain * (0.04 + 0.96 * fresnel) * horBoost * mix(0.28, 1.0, crestCatch) * ft;
    }

    // Crisp sun/key directional specular glitter along wave crests facing the authored scene light!
    if (authored && envHas(1)) {
        vec3 L = envLightDir();
        vec3 Lw = normalize(vec3(L.x * 0.72, max(0.10, -L.y * 0.52 + L.z * 0.28), max(0.35, L.z * 0.85)));
        float rDotL = max(0.0, dot(normalize(reflected), Lw));
        float glitter = (pow(rDotL, 64.0) * 1.35 + pow(rDotL, 16.0) * 0.20) * envHighlightGain();
        surface += envLightColor() * glitter * refl * (0.18 + 0.82 * fresnel) * mix(1.0, 0.28, smoothstep(0.0, 0.55, vNorm));
    }

    // Overhead glowing glass waveform area-light specular sheen across the sculpted 3D Solstice ocean waves!
    // Keeps troughs deep obsidian-blue/black while rolling wave crests gleam with fiery amber (left) & electric cyan (right)!
    {
        vec3 waveCol = colorAt(p.x);
        float slopeTilt = clamp(grad.y * 3.8 + grad.x * 0.85, -1.5, 2.5);
        float crestSheen = pow(max(0.0, 0.32 + slopeTilt * 0.65), 3.4);
        float crestGlint = pow(max(0.0, 0.15 + slopeTilt * 0.78), 7.5);
        float sideEnv = mix(0.35, 1.0, smoothstep(0.04, 0.28, abs(uv.x - 0.5)) + smoothstep(0.45, 0.15, vNorm));
        float depthFade = smoothstep(0.01, 0.14, vNorm) * (1.0 - smoothstep(0.72, 1.0, vNorm) * 0.55);
        float orbQuietW = 1.0;
        if (playBox.z > 4.0 && dockMode < 0.5) {
            vec2 od = (p - (playBox.xy + 0.5 * playBox.zw)) / max(vec2(1.0), vec2(playBox.z * 1.5, playBox.w * 1.3));
            orbQuietW = 1.0 - 0.65 * exp2(-dot(od, od));
        }
        vec3 oceanTint = mix(vec3(0.006, 0.042, 0.068), waveCol, 0.74);
        surface += (oceanTint * crestSheen * 0.26 + mix(waveCol, pearl, 0.28) * crestGlint * 0.42)
                 * refl * depthFade * sideEnv * orbQuietW * mix(0.55, 1.05, ft);
    }

    // 5. Mirror reflection of the upright 3D glass waveform fins & ink on the dark water plane.
    float waveDepth = (p.y - max(horY, lineY + 0.02 * f)) / f;
    if (waveDepth > -0.15 && waveDepth < 1.15) {
        float dist = max(0.0, waveDepth);
        // Mirror-reflect p.y across the waterline/fin base, perturbed organically by ocean normal grad!
        float mirrorAxis = mix(lineY + 0.24 * f, max(horY, lineY + 0.30 * f), ft);
        vec2 samplePt = vec2(p.x + grad.x * (28.0 + 75.0 * dist) * unitPx,
                             mirrorAxis - (p.y - mirrorAxis) * mix(0.86, 0.72, ft) + grad.y * (24.0 + 62.0 * dist) * unitPx);
        vec3 refFins = reflectedBank(samplePt, (0.014 + 0.068 * dist) * f);
        if (dist < 0.14) {
            refFins = mix(finsAtUnclipped(samplePt, vec3(0.0)), refFins, smoothstep(0.015, 0.14, dist));
        }
        float refFade = exp(-dist * mix(3.4, 2.9, ft)) * (1.0 - smoothstep(0.62, 1.12, dist));
        float finReflWeight = mix(0.36 + 0.64 * fresnel, 0.24 + 0.76 * fresnel, ft);
        surface += refFins * refl * refFade * finReflWeight * mix(0.92, 0.78, ft);
    }

    // 6. Tier 1 AOT Spectral Ray-Traced Seek Sphere Caustics + Delicate Water Meniscus (NO target rings!).
    if (lens.z > 2.0) {
        float lensBaseY = focusActive() ? lens.y : lineY;
        float lensContactY = max(horY + 2.0 * unitPx, lensBaseY + 0.90 * lens.z);
        vec2 lensFloor = (p - vec2(lens.x, lensContactY)) / max(1.0, lens.z);
        vec2 warp = grad * 5.2 + 0.12 * vec2(sin(lensFloor.y * 4.5 + clockTime * 1.4), cos(lensFloor.x * 3.8 - clockTime * 1.1));
        vec2 lq = lensFloor * vec2(1.0, 3.25) + warp;
        float lRho = length(lq);
        if (lRho < 2.92) {
            vec4 aotLens = sampleAotSphere(lq, true);
            surface *= (1.0 - aotLens.a * mix(0.45, 0.36, ft));
            vec3 lensHue = mix(copper, ice, sat(0.42 + 0.48 * lq.x));
            vec3 lensTint = mix(lensHue, pearl, 0.22);
            // Delicate, thin meniscus ripple threads (suppressed in compact dock where clean color pool looks best).
            float dockQuiet = dockMode > 0.5 ? 0.35 : 1.0;
            vec3 causticAdd = aotLens.rgb * lensTint * causticMaster * mix(0.58, 0.82, ft) * dockQuiet;
            float rimRefl = peak((lRho - 0.98) * 44.0) * 0.14 * refl * (1.0 - smoothstep(1.15, 1.8, lRho));
            // Subtle glowing warm/cool color scatter under the dock sphere matching 03-Library dock!
            vec3 dockPool = dockMode > 0.5 ? (lensHue * bell(lRho * 0.88) * 0.36 * causticMaster) : vec3(0.0);
            surface += (causticAdd + lensTint * rimRefl + dockPool) * (1.0 - smoothstep(2.1, 2.9, lRho));
        }
    }

    // 7. Tier 1 AOT Spectral Ray-Traced Play Orb Molten-Gold Caustics (01 Listen & 09 Focus)!
    vec2 orb = playBox.xy + 0.5 * playBox.zw;
    float R = 0.5 * playBox.z;
    if (R > 2.0 && params[22].x > 0.5 && dockMode < 0.5) {
        float contact = orb.y + 0.90 * R;
        vec2 floorPos = (p - vec2(orb.x, contact)) / max(1.0, R);
        vec2 orbWarp = grad * 6.2 + 0.16 * vec2(sin(floorPos.y * 5.2 - clockTime * 1.3), cos(floorPos.x * 3.8 + clockTime * 1.1));
        vec2 q = floorPos * vec2(0.76, 2.75) + orbWarp;
        q.y += params[67].z * 0.16;
        float rho = length(q);
        if (rho < 2.92) {
            float finish = params[136].w;
            float press = params[67].z;
            float light = params[137].z > 0.0 ? params[122].w : 1.0;
            vec2 mirrorRay = vec2(floorPos.x, floorPos.y - 1.0) + grad * 2.4;
            float mirror = length(mirrorRay);
            float fade = smoothstep(-0.08, 0.12, floorPos.y) * (1.0 - smoothstep(0.12, 0.62, floorPos.y));
            if (finish >= 0.5 && finish < 2.5) {
                bool metal = finish < 1.5;
                vec3 base = metal ? vec3(0.63, 0.68, 0.76) : vec3(1.0, 0.89, 0.71);
                float width = metal ? 0.041 : 0.088;
                float glint = peak((mirror - 0.96) / width) + 0.24 * peak((mirror - 0.79) * 29.0);
                vec3 ray = normalize(vec3(mirrorRay, 0.32 + 0.15 * press));
                vec3 reflection = base * (0.16 * bell(mirror * 1.35) + 0.39 * glint)
                                + softbox(ray, p.x) * (0.11 + 0.36 * glint) * (metal ? 0.45 : 0.20);
                surface *= 1.0 - 0.58 * bell(rho * 0.84);
                surface += refl * reflection * fade * light * (1.0 - smoothstep(1.04, 1.35, mirror));
            } else {
                bool gem = finish >= 2.5;
                vec3 dye = gem ? mix(vec3(0.48, 0.10, 0.98), vec3(1.0, 0.54, 0.11), 0.47 * sat(0.42 + 0.58 * q.x))
                               : vec3(1.0, 0.22, 0.008);
                vec4 aotOrb = sampleAotSphere(q, false);
                surface *= (1.0 - aotOrb.a * 0.52);
                vec3 image = dye * (0.85 * bell(mirror * 1.25)) + mix(dye, vec3(1.0, 0.72, 0.28), 0.35) * (0.28 * bell(rho * 1.45));
                float gain = gem ? 0.42 : max(0.85, params[65].x);
                float liveSpread = clamp(1.0 + curvature * 0.28, 0.45, 2.2);
                vec3 aureole = aotOrb.rgb * mix(dye, vec3(1.0, 0.46, 0.04), 0.38) * (1.55 + 0.32 * liveSpread);
                surface += (causticMaster * aureole + refl * image * fade * 0.82) * gain * light * (1.0 - smoothstep(2.15, 2.90, rho));
            }
        }
    }

    // Keep the 01 Listen fine time ruler subtly legible without erasing water ripples underneath.
    float ruleQuiet = (ft < 0.01 && dockMode < 0.5) ? 0.38 * bell((p.y - rule.y) / (16.0 * unitPx)) : 0.0;
    return mix(bg, surface, open * (1.0 - ruleQuiet)) + meniscusAdd;
}
