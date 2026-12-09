#include "Camera.h"

#include <glm/gtc/matrix_transform.hpp>
#include <cmath>

void Camera::reset() {
    eye = kInitEye;
    center = kInitCenter;
    up = kInitUp;
}

glm::mat4 Camera::view() const {
    return glm::lookAt(eye, center, up);
}

glm::mat4 Camera::projection(float aspect) const {
    return glm::perspective(glm::radians(fovyDeg), aspect, nearPlane, farPlane);
}

void Camera::rotate(float yaw, float pitch) {
    glm::vec3 dir = center - eye;
    float dist = glm::length(dir);
    if (dist < 1e-5f) {
        dist = 1.0f;
        dir = glm::vec3(0, 0, -1);
    }
    dir /= dist;

    // yaw around world up
    glm::mat4 r = glm::rotate(glm::mat4(1.0f), yaw, glm::normalize(up));
    dir = glm::vec3(r * glm::vec4(dir, 0.0f));

    // pitch around right axis, clamped so we never flip over the pole
    glm::vec3 right = glm::normalize(glm::cross(dir, up));
    const float curPitch = std::asin(glm::clamp(glm::dot(dir, glm::normalize(up)), -1.0f, 1.0f));
    const float limit = glm::radians(89.0f);
    const float newPitch = glm::clamp(curPitch + pitch, -limit, limit);
    r = glm::rotate(glm::mat4(1.0f), newPitch - curPitch, right);
    dir = glm::normalize(glm::vec3(r * glm::vec4(dir, 0.0f)));

    center = eye + dir * dist;
}

void Camera::move(const glm::vec3& delta) {
    glm::vec3 forward = center - eye;
    if (glm::length(forward) < 1e-5f)
        return;
    forward = glm::normalize(forward);
    glm::vec3 right = glm::normalize(glm::cross(forward, up));
    glm::vec3 camUp = glm::normalize(up);

    glm::vec3 t = right * delta.x + camUp * delta.y + forward * delta.z;
    eye += t;
    center += t;
}
