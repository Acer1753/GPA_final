#include "DeferredPipeline.h"

#include "../terrain/TerrainSceneObject.h"

#include <glm/gtc/type_ptr.hpp>

// Uniform locations shared with the starter code. TerrainSceneObject::update() writes the model
// matrix, terrain UV matrix and binds its textures through these fixed locations / units
// (see SceneRenderer::setUpShader), so shaders/deferred/gbuffer_terrain.vert declares the same ones.
namespace TerrainLoc {
    constexpr GLint ModelMat = 0;
    constexpr GLint AlbedoMap = 4;    // texture unit 0
    constexpr GLint ElevationMap = 5; // texture unit 3
    constexpr GLint NormalMap = 6;    // texture unit 2
    constexpr GLint ViewMat = 7;
    constexpr GLint ProjMat = 8;
}

bool DeferredPipeline::init() {
    bool ok = true;
    ok = m_terrainProgram.load("shaders/deferred/gbuffer_terrain.vert",
                               "shaders/deferred/gbuffer_terrain.frag") && ok;
    ok = m_meshProgram.load("shaders/deferred/gbuffer_mesh.vert",
                            "shaders/deferred/gbuffer_mesh.frag") && ok;
    ok = m_lightingProgram.load("shaders/deferred/fullscreen.vert",
                                "shaders/deferred/lighting.frag") && ok;
    ok = m_compositeProgram.load("shaders/deferred/fullscreen.vert",
                                 "shaders/deferred/composite.frag") && ok;
    ok = bloom.init() && ok;
    ok = shadow.init() && ok;
    if (!ok)
        return false;

    m_terrainProgram.use();
    glUniform1i(TerrainLoc::AlbedoMap, 0);
    glUniform1i(TerrainLoc::ElevationMap, 3);
    glUniform1i(TerrainLoc::NormalMap, 2);
    glUseProgram(0);
    return true;
}

void DeferredPipeline::resize(int w, int h) {
    if (w <= 0 || h <= 0 || (w == m_width && h == m_height))
        return;
    m_width = w;
    m_height = h;
    m_gbuffer.resize(w, h);
    m_lit.resize(w, h, GL_RGBA16F);
    bloom.resize(w, h);
}

// ---------------------------------------------------------------------------
// Geometry pass
// ---------------------------------------------------------------------------
void DeferredPipeline::beginGeometryPass() {
    // clear the lighting target too, so areas outside the viewports stay black
    m_lit.bind();
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);

    m_gbuffer.bindForWriting();
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glClearColor(0, 0, 0, 0);
    glClearDepth(1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void DeferredPipeline::setView(const ViewParams& v) {
    glBindFramebuffer(GL_FRAMEBUFFER, m_gbuffer.fbo);
    glViewport(v.viewport.x, v.viewport.y, v.viewport.z, v.viewport.w);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

void DeferredPipeline::drawTerrain(TerrainSceneObject* terrain, const ViewParams& v) {
    if (!terrain)
        return;
    m_terrainProgram.use();
    glUniformMatrix4fv(TerrainLoc::ViewMat, 1, GL_FALSE, glm::value_ptr(v.view));
    glUniformMatrix4fv(TerrainLoc::ProjMat, 1, GL_FALSE, glm::value_ptr(v.proj));
    terrain->update(); // binds textures (units 0, 2, 3), model matrices and draws every chunk
}

void DeferredPipeline::drawModel(const Model& model, const glm::mat4& modelMatrix,
                                 const ViewParams& v, const glm::vec3& emissive) {
    Program& p = m_meshProgram;
    p.use();
    p.set("uView", v.view);
    p.set("uProj", v.proj);
    p.set("uModel", modelMatrix);
    p.set("uNormalMatrix", glm::transpose(glm::inverse(glm::mat3(modelMatrix))));
    p.set("uNormalMappingEnabled", settings.normalMapping);
    p.set("uEmissive", emissive);
    model.draw([&](const Material& m) {
        p.set("uKd", m.Kd);
        p.set("uKs", m.Ks);
        p.set("uNs", m.Ns);
        p.set("uHasDiffuseMap", m.diffuseMap != 0);
        p.set("uAlphaCutout", m.alphaCutout);
        p.setTexture("uDiffuseMap", 0, m.diffuseMap);
        p.set("uHasNormalMap", m.normalMap != 0);
        p.setTexture("uNormalMap", 1, m.normalMap);
    });
}

// ---------------------------------------------------------------------------
// Lighting
// ---------------------------------------------------------------------------
static void bindGBufferTextures(const GBuffer& g) {
    glBindTextureUnit(0, g.position);
    glBindTextureUnit(1, g.normal);
    glBindTextureUnit(2, g.ambient);
    glBindTextureUnit(3, g.diffuse);
    glBindTextureUnit(4, g.specular);
    glBindTextureUnit(5, g.emissive);
}

void DeferredPipeline::lightingPass(const ViewParams& v) {
    glBindFramebuffer(GL_FRAMEBUFFER, m_lit.fbo);
    glViewport(v.viewport.x, v.viewport.y, v.viewport.z, v.viewport.w);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);

    Program& p = m_lightingProgram;
    p.use();
    bindGBufferTextures(m_gbuffer); // units 0-5 (use 6+ for shadow maps / light buffers)
    p.set("uCameraPos", v.eye);
    p.set("uLightDir", glm::normalize(settings.lightDir));
    p.set("uIa", settings.Ia);
    p.set("uId", settings.Id);
    p.set("uIs", settings.Is);
    p.set("uFogEnabled", settings.fog);
    glBindTextureUnit(6, shadow.depthTexture());
    p.set("uShadowEnabled", shadow.enabled);
    p.set("uLightViewProj", shadow.lightViewProj());
    p.set("uShadowBias", shadow.bias);
    p.set("uShadowNormalOffset", shadow.normalOffset);
    p.set("uShadowPcfRadius", shadow.pcfRadius);
    glutil::drawFullscreenTriangle();
    glBindTextureUnit(6, 0);

    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}

void DeferredPipeline::composite(GLuint outputFbo) {
    GLuint bloomTex = 0;
    const bool showBloom = settings.display == (int)GBufferView::Bloom;
    if (settings.bloom || showBloom)
        bloomTex = bloom.apply(m_lit.color);

    glBindFramebuffer(GL_FRAMEBUFFER, outputFbo);
    glViewport(0, 0, m_width, m_height);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);

    Program& p = m_compositeProgram;
    p.use();
    bindGBufferTextures(m_gbuffer);
    glBindTextureUnit(6, m_lit.color);
    glBindTextureUnit(7, bloomTex);
    p.set("uDisplayMode", settings.display);
    p.set("uBloomEnabled", settings.bloom && bloomTex != 0);
    p.set("uBloomStrength", bloom.strength);
    glutil::drawFullscreenTriangle();

    // Copy scene depth so forward passes after this can depth test against the scene.
    glDepthMask(GL_TRUE);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, m_gbuffer.fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, outputFbo);
    glBlitFramebuffer(0, 0, m_width, m_height, 0, 0, m_width, m_height, GL_DEPTH_BUFFER_BIT,
                      GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, outputFbo);
    glEnable(GL_DEPTH_TEST);
}
