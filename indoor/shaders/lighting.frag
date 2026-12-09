#version 410 core
// Lighting pass (deferred shading): Blinn-Phong from the G-buffer into an HDR target.
in vec2 vUV;
out vec4 fragColor;

uniform sampler2D gPosition;
uniform sampler2D gNormal;
uniform sampler2D gAmbient;
uniform sampler2D gDiffuse;
uniform sampler2D gSpecular;
uniform sampler2D gEmissive;

uniform vec3 uCameraPos;
uniform vec3 uBackground;

// Directional light (spec: Blinn-Phong / directional shadow).
// Direction points from the light position towards its look-at target.
uniform bool uDirLightEnabled;
uniform vec3 uDirLightPos;
uniform vec3 uDirLightTarget;
uniform vec3 uIa; // ambient
uniform vec3 uId; // diffuse
uniform vec3 uIs; // specular

// Point light (spec: bloom effect)
uniform bool uPointLightEnabled;
uniform vec3 uPointLightPos;
uniform vec3 uPointLightColor;
uniform vec3 uPointLightAtten; // constant, linear, quadratic

// ---------------------------------------------------------------------------
// Shadow hooks: return 1.0 = fully lit, 0.0 = fully in shadow.
// TODO(B): directional shadow map (sample uShadowMap with uLightSpaceMatrix).
// TODO(B): point light shadow (cube map).
// ---------------------------------------------------------------------------
float directionalShadow(vec3 worldPos, vec3 N, vec3 L) {
    return 1.0;
}

float pointShadow(vec3 worldPos, vec3 N) {
    return 1.0;
}

vec3 blinnPhong(vec3 N, vec3 V, vec3 L, vec3 diffuseColor, vec3 Ks, float Ns,
                vec3 lightDiffuse, vec3 lightSpecular) {
    float NdotL = max(dot(N, L), 0.0);
    vec3 H = normalize(L + V);
    float spec = NdotL > 0.0 ? pow(max(dot(N, H), 0.0), Ns) : 0.0;
    return lightDiffuse * diffuseColor * NdotL + lightSpecular * Ks * spec;
}

void main() {
    vec4 posSample = texture(gPosition, vUV);
    if (posSample.w < 0.5) { // no geometry
        fragColor = vec4(uBackground, 1.0);
        return;
    }

    vec3 P = posSample.xyz;
    vec3 N = normalize(texture(gNormal, vUV).xyz);
    vec3 ambientColor = texture(gAmbient, vUV).rgb;
    vec3 diffuseColor = texture(gDiffuse, vUV).rgb;
    vec4 specSample = texture(gSpecular, vUV);
    vec3 Ks = specSample.rgb;
    float Ns = max(specSample.a, 1.0);
    vec3 emissive = texture(gEmissive, vUV).rgb;

    vec3 V = normalize(uCameraPos - P);
    vec3 color = uIa * ambientColor;

    if (uDirLightEnabled) {
        vec3 L = normalize(uDirLightPos - uDirLightTarget);
        float shadow = directionalShadow(P, N, L);
        color += shadow * blinnPhong(N, V, L, diffuseColor, Ks, Ns, uId, uIs);
    }

    if (uPointLightEnabled) {
        vec3 toLight = uPointLightPos - P;
        float d = length(toLight);
        vec3 L = toLight / max(d, 1e-4);
        float atten = 1.0 / (uPointLightAtten.x + uPointLightAtten.y * d + uPointLightAtten.z * d * d);
        float shadow = pointShadow(P, N);
        color += shadow * atten *
                 blinnPhong(N, V, L, diffuseColor, Ks, Ns, uPointLightColor, uPointLightColor);
    }

    color += emissive;
    fragColor = vec4(color, 1.0);
}
