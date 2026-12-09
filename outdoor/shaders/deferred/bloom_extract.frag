#version 460 core
// Bloom step 1: keep only pixels brighter than the threshold.
in vec2 vUV;
out vec4 fragColor;
uniform sampler2D uScene;
uniform float uThreshold;

void main() {
    vec3 c = texture(uScene, vUV).rgb;
    float luminance = dot(c, vec3(0.2126, 0.7152, 0.0722));
    // soft knee so the cut-off is not a hard edge
    float w = clamp((luminance - uThreshold) / max(uThreshold * 0.5, 1e-4), 0.0, 1.0);
    fragColor = vec4(c * w, 1.0);
}
