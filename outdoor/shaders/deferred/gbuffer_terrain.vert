#version 460 core
// Geometry pass for the terrain. Same displacement as the starter terrainProcess(), but outputs
// world-space data for the G-buffer. Uniform locations must match SceneRenderer::setUpShader()
// because TerrainSceneObject::update() sets them by location.
layout(location = 0) in vec3 v_vertex;

layout(location = 0) uniform mat4 modelMat;
layout(location = 5) uniform sampler2D elevationMap; // texture unit 3
layout(location = 6) uniform sampler2D normalMap;    // texture unit 2
layout(location = 7) uniform mat4 viewMat;
layout(location = 8) uniform mat4 projMat;
layout(location = 9) uniform mat4 terrainVToUVMat;

out vec3 vWorldPos;
out vec3 vWorldNormal;
out vec2 vUV;

void main() {
    vec4 worldV = modelMat * vec4(v_vertex, 1.0);
    vec4 uv = terrainVToUVMat * worldV;
    uv.y = uv.z;
    worldV.y = texture(elevationMap, uv.xy).r;
    // the terrain normal map is indexed by world position, so it is already in world space
    vec3 n = texture(normalMap, uv.xy).rgb * 2.0 - 1.0;

    vWorldPos = worldV.xyz;
    vWorldNormal = n;
    vUV = uv.xy;
    gl_Position = projMat * viewMat * worldV;
}
