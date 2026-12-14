#version 410 core
in vec2 vUV;
out vec4 fragColor;

uniform sampler2D gPosition;
uniform sampler2D gNormal;
uniform sampler2D uNoise;

uniform vec3 uSamples[64];
uniform int uKernelSize;
uniform float uRadius;
uniform float uBias;
uniform float uPower;
uniform mat4 uView;
uniform mat4 uProj;
uniform vec2 uNoiseScale;

void main() {
    vec4 posSample = texture(gPosition, vUV);
    if (posSample.w < 0.5) {
        fragColor = vec4(1.0);
        return;
    }

    vec3 fragPos = (uView * vec4(posSample.xyz, 1.0)).xyz;
    vec3 N = normalize(mat3(uView) * texture(gNormal, vUV).xyz);
    if (dot(N, -fragPos) < 0.0)
        N = -N;

    vec3 randomVec = normalize(texture(uNoise, vUV * uNoiseScale).xyz + vec3(0.0, 0.0, 1e-4));
    vec3 T = normalize(randomVec - N * dot(randomVec, N));
    vec3 B = cross(N, T);
    mat3 TBN = mat3(T, B, N);

    float occlusion = 0.0;
    for (int i = 0; i < uKernelSize; i++) {
        vec3 samplePos = fragPos + TBN * uSamples[i] * uRadius;
        vec4 offset = uProj * vec4(samplePos, 1.0);
        vec2 uv = offset.xy / offset.w * 0.5 + 0.5;
        if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0))))
            continue;
        vec4 s = texture(gPosition, uv);
        if (s.w < 0.5)
            continue;
        float sceneDepth = (uView * vec4(s.xyz, 1.0)).z;
        float rangeCheck = smoothstep(0.0, 1.0, uRadius / max(abs(fragPos.z - sceneDepth), 1e-4));
        occlusion += (sceneDepth >= samplePos.z + uBias ? 1.0 : 0.0) * rangeCheck;
    }

    float ao = 1.0 - occlusion / float(uKernelSize);
    fragColor = vec4(vec3(pow(clamp(ao, 0.0, 1.0), uPower)), 1.0);
}
