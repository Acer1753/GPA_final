#version 410 core
in vec2 vUV;
out vec4 fragColor;

uniform sampler2D uImage;
uniform sampler2D gPosition;
uniform sampler2D gNormal;
uniform vec3 uCameraPos;
uniform int uMode;
uniform float uThickness;
uniform float uDepthThreshold;
uniform float uNormalThreshold;
uniform float uLumaThreshold;
uniform vec3 uEdgeColor;

const float KX[9] = float[](-1.0, 0.0, 1.0, -2.0, 0.0, 2.0, -1.0, 0.0, 1.0);
const float KY[9] = float[](-1.0, -2.0, -1.0, 0.0, 0.0, 0.0, 1.0, 2.0, 1.0);

float luma(vec3 c) {
    return dot(c, vec3(0.299, 0.587, 0.114));
}

float objectEdge(vec2 texel) {
    float dCenter = 0.0;
    vec2 gd = vec2(0.0);
    vec3 gnx = vec3(0.0), gny = vec3(0.0);
    for (int i = 0; i < 9; i++) {
        vec2 uv = vUV + vec2(float(i % 3 - 1), float(1 - i / 3)) * texel;
        vec4 p = texture(gPosition, uv);
        float d = p.w > 0.5 ? length(p.xyz - uCameraPos) : 100.0;
        vec3 n = p.w > 0.5 ? texture(gNormal, uv).xyz : vec3(0.0);
        if (i == 4)
            dCenter = d;
        gd += vec2(KX[i], KY[i]) * d;
        gnx += KX[i] * n;
        gny += KY[i] * n;
    }
    float depthEdge = length(gd) / max(dCenter, 1e-3);
    float normalEdge = sqrt(dot(gnx, gnx) + dot(gny, gny));
    return max(step(uDepthThreshold, depthEdge), step(uNormalThreshold, normalEdge));
}

float imageEdge(vec2 texel) {
    vec2 g = vec2(0.0);
    for (int i = 0; i < 9; i++) {
        vec2 uv = vUV + vec2(float(i % 3 - 1), float(1 - i / 3)) * texel;
        g += vec2(KX[i], KY[i]) * luma(texture(uImage, uv).rgb);
    }
    return smoothstep(uLumaThreshold, uLumaThreshold * 1.5, length(g));
}

void main() {
    vec3 color = texture(uImage, vUV).rgb;
    vec2 texel = uThickness / vec2(textureSize(uImage, 0));
    float edge = 0.0;
    if (uMode == 1)
        edge = objectEdge(texel);
    else if (uMode == 2)
        edge = imageEdge(texel);
    fragColor = vec4(mix(color, uEdgeColor, edge), 1.0);
}
