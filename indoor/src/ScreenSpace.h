#pragma once

#include <glad/glad.h>
#include <glm/glm.hpp>
#include <vector>

#include "GBuffer.h"
#include "GLUtil.h"

class Ssao {
  public:
    int kernelSize = 64;
    float radius = 0.3f;
    float bias = 0.025f;
    float power = 1.5f;

    ColorTarget raw;
    ColorTarget blurred;

    bool init();
    void resize(int w, int h);
    GLuint apply(const GBuffer& gbuffer, const glm::mat4& view, const glm::mat4& proj);

  private:
    Program m_ssao, m_blur;
    GLuint m_noise = 0;
    std::vector<glm::vec3> m_kernel;
};

class Ssr {
  public:
    float strength = 0.5f;
    float maxDistance = 4.0f;
    int steps = 96;
    int refineSteps = 8;
    float thickness = 0.15f;
    bool horizontalOnly = true;
    bool reflectionOnly = false;

    ColorTarget result;

    bool init();
    void resize(int w, int h);
    GLuint apply(const GBuffer& gbuffer, GLuint hdrScene, const glm::mat4& view,
                 const glm::mat4& proj);

  private:
    Program m_ssr;
};
