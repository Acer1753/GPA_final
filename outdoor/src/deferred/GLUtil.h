#pragma once
// Small OpenGL helpers shared by every pass (Part A).
// NOTE: stb_image is implemented in GLUtil.cpp. Do not define STB_IMAGE_IMPLEMENTATION again;
//       use glutil::loadTexture() instead.
// Shader programs, textures and the full-screen triangle used by post-processing.

#include <glad/glad.h>
#include <glm/glm.hpp>
#include <string>
#include <unordered_map>

// ---------------------------------------------------------------------------
// Shader program wrapper with a uniform-location cache.
// Usage:
//   Program p; p.load("shaders/a.vert", "shaders/a.frag");
//   p.use(); p.set("uModel", modelMatrix);
// ---------------------------------------------------------------------------
class Program {
  public:
    GLuint id = 0;

    bool load(const std::string& vsPath, const std::string& fsPath);
    void use() const { glUseProgram(id); }
    GLint loc(const char* name);

    void set(const char* name, int v) { glUniform1i(loc(name), v); }
    void set(const char* name, bool v) { glUniform1i(loc(name), v ? 1 : 0); }
    void set(const char* name, float v) { glUniform1f(loc(name), v); }
    void set(const char* name, const glm::vec2& v) { glUniform2fv(loc(name), 1, &v[0]); }
    void set(const char* name, const glm::vec3& v) { glUniform3fv(loc(name), 1, &v[0]); }
    void set(const char* name, const glm::vec4& v) { glUniform4fv(loc(name), 1, &v[0]); }
    void set(const char* name, const glm::mat3& m) { glUniformMatrix3fv(loc(name), 1, GL_FALSE, &m[0][0]); }
    void set(const char* name, const glm::mat4& m) { glUniformMatrix4fv(loc(name), 1, GL_FALSE, &m[0][0]); }

    // Bind a 2D texture to a texture unit and point a sampler uniform at it.
    void setTexture(const char* name, int unit, GLuint tex, GLenum target = GL_TEXTURE_2D) {
        glActiveTexture(GL_TEXTURE0 + unit);
        glBindTexture(target, tex);
        glUniform1i(loc(name), unit);
    }

  private:
    std::unordered_map<std::string, GLint> m_cache;
};

namespace glutil {
    // Reads a text file. Returns empty string and prints an error if missing.
    std::string readFile(const std::string& path);

    // Loads an image file as an RGBA8 texture with mipmaps.
    // hasCutout is set to true when the image has pixels with alpha < 0.5.
    GLuint loadTexture(const std::string& path, bool* hasCutout = nullptr);

    // Creates an empty 2D texture (used for render targets).
    GLuint createTexture(int w, int h, GLint internalFormat, GLenum format, GLenum type,
                         GLint filter = GL_NEAREST, GLint wrap = GL_CLAMP_TO_EDGE);

    // Draws a full-screen triangle. Vertex shader: shaders/deferred/fullscreen.vert
    void drawFullscreenTriangle();

    // Prints any pending GL error with a label (debug helper).
    void checkError(const char* label);
}
