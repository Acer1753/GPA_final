#version 460 core

layout(location = 0) out vec4 outHdrColor;
layout(location = 1) out vec4 outBrightColor;

#include "outdoor_gbuffer.glsl"
layout(binding = 10) uniform sampler2DArray u_csmTexArray;

uniform mat4 u_pixelToWorld;
uniform vec3 u_cameraPos;
uniform mat4 u_playerViewMat;
uniform mat4 u_playerProjMat;
uniform mat4 u_lightVP[3];
uniform int u_enableCSM;
uniform int u_visualizeCSM;

const vec3 LIGHT_DIR = normalize(vec3(0.4, 0.5, 0.8));
const vec3 LIGHT_IA = vec3(0.2);
const vec3 LIGHT_ID = vec3(0.64);
const vec3 LIGHT_IS = vec3(0.16);

float evalCascadeShadow(int cascadeIdx, vec3 worldPos, float ndotl) {
    vec4 lightClip = u_lightVP[cascadeIdx] * vec4(worldPos, 1.0);
    vec3 proj = (lightClip.xyz / lightClip.w) * 0.5 + 0.5;
    if (proj.x < 0.0 || proj.x > 1.0 || proj.y < 0.0 || proj.y > 1.0 || proj.z > 1.0) {
        return -1.0;
    }

    float baseBias = (cascadeIdx == 0) ? 0.0006 : ((cascadeIdx == 1) ? 0.0012 : 0.0024);
    float bias = max(baseBias * (1.0 - ndotl), 0.00025);
    vec2 texelSize = 1.0 / vec2(textureSize(u_csmTexArray, 0).xy);

    float shadow = 0.0;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            vec2 sampleUV = clamp(proj.xy + vec2(x, y) * texelSize, vec2(0.0), vec2(1.0));
            float pcfDepth = texture(u_csmTexArray, vec3(sampleUV, float(cascadeIdx))).r;
            shadow += (proj.z - bias > pcfDepth) ? 1.0 : 0.0;
        }
    }
    return shadow / 9.0;
}

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    float depth = texelFetch(gLinearDepth, pixel, 0).r;
    if (depth <= 0.0) {
        outHdrColor = vec4(0.0, 0.0, 0.0, 1.0);
        outBrightColor = vec4(0.0);
        return;
    }

    vec3 worldPos = worldPosition(u_pixelToWorld, depth);
    vec3 N = surfaceNormal(pixel);
    vec4 material = texelFetch(gMaterial, pixel, 0);
    vec3 Kd = material.rgb;
    vec3 Ks = material.aaa;
    float shininess = mix(1.0, 32.0, material.a);

    vec3 V = normalize(u_cameraPos - worldPos);
    vec3 H = normalize(LIGHT_DIR + V);

    float ndotl = max(dot(N, LIGHT_DIR), 0.0);
    float spec = (ndotl > 0.0 && shininess > 0.0) ? pow(max(dot(N, H), 0.0), shininess) : 0.0;

    vec4 playerViewPos = u_playerViewMat * vec4(worldPos, 1.0);
    float playerDepth = -playerViewPos.z;
    int primaryCascade = (playerDepth <= 50.0) ? 0 : ((playerDepth <= 200.0) ? 1 : 2);

    float shadow = 0.0;
    if (u_enableCSM != 0 && ndotl > 0.0) {
        float s = -1.0;
        if (playerDepth >= 0.0 && playerDepth <= 500.0) {
            s = evalCascadeShadow(primaryCascade, worldPos, ndotl);
        }
        if (s < 0.0) {
            for (int c = 0; c < 3; ++c) {
                s = evalCascadeShadow(c, worldPos, ndotl);
                if (s >= 0.0) {
                    break;
                }
            }
        }
        shadow = max(s, 0.0);
    }

    vec3 litColor = LIGHT_IA * Kd + (1.0 - shadow) * (LIGHT_ID * Kd * ndotl + LIGHT_IS * Ks * spec);

    if (u_visualizeCSM != 0) {
        vec4 playerClip = u_playerProjMat * playerViewPos;
        if (playerClip.w > 0.0) {
            vec3 pNDC = playerClip.xyz / playerClip.w;
            if (abs(pNDC.x) <= 1.0 && abs(pNDC.y) <= 1.0 && playerDepth >= 1.0 && playerDepth <= 500.0) {
                vec3 cascadeTint = (primaryCascade == 0)
                    ? vec3(1.0, 0.0, 0.0)
                    : ((primaryCascade == 1) ? vec3(0.0, 1.0, 0.0) : vec3(0.0, 0.0, 1.0));
                litColor = mix(litColor, cascadeTint, 0.35);
            }
        }
    }

    // Distance fog matching starter (MIN_DIST = 350, MAX_DIST = 400, FOG_COLOR = black)
    float dis = distance(worldPos, u_cameraPos);
    float fogFactor = clamp((400.0 - dis) / (400.0 - 350.0), 0.0, 1.0);
    fogFactor = fogFactor * fogFactor;
    litColor *= fogFactor;

    outHdrColor = vec4(litColor, 1.0);
    outBrightColor = vec4(0.0);
}
