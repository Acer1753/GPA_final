#pragma once
// OBJ model loading with Assimp. The outdoor .obj files have no .mtl, so set textures and
// material values on model.materials[...] after load() (see StudentRenderer.cpp).
// Vertex layout (attribute locations used by every geometry shader):
//   0: position (vec3)   1: normal (vec3)   2: uv (vec2)   3: tangent (vec4, w = bitangent sign)

#include <glad/glad.h>
#include <glm/glm.hpp>
#include <functional>
#include <string>
#include <vector>

struct Material {
    std::string name;
    glm::vec3 Ka{1.0f};       // ambient reflectance
    glm::vec3 Kd{0.8f};       // diffuse color (used when there is no map_Kd)
    glm::vec3 Ks{0.0f};       // specular reflectance
    float Ns = 1.0f;          // shininess
    GLuint diffuseMap = 0;    // map_Kd
    GLuint normalMap = 0;     // map_Bump / norm (tangent-space normal map)
    bool alphaCutout = false; // diffuse map has alpha < 0.5 somewhere -> discard in shader
};

struct Vertex {
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec2 uv;
    glm::vec4 tangent;
};

struct Mesh {
    GLuint vao = 0, vbo = 0, ebo = 0;
    GLsizei indexCount = 0;
    int materialIndex = 0;
    glm::vec3 boundsMin{0.0f}, boundsMax{0.0f};

    void upload(const std::vector<Vertex>& vertices, const std::vector<unsigned>& indices);
    void draw() const;
};

class Model {
  public:
    std::vector<Mesh> meshes;
    std::vector<Material> materials;
    glm::mat4 modelMatrix{1.0f};

    bool load(const std::string& path);

    // Calls bindMaterial(material) before each mesh draw so the caller can set uniforms.
    void draw(const std::function<void(const Material&)>& bindMaterial) const;

    // Procedural unit UV-sphere (radius 1), one mesh + one material.
    static Model makeSphere(int stacks = 32, int slices = 64);
};
