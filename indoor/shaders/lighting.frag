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

uniform bool uDirShadowEnabled;
uniform sampler2D uDirShadowMap;
uniform mat4 uLightSpaceMatrix;
uniform float uDirShadowBias;
uniform float uDirShadowNormalOffset;
uniform int uDirShadowPCF;

uniform bool uPointShadowEnabled;
uniform samplerCube uPointShadowMap;
uniform float uPointShadowFar;
uniform float uPointShadowBias;

uniform bool uAreaLightEnabled;
uniform vec3 uAreaCenter;
uniform vec3 uAreaRight;
uniform vec3 uAreaUp;
uniform vec3 uAreaNormal;
uniform vec2 uAreaHalfSize;
uniform vec3 uAreaColor;

uniform bool uToonShading;
uniform int uToonSteps;

uniform bool uSsaoEnabled;
uniform bool uSsaoAllLights;
uniform sampler2D uSsao;

const float PI = 3.14159265359;

float toonStep(float x) {
    float steps = float(max(uToonSteps, 1));
    return clamp(ceil(clamp(x, 0.0, 1.0) * steps) / steps, 0.0, 1.0);
}

float directionalShadow(vec3 worldPos, vec3 N, vec3 L) {
    if (!uDirShadowEnabled)
        return 1.0;
    float NdotL = dot(N, L);
    vec3 P = worldPos + N * uDirShadowNormalOffset;
    vec4 ls = uLightSpaceMatrix * vec4(P, 1.0);
    vec3 c = ls.xyz / ls.w * 0.5 + 0.5;
    if (c.z > 1.0)
        return 1.0;
    float bias = max(uDirShadowBias * (1.0 - max(NdotL, 0.0)), uDirShadowBias * 0.1);
    vec2 texel = 1.0 / vec2(textureSize(uDirShadowMap, 0));
    float lit = 0.0;
    int r = clamp(uDirShadowPCF, 0, 4);
    for (int x = -r; x <= r; x++) {
        for (int y = -r; y <= r; y++) {
            float d = texture(uDirShadowMap, c.xy + vec2(x, y) * texel).r;
            lit += (c.z - bias > d) ? 0.0 : 1.0;
        }
    }
    return lit / float((2 * r + 1) * (2 * r + 1));
}

const vec3 kDiskOffsets[20] = vec3[](
    vec3(1, 1, 1), vec3(1, -1, 1), vec3(-1, -1, 1), vec3(-1, 1, 1),
    vec3(1, 1, -1), vec3(1, -1, -1), vec3(-1, -1, -1), vec3(-1, 1, -1),
    vec3(1, 1, 0), vec3(1, -1, 0), vec3(-1, -1, 0), vec3(-1, 1, 0),
    vec3(1, 0, 1), vec3(-1, 0, 1), vec3(1, 0, -1), vec3(-1, 0, -1),
    vec3(0, 1, 1), vec3(0, -1, 1), vec3(0, -1, -1), vec3(0, 1, -1));

float pointShadow(vec3 worldPos, vec3 N) {
    if (!uPointShadowEnabled)
        return 1.0;
    vec3 toFrag = worldPos + N * 0.01 - uPointLightPos;
    float current = length(toFrag);
    if (current > uPointShadowFar)
        return 1.0;
    float viewDist = length(uCameraPos - worldPos);
    float radius = (1.0 + viewDist / uPointShadowFar) * 0.01;
    float shadow = 0.0;
    for (int i = 0; i < 20; i++) {
        float closest = texture(uPointShadowMap, toFrag + kDiskOffsets[i] * radius).r * uPointShadowFar;
        if (current - uPointShadowBias > closest)
            shadow += 1.0;
    }
    return 1.0 - shadow / 20.0;
}

vec3 blinnPhong(vec3 N, vec3 V, vec3 L, vec3 diffuseColor, vec3 Ks, float Ns,
                vec3 lightDiffuse, vec3 lightSpecular, float intensity) {
    float NdotL = max(dot(N, L), 0.0);
    vec3 H = normalize(L + V);
    float spec = NdotL > 0.0 ? pow(max(dot(N, H), 0.0), Ns) : 0.0;
    float d = NdotL * intensity;
    float s = spec * intensity;
    if (uToonShading) {
        d = toonStep(d);
        s = step(0.5, s);
    }
    return lightDiffuse * diffuseColor * d + lightSpecular * Ks * s;
}

