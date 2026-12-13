#version 460 core

in vec3 f_viewVertex;
in vec3 f_emissiveColor;

layout(location = 0) out vec4 outHdrColor;
layout(location = 1) out vec4 outBrightColor;

layout(location = 10) uniform int u_forwardMode;

void main() {
    float dis = length(f_viewVertex);
    float fogFactor = clamp((400.0 - dis) / (400.0 - 350.0), 0.0, 1.0);
    fogFactor = fogFactor * fogFactor;
    vec3 color = f_emissiveColor * fogFactor;

    outHdrColor = vec4(color, 1.0);
    outBrightColor = (u_forwardMode == 1) ? vec4(color, 1.0) : vec4(0.0);
}
