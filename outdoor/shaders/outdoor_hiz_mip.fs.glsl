#version 460 core

layout(binding = 0) uniform sampler2D u_hizTex;

uniform int u_prevLevel;

void main() {
    // GL_TEXTURE_BASE_LEVEL is set to (level - 1) on the CPU, so LOD 0 always references the previous level
    ivec2 prevSize = textureSize(u_hizTex, 0);
    ivec2 currSize = max(ivec2(1), prevSize / 2);
    ivec2 currCoord = ivec2(gl_FragCoord.xy);
    ivec2 p = currCoord * 2;

    float d00 = texelFetch(u_hizTex, clamp(p + ivec2(0, 0), ivec2(0), prevSize - 1), 0).r;
    float d10 = texelFetch(u_hizTex, clamp(p + ivec2(1, 0), ivec2(0), prevSize - 1), 0).r;
    float d01 = texelFetch(u_hizTex, clamp(p + ivec2(0, 1), ivec2(0), prevSize - 1), 0).r;
    float d11 = texelFetch(u_hizTex, clamp(p + ivec2(1, 1), ivec2(0), prevSize - 1), 0).r;

    float maxD = max(max(d00, d10), max(d01, d11));

    bool extraX = ((prevSize.x & 1) != 0) && (currCoord.x == currSize.x - 1);
    bool extraY = ((prevSize.y & 1) != 0) && (currCoord.y == currSize.y - 1);

    if (extraX) {
        float d20 = texelFetch(u_hizTex, clamp(p + ivec2(2, 0), ivec2(0), prevSize - 1), 0).r;
        float d21 = texelFetch(u_hizTex, clamp(p + ivec2(2, 1), ivec2(0), prevSize - 1), 0).r;
        maxD = max(maxD, max(d20, d21));
    }
    if (extraY) {
        float d02 = texelFetch(u_hizTex, clamp(p + ivec2(0, 2), ivec2(0), prevSize - 1), 0).r;
        float d12 = texelFetch(u_hizTex, clamp(p + ivec2(1, 2), ivec2(0), prevSize - 1), 0).r;
        maxD = max(maxD, max(d02, d12));
    }
    if (extraX && extraY) {
        float d22 = texelFetch(u_hizTex, clamp(p + ivec2(2, 2), ivec2(0), prevSize - 1), 0).r;
        maxD = max(maxD, d22);
    }

    gl_FragDepth = maxD;
}
