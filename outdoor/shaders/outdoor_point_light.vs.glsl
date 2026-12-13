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

out vec4 f_lightPosRadius;
out vec4 f_lightColorIntensity;

uniform mat4 u_viewProjMat;

void main() {
    Light light = visibleLights[gl_InstanceID];
    f_lightPosRadius = light.positionRadius;
    f_lightColorIntensity = light.colorIntensity;

    // 1.15x radius guarantees polyhedron encloses the entire analytical sphere of radius R
    vec3 worldPos = light.positionRadius.xyz + v_vertex * (light.positionRadius.w * 1.15);
    gl_Position = u_viewProjMat * vec4(worldPos, 1.0);
}
