#version 460 core
// Bloom step 2: separable 9-tap Gaussian blur (run horizontally and vertically many times).
in vec2 vUV;
out vec4 fragColor;
uniform sampler2D uImage;
uniform bool uHorizontal;

const float weight[5] = float[](0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216);

void main() {
    vec2 texel = 1.0 / vec2(textureSize(uImage, 0));
    vec2 dir = uHorizontal ? vec2(texel.x, 0.0) : vec2(0.0, texel.y);
    vec3 result = texture(uImage, vUV).rgb * weight[0];
    for (int i = 1; i < 5; i++) {
        result += texture(uImage, vUV + dir * float(i)).rgb * weight[i];
        result += texture(uImage, vUV - dir * float(i)).rgb * weight[i];
    }
    fragColor = vec4(result, 1.0);
}
