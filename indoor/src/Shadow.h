#pragma once
#include <glad/glad.h>
#include <glm/glm.hpp>

class DirShadowMap {
  public:
    GLuint fbo = 0;
    GLuint depth = 0;
    int size = 0;

    void init(int resolution);
    static glm::mat4 lightMatrix(const glm::vec3& pos, const glm::vec3& target, float range,
                                 float nearPlane, float farPlane);
    void begin() const; 
    void end() const;
};

class CubeShadowMap {
  public:
    GLuint fbo = 0;
    GLuint cube = 0;
    int size = 0;

    void init(int resolution);
   static glm::mat4 faceMatrix(int face, const glm::vec3& lightPos, float nearPlane, float farPlane);
    void beginFace(int face) const;
    void end() const;
};
