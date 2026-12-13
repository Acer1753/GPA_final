#version 460 core

#define WRITE_GBUFFER
#include "outdoor_gbuffer.glsl"

in vec3 f_worldNormal;
in vec3 f_uv;
in vec3 f_worldTangent;
in float f_tangentSign;
flat in int f_pixelMode;

layout(location = 4, binding = 0) uniform sampler2D albedoTexture;
layout(location = 6, binding = 2) uniform sampler2D normalMap;
layout(binding = 11) uniform sampler2D u_meshAlbedoTex;
layout(binding = 12) uniform sampler2D u_rockNormalTex;

uniform int u_enableNormalMap;

void main() {
    vec3 albedo = vec3(1.0);
    vec3 N = normalize(f_worldNormal);
    float glossy = 0.0;

    if (f_pixelMode == 7) {
        // Terrain
        albedo = texture(albedoTexture, f_uv.xy).rgb;
        N = normalize(texture(normalMap, f_uv.xy).rgb * 2.0 - 1.0);
    } else if (f_pixelMode == 1) {
        // Magic stone
        albedo = texture(u_meshAlbedoTex, f_uv.xy).rgb;
        if (u_enableNormalMap != 0) {
            vec3 mapN = texture(u_rockNormalTex, f_uv.xy).xyz * 2.0 - 1.0;
            vec3 T = normalize(f_worldTangent);
            T = normalize(T - dot(T, N) * N);
            vec3 B = cross(N, T) * f_tangentSign;
            N = normalize(T * mapN.x + B * mapN.y + N * mapN.z);
        }
        glossy = 1.0;
    } else if (f_pixelMode == 2) {
        // Airplane
        albedo = texture(u_meshAlbedoTex, f_uv.xy).rgb;
        glossy = 1.0;
    }

    writeSurface(N, albedo, glossy);
}
