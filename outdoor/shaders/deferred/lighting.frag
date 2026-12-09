#version 460 core
// Lighting pass: Blinn-Phong with one directional light (outdoor spec) + fog, into HDR.
// Runs once per viewport; G-buffer is read with texelFetch at gl_FragCoord.
out vec4 fragColor;

layout(binding = 0) uniform sampler2D gPosition;
layout(binding = 1) uniform sampler2D gNormal;
layout(binding = 2) uniform sampler2D gAmbient;
layout(binding = 3) uniform sampler2D gDiffuse;
layout(binding = 4) uniform sampler2D gSpecular;
layout(binding = 5) uniform sampler2D gEmissive;

uniform vec3 uCameraPos;
uniform vec3 uLightDir; // normalized, points towards the light
uniform vec3 uIa;
uniform vec3 uId;
uniform vec3 uIs;
uniform bool uFogEnabled;

// ---------------------------------------------------------------------------
// TODO(cascade shadow map): return 1.0 = lit, 0.0 = in shadow.
float directionalShadow(vec3 worldPos, vec3 N) {
    return 1.0;
}

// TODO(firefly point lights): add the contribution of the visible fireflies here.
vec3 pointLights(vec3 P, vec3 N, vec3 V, vec3 diffuse, vec3 Ks, float Ns) {
    return vec3(0.0);
}
// ---------------------------------------------------------------------------

// Same fog as the starter shader (fog color black, from 350 to 400 units).
vec3 withFog(vec3 color, float dist) {
    const float MAX_DIST = 400.0;
    const float MIN_DIST = 350.0;
    float f = clamp((MAX_DIST - dist) / (MAX_DIST - MIN_DIST), 0.0, 1.0);
    return mix(vec3(0.0), color, f * f);
}

void main() {
    ivec2 px = ivec2(gl_FragCoord.xy);
    vec4 posSample = texelFetch(gPosition, px, 0);
    if (posSample.w < 0.5) { // sky / no geometry
        fragColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }

    vec3 P = posSample.xyz;
    vec3 N = normalize(texelFetch(gNormal, px, 0).xyz);
    vec3 ambient = texelFetch(gAmbient, px, 0).rgb;
    vec3 diffuse = texelFetch(gDiffuse, px, 0).rgb;
    vec4 spec = texelFetch(gSpecular, px, 0);
    vec3 Ks = spec.rgb;
    float Ns = max(spec.a, 1.0);
    vec3 emissive = texelFetch(gEmissive, px, 0).rgb;

    vec3 V = normalize(uCameraPos - P);
    vec3 L = uLightDir;
    vec3 H = normalize(L + V);
    float NdotL = max(dot(N, L), 0.0);
    float specTerm = NdotL > 0.0 ? pow(max(dot(N, H), 0.0), Ns) : 0.0;

    vec3 color = uIa * ambient;
    color += directionalShadow(P, N) * (uId * diffuse * NdotL + uIs * Ks * specTerm);
    color += pointLights(P, N, V, diffuse, Ks, Ns);
    color += emissive;

    if (uFogEnabled)
        color = withFog(color, length(uCameraPos - P));
    fragColor = vec4(color, 1.0);
}
