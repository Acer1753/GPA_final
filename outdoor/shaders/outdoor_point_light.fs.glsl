#version 460 core

in vec4 f_lightPosRadius;
in vec4 f_lightColorIntensity;

layout(location = 0) out vec4 outHdrColor;
layout(location = 1) out vec4 outBrightColor;

#include "outdoor_gbuffer.glsl"
uniform mat4 u_pixelToWorld;
uniform vec3 u_cameraPos;

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    float depth = texelFetch(gLinearDepth, pixel, 0).r;
    if (depth <= 0.0) {
        discard;
    }

    vec3 worldPos = worldPosition(u_pixelToWorld, depth);
    vec3 toLight = f_lightPosRadius.xyz - worldPos;
    float d2 = dot(toLight, toLight);
    float radius = f_lightPosRadius.w;
    if (d2 >= radius * radius) {
        discard;
    }

    vec3 N = surfaceNormal(pixel);
    vec4 material = texelFetch(gMaterial, pixel, 0);
    vec3 Kd = material.rgb;
    vec3 Ks = material.aaa;
    float shininess = mix(1.0, 32.0, material.a);

    float d = sqrt(max(d2, 1e-6));
    vec3 L = toLight / d;
    vec3 V = normalize(u_cameraPos - worldPos);
    vec3 H = normalize(L + V);

    float diff = max(dot(N, L), 0.0);
    float spec = (diff > 0.0 && shininess > 0.0) ? pow(max(dot(N, H), 0.0), shininess) : 0.0;

    float window = clamp(1.0 - d2 / (radius * radius), 0.0, 1.0);
    float att = (window * window) / (1.0 + d2);

    vec3 radiance = f_lightColorIntensity.rgb * f_lightColorIntensity.w * att;
    vec3 color = radiance * (Kd * diff + Ks * spec);

    float dis = distance(worldPos, u_cameraPos);
    float fogFactor = clamp((400.0 - dis) / (400.0 - 350.0), 0.0, 1.0);
    fogFactor = fogFactor * fogFactor;
    color *= fogFactor;

    outHdrColor = vec4(color, 0.0);
    outBrightColor = vec4(0.0);
}
