#pragma once
// Bloom (Part A): bright-pass -> repeated separable Gaussian blur (ping-pong) at half resolution.
// The blurred result is added to the HDR image in the composite pass (shaders/deferred/composite.frag).

#include "GBuffer.h"
#include "GLUtil.h"

class Bloom {
  public:
    float threshold = 1.0f; // luminance above this value blooms
    int iterations = 10;    // number of horizontal+vertical blur pairs
    float strength = 1.0f;  // multiplier when added back in composite.frag

    bool init();
    void resize(int fullW, int fullH);
    // Returns the blurred bloom texture (half resolution, linear filtered).
    GLuint apply(GLuint hdrTexture);
    GLuint brightTexture() const { return m_bright.color; }

  private:
    Program m_extract, m_blur;
    ColorTarget m_bright;
    ColorTarget m_pingpong[2];
};
