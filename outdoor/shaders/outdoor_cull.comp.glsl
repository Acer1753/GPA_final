#version 460 core

layout(local_size_x = 256, local_size_y = 1, local_size_z = 1) in;

struct DrawCommand {
    uint count;
    uint instanceCount;
    uint firstIndex;
    uint baseVertex;
    uint baseInstance;
};

layout(std430, binding = 0) buffer DrawCommandsBlock {
    DrawCommand commands[]; // Buildings, grass bins (4 + 3 + 6 + 1), bushes.
};

layout(std430, binding = 1) readonly buffer CullSphereBlock {
    vec4 cullSpheres[]; // xyz: world-space bounding sphere center, w: radius
};

layout(std430, binding = 4) buffer RoutingBlock {
    uvec2 routes[];
};

uniform mat4 u_otherView;
uniform float u_otherFocal;

layout(binding = 0) uniform sampler2D u_hizTex;

uniform uint u_totalInstances;
uniform uint u_meshStarts[6]; // [0..4] start index per mesh, [5] totalInstances
uniform mat4 u_playerView;
uniform mat4 u_playerProj;
uniform vec4 u_frustumPlanes[6];
uniform vec3 u_lodCameraPos;
uniform int u_enableFrustum;
uniform int u_enableHiZ;
uniform int u_numHizLevels;
uniform ivec2 u_hizSize;

uint findMeshIndex(uint idx) {
    if (idx < u_meshStarts[1]) return 0u;
    if (idx < u_meshStarts[2]) return 1u;
    if (idx < u_meshStarts[3]) return 2u;
    if (idx < u_meshStarts[4]) return 3u;
    return 4u;
}

void main() {
    uint idx = gl_GlobalInvocationID.x;
    if (idx >= u_totalInstances) {
        return;
    }

    // Preserve LOD history across occlusion, but invalidate the slot until we pass all tests.
    routes[idx].y = 0xffffffffu;
    uint meshIdx = findMeshIndex(idx);
    vec4 sphere = cullSpheres[idx];
    vec4 viewCenter = u_playerView * vec4(sphere.xyz, 1.0);

    if (u_enableFrustum != 0) {
        // Distance culling beyond depth 400 (matches fog max distance & playerCameraFar)
        float depth = -viewCenter.z;
        if (depth - sphere.w > 400.0 || depth + sphere.w < 0.1) {
            return;
        }

        // View-frustum culling against 6 normalized player frustum planes
        for (int i = 0; i < 6; ++i) {
            if (dot(u_frustumPlanes[i].xyz, sphere.xyz) + u_frustumPlanes[i].w < -sphere.w) {
                return;
            }
        }
    }

    // Hierarchical-Z occlusion culling applied to foliage (0=grassB, 1=bush01, 2=bush05)
    if (u_enableHiZ != 0 && meshIdx < 3u) {
        // Only test spheres fully in front of player near plane
        if (viewCenter.z + sphere.w < -0.1) {
            vec4 clipCenter = u_playerProj * viewCenter;
            vec3 ndcCenter = clipCenter.xyz / clipCenter.w;
            vec2 uv = ndcCenter.xy * 0.5 + 0.5;

            if (all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0)))) {
                vec4 clipNear = u_playerProj * vec4(viewCenter.xy, viewCenter.z + sphere.w, 1.0);
                float sphereNearDepth = (clipNear.z / clipNear.w) * 0.5 + 0.5;

                float minDepth = max(-viewCenter.z - sphere.w, 0.1);
                float halfW = u_playerProj[0][0] * sphere.w / minDepth;
                float vertR = (meshIdx == 0u) ? 0.85 : sphere.w;
                float halfH = u_playerProj[1][1] * vertR / minDepth;

                vec2 halfUv = vec2(halfW, halfH) * 0.5;
                float pxDiameter = max(halfW * float(u_hizSize.x), halfH * float(u_hizSize.y));
                float maxLod = float(max(u_numHizLevels - 1, 0));
                float lod = clamp(floor(log2(max(pxDiameter, 1.0))), 0.0, maxLod);

                vec2 tapHalfUv = halfUv * 0.5;
                vec2 uv00 = clamp(uv - tapHalfUv, vec2(0.0), vec2(1.0));
                vec2 uv10 = clamp(uv + vec2(tapHalfUv.x, -tapHalfUv.y), vec2(0.0), vec2(1.0));
                vec2 uv01 = clamp(uv + vec2(-tapHalfUv.x, tapHalfUv.y), vec2(0.0), vec2(1.0));
                vec2 uv11 = clamp(uv + tapHalfUv, vec2(0.0), vec2(1.0));

                float d00 = textureLod(u_hizTex, uv00, lod).r;
                float d10 = textureLod(u_hizTex, uv10, lod).r;
                float d01 = textureLod(u_hizTex, uv01, lod).r;
                float d11 = textureLod(u_hizTex, uv11, lod).r;
                float maxOccluderDepth = max(max(d00, d10), max(d01, d11));

                if (sphereNearDepth > maxOccluderDepth) {
                    return;
                }
            }
        }
    }

    uint cmdIdx;
    if (meshIdx == 0u) {
        float lodDist = min(length(viewCenter.xyz), distance(sphere.xyz, u_lodCameraPos));
        if (lodDist < 40.0) {
            cmdIdx = 2u + min(uint(lodDist / 10.0), 3u);
        } else if (lodDist < 100.0) {
            cmdIdx = 6u + min(uint((lodDist - 40.0) / 20.0), 2u);
        } else {
            cmdIdx = 9u + min(uint((lodDist - 100.0) / 50.0), 5u);
            // Bound the projected blade shape change in both views. Stagger transitions
            // per patch and use hysteresis to avoid toggling with small camera movements.
            float focal = 0.5 * float(u_hizSize.y) * u_playerProj[1][1];
            float scale = focal / max(0.1, -viewCenter.z - sphere.w);
            if (u_otherFocal > 0.0) {
                float depth = -(u_otherView * vec4(sphere.xyz, 1.0)).z;
                if (depth + sphere.w > 0.0)
                    scale = max(scale, u_otherFocal / max(0.1, depth - sphere.w));
            }
            float jitter = float((idx * 2654435761u) >> 24u) / 255.0;
            float limit = (routes[idx].x == 15u ? 4.6 : 4.2) + 0.3 * jitter;
            // Keep the full LOD 2 silhouette until fog has attenuated nearly all lighting.
            float transition = 382.0 + 10.0 * jitter;
            if (routes[idx].x == 15u) transition -= 4.0;
            if (lodDist > transition && scale < limit)
                cmdIdx = 15u;
        }
    } else {
        cmdIdx = meshIdx >= 3u ? meshIdx - 3u : 15u + meshIdx;
    }

    // Each input reserves exactly one slot, so the sum cannot exceed u_totalInstances.
    uint slot = atomicAdd(commands[cmdIdx].instanceCount, 1u);
    routes[idx] = uvec2(cmdIdx, slot);
}