vec3 integrateEdgeVec(vec3 v1, vec3 v2) {
    float x = dot(v1, v2);
    float y = abs(x);
    float a = 0.8543985 + (0.4965155 + 0.0145206 * y) * y;
    float b = 3.4175940 + (4.1616724 + y) * y;
    float v = a / b;
    float thetaSinTheta = (x > 0.0) ? v : 0.5 * inversesqrt(max(1.0 - x * x, 1e-7)) - v;
    return cross(v1, v2) * thetaSinTheta;
}

void clipQuadToHorizon(inout vec3 L[5], out int n) {
    int config = 0;
    if (L[0].z > 0.0) config += 1;
    if (L[1].z > 0.0) config += 2;
    if (L[2].z > 0.0) config += 4;
    if (L[3].z > 0.0) config += 8;

    n = 0;
    if (config == 1) {
        n = 3;
        L[1] = -L[1].z * L[0] + L[0].z * L[1];
        L[2] = -L[3].z * L[0] + L[0].z * L[3];
    } else if (config == 2) {
        n = 3;
        L[0] = -L[0].z * L[1] + L[1].z * L[0];
        L[2] = -L[2].z * L[1] + L[1].z * L[2];
    } else if (config == 3) {
        n = 4;
        L[2] = -L[2].z * L[1] + L[1].z * L[2];
        L[3] = -L[3].z * L[0] + L[0].z * L[3];
    } else if (config == 4) {
        n = 3;
        L[0] = -L[3].z * L[2] + L[2].z * L[3];
        L[1] = -L[1].z * L[2] + L[2].z * L[1];
    } else if (config == 6) {
        n = 4;
        L[0] = -L[0].z * L[1] + L[1].z * L[0];
        L[3] = -L[3].z * L[2] + L[2].z * L[3];
    } else if (config == 7) {
        n = 5;
        L[4] = -L[3].z * L[0] + L[0].z * L[3];
        L[3] = -L[3].z * L[2] + L[2].z * L[3];
    } else if (config == 8) {
        n = 3;
        L[0] = -L[0].z * L[3] + L[3].z * L[0];
        L[1] = -L[2].z * L[3] + L[3].z * L[2];
        L[2] = L[3];
    } else if (config == 9) {
        n = 4;
        L[1] = -L[1].z * L[0] + L[0].z * L[1];
        L[2] = -L[2].z * L[3] + L[3].z * L[2];
    } else if (config == 11) {
        n = 5;
        L[4] = L[3];
        L[3] = -L[2].z * L[3] + L[3].z * L[2];
        L[2] = -L[2].z * L[1] + L[1].z * L[2];
    } else if (config == 12) {
        n = 4;
        L[1] = -L[1].z * L[2] + L[2].z * L[1];
        L[0] = -L[0].z * L[3] + L[3].z * L[0];
    } else if (config == 13) {
        n = 5;
        L[4] = L[3];
        L[3] = L[2];
        L[2] = -L[1].z * L[2] + L[2].z * L[1];
        L[1] = -L[1].z * L[0] + L[0].z * L[1];
    } else if (config == 14) {
        n = 5;
        L[4] = -L[0].z * L[3] + L[3].z * L[0];
        L[0] = -L[0].z * L[1] + L[1].z * L[0];
    } else if (config == 15) {
        n = 4;
    }
    if (n == 3)
        L[3] = L[0];
    if (n == 4)
        L[4] = L[0];
}

