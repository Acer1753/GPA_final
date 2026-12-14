#pragma once
// Outdoor deferred pipeline (Part A): G-buffer, Blinn-Phong lighting, bloom, G-buffer display.
//
// Per frame (driven by StudentRenderer.cpp):
//   resize(w, h)
//   beginGeometryPass()                       clear the whole G-buffer once
//   for each view: setView(view) + draw...()  write terrain / meshes / instances into the G-buffer
//   for each view: lightingPass(view)         Blinn-Phong + fog into an HDR target
//   composite(Framework::outputFbo)           bloom, write final HDR (or a G-buffer view) and copy depth
//
// After composite(), Framework::outputFbo holds the HDR color and the scene depth, so forward
// objects (e.g. the player frustum lines) can be drawn on top with depth testing.

#include "Bloom.h"
#include "DirectionalShadow.h"
#include "GBuffer.h"
#include "GLUtil.h"
#include "Model.h"

#include <glm/glm.hpp>
#include <vector>

class TerrainSceneObject;

struct ViewParams {
    glm::ivec4 viewport; // x, y, w, h (from MyCameraManager)
    glm::mat4 view;
    glm::mat4 proj;
    glm::vec3 eye;       // world-space camera position (for specular and fog)
};

enum class GBufferView : int {
    Final = 0,
    WorldPosition,
    WorldNormal,
    Ambient,
    Diffuse,
    Specular,
    Emissive,
    Bloom,
};

struct DeferredSettings {
    int display = (int)GBufferView::Final;

    // Directional light (spec: outdoor Blinn-Phong)
    glm::vec3 lightDir{0.4f, 0.5f, 0.8f}; // direction towards the light
    glm::vec3 Ia{0.2f};
    glm::vec3 Id{0.64f};
    glm::vec3 Is{0.16f};

    bool normalMapping = true; // magic stone normal map
    bool fog = true;           // same fog as the starter shader (350 - 400 units)

    bool bloom = true;
};

class DeferredPipeline {
  public:
    DeferredSettings settings;
    Bloom bloom;
    DirectionalShadow shadow;

    bool init();
    void resize(int w, int h);
    const GBuffer& gbuffer() const { return m_gbuffer; }

    // ---- geometry pass -------------------------------------------------------
    void beginGeometryPass();
    void setView(const ViewParams& v);

    // Terrain uses the starter's TerrainSceneObject::update() with our G-buffer shader.
    void drawTerrain(TerrainSceneObject* terrain, const ViewParams& v);

    // Regular mesh with a material (diffuse map, optional normal map, Ks, Ns, emissive).
    void drawModel(const Model& model, const glm::mat4& modelMatrix, const ViewParams& v,
                   const glm::vec3& emissive = glm::vec3(0.0f));

    // ---- lighting / output -----------------------------------------------------
    void lightingPass(const ViewParams& v);
    void composite(GLuint outputFbo);

    GLuint litTexture() const { return m_lit.color; }
    int width() const { return m_width; }
    int height() const { return m_height; }

  private:
    GBuffer m_gbuffer;
    ColorTarget m_lit; // HDR lighting result (both viewports)

    Program m_terrainProgram;
    Program m_meshProgram;
    Program m_lightingProgram;
    Program m_compositeProgram;

    int m_width = 0, m_height = 0;
};
