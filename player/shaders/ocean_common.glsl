// Shared unified perspective ocean projection and 48-mode Solstice wave field.
// Included by caustic.vert (vertex stage) and water.glsl (fragment stage) so
// refracted caustic cusps lock 1:1 to surface wave crests and contact wakes.

float oceanHorizonPx() {
    float ft = clamp(params[175].x, 0.0, 1.0);
    float szY = max(1.0, params[0].y);
    float waveH = max(1.0, params[2].w);
    float baseLine = params[8].x;
    float dockMode = params[182].z;
    if (dockMode > 0.5) {
        return clamp(baseLine - 0.10 * waveH, 0.0, szY * 0.85);
    }
    if (ft > 1e-4) {
        // Unified single ocean begins cleanly at the Focus horizon line and spans continuously to bottom.
        float skyH = clamp(params[168].x, 0.16, 0.54);
        float listenH = clamp(baseLine - 0.14 * waveH, 0.05 * szY, 0.85 * szY);
        return mix(listenH, skyH * szY, ft);
    }
    if (params[165].w >= 0.5 && params[169].x > 1e-4) {
        float sm = clamp(params[169].x, 0.0, 1.0);
        float wl = clamp(params[169].y, 0.05, 0.95) * szY;
        float listenH = clamp(baseLine - 0.14 * waveH, 0.05 * szY, 0.85 * szY);
        return mix(listenH, wl, sm);
    }
    return clamp(params[3].y - 0.185 * waveH, 0.05 * szY, 0.92 * szY);
}

// Unified perspective camera mapping screen pixel -> horizontal ocean world plane (metres).
// Single continuous projection from horizon to foreground bottom (zero two-waters seam).
vec2 oceanScreenToWorld(vec2 p, out float vNorm, out float footprint) {
    vec2 sz = max(vec2(1.0), params[0].xy);
    float horY = oceanHorizonPx();
    float span = max(16.0, sz.y - horY);
    float ft = clamp(params[175].x, 0.0, 1.0);
    float dockMode = params[182].z;
    vNorm = max(0.0, (p.y - horY) / span);
    float camH = mix(mix(2.25, 2.55, ft), 1.85, dockMode);
    float nearBias = mix(mix(0.24, 0.085, ft), 0.30, dockMode);
    float horizScale = mix(0.56, 0.62, ft);
    float denom = vNorm + nearBias;
    float wz = camH / max(0.035, denom);
    float wx = ((p.x - 0.5 * sz.x) / sz.y) * wz * horizScale;
    footprint = (wz / max(0.035, denom)) / span * 1.45;
    return vec2(wx, wz);
}

vec2 oceanWorldToScreen(vec2 worldPos) {
    vec2 sz = max(vec2(1.0), params[0].xy);
    float horY = oceanHorizonPx();
    float span = max(16.0, sz.y - horY);
    float ft = clamp(params[175].x, 0.0, 1.0);
    float dockMode = params[182].z;
    float camH = mix(mix(2.25, 2.55, ft), 1.85, dockMode);
    float nearBias = mix(mix(0.24, 0.085, ft), 0.30, dockMode);
    float horizScale = mix(0.56, 0.62, ft);
    float wz = max(0.22, worldPos.y);
    float vNorm = (camH / wz) - nearBias;
    float py = horY + vNorm * span;
    float px = 0.5 * sz.x + (worldPos.x / (wz * horizScale)) * sz.y;
    return vec2(px, py);
}

// Footprint-filtered 48-mode wave slope & curvature (Solstice spectral basis).
vec2 oceanSlopeCore(vec2 pos, float footprint, out float curvature) {
    vec2 slope = vec2(0.0);
    float curv = 0.0;
    float ft = clamp(params[175].x, 0.0, 1.0);
    // Scale world position smoothly so ocean-scale swells roll across Focus while tighter obsidian ripples fit Listen.
    vec2 wp = pos * mix(0.82, 0.68, ft);
    float fp = max(0.006, footprint * mix(1.35, 1.05, ft));
    for (int i = 72; i < 120; ++i) {
        vec4 m = params[i];
        float klen = length(m.xy);
        float span = klen * fp;
        if (span >= 3.2) {
            break;
        }
        float phase = dot(m.xy, wp) + m.z;
        float atten = 1.0 - smoothstep(0.95, 3.2, span);
        float amp = m.w * atten;
        slope += m.xy * (amp * cos(phase));
        curv += dot(m.xy, m.xy) * amp * sin(phase);
    }
    curvature = curv;
    return slope;
}

// Small-scale capillary ripples radiating around an immersed glass object (Seek Sphere / Play Orb).
vec2 oceanContactRipples(vec2 p, vec2 centerPx, float radiusPx, float strength, float t) {
    if (radiusPx < 4.0 || strength <= 1e-4) {
        return vec2(0.0);
    }
    vec2 d = (p - centerPx) / max(1.0, radiusPx);
    // Perspective foreshortening on horizontal water plane.
    vec2 q = vec2(d.x, d.y * 3.15);
    float r = length(q);
    if (r < 0.15 || r > 3.8) {
        return vec2(0.0);
    }
    float env = exp(-0.92 * max(0.0, r - 0.65)) * smoothstep(0.15, 0.55, r) * (1.0 - smoothstep(2.6, 3.8, r));
    float ring1 = cos(r * 13.5 - t * 2.4) * 0.68 + cos(r * 23.0 - t * 3.1) * 0.32;
    vec2 dir = q / max(0.02, r);
    return dir * (ring1 * env * strength * 0.18);
}

// Complete wave slope at screen position p (48 sorted ocean modes + object contact ripples + play press wake).
vec2 oceanSlopeAt(vec2 p, vec2 worldPos, float footprint, out float curvature) {
    vec2 g = oceanSlopeCore(worldPos, footprint, curvature);
    float ft = clamp(params[175].x, 0.0, 1.0);
    float t = params[0].w;

    // Seek lens capillary contact ripples where sphere sits on the water.
    vec4 ln = params[18];
    if (ln.z > 4.0) {
        vec2 lensBase = vec2(ln.x, ln.y + 0.88 * ln.z);
        g += oceanContactRipples(p, lensBase, ln.z, mix(0.65, 1.25, ft), t);
    }
    // Play orb gentle broken contact waves + interactive press wake (avoid concentric bullseye rings!).
    vec4 pb = params[5];
    float R = 0.5 * pb.z;
    if (R > 4.0 && params[22].x > 0.5) {
        vec2 orbBase = vec2(pb.x + R, pb.y + pb.w * 0.5 + 0.86 * R);
        g += oceanContactRipples(p, orbBase, R, mix(0.22, 0.34, ft), t * 0.85 + 1.1);
        float age = params[67].w;
        if (age < 3.0) {
            float dummyV, dummyF;
            vec2 orbW = oceanScreenToWorld(orbBase, dummyV, dummyF);
            vec2 wd = worldPos - orbW;
            float wr = length(wd);
            float wwidth = 0.045 + 0.04 * age;
            float wdist = wr - 0.55 * age;
            float wpulse = exp2(-(wdist / wwidth) * (wdist / wwidth)) * exp(-1.65 * age) * smoothstep(0.0, 0.07, age);
            g += wpulse * 0.14 * sin(wdist / (0.014 + 0.003 * age)) * wd / max(0.015, wr);
        }
    }

    float waterAmp = params[183].x > 1e-4 ? clamp(params[183].x, 0.0, 2.0) : 1.0;
    float level = clamp(params[64].x, 0.0, 2.0) * waterAmp;
    return g * level * mix(0.58, 0.96, ft);
}
