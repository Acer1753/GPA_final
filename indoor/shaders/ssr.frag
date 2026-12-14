#version 410 core
in vec2 vUV;
out vec4 fragColor;

uniform sampler2D uScene;
uniform sampler2D gPosition;
uniform sampler2D gNormal;
uniform sampler2D gSpecular;

uniform mat4 uView;
uniform mat4 uProj;
uniform float uStrength;
uniform float uMaxDistance;
uniform int uSteps;
uniform int uRefineSteps;
uniform float uThickness;
uniform bool uHorizontalOnly;
uniform bool uReflectionOnly;

vec2 project(vec3 p) {
    vec4 c = uProj * vec4(p, 1.0);
    return c.xy / c.w * 0.5 + 0.5;
}

bool inside(vec2 uv) {
    return all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0)));
}

float sceneDepth(vec2 uv, out bool valid) {
    vec4 s = texture(gPosition, uv);
    valid = s.w >= 0.5;
    return (uView * vec4(s.xyz, 1.0)).z;
}

void writeOut(vec3 scene, vec3 reflection) {
    fragColor = vec4(uReflectionOnly ? reflection : scene + reflection, 1.0);
}

void main() {
    vec3 scene = texture(uScene, vUV).rgb;
    vec4 posSample = texture(gPosition, vUV);
    if (posSample.w < 0.5) {
        writeOut(scene, vec3(0.0));
        return;
    }

    vec3 Nw = normalize(texture(gNormal, vUV).xyz);
    vec3 P = (uView * vec4(posSample.xyz, 1.0)).xyz;
    vec3 N = normalize(mat3(uView) * Nw);
    if (dot(N, -P) < 0.0) {
        N = -N;
        Nw = -Nw;
    }

    vec3 Ks = texture(gSpecular, vUV).rgb;
    float reflectivity = uStrength * clamp(max(Ks.r, max(Ks.g, Ks.b)) * 2.0, 0.0, 1.0);
    if (uHorizontalOnly)
        reflectivity *= smoothstep(0.85, 0.95, Nw.y);
    if (reflectivity <= 1e-3) {
        writeOut(scene, vec3(0.0));
        return;
    }

    vec3 V = normalize(P);
    vec3 R = normalize(reflect(V, N));
    float stepLen = uMaxDistance / float(uSteps);

    vec3 prev = P + N * 0.02;
    vec3 cur = prev;
    bool hit = false;
    vec2 hitUV = vec2(0.0);
    vec3 hitPos = P;

    for (int i = 0; i < uSteps; i++) {
        prev = cur;
        cur += R * stepLen;
        if (cur.z > -0.05)
            break;
        vec2 uv = project(cur);
        if (!inside(uv))
            break;
        bool valid;
        float z = sceneDepth(uv, valid);
        if (!valid)
            continue;
        float diff = z - cur.z;
        if (diff > 0.0 && diff < uThickness) {
            vec3 a = prev;
            vec3 b = cur;
            for (int j = 0; j < uRefineSteps; j++) {
                vec3 mid = (a + b) * 0.5;
                bool v;
                float zm = sceneDepth(project(mid), v);
                if (v && zm - mid.z > 0.0)
                    b = mid;
                else
                    a = mid;
            }
            hitUV = project(b);
            hitPos = b;
            hit = true;
            break;
        }
    }

    if (!hit) {
        writeOut(scene, vec3(0.0));
        return;
    }

    vec2 edge = smoothstep(vec2(0.0), vec2(0.1), min(hitUV, 1.0 - hitUV));
    float fade = edge.x * edge.y;
    fade *= 1.0 - clamp(length(hitPos - P) / uMaxDistance, 0.0, 1.0);
    fade *= 1.0 - smoothstep(0.3, 0.8, R.z);

    vec3 reflection = texture(uScene, hitUV).rgb * reflectivity * fade;
    writeOut(scene, reflection);
}
