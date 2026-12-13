#version 460 core

in vec2 f_uv;
out vec4 fragColor;

layout(binding = 0) uniform sampler2D u_hdrTex;
layout(binding = 1) uniform sampler2D u_bloomTex;
#include "outdoor_gbuffer.glsl"
layout(binding = 10) uniform sampler2D u_hizTex;

uniform mat4 u_pixelToWorld[2];
uniform int u_displayMode;
uniform int u_enableBloom;
uniform float u_bloomStrength;
uniform int u_hizDisplayLevel;
uniform mat4 u_invPlayerProj;
uniform vec4 u_playerNormRect; // (x0, y0, w, h) in [0, 1]

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    if (u_displayMode == 0) {
        vec3 color = texture(u_hdrTex, f_uv).rgb;
        if (u_enableBloom != 0) {
            color += texture(u_bloomTex, f_uv).rgb * u_bloomStrength;
        }
        fragColor = vec4(color, 1.0);
    } else if (u_displayMode == 1) {
        float depth = texelFetch(gLinearDepth, pixel, 0).r;
        int view = f_uv.x < u_playerNormRect.x ? 0 : 1;
        vec3 pos = worldPosition(u_pixelToWorld[view], depth);
        vec3 v = depth > 0.0 && length(pos) > 1e-6 ? normalize(pos) * 0.5 + 0.5 : vec3(0.0);
        fragColor = vec4(v, 1.0);
    } else if (u_displayMode == 2) {
        float depth = texelFetch(gLinearDepth, pixel, 0).r;
        vec3 v = depth > 0.0 ? surfaceNormal(pixel) * 0.5 + 0.5 : vec3(0.0);
        fragColor = vec4(v, 1.0);
    } else if (u_displayMode >= 3 && u_displayMode <= 5) {
        vec4 material = texelFetch(gMaterial, pixel, 0);
        fragColor = vec4(u_displayMode == 5 ? material.aaa : material.rgb, 1.0);
    } else {
        // Hi-Z depth mipmap visualization in player viewport
        if (f_uv.x >= u_playerNormRect.x && f_uv.x <= u_playerNormRect.x + u_playerNormRect.z &&
            f_uv.y >= u_playerNormRect.y && f_uv.y <= u_playerNormRect.y + u_playerNormRect.w) {
            vec2 localUV = (f_uv - u_playerNormRect.xy) / u_playerNormRect.zw;
            float depthVal = textureLod(u_hizTex, localUV, float(u_hizDisplayLevel)).r;
            vec4 ndcV = vec4(localUV.x * 2.0 - 1.0, localUV.y * 2.0 - 1.0, depthVal * 2.0 - 1.0, 1.0);
            vec4 viewV = u_invPlayerProj * ndcV;
            viewV /= viewV.w;
            float d = clamp(-viewV.z / 512.0, 0.0, 1.0);
            fragColor = vec4(d, d, d, 1.0);
        } else {
            // Keep God view properly tone-mapped while player viewport displays raw Hi-Z depth
            vec3 gc = max(texture(u_hdrTex, f_uv).rgb, vec3(0.0));
            fragColor = vec4(pow(gc / (1.0 + gc), vec3(1.0 / 2.2)), 1.0);
        }
    }
}
