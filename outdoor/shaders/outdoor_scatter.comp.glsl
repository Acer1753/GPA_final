#version 460 core

layout(local_size_x = 256) in;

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

layout(std430, binding = 0) buffer DrawCommandsBlock { DrawCommand commands[]; };
layout(std430, binding = 2) readonly buffer TransformBlock { InstanceTransform transforms[]; };
layout(std430, binding = 3) writeonly buffer VisibleBlock { InstanceTransform visible[]; };
layout(std430, binding = 4) readonly buffer RoutingBlock { uvec2 routes[]; };

uint binOffset(uint bin) {
    uint base = 0u;
    for (uint i = 0u; i < bin; ++i)
        base += commands[i].instanceCount;
    return base;
}

void main() {
    uint idx = gl_GlobalInvocationID.x;
    // Read only counts, never another invocation's baseInstance.
    if (idx < commands.length())
        commands[idx].baseInstance = binOffset(idx);

    if (idx >= routes.length()) return;
    uvec2 route = routes[idx];
    if (route.y == 0xffffffffu) return;
    visible[binOffset(route.x) + route.y] = transforms[idx];
}
