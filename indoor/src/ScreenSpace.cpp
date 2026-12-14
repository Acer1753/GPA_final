#include "ScreenSpace.h"

#include <random>

bool Ssao::init() {
    bool ok = m_ssao.load("shaders/fullscreen.vert", "shaders/ssao.frag");
    ok = m_blur.load("shaders/fullscreen.vert", "shaders/ssao_blur.frag") && ok;

    std::mt19937 rng(1234u);
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    m_kernel.clear();
    for (int i = 0; i < 64; i++) {
        glm::vec3 s(u(rng) * 2.0f - 1.0f, u(rng) * 2.0f - 1.0f, u(rng));
        s = glm::normalize(s) * u(rng);
        float scale = (float)i / 64.0f;
        scale = 0.1f + 0.9f * scale * scale;
        m_kernel.push_back(s * scale);
    }

    std::vector<glm::vec4> noise;
    for (int i = 0; i < 16; i++)
        noise.emplace_back(u(rng) * 2.0f - 1.0f, u(rng) * 2.0f - 1.0f, 0.0f, 0.0f);
    if (!m_noise)
        m_noise = glutil::createTexture(4, 4, GL_RGBA16F, GL_RGBA, GL_FLOAT, GL_NEAREST, GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D, m_noise);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 4, 4, GL_RGBA, GL_FLOAT, noise.data());
    glBindTexture(GL_TEXTURE_2D, 0);
    return ok;
}

void Ssao::resize(int w, int h) {
    raw.resize(w, h, GL_RGBA8, 0, GL_NEAREST);
    blurred.resize(w, h, GL_RGBA8, 0, GL_LINEAR);
}

GLuint Ssao::apply(const GBuffer& gbuffer, const glm::mat4& view, const glm::mat4& proj) {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);

    raw.bind();
    Program& p = m_ssao;
    p.use();
    p.setTexture("gPosition", 0, gbuffer.position);
    p.setTexture("gNormal", 1, gbuffer.normal);
    p.setTexture("uNoise", 2, m_noise);
    glUniform3fv(p.loc("uSamples"), 64, &m_kernel[0].x);
    p.set("uKernelSize", glm::clamp(kernelSize, 1, 64));
    p.set("uRadius", radius);
    p.set("uBias", bias);
    p.set("uPower", power);
    p.set("uView", view);
    p.set("uProj", proj);
    p.set("uNoiseScale", glm::vec2(raw.width / 4.0f, raw.height / 4.0f));
    glutil::drawFullscreenTriangle();

    blurred.bind();
    m_blur.use();
    m_blur.setTexture("uInput", 0, raw.color);
    glutil::drawFullscreenTriangle();

    glEnable(GL_DEPTH_TEST);
    return blurred.color;
}

bool Ssr::init() {
    return m_ssr.load("shaders/fullscreen.vert", "shaders/ssr.frag");
}

void Ssr::resize(int w, int h) {
    result.resize(w, h, GL_RGBA16F);
}

GLuint Ssr::apply(const GBuffer& gbuffer, GLuint hdrScene, const glm::mat4& view,
                  const glm::mat4& proj) {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);

    result.bind();
    Program& p = m_ssr;
    p.use();
    p.setTexture("uScene", 0, hdrScene);
    p.setTexture("gPosition", 1, gbuffer.position);
    p.setTexture("gNormal", 2, gbuffer.normal);
    p.setTexture("gSpecular", 3, gbuffer.specular);
    p.set("uView", view);
    p.set("uProj", proj);
    p.set("uStrength", strength);
    p.set("uMaxDistance", maxDistance);
    p.set("uSteps", glm::max(steps, 1));
    p.set("uRefineSteps", glm::max(refineSteps, 0));
    p.set("uThickness", thickness);
    p.set("uHorizontalOnly", horizontalOnly);
    p.set("uReflectionOnly", reflectionOnly);
    glutil::drawFullscreenTriangle();

    glEnable(GL_DEPTH_TEST);
    return result.color;
}
