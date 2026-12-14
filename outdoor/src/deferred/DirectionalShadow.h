#pragma once

#include "GLUtil.h"
#include "Model.h"

#include <glm/glm.hpp>

class TerrainSceneObject;

class DirectionalShadow {
  public:
    bool enabled = true;
    int size = 4096;
    float distance = 150.0f;
    float depthMargin = 300.0f;
    float bias = 0.0005f;
    float normalOffset = 0.15f;
    int pcfRadius = 1;

    bool init();
    void fit(const glm::vec3& lightDir, const glm::mat4& cameraView, const glm::mat4& cameraProj);
    void begin();
    void drawTerrain(TerrainSceneObject* terrain);
    void drawModel(const Model& model, const glm::mat4& modelMatrix);
    void end();

    const glm::mat4& lightViewProj() const { return m_lightViewProj; }
    const glm::mat4& lightView() const { return m_lightView; }
    const glm::mat4& lightProj() const { return m_lightProj; }
    GLuint depthTexture() const { return m_depth; }
    float texelWorldSize() const { return m_texelWorld; }

  private:
    void allocate();

    GLuint m_fbo = 0;
    GLuint m_depth = 0;
    int m_allocatedSize = 0;
    Program m_terrainProgram;
    Program m_meshProgram;
    glm::mat4 m_lightView{1.0f}, m_lightProj{1.0f}, m_lightViewProj{1.0f};
    float m_texelWorld = 0.0f;
    GLint m_prevViewport[4] = {0, 0, 0, 0};
};
