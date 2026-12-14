#include "DirectionalShadow.h"

#include "../terrain/TerrainSceneObject.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cmath>

namespace {
    constexpr GLint kTerrainModelMat = 0;
    constexpr GLint kTerrainElevationMap = 5;
    constexpr GLint kTerrainNormalMap = 6;
    constexpr GLint kTerrainViewMat = 7;
    constexpr GLint kTerrainProjMat = 8;
}

bool DirectionalShadow::init() {
    bool ok = m_terrainProgram.load("shaders/deferred/gbuffer_terrain.vert",
                                    "shaders/deferred/shadow_depth.frag");
    ok = m_meshProgram.load("shaders/deferred/shadow_mesh.vert",
                            "shaders/deferred/shadow_mesh.frag") && ok;
    if (!ok)
        return false;
    m_terrainProgram.use();
    glUniform1i(kTerrainElevationMap, 3);
    glUniform1i(kTerrainNormalMap, 2);
    glUseProgram(0);
    allocate();
    return true;
}

void DirectionalShadow::allocate() {
    if (m_allocatedSize == size && m_depth)
        return;
    if (m_depth)
        glDeleteTextures(1, &m_depth);
    if (!m_fbo)
        glCreateFramebuffers(1, &m_fbo);

    glCreateTextures(GL_TEXTURE_2D, 1, &m_depth);
    glTextureStorage2D(m_depth, 1, GL_DEPTH_COMPONENT32F, size, size);
    glTextureParameteri(m_depth, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(m_depth, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(m_depth, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTextureParameteri(m_depth, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    const float border[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    glTextureParameterfv(m_depth, GL_TEXTURE_BORDER_COLOR, border);
    glTextureParameteri(m_depth, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTextureParameteri(m_depth, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);

    glNamedFramebufferTexture(m_fbo, GL_DEPTH_ATTACHMENT, m_depth, 0);
    glNamedFramebufferDrawBuffer(m_fbo, GL_NONE);
    glNamedFramebufferReadBuffer(m_fbo, GL_NONE);
    m_allocatedSize = size;
}

void DirectionalShadow::fit(const glm::vec3& lightDir, const glm::mat4& cameraView,
                            const glm::mat4& cameraProj) {
    const glm::mat4 invViewProj = glm::inverse(cameraProj * cameraView);
    glm::vec3 nearCorners[4], farCorners[4];
    for (int i = 0; i < 4; i++) {
        const float x = (i & 1) ? 1.0f : -1.0f;
        const float y = (i & 2) ? 1.0f : -1.0f;
        glm::vec4 n = invViewProj * glm::vec4(x, y, -1.0f, 1.0f);
        glm::vec4 f = invViewProj * glm::vec4(x, y, 1.0f, 1.0f);
        nearCorners[i] = glm::vec3(n) / n.w;
        farCorners[i] = glm::vec3(f) / f.w;
    }

    const float nearDepth = -(cameraView * glm::vec4(nearCorners[0], 1.0f)).z;
    const float farDepth = -(cameraView * glm::vec4(farCorners[0], 1.0f)).z;
    const float t = glm::clamp((distance - nearDepth) / std::max(farDepth - nearDepth, 1e-4f), 0.0f, 1.0f);

    glm::vec3 corners[8];
    glm::vec3 center(0.0f);
    for (int i = 0; i < 4; i++) {
        corners[i] = nearCorners[i];
        corners[i + 4] = glm::mix(nearCorners[i], farCorners[i], t);
        center += corners[i] + corners[i + 4];
    }
    center /= 8.0f;

    float radius = 0.0f;
    for (const glm::vec3& c : corners)
        radius = std::max(radius, glm::length(c - center));
    radius = std::ceil(radius);

    const glm::vec3 L = glm::normalize(lightDir);
    const glm::vec3 up = std::abs(L.y) > 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
    m_lightView = glm::lookAt(L, glm::vec3(0.0f), up);

    const float texel = 2.0f * radius / (float)size;
    glm::vec3 c = glm::vec3(m_lightView * glm::vec4(center, 1.0f));
    c.x = std::floor(c.x / texel) * texel;
    c.y = std::floor(c.y / texel) * texel;

    const float zMax = c.z + radius + depthMargin;
    const float zMin = c.z - radius;
    m_lightProj = glm::ortho(c.x - radius, c.x + radius, c.y - radius, c.y + radius, -zMax, -zMin);
    m_lightViewProj = m_lightProj * m_lightView;
    m_texelWorld = texel;
}

void DirectionalShadow::begin() {
    allocate();
    glGetIntegerv(GL_VIEWPORT, m_prevViewport);
    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    glViewport(0, 0, size, size);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glClearDepth(1.0);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.5f, 2.0f);
}

void DirectionalShadow::drawTerrain(TerrainSceneObject* terrain) {
    if (!terrain)
        return;
    m_terrainProgram.use();
    glUniformMatrix4fv(kTerrainViewMat, 1, GL_FALSE, glm::value_ptr(m_lightView));
    glUniformMatrix4fv(kTerrainProjMat, 1, GL_FALSE, glm::value_ptr(m_lightProj));
    terrain->update();
}

void DirectionalShadow::drawModel(const Model& model, const glm::mat4& modelMatrix) {
    Program& p = m_meshProgram;
    p.use();
    p.set("uLightViewProj", m_lightViewProj);
    p.set("uModel", modelMatrix);
    model.draw([&](const Material& m) {
        p.set("uAlphaCutout", m.alphaCutout && m.diffuseMap != 0);
        p.setTexture("uDiffuseMap", 0, m.diffuseMap);
    });
}

void DirectionalShadow::end() {
    glDisable(GL_POLYGON_OFFSET_FILL);
    glBindVertexArray(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(m_prevViewport[0], m_prevViewport[1], m_prevViewport[2], m_prevViewport[3]);
}
