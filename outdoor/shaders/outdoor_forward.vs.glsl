#version 460 core

layout(location = 0) in vec3 v_vertex;

struct Light {
    vec4 positionRadius;
    vec4 colorIntensity;
    mat4 model;
};

layout(std430, binding = 4) readonly buffer VisibleLightsBlock {
    Light visibleLights[];
};

out vec3 f_viewVertex;
out vec3 f_emissiveColor;

layout(location = 0) uniform mat4 modelMat;
layout(location = 7) uniform mat4 viewMat;
layout(location = 8) uniform mat4 projMat;
layout(location = 10) uniform int u_forwardMode; // 0 = view frustum lines, 1 = instanced firefly cubes

void main() {
    vec4 worldV;
    if (u_forwardMode == 1) {
        Light light = visibleLights[gl_InstanceID];
        worldV = light.model * vec4(v_vertex, 1.0);
        f_emissiveColor = light.colorIntensity.rgb * light.colorIntensity.w;
    } else {
        worldV = modelMat * vec4(v_vertex, 1.0);
        f_emissiveColor = vec3(1.0, 0.0, 0.0);
    }

    vec4 viewV = viewMat * worldV;
    f_viewVertex = viewV.xyz;
    gl_Position = projMat * viewV;
}
