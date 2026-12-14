#version 410 core
in vec2 vUV;
out vec4 fragColor;

uniform sampler2D uOcclusion;
uniform vec2 uLightUV;
uniform int uSamples;
uniform float uExposure;
uniform float uDecay;
uniform float uWeight;
uniform float uDensity;
uniform float uFade;

void main() {
    if (uFade <= 0.0) {
        fragColor = vec4(0.0);
        return;
    }
    int n = clamp(uSamples, 1, 256);
    vec2 uv = vUV;
    vec2 delta = (uv - uLightUV) * (uDensity / float(n));
    vec3 color = texture(uOcclusion, uv).rgb;
    float illumination = 1.0;
    for (int i = 0; i < 256; i++) {
        if (i >= n)
            break;
        uv -= delta;
        color += texture(uOcclusion, uv).rgb * illumination * uWeight;
        illumination *= uDecay;
    }
    fragColor = vec4(color * uExposure * uFade, 1.0);
}
