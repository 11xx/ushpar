#version 450
// Hardware-Rasterized Refracted-Grid HDR Caustic Splatting (Fragment Stage).
// Evaluates exact 2D Jacobian area compression (oldArea / newArea) so diverging troughs
// drop strictly to 0 (pitch-dark obsidian) while focused folds flare into white-hot HDR filaments!

layout(set = 3, binding = 0, std140) uniform Scene { vec4 params[192]; };

layout(location = 0) in vec2 vOldPos;
layout(location = 1) in vec2 vNewPos;
layout(location = 2) in vec3 vLightColor;
layout(location = 3) in float vWeight;

layout(location = 0) out vec4 fragCaustic;

void main() {
    if (vWeight <= 1e-5) {
        discard;
    }
    float ft = clamp(params[175].x, 0.0, 1.0);
    float dockMode = params[182].z;
    // Strict hard clip above the 01 Listen Up Next divider line (half-res frag coord * 2.0 = full screen Y).
    if (ft < 0.5 && dockMode < 0.5 && params[7].y > 1.0 && gl_FragCoord.y * 2.0 > params[7].y - 10.0 * max(1.0, params[0].z)) {
        discard;
    }
    vec2 dOldX = dFdx(vOldPos);
    vec2 dOldY = dFdy(vOldPos);
    vec2 dNewX = dFdx(vNewPos);
    vec2 dNewY = dFdy(vNewPos);

    float oldArea = abs(dOldX.x * dOldY.y - dOldX.y * dOldY.x);
    float newArea = abs(dNewX.x * dNewY.y - dNewX.y * dNewY.x);

    // Smooth inverse-area flux conservation: soft floor prevents 1-px spike aliasing while preserving glowing webs!
    float ratio = oldArea / max(newArea, oldArea * 0.085 + 1e-8);
    ratio = min(ratio, 11.0);

    float sharpness = params[183].y > 1e-4 ? clamp(params[183].y, 0.5, 2.0) : 1.0;

    // Two-tier luminous response: silky woven ribbon body (ratio > 1.07) + blazing white-gold/cyan cusp nodes (> 1.85)!
    float floorCut = mix(1.10, 1.06, ft);
    float excess = max(0.0, ratio - floorCut);
    float ribbon = pow(excess, 1.05 * sharpness) * 0.24;
    float hotCusp = pow(max(0.0, ratio - 1.85), 1.42 * sharpness) * 0.22;

    float intensity = min(6.5, (ribbon + hotCusp) * vWeight);
    if (intensity <= 1e-5) {
        discard;
    }
    vec3 col = vLightColor * intensity;
    fragCaustic = vec4(col, intensity);
}
