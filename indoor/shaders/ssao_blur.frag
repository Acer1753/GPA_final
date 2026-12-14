#version 410 core
in vec2 vUV;
out vec4 fragColor;

uniform sampler2D uInput;

void main() {
    vec2 texel = 1.0 / vec2(textureSize(uInput, 0));
    float sum = 0.0;
    for (int x = -2; x < 2; x++)
        for (int y = -2; y < 2; y++)
            sum += texture(uInput, vUV + vec2(x, y) * texel).r;
    fragColor = vec4(vec3(sum / 16.0), 1.0);
}
