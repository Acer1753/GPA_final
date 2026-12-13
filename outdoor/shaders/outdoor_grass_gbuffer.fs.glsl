#version 460 core

#define WRITE_GBUFFER
#include "outdoor_gbuffer.glsl"

in vec3 f_worldNormal;
in vec2 f_uv;
flat in float f_texLayer;

layout(binding = 4) uniform sampler2DArray u_instancedTexArray;

void main() {
    vec3 albedo = texture(u_instancedTexArray, vec3(f_uv, f_texLayer)).rgb;
    writeSurface(f_worldNormal, albedo, 0.0);
}
