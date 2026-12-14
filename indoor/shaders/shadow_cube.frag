#version 410 core
in vec3 vWorldPos;
in vec2 vUV;

uniform bool uAlphaCutout;
uniform sampler2D uDiffuseMap;
uniform vec3 uLightPos;
uniform float uFar;

void main() {
    if (uAlphaCutout && texture(uDiffuseMap, vUV).a < 0.5)
        discard;
    gl_FragDepth = length(vWorldPos - uLightPos) / uFar;
}
