#version 460 core
// Writes the final HDR color (lit scene + bloom) into Framework::outputFbo, or one G-buffer for
// debugging. The framework then applies tone mapping + gamma, except in raw debug mode, which
// StudentRenderer turns on for G-buffer views (spec: no gamma on G-buffers).
in vec2 vUV;
out vec4 fragColor;

layout(binding = 0) uniform sampler2D gPosition;
layout(binding = 1) uniform sampler2D gNormal;
layout(binding = 2) uniform sampler2D gAmbient;
layout(binding = 3) uniform sampler2D gDiffuse;
layout(binding = 4) uniform sampler2D gSpecular;
layout(binding = 5) uniform sampler2D gEmissive;
layout(binding = 6) uniform sampler2D uLit;
layout(binding = 7) uniform sampler2D uBloom;

uniform int uDisplayMode; // GBufferView in DeferredPipeline.h
uniform bool uBloomEnabled;
uniform float uBloomStrength;

// spec: RGB = normalize(v) * 0.5 + 0.5
vec3 visualizeVector(vec4 s) {
    if (s.w < 0.5)
        return vec3(0.0);
    return normalize(s.xyz) * 0.5 + 0.5;
}

void main() {
    ivec2 px = ivec2(gl_FragCoord.xy);
    vec3 c;
    if (uDisplayMode == 1)      c = visualizeVector(texelFetch(gPosition, px, 0));
    else if (uDisplayMode == 2) c = visualizeVector(texelFetch(gNormal, px, 0));
    else if (uDisplayMode == 3) c = texelFetch(gAmbient, px, 0).rgb;
    else if (uDisplayMode == 4) c = texelFetch(gDiffuse, px, 0).rgb;
    else if (uDisplayMode == 5) c = texelFetch(gSpecular, px, 0).rgb;
    else if (uDisplayMode == 6) c = texelFetch(gEmissive, px, 0).rgb;
    else if (uDisplayMode == 7) c = texture(uBloom, vUV).rgb * uBloomStrength;
    else {
        c = texelFetch(uLit, px, 0).rgb;
        if (uBloomEnabled)
            c += texture(uBloom, vUV).rgb * uBloomStrength;
    }
    fragColor = vec4(c, 1.0);
}
