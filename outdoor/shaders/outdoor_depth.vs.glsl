#version 460 core

layout(location = 0) in vec3 v_vertex;
layout(location = 4) in vec4 i_posAndLayer;
layout(location = 5) in vec4 i_rotQuat;

layout(location = 0) uniform mat4 modelMat;
layout(location = 1) uniform int vertexProcessIdx;
layout(location = 5, binding = 3) uniform sampler2D elevationMap;
layout(location = 9) uniform mat4 terrainVToUVMat;
layout(location = 10) uniform mat4 u_lightOrCamVP;

vec3 rotateByQuat(vec3 v, vec4 q) {
    vec3 t = 2.0 * cross(q.xyz, v);
    return v + q.w * t + cross(q.xyz, t);
}

void main() {
    vec4 worldV;
    if (vertexProcessIdx == 3) {
        // Terrain chunk
        worldV = modelMat * vec4(v_vertex, 1.0);
        vec4 uv = terrainVToUVMat * worldV;
        uv.y = uv.z;
        worldV.y = texture(elevationMap, uv.xy).r;
    } else if (vertexProcessIdx == 1) {
        // Hardware instanced occluders / shadow casters
        worldV = vec4(rotateByQuat(v_vertex, i_rotQuat) + i_posAndLayer.xyz, 1.0);
    } else {
        // Single mesh (magic stone, airplane)
        worldV = modelMat * vec4(v_vertex, 1.0);
    }

    gl_Position = u_lightOrCamVP * worldV;
}