float areaFormFactor(vec3 P, vec3 N, vec3 V) {
    vec3 T1 = V - N * dot(V, N);
    if (dot(T1, T1) < 1e-6)
        T1 = abs(N.x) < 0.9 ? cross(N, vec3(1, 0, 0)) : cross(N, vec3(0, 1, 0));
    T1 = normalize(T1);
    vec3 T2 = cross(N, T1);
    mat3 toLocal = transpose(mat3(T1, T2, N));

    vec3 ex = uAreaRight * uAreaHalfSize.x;
    vec3 ey = uAreaUp * uAreaHalfSize.y;
    vec3 L[5];
    L[0] = toLocal * (uAreaCenter - ex - ey - P);
    L[1] = toLocal * (uAreaCenter + ex - ey - P);
    L[2] = toLocal * (uAreaCenter + ex + ey - P);
    L[3] = toLocal * (uAreaCenter - ex + ey - P);
    L[4] = L[3];

    int n;
    clipQuadToHorizon(L, n);
    if (n == 0)
        return 0.0;
    for (int i = 0; i < 5; i++)
        L[i] = normalize(L[i]);

    float sum = integrateEdgeVec(L[0], L[1]).z + integrateEdgeVec(L[1], L[2]).z +
                integrateEdgeVec(L[2], L[3]).z;
    if (n >= 4)
        sum += integrateEdgeVec(L[3], L[4]).z;
    if (n == 5)
        sum += integrateEdgeVec(L[4], L[0]).z;
    return abs(sum) / (2.0 * PI);
}

vec3 areaLight(vec3 P, vec3 N, vec3 V, vec3 diffuseColor, vec3 Ks, float Ns) {
    if (dot(P - uAreaCenter, uAreaNormal) <= 0.0)
        return vec3(0.0);

    float ff = areaFormFactor(P, N, V);
    if (uToonShading)
        ff = toonStep(ff * 4.0) * 0.25;
    vec3 color = uAreaColor * diffuseColor * ff;

    vec3 R = reflect(-V, N);
    vec3 hit = P - uAreaNormal * dot(P - uAreaCenter, uAreaNormal);
    float denom = dot(R, uAreaNormal);
    if (denom < -1e-4) {
        float t = dot(uAreaCenter - P, uAreaNormal) / denom;
        hit = P + R * t;
    }
    vec3 local = hit - uAreaCenter;
    vec3 closest = uAreaCenter +
                   uAreaRight * clamp(dot(local, uAreaRight), -uAreaHalfSize.x, uAreaHalfSize.x) +
                   uAreaUp * clamp(dot(local, uAreaUp), -uAreaHalfSize.y, uAreaHalfSize.y);
    vec3 toLight = closest - P;
    float d2 = max(dot(toLight, toLight), 1e-4);
    vec3 L = toLight * inversesqrt(d2);
    float NdotL = max(dot(N, L), 0.0);
    float cosLight = max(dot(-L, uAreaNormal), 0.0);
    float area = 4.0 * uAreaHalfSize.x * uAreaHalfSize.y;
    float energy = clamp(area * cosLight / d2, 0.0, 1.0);
    vec3 H = normalize(L + V);
    float spec = NdotL > 0.0 ? pow(max(dot(N, H), 0.0), Ns) * energy : 0.0;
    if (uToonShading)
        spec = step(0.5, spec);
    return color + uAreaColor * Ks * spec;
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
    float ao = uSsaoEnabled ? texture(uSsao, vUV).r : 1.0;
    vec3 color = vec3(0.0);

    if (uDirLightEnabled) {
        vec3 L = normalize(uDirLightPos - uDirLightTarget);
        float shadow = directionalShadow(P, N, L);
        color += blinnPhong(N, V, L, diffuseColor, Ks, Ns, uId, uIs, shadow);
    }

    if (uPointLightEnabled) {
        vec3 toLight = uPointLightPos - P;
        float d = length(toLight);
        vec3 L = toLight / max(d, 1e-4);
        float atten = 1.0 / (uPointLightAtten.x + uPointLightAtten.y * d + uPointLightAtten.z * d * d);
        float shadow = pointShadow(P, N);
        color += blinnPhong(N, V, L, diffuseColor, Ks, Ns, uPointLightColor, uPointLightColor,
                            shadow * atten);
    }

    if (uAreaLightEnabled)
        color += areaLight(P, N, V, diffuseColor, Ks, Ns);

    if (uSsaoAllLights)
        color *= ao;
    color += uIa * ambientColor * ao;

    color += emissive;
    fragColor = vec4(color, 1.0);
}
