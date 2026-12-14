#pragma once
#include <glad/glad.h>
#include <glm/glm.hpp>

#include "GBuffer.h"
#include "GLUtil.h"
#include "Model.h"

class Volumetric {
  public:
    int samples = 100;
    float exposure = 0.2f;
    float decay = 0.96815f;
    float weight = 0.58767f;
    float density = 0.926f;
    float sampleWeight = 0.4f;
    glm::vec3 background{0.19f};
    float sphereRadius = 1.0f;

    ColorTarget occlusion;
    ColorTarget scatter;

    bool init();
    void resize(int w, int h, GLuint sharedDepth);
    GLuint apply(GLuint gPosition, const Model& sphere, const glm::vec3& lightPos,
                 const glm::vec3& eye, const glm::mat4& view, const glm::mat4& proj);

  private:
    Program m_mask;
    Program m_solid;
    Program m_scatter;
};
