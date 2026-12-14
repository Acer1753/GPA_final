#version 410 core
in vec3 vWorldPos;
in vec2 vUV;

uniform bool uAlphaCutout;
uniform sampler2D uDiffuseMap;

void main() {
    if (uAlphaCutout && texture(uDiffuseMap, vUV).a < 0.5)
        discard;
}
