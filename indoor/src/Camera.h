#pragma once
// First-person style camera defined by eye / center / up (spec: "Render scene correctly").
// - Mouse drag rotates the look direction around the eye.
// - W/A/S/D moves forward/left/back/right, Q/E moves down/up (eye and center move together).
// - eye and center can also be edited directly from ImGui.

#include <glm/glm.hpp>

class Camera {
  public:
    // Initial view required by the spec
    inline static const glm::vec3 kInitEye{4.0f, 1.0f, -1.5f};
    inline static const glm::vec3 kInitCenter{3.0f, 1.0f, -1.5f};
    inline static const glm::vec3 kInitUp{0.0f, 1.0f, 0.0f};

    glm::vec3 eye = kInitEye;
    glm::vec3 center = kInitCenter;
    glm::vec3 up = kInitUp;

    float fovyDeg = 60.0f;
    float nearPlane = 0.1f;
    float farPlane = 100.0f;

    void reset();
    glm::mat4 view() const;
    glm::mat4 projection(float aspect) const;

    // dx, dy in radians (yaw around world up, pitch around camera right)
    void rotate(float yaw, float pitch);
    // delta in camera space: x = right, y = up, z = forward
    void move(const glm::vec3& delta);
};
