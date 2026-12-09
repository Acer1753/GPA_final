#pragma once
// G-buffer for deferred shading (Part A, outdoor).
// In the outdoor scene ambient == diffuse (spec), but both are stored so all 5 G-buffers can be shown.
//
//  attachment | texture   | format   | content
//  -----------+-----------+----------+-----------------------------------------------
//  COLOR0     | position  | RGBA32F  | xyz = world-space position, w = 1 where geometry exists
//  COLOR1     | normal    | RGBA16F  | xyz = world-space normal (normal map applied), w = 1 where geometry exists
//  COLOR2     | ambient   | RGBA8    | rgb = ambient color (= diffuse outdoors)
//  COLOR3     | diffuse   | RGBA8    | rgb = map_Kd texel or Kd
//  COLOR4     | specular  | RGBA16F  | rgb = Ks, a = Ns (shininess)
//  COLOR5     | emissive  | RGBA16F  | rgb = emitted radiance (HDR, used by bloom)
//  DEPTH      | depth     | DEPTH32F | hardware depth (same format as Framework::outputFbo, so it can be blitted)

#include <glad/glad.h>

class GBuffer {
  public:
    GLuint fbo = 0;
    GLuint position = 0, normal = 0, ambient = 0, diffuse = 0, specular = 0, emissive = 0;
    GLuint depth = 0;
    int width = 0, height = 0;

    static constexpr int kNumColorAttachments = 6;

    void resize(int w, int h); // (re)creates every texture; safe to call every frame
    void bindForWriting() const;
    void release();
};

// A single-color HDR render target that shares a depth texture (e.g. the G-buffer depth),
// so forward-rendered objects drawn after the lighting pass are still depth tested.
class ColorTarget {
  public:
    GLuint fbo = 0;
    GLuint color = 0;
    int width = 0, height = 0;

    void resize(int w, int h, GLint internalFormat, GLuint sharedDepth = 0,
                GLint filter = GL_LINEAR);
    void bind() const;
    void release();
};
