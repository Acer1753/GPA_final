#version 410 core
// Geometry pass (deferred shading): write material + geometry data into the G-buffer.
in vec3 vWorldPos;
in vec3 vNormal;
in vec4 vTangent;
in vec2 vUV;

layout(location = 0) out vec4 gPosition; // xyz world position, w = 1 (geometry mask)
layout(location = 1) out vec4 gNormal;   // xyz world normal,   w = 1 (geometry mask)
layout(location = 2) out vec4 gAmbient;  // Ka * diffuse color
layout(location = 3) out vec4 gDiffuse;  // diffuse color (map_Kd or Kd)
layout(location = 4) out vec4 gSpecular; // rgb = Ks, a = Ns
layout(location = 5) out vec4 gEmissive; // emitted radiance (HDR)

uniform vec3 uKa;
uniform vec3 uKd;
uniform vec3 uKs;
uniform float uNs;
uniform vec3 uEmissive;
uniform bool uEmissiveFrontOnly;

uniform bool uHasDiffuseMap;
uniform sampler2D uDiffuseMap;
uniform bool uAlphaCutout;

uniform bool uHasNormalMap;
uniform bool uNormalMappingEnabled;
uniform sampler2D uNormalMap;

void main() {
    vec3 diffuse = uKd;
    if (uHasDiffuseMap) {
        vec4 texel = texture(uDiffuseMap, vUV);
        // spec hint: discard fragments whose alpha < 0.5 (plant leaves)
        if (uAlphaCutout && texel.a < 0.5)
            discard;
        diffuse = texel.rgb;
    }

    vec3 N = normalize(vNormal);
    // Two-sided lighting for thin geometry such as leaves.
    if (!gl_FrontFacing)
        N = -N;

    if (uHasNormalMap && uNormalMappingEnabled) {
        vec3 T = normalize(vTangent.xyz);
        T = normalize(T - dot(T, N) * N); // Gram-Schmidt
        vec3 B = cross(N, T) * vTangent.w;
        vec3 n = texture(uNormalMap, vUV).xyz * 2.0 - 1.0;
        N = normalize(mat3(T, B, N) * n);
    }

    gPosition = vec4(vWorldPos, 1.0);
    gNormal = vec4(N, 1.0);
    gAmbient = vec4(uKa * diffuse, 1.0);
    gDiffuse = vec4(diffuse, 1.0);
    gSpecular = vec4(uKs, uNs);
    gEmissive = vec4((uEmissiveFrontOnly && !gl_FrontFacing) ? vec3(0.0) : uEmissive, 1.0);
}
