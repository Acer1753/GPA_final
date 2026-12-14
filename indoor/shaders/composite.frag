#version 410 core
// Final pass: HDR scene + bloom -> screen, or show one G-buffer for debugging.
in vec2 vUV;
out vec4 fragColor;

uniform int uDisplayMode; // see DisplayMode in main.cpp

uniform sampler2D uScene; // HDR lit scene
uniform sampler2D uBloom; // blurred bright pass
uniform bool uBloomEnabled;
uniform float uBloomStrength;
uniform bool uToneMapping;
uniform float uExposure;
uniform bool uGamma;

uniform sampler2D uVolumetric;
uniform bool uVolumetricEnabled;
uniform float uVolumetricWeight;
uniform sampler2D uDebug;

uniform sampler2D gPosition;
uniform sampler2D gNormal;
uniform sampler2D gAmbient;
uniform sampler2D gDiffuse;
uniform sampler2D gSpecular;
uniform sampler2D gEmissive;

// spec: RGB = normalize(v) * 0.5 + 0.5
vec3 visualizeVector(vec4 s) {
    if (s.w < 0.5)
        return vec3(0.0);
    return normalize(s.xyz) * 0.5 + 0.5;
}

void main() {
    vec3 c;
    if (uDisplayMode == 1) {
        c = visualizeVector(texture(gPosition, vUV));
    } else if (uDisplayMode == 2) {
        c = visualizeVector(texture(gNormal, vUV));
    } else if (uDisplayMode == 3) {
        c = texture(gAmbient, vUV).rgb;
    } else if (uDisplayMode == 4) {
        c = texture(gDiffuse, vUV).rgb;
    } else if (uDisplayMode == 5) {
        c = texture(gSpecular, vUV).rgb;
    } else if (uDisplayMode == 6) {
        c = texture(gEmissive, vUV).rgb;
    } else if (uDisplayMode == 7) {
        c = texture(uBloom, vUV).rgb * uBloomStrength;
    } else if (uDisplayMode == 8 || uDisplayMode == 11) {
        c = vec3(texture(uDebug, vUV).r);
    } else if (uDisplayMode == 9 || uDisplayMode == 10 || uDisplayMode == 12) {
        c = texture(uDebug, vUV).rgb;
    } else {
        c = texture(uScene, vUV).rgb;
        if (uBloomEnabled)
            c += texture(uBloom, vUV).rgb * uBloomStrength;
        if (uVolumetricEnabled)
            c += texture(uVolumetric, vUV).rgb * uVolumetricWeight;
        if (uToneMapping)
            c = vec3(1.0) - exp(-c * uExposure);
        if (uGamma)
            c = pow(max(c, vec3(0.0)), vec3(1.0 / 2.2));
    }
    fragColor = vec4(clamp(c, 0.0, 1.0), 1.0);
}
