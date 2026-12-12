#version 460 core

layout(location = 0) in vec3 v_vertex;
layout(location = 1) in vec3 v_normal;
layout(location = 2) in vec2 v_uv;
layout(location = 4) in vec4 i_posAndLayer;
layout(location = 5) in vec4 i_rotQuat;

out vec3 f_worldNormal;
out vec2 f_uv;
flat out float f_texLayer;

layout(location = 7) uniform mat4 viewMat;
layout(location = 8) uniform mat4 projMat;

vec3 rotateByQuat(vec3 v, vec4 q) {
    vec3 t = 2.0 * cross(q.xyz, v);
    return v + q.w * t + cross(q.xyz, t);
}

void main() {
    vec3 worldPos = rotateByQuat(v_vertex, i_rotQuat) + i_posAndLayer.xyz;
    f_worldNormal = rotateByQuat(v_normal, i_rotQuat);
    f_uv = v_uv;
    f_texLayer = i_posAndLayer.w;
    gl_Position = projMat * viewMat * vec4(worldPos, 1.0);
}
