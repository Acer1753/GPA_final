#version 410 core
in vec2 vUV;
out vec4 fragColor;

uniform sampler2D uImage;
uniform bool uEnabled;
uniform bool uShowEdges;
uniform float uEdgeThresholdMin;
uniform float uEdgeThresholdMax;
uniform float uSubpixelQuality;

const float QUALITY[12] = float[](1.0, 1.0, 1.0, 1.0, 1.0, 1.5, 2.0, 2.0, 2.0, 2.0, 4.0, 8.0);

float luma(vec3 c) {
    return sqrt(dot(c, vec3(0.299, 0.587, 0.114)));
}

float lumaAt(vec2 uv) {
    return luma(textureLod(uImage, uv, 0.0).rgb);
}

void main() {
    vec3 colorCenter = texture(uImage, vUV).rgb;
    if (!uEnabled) {
        fragColor = vec4(colorCenter, 1.0);
        return;
    }
    vec2 inv = 1.0 / vec2(textureSize(uImage, 0));

    float lC = luma(colorCenter);
    float lD = luma(textureOffset(uImage, vUV, ivec2(0, -1)).rgb);
    float lU = luma(textureOffset(uImage, vUV, ivec2(0, 1)).rgb);
    float lL = luma(textureOffset(uImage, vUV, ivec2(-1, 0)).rgb);
    float lR = luma(textureOffset(uImage, vUV, ivec2(1, 0)).rgb);

    float lMin = min(lC, min(min(lD, lU), min(lL, lR)));
    float lMax = max(lC, max(max(lD, lU), max(lL, lR)));
    float range = lMax - lMin;
    if (range < max(uEdgeThresholdMin, lMax * uEdgeThresholdMax)) {
        fragColor = vec4(colorCenter, 1.0);
        return;
    }

    float lDL = luma(textureOffset(uImage, vUV, ivec2(-1, -1)).rgb);
    float lUR = luma(textureOffset(uImage, vUV, ivec2(1, 1)).rgb);
    float lUL = luma(textureOffset(uImage, vUV, ivec2(-1, 1)).rgb);
    float lDR = luma(textureOffset(uImage, vUV, ivec2(1, -1)).rgb);

    float lDU = lD + lU;
    float lLR = lL + lR;
    float lLeftCorners = lDL + lUL;
    float lDownCorners = lDL + lDR;
    float lRightCorners = lDR + lUR;
    float lUpCorners = lUR + lUL;

    float edgeH = abs(-2.0 * lL + lLeftCorners) + abs(-2.0 * lC + lDU) * 2.0 +
                  abs(-2.0 * lR + lRightCorners);
    float edgeV = abs(-2.0 * lU + lUpCorners) + abs(-2.0 * lC + lLR) * 2.0 +
                  abs(-2.0 * lD + lDownCorners);
    bool isHorizontal = edgeH >= edgeV;

    float luma1 = isHorizontal ? lD : lL;
    float luma2 = isHorizontal ? lU : lR;
    float g1 = luma1 - lC;
    float g2 = luma2 - lC;
    bool is1Steepest = abs(g1) >= abs(g2);
    float gradientScaled = 0.25 * max(abs(g1), abs(g2));

    float stepLength = isHorizontal ? inv.y : inv.x;
    float lumaLocalAverage;
    if (is1Steepest) {
        stepLength = -stepLength;
        lumaLocalAverage = 0.5 * (luma1 + lC);
    } else {
        lumaLocalAverage = 0.5 * (luma2 + lC);
    }

    vec2 currentUv = vUV;
    if (isHorizontal)
        currentUv.y += stepLength * 0.5;
    else
        currentUv.x += stepLength * 0.5;

    vec2 offset = isHorizontal ? vec2(inv.x, 0.0) : vec2(0.0, inv.y);
    vec2 uv1 = currentUv - offset * QUALITY[0];
    vec2 uv2 = currentUv + offset * QUALITY[0];

    float lumaEnd1 = lumaAt(uv1) - lumaLocalAverage;
    float lumaEnd2 = lumaAt(uv2) - lumaLocalAverage;
    bool reached1 = abs(lumaEnd1) >= gradientScaled;
    bool reached2 = abs(lumaEnd2) >= gradientScaled;
    bool reachedBoth = reached1 && reached2;
    if (!reached1)
        uv1 -= offset * QUALITY[1];
    if (!reached2)
        uv2 += offset * QUALITY[1];

    if (!reachedBoth) {
        for (int i = 2; i < 12; i++) {
            if (!reached1)
                lumaEnd1 = lumaAt(uv1) - lumaLocalAverage;
            if (!reached2)
                lumaEnd2 = lumaAt(uv2) - lumaLocalAverage;
            reached1 = abs(lumaEnd1) >= gradientScaled;
            reached2 = abs(lumaEnd2) >= gradientScaled;
            reachedBoth = reached1 && reached2;
            if (!reached1)
                uv1 -= offset * QUALITY[i];
            if (!reached2)
                uv2 += offset * QUALITY[i];
            if (reachedBoth)
                break;
        }
    }

    float distance1 = isHorizontal ? (vUV.x - uv1.x) : (vUV.y - uv1.y);
    float distance2 = isHorizontal ? (uv2.x - vUV.x) : (uv2.y - vUV.y);
    bool isDirection1 = distance1 < distance2;
    float distanceFinal = min(distance1, distance2);
    float edgeThickness = distance1 + distance2;
    float pixelOffset = -distanceFinal / edgeThickness + 0.5;

    bool isLumaCenterSmaller = lC < lumaLocalAverage;
    bool correctVariation = ((isDirection1 ? lumaEnd1 : lumaEnd2) < 0.0) != isLumaCenterSmaller;
    float finalOffset = correctVariation ? pixelOffset : 0.0;

    float lumaAverage = (1.0 / 12.0) * (2.0 * (lDU + lLR) + lLeftCorners + lRightCorners);
    float sub1 = clamp(abs(lumaAverage - lC) / range, 0.0, 1.0);
    float sub2 = (-2.0 * sub1 + 3.0) * sub1 * sub1;
    finalOffset = max(finalOffset, sub2 * sub2 * uSubpixelQuality);

    vec2 finalUv = vUV;
    if (isHorizontal)
        finalUv.y += finalOffset * stepLength;
    else
        finalUv.x += finalOffset * stepLength;

    vec3 result = textureLod(uImage, finalUv, 0.0).rgb;
    if (uShowEdges)
        result = mix(result, vec3(1.0, 0.0, 0.0), 0.7);
    fragColor = vec4(result, 1.0);
}
