#include "Bloom.h"

#include <algorithm>

bool Bloom::init() {
    bool ok = m_extract.load("shaders/deferred/fullscreen.vert", "shaders/deferred/bloom_extract.frag");
    ok = m_blur.load("shaders/deferred/fullscreen.vert", "shaders/deferred/bloom_blur.frag") && ok;
    return ok;
}

void Bloom::resize(int fullW, int fullH) {
    const int w = std::max(1, fullW / 2);
    const int h = std::max(1, fullH / 2);
    if (w == m_bright.width && h == m_bright.height && m_bright.fbo)
        return;
    m_bright.resize(w, h, GL_RGBA16F);
    m_pingpong[0].resize(w, h, GL_RGBA16F);
    m_pingpong[1].resize(w, h, GL_RGBA16F);
}

GLuint Bloom::apply(GLuint hdrTexture) {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);

    // 1) bright pass (also downsamples to half resolution)
    m_bright.bind();
    m_extract.use();
    m_extract.setTexture("uScene", 0, hdrTexture);
    m_extract.set("uThreshold", threshold);
    glutil::drawFullscreenTriangle();

    // 2) ping-pong Gaussian blur
    m_blur.use();
    GLuint src = m_bright.color;
    const int passes = std::max(1, iterations) * 2;
    for (int i = 0; i < passes; i++) {
        const int dst = i % 2;
        m_pingpong[dst].bind();
        m_blur.set("uHorizontal", dst == 0);
        m_blur.setTexture("uImage", 0, src);
        glutil::drawFullscreenTriangle();
        src = m_pingpong[dst].color;
    }
    return src;
}
