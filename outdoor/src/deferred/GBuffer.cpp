#include "GBuffer.h"
#include "GLUtil.h"

#include <iostream>

void GBuffer::release() {
    GLuint texs[] = {position, normal, ambient, diffuse, specular, emissive, depth};
    glDeleteTextures(7, texs);
    if (fbo)
        glDeleteFramebuffers(1, &fbo);
    fbo = position = normal = ambient = diffuse = specular = emissive = depth = 0;
}

void GBuffer::resize(int w, int h) {
    if (w <= 0 || h <= 0 || (w == width && h == height && fbo))
        return;
    release();
    width = w;
    height = h;

    position = glutil::createTexture(w, h, GL_RGBA32F, GL_RGBA, GL_FLOAT);
    normal = glutil::createTexture(w, h, GL_RGBA16F, GL_RGBA, GL_FLOAT);
    ambient = glutil::createTexture(w, h, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE);
    diffuse = glutil::createTexture(w, h, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE);
    specular = glutil::createTexture(w, h, GL_RGBA16F, GL_RGBA, GL_FLOAT);
    emissive = glutil::createTexture(w, h, GL_RGBA16F, GL_RGBA, GL_FLOAT);
    depth = glutil::createTexture(w, h, GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT);

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    GLuint colors[] = {position, normal, ambient, diffuse, specular, emissive};
    GLenum drawBuffers[kNumColorAttachments];
    for (int i = 0; i < kNumColorAttachments; i++) {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, GL_TEXTURE_2D, colors[i], 0);
        drawBuffers[i] = GL_COLOR_ATTACHMENT0 + i;
    }
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth, 0);
    glDrawBuffers(kNumColorAttachments, drawBuffers);

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        std::cerr << "[GBuffer] framebuffer incomplete\n";
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void GBuffer::bindForWriting() const {
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, width, height);
}

// ---------------------------------------------------------------------------
void ColorTarget::release() {
    if (color)
        glDeleteTextures(1, &color);
    if (fbo)
        glDeleteFramebuffers(1, &fbo);
    color = fbo = 0;
}

void ColorTarget::resize(int w, int h, GLint internalFormat, GLuint sharedDepth, GLint filter) {
    release();
    width = w;
    height = h;
    const GLenum type = (internalFormat == GL_RGBA8) ? GL_UNSIGNED_BYTE : GL_FLOAT;
    color = glutil::createTexture(w, h, internalFormat, GL_RGBA, type, filter);

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
    if (sharedDepth)
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, sharedDepth, 0);
    GLenum db = GL_COLOR_ATTACHMENT0;
    glDrawBuffers(1, &db);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        std::cerr << "[ColorTarget] framebuffer incomplete\n";
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void ColorTarget::bind() const {
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, width, height);
}
