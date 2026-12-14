#version 410 core
in vec2 vUV;
out vec4 fragColor;

uniform sampler2D gPosition;
uniform vec3 uBackground;

void main() {
    bool geometry = texture(gPosition, vUV).w > 0.5;
    fragColor = vec4(geometry ? vec3(0.0) : uBackground, 1.0);
}
