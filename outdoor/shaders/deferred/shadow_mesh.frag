#version 460 core
in vec2 vUV;

uniform sampler2D uDiffuseMap;
uniform bool uAlphaCutout;

void main() {
    if (uAlphaCutout && texture(uDiffuseMap, vUV).a < 0.5)
        discard;
}
