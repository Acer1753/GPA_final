// Octahedral normals use both hemispheres, including normals on the coordinate axes.
vec2 foldOct(vec2 v) {
    return (1.0 - abs(v.yx)) * mix(vec2(-1.0), vec2(1.0), greaterThanEqual(v, vec2(0.0)));
}

#ifdef WRITE_GBUFFER
layout(location = 0) out float gLinearDepth;
layout(location = 1) out vec2 gNormal;
layout(location = 2) out vec4 gMaterial;

void writeSurface(vec3 normal, vec3 albedo, float glossy) {
    vec3 n = normal / max(dot(abs(normal), vec3(1.0)), 1e-10);
    gNormal = n.z < 0.0 ? foldOct(n.xy) : n.xy;
    gLinearDepth = 1.0 / gl_FragCoord.w;
    // All current materials share Ka and Kd. Only the rock and airplane have white Ks.
    gMaterial = vec4(albedo, glossy);
}
#else
layout(binding = 5) uniform sampler2D gLinearDepth;
layout(binding = 6) uniform sampler2D gNormal;
layout(binding = 7) uniform sampler2D gMaterial;

vec3 surfaceNormal(ivec2 pixel) {
    vec2 e = texelFetch(gNormal, pixel, 0).rg;
    vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    if (n.z < 0.0) n.xy = foldOct(n.xy);
    return normalize(n);
}

vec3 worldPosition(mat4 pixelToWorld, float depth) {
    return (pixelToWorld * vec4(gl_FragCoord.xy * depth, depth, 1.0)).xyz;
}
#endif
