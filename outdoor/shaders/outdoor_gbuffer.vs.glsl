#version 460 core

layout(location = 0) in vec3 v_vertex;
layout(location = 1) in vec3 v_normal;
layout(location = 2) in vec3 v_uv;
layout(location = 3) in vec4 v_tangent; // xyz: tangent, w: bitangent sign

out vec3 f_worldNormal;
out vec3 f_uv;
out vec3 f_worldTangent;
out float f_tangentSign;
flat out int f_pixelMode;

layout(location = 0) uniform mat4 modelMat;
layout(location = 1) uniform int vertexProcessIdx;
layout(location = 2) uniform int pixelProcessId;
layout(location = 5, binding = 3) uniform sampler2D elevationMap;
layout(location = 7) uniform mat4 viewMat;
layout(location = 8) uniform mat4 projMat;
layout(location = 9) uniform mat4 terrainVToUVMat;

void main() {
    vec4 worldV;
    vec3 worldN;
    vec3 uvOut = v_uv;
    vec3 worldT = vec3(1.0, 0.0, 0.0);
    float tanSign = 1.0;

    if (vertexProcessIdx == 3) {
        // Terrain chunk (normalMap is sampled per visible pixel in the fragment shader)
        worldV = modelMat * vec4(v_vertex, 1.0);
        vec4 uv = terrainVToUVMat * worldV;
        uv.y = uv.z;
        worldV.y = texture(elevationMap, uv.xy).r;
        worldN = vec3(0.0, 1.0, 0.0);
        uvOut = uv.xyz;
    } else {
        // Single mesh (magic stone, airplane; both use rigid orthogonal model transforms)
        worldV = modelMat * vec4(v_vertex, 1.0);
        worldN = normalize(mat3(modelMat) * v_normal);
        worldT = normalize(mat3(modelMat) * v_tangent.xyz);
        tanSign = v_tangent.w;
    }

    f_worldNormal = worldN;
    f_uv = uvOut;
    f_worldTangent = worldT;
    f_tangentSign = tanSign;
    f_pixelMode = pixelProcessId;

    gl_Position = projMat * viewMat * worldV;
}
