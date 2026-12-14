#version 410 core
in vec3 vWorldPos;
in vec2 vUV;
out vec4 fragColor;

uniform vec3 uColor;

void main() {
    fragColor = vec4(uColor, 1.0);
}
