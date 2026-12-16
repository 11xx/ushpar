#version 450
#extension GL_GOOGLE_include_directive : require
// Hardware-Rasterized Refracted-Grid HDR Caustic Splatting (Vertex Stage).
// Footprint-filters every caustic wave mode against the actual vertex grid spacing so
// distant horizon triangles never alias into RGB spikes, while foreground & midground waves
// focus right across the physical optical cusp threshold (0.25 * H * A * k^2 ~ 1.35),
// generating razor-sharp interlocking golden-amber & electric-cyan HDR caustic webs!

layout(set = 1, binding = 0, std140) uniform Scene { vec4 params[192]; };
layout(set = 1, binding = 1, std140) uniform Front { vec4 front[190]; };
layout(set = 1, binding = 2, std140) uniform Middle { vec4 middle[190]; };
layout(set = 1, binding = 3, std140) uniform Back { vec4 back[190]; };

#include "ocean_common.glsl"

layout(location = 0) out vec2 vOldPos;
layout(location = 1) out vec2 vNewPos;
layout(location = 2) out vec3 vLightColor;
layout(location = 3) out float vWeight;

const int GRID_X = 200;
const int GRID_Y = 100;

vec3 causticWaveColor(float px) {
    float szX = max(1.0, params[0].x);
    float lensX = params[18].x;
    float t = smoothstep(-0.045, 0.075, (px - lensX) / szX);
    vec3 copper = vec3(1.0, 0.26, 0.016);
    vec3 ice = vec3(0.016, 0.72, 1.0);
    vec3 base = mix(copper, ice, t);
    if (params[137].z == 0.0) {
        return base;
    }
    vec3 lamp = mix(params[122].rgb, params[123].rgb, t);
    float lum = dot(lamp, vec3(0.2126, 0.7152, 0.0722));
    vec3 pal = max(vec3(0.0), mix(vec3(lum), lamp, max(1.0, params[123].w)));
    return mix(base, pal, 0.14);
}

// Compute actual world-space cell size around this grid vertex so wave modes above Nyquist
// are smoothly attenuated -> ZERO jagged aliased triangles near the distant horizon!
float gridCellWorldSpacing(vec2 pxPos, float horY, float footerY) {
    vec2 sz = max(vec2(1.0), params[0].xy);
    float dxPx = (1.20 * sz.x) / float(GRID_X);
    float dyPx = max(2.0, (footerY - horY) / float(GRID_Y));
    float v0, f0, v1, f1, v2, f2;
    vec2 p0 = oceanScreenToWorld(pxPos, v0, f0);
    vec2 px1 = oceanScreenToWorld(pxPos + vec2(dxPx, 0.0), v1, f1);
    vec2 py1 = oceanScreenToWorld(pxPos + vec2(0.0, dyPx), v2, f2);
    return max(length(px1 - p0), length(py1 - p0));
}

// Evaluate multi-directional anisotropic ocean caustic focusing waves calibrated right at the
// smooth physical cusp onset (0.25 * H * A * k^2 ~ 0.92..1.18) so refracted triangles form
// silky interwoven flowing ocean light webs (zero harsh straight Voronoi sticks!).
vec2 causticFocusGrad(vec2 p, vec2 worldPos, float cellSize, float ft) {
    float t = params[0].w;
    float waterAmp = params[183].x > 1e-4 ? clamp(params[183].x, 0.0, 2.0) : 1.0;
    float level = clamp(params[64].x, 0.0, 2.0) * waterAmp;

    // 8 flowing anisotropic ocean wave trains (~7-10 interwoven luminous cells across foreground width).
    const vec2 dirs[8] = vec2[8](
        vec2( 4.2,  5.6),
        vec2(-3.8,  6.4),
        vec2( 6.6, -4.8),
        vec2(-6.2, -5.4),
        vec2( 2.4,  9.2),
        vec2(-8.4,  3.2),
        vec2( 9.0,  6.8),
        vec2(-5.4, 10.6)
    );
    const float amps[8] = float[8](0.044, 0.041, 0.036, 0.033, 0.025, 0.022, 0.016, 0.014);
    const float rates[8] = float[8](1.05, -0.88, 1.26, -1.42, 1.55, -1.68, 1.84, -2.02);

    vec2 wp = worldPos * mix(1.42, 1.38, ft);
    vec2 grad = vec2(0.0);
    for (int i = 0; i < 8; ++i) {
        vec2 k = dirs[i];
        float klen = length(k);
        // Nyquist footprint filter relative to actual vertex cell spacing (kills distant spikes cleanly!).
        float span = klen * cellSize;
        float filt = 1.0 - smoothstep(0.55, 1.65, span);
        if (filt <= 1e-4) {
            continue;
        }
        float phase = dot(k, wp) + t * rates[i] + float(i) * 1.17;
        grad += k * (amps[i] * cos(phase) * filt);
    }

    // Couple organically with the 48-mode Solstice swell so caustics breathe with the ocean waves.
    float curv;
    vec2 baseG = oceanSlopeAt(p, worldPos, max(0.04, cellSize * 0.9), curv);
    return (grad * mix(0.80, 0.96, ft) + baseG * 0.58) * level;
}

