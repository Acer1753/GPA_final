#version 460 core
// Terrain material (spec): ambient = diffuse = albedo texture, Ks = 0, Ns = 1.
in vec3 vWorldPos;
in vec3 vWorldNormal;
in vec2 vUV;

layout(location = 4) uniform sampler2D albedoTexture; // texture unit 0
// TerrainSceneObject::update() sets this location, so it must exist (and be used) in this program,
// otherwise glUniform1i(2, ...) raises GL_INVALID_OPERATION.
layout(location = 2) uniform int pixelProcessId;

layout(location = 0) out vec4 gPosition;
layout(location = 1) out vec4 gNormal;
layout(location = 2) out vec4 gAmbient;
layout(location = 3) out vec4 gDiffuse;
layout(location = 4) out vec4 gSpecular;
layout(location = 5) out vec4 gEmissive;

void main() {
    if (pixelProcessId < 0)
        discard;
    vec3 albedo = texture(albedoTexture, vUV).rgb;
    gPosition = vec4(vWorldPos, 1.0);
    gNormal = vec4(normalize(vWorldNormal), 1.0);
    gAmbient = vec4(albedo, 1.0);
    gDiffuse = vec4(albedo, 1.0);
    gSpecular = vec4(0.0, 0.0, 0.0, 1.0);
    gEmissive = vec4(0.0);
}
