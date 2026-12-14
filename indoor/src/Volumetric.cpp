#include "Volumetric.h"

#include <glm/gtc/matrix_transform.hpp>

bool Volumetric::init() {
    bool ok = m_mask.load("shaders/fullscreen.vert", "shaders/volumetric_mask.frag");
    ok = m_solid.load("shaders/shadow.vert", "shaders/solid_color.frag") && ok;
    ok = m_scatter.load("shaders/fullscreen.vert", "shaders/volumetric_scatter.frag") && ok;
    return ok;
}

void Volumetric::resize(int w, int h, GLuint sharedDepth) {
    occlusion.resize(w, h, GL_RGBA8, sharedDepth);
    scatter.resize(w, h, GL_RGBA16F);
}

GLuint Volumetric::apply(GLuint gPosition, const Model& sphere, const glm::vec3& lightPos,
                         const glm::vec3& eye, const glm::mat4& view, const glm::mat4& proj) {
    glDisable(GL_BLEND);

    occlusion.bind();
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    m_mask.use();
    m_mask.setTexture("gPosition", 0, gPosition);
    m_mask.set("uBackground", background);
    glutil::drawFullscreenTriangle();

    glEnable(GL_DEPTH_TEST);
    m_solid.use();
    m_solid.set("uViewProj", proj * view);
    m_solid.set("uModel", glm::translate(glm::mat4(1.0f), lightPos) *
                              glm::scale(glm::mat4(1.0f), glm::vec3(sphereRadius)));
    m_solid.set("uColor", glm::vec3(1.0f));
    sphere.draw(nullptr);
    glDepthMask(GL_TRUE);

    const glm::vec4 clip = proj * view * glm::vec4(lightPos, 1.0f);
    glm::vec2 lightUV(0.5f);
    float fade = 0.0f;
    if (clip.w > 1e-4f) {
        lightUV = glm::vec2(clip) / clip.w * 0.5f + 0.5f;
        const glm::vec3 forward = -glm::vec3(view[0][2], view[1][2], view[2][2]);
        const float facing = glm::dot(glm::normalize(forward), glm::normalize(lightPos - eye));
        fade = glm::smoothstep(0.0f, 0.3f, facing);
    }

    scatter.bind();
    glDisable(GL_DEPTH_TEST);
    m_scatter.use();
    m_scatter.setTexture("uOcclusion", 0, occlusion.color);
    m_scatter.set("uLightUV", lightUV);
    m_scatter.set("uSamples", samples);
    m_scatter.set("uExposure", exposure);
    m_scatter.set("uDecay", decay);
    m_scatter.set("uWeight", weight);
    m_scatter.set("uDensity", density);
    m_scatter.set("uFade", fade);
    glutil::drawFullscreenTriangle();
    glEnable(GL_DEPTH_TEST);
    return scatter.color;
}