void main() {
    int quadId = gl_VertexIndex / 6;
    int corner = gl_VertexIndex % 6;
    int qx = quadId % GRID_X;
    int qy = quadId / GRID_X;

    int dx = (corner == 1 || corner == 2 || corner == 4) ? 1 : 0;
    int dy = (corner == 2 || corner == 4 || corner == 5) ? 1 : 0;

    float gu = float(qx + dx) / float(GRID_X);
    float gv = float(qy + dy) / float(GRID_Y);

    vec2 sz = max(vec2(1.0), params[0].xy);
    float uPx = max(1.0, params[0].z);
    float horY = oceanHorizonPx();
    float ft = clamp(params[175].x, 0.0, 1.0);
    float dockMode = params[182].z;
    // Keep 01 Listen caustics strictly above the Up Next divider rule (zero bleed onto Up Next covers!).
    float footerY = (ft > 0.5 || dockMode > 0.5 || params[7].y <= 1.0)
                        ? sz.y
                        : max(horY + 16.0, params[7].y - 16.0 * uPx);

    float px = mix(-0.10 * sz.x, 1.10 * sz.x, gu);
    float yStart = mix(horY + 2.0, horY + 0.08 * max(16.0, footerY - horY), ft);
    float py = mix(yStart, max(yStart + 4.0, footerY), gv);

    float vNorm, foot;
    vec2 P_old = oceanScreenToWorld(vec2(px, py), vNorm, foot);
    float cellSize = gridCellWorldSpacing(vec2(px, py), yStart, footerY);
    vec2 grad = causticFocusGrad(vec2(px, py), P_old, cellSize, ft);

    // Subtle physical water Cauchy dispersion (warm-gold / ice-cyan edges, zero neon rainbow).
    int ch = gl_InstanceIndex;
    float eta = ch == 0 ? 1.328 : (ch == 1 ? 1.333 : 1.339);
    vec3 chMask = ch == 0 ? vec3(1.0, 0.0, 0.0) : (ch == 1 ? vec3(0.0, 1.0, 0.0) : vec3(0.0, 0.0, 1.0));

    vec3 N = normalize(vec3(-grad.x, 1.0, -grad.y));
    vec3 L_in = normalize(vec3(
        params[165].w >= 0.5 ? clamp(params[165].x * 0.14, -0.18, 0.18) : -0.04,
        -0.94,
        -0.34));
    vec3 T = refract(L_in, N, 1.0 / eta);
    if (dot(T, T) < 1e-4) {
        T = L_in;
    }

    // Smooth focal depth calibrated right at cusp onset; gently tapers near bottom edge to prevent foreground fold-over lines!
    float depthProfile = mix(0.44, 0.84, smoothstep(0.05, 0.50, vNorm)) * mix(1.0, 0.64, smoothstep(0.62, 1.0, vNorm));
    float receiverDepth = mix(0.38, 0.48, ft) * depthProfile;
    vec2 P_new = P_old + T.xz * (receiverDepth / max(0.35, -T.y));

    vec2 scrNew = oceanWorldToScreen(P_new);
    // SDL3 GPU uses Y-up NDC (+1 = top, -1 = bottom) across Vulkan/D3D12/Metal.
    vec2 ndc = vec2((scrNew.x / sz.x) * 2.0 - 1.0, 1.0 - (scrNew.y / sz.y) * 2.0);

    float finU = clamp(px / sz.x, 0.0, 1.0);
    int fi = clamp(int(finU * 189.0), 0, 189);
    float finH = max(front[fi].y, max(middle[fi].y, back[fi].y)) / max(1.0, params[2].w);
    float finBoost = 0.76 + 0.92 * clamp(finH * 2.2, 0.0, 1.3);

    // Sweeping luminous network concentrated in the upper/mid foreground water, tapering gracefully toward corners.
    float nearFade = smoothstep(mix(0.02, 0.09, ft), mix(0.14, 0.26, ft), vNorm);
    float farFade = mix(1.0 - smoothstep(0.62, 0.98, vNorm), mix(1.0, 0.42, smoothstep(0.48, 1.0, vNorm)), ft);
    float dockFade = dockMode > 0.5 ? (1.0 - smoothstep(0.65, 1.0, vNorm)) : 1.0;

    // Clean negative-space quieting behind Focus Title/Artist AND over the Play Orb footprint.
    float quiet = 1.0;
    if (ft > 0.2) {
        vec2 ha = (vec2(px, py) - params[138].xy - 0.5 * params[138].zw) / max(vec2(1.0), vec2(0.70 * params[138].z, 1.45 * params[138].w));
        vec2 hb = (vec2(px, py) - params[139].xy - 0.5 * params[139].zw) / max(vec2(1.0), vec2(0.78 * params[139].z, 1.65 * params[139].w));
        float veil = max(exp2(-(ha.x * ha.x) * (ha.x * ha.x) - ha.y * ha.y), exp2(-(hb.x * hb.x) * (hb.x * hb.x) - hb.y * hb.y));
        quiet *= (1.0 - 0.86 * ft * veil);
    }
    vec4 pb = params[5];
    if (pb.z > 4.0 && dockMode < 0.5) {
        vec2 od = (vec2(px, py) - (pb.xy + 0.5 * pb.zw)) / max(vec2(1.0), vec2(pb.z * 1.45, pb.w * 1.35));
        quiet *= (1.0 - 0.82 * exp2(-dot(od, od)));
    }

    float cGain = clamp(params[64].z, 0.0, 2.0) * (params[182].w > 1e-4 ? clamp(params[182].w, 0.0, 2.0) : 1.0);
    if (params[165].w >= 0.5) {
        int mask = clamp(int(floor(params[174].w + 0.5)), 0, 31);
        if ((mask & 8) == 0) {
            cGain = 0.0;
        } else {
            cGain *= clamp(params[171].w, 0.0, 2.0);
        }
    }

    vOldPos = P_old;
    vNewPos = P_new;
    vLightColor = causticWaveColor(px) * chMask;
    vWeight = finBoost * nearFade * farFade * dockFade * quiet * cGain;
    gl_Position = vec4(ndc, 0.0, 1.0);
}
