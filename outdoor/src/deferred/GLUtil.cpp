#include "GLUtil.h"

#include <fstream>
#include <iostream>
#include <sstream>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

// ---------------------------------------------------------------------------
// Program
// ---------------------------------------------------------------------------
static GLuint compileShader(GLenum type, const std::string& src, const std::string& path) {
    GLuint s = glCreateShader(type);
    const char* code = src.c_str();
    glShaderSource(s, 1, &code, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetShaderiv(s, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(len + 1);
        glGetShaderInfoLog(s, len, nullptr, log.data());
        std::cerr << "[Shader] compile error in " << path << ":\n" << log.data() << "\n";
        glDeleteShader(s);
        return 0;
    }
    return s;
}

bool Program::load(const std::string& vsPath, const std::string& fsPath) {
    const std::string vsSrc = glutil::readFile(vsPath);
    const std::string fsSrc = glutil::readFile(fsPath);
    if (vsSrc.empty() || fsSrc.empty())
        return false;

    GLuint vs = compileShader(GL_VERTEX_SHADER, vsSrc, vsPath);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fsSrc, fsPath);
    if (!vs || !fs)
        return false;

    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetProgramiv(p, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(len + 1);
        glGetProgramInfoLog(p, len, nullptr, log.data());
        std::cerr << "[Shader] link error (" << vsPath << ", " << fsPath << "):\n"
                  << log.data() << "\n";
        glDeleteProgram(p);
        return false;
    }

    if (id)
        glDeleteProgram(id);
    id = p;
    m_cache.clear();
    return true;
}

GLint Program::loc(const char* name) {
    auto it = m_cache.find(name);
    if (it != m_cache.end())
        return it->second;
    GLint l = glGetUniformLocation(id, name);
    m_cache[name] = l;
    return l;
}

// ---------------------------------------------------------------------------
// glutil
// ---------------------------------------------------------------------------
namespace glutil {

    std::string readFile(const std::string& path) {
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            std::cerr << "[File] cannot open " << path << "\n";
            return "";
        }
        std::stringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }

    GLuint loadTexture(const std::string& path, bool* hasCutout) {
        int w = 0, h = 0, n = 0;
        stbi_set_flip_vertically_on_load(true);
        unsigned char* data = stbi_load(path.c_str(), &w, &h, &n, 4);
        if (!data) {
            std::cerr << "[Texture] failed to load " << path << "\n";
            return 0;
        }

        if (hasCutout) {
            *hasCutout = false;
            if (n == 4 || n == 2) {
                for (int i = 0; i < w * h; i++) {
                    if (data[i * 4 + 3] < 128) {
                        *hasCutout = true;
                        break;
                    }
                }
            }
        }

        GLuint tex;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glBindTexture(GL_TEXTURE_2D, 0);
        stbi_image_free(data);
        return tex;
    }

    GLuint createTexture(int w, int h, GLint internalFormat, GLenum format, GLenum type,
                         GLint filter, GLint wrap) {
        GLuint tex;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, w, h, 0, format, type, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
        glBindTexture(GL_TEXTURE_2D, 0);
        return tex;
    }

    void drawFullscreenTriangle() {
        // Core profile needs a VAO bound even when no attributes are used.
        static GLuint vao = 0;
        if (!vao)
            glGenVertexArrays(1, &vao);
        glBindVertexArray(vao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindVertexArray(0);
    }

    void checkError(const char* label) {
        GLenum e;
        while ((e = glGetError()) != GL_NO_ERROR)
            std::cerr << "[GL] error 0x" << std::hex << e << std::dec << " at " << label << "\n";
    }
}
