#version 460 core

layout(local_size_x = 256, local_size_y = 1, local_size_z = 1) in;

struct DrawCommand {
    uint count;
    uint instanceCount;
    uint firstIndex;
    uint baseVertex;
    uint baseInstance;
};

struct InstanceTransform {
    vec4 posAndLayer;
    vec4 rotQuat;
};

layout(std430, binding = 0) buffer CsmDrawCommandsBlock {
    DrawCommand commands[]; // 3 cascades * 4 meshes = 12 commands
};

layout(std430, binding = 1) readonly buffer CullSphereBlock {
    vec4 cullSpheres[];
};

layout(std430, binding = 2) readonly buffer InstanceTransformBlock {
    InstanceTransform instanceTransforms[];
};

layout(std430, binding = 3) writeonly buffer CsmVisibleInstanceBlock {
    InstanceTransform csmVisibleInstances[];
};

uniform uint u_shadowStart;      // meshStarts[1]
uniform uint u_shadowCount;      // totalInstances - meshStarts[1]
uniform uint u_shadowOffsets[5]; // local offsets for bush01, bush05, buildingV2, buildingV1
uniform vec4 u_csmPlanes[18];    // 3 cascades * 6 normalized frustum planes

uint findShadowMesh(uint localIdx) {
    if (localIdx < u_shadowOffsets[1]) return 0u;
    if (localIdx < u_shadowOffsets[2]) return 1u;
    if (localIdx < u_shadowOffsets[3]) return 2u;
    return 3u;
}

void main() {
    uint tid = gl_GlobalInvocationID.x;
    uint totalWork = u_shadowCount * 3u;
    if (tid >= totalWork) {
        return;
    }

    uint cascade = tid / u_shadowCount;
    uint localIdx = tid - cascade * u_shadowCount;
    uint rawIdx = u_shadowStart + localIdx;
    uint meshSlot = findShadowMesh(localIdx);

    vec4 sphere = cullSpheres[rawIdx];
    uint planeBase = cascade * 6u;
    for (int i = 0; i < 6; ++i) {
        vec4 plane = u_csmPlanes[planeBase + uint(i)];
        if (dot(plane.xyz, sphere.xyz) + plane.w < -sphere.w) {
            return;
        }
    }

    uint cmdIdx = cascade * 4u + meshSlot;
    uint dstOffset = atomicAdd(commands[cmdIdx].instanceCount, 1u);
    csmVisibleInstances[commands[cmdIdx].baseInstance + dstOffset] = instanceTransforms[rawIdx];
}
