#version 460 core

in vec2 f_uv;
out vec4 fragColor;

layout(binding = 0) uniform sampler2D u_image;

uniform int u_horizontal;
uniform float u_splitX; // Normalized viewport split X (0.0 when playerOnly)

const float WEIGHTS[5] = float[5](0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216);

vec2 clampViewportUV(vec2 sampleUV, vec2 originUV) {
    if (u_splitX > 0.0) {
        if (originUV.x < u_splitX) {
            sampleUV.x = min(sampleUV.x, u_splitX - 0.001);
        } else {
            sampleUV.x = max(sampleUV.x, u_splitX + 0.001);
        }
    }
    return clamp(sampleUV, vec2(0.0), vec2(1.0));
}

void main() {
    vec2 texOffset = 1.0 / vec2(textureSize(u_image, 0));
    vec3 result = texture(u_image, f_uv).rgb * WEIGHTS[0];

    vec2 stepDir = (u_horizontal != 0) ? vec2(texOffset.x, 0.0) : vec2(0.0, texOffset.y);
    for (int i = 1; i < 5; ++i) {
        vec2 offset = stepDir * float(i);
        result += texture(u_image, clampViewportUV(f_uv + offset, f_uv)).rgb * WEIGHTS[i];
        result += texture(u_image, clampViewportUV(f_uv - offset, f_uv)).rgb * WEIGHTS[i];
    }

    fragColor = vec4(result, 1.0);
}
