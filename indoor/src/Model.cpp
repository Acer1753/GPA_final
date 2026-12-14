#include "Model.h"
#include "GLUtil.h"

#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <iostream>
#include <map>

namespace fs = std::filesystem;

// ---------------------------------------------------------------------------
// Mesh
// ---------------------------------------------------------------------------
void Mesh::upload(const std::vector<Vertex>& vertices, const std::vector<unsigned>& indices) {
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glGenBuffers(1, &ebo);

    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(Vertex), vertices.data(),
                 GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned), indices.data(),
                 GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          (void*)offsetof(Vertex, position));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, normal));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, uv));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, tangent));
    glBindVertexArray(0);

    indexCount = (GLsizei)indices.size();

    if (!vertices.empty()) {
        boundsMin = boundsMax = vertices[0].position;
        for (const Vertex& v : vertices) {
            boundsMin = glm::min(boundsMin, v.position);
            boundsMax = glm::max(boundsMax, v.position);
        }
    }
}

void Mesh::draw() const {
    glBindVertexArray(vao);
    glDrawElements(GL_TRIANGLES, indexCount, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
}

// ---------------------------------------------------------------------------
// Texture path helpers
// ---------------------------------------------------------------------------
// Resolve a texture path from the .mtl relative to the model directory.
// Handles Windows separators and file names that contain spaces.
static std::string resolveTexturePath(const fs::path& modelDir, std::string rel) {
    for (char& c : rel)
        if (c == '\\')
            c = '/';
    fs::path p = modelDir / rel;
    if (fs::exists(p))
        return p.string();

    // Fallback: search the expected folder for a file that starts with the given name
    // (some importers cut the file name at the first space).
    fs::path dir = p.parent_path();
    std::string stem = p.filename().string();
    if (fs::exists(dir)) {
        for (const auto& entry : fs::directory_iterator(dir)) {
            const std::string name = entry.path().filename().string();
            if (name.rfind(stem, 0) == 0)
                return entry.path().string();
        }
    }
    return p.string();
}

static GLuint loadTextureCached(const std::string& path, bool* hasCutout) {
    struct Entry {
        GLuint tex;
        bool cutout;
    };
    static std::map<std::string, Entry> cache;
    auto it = cache.find(path);
    if (it != cache.end()) {
        if (hasCutout)
            *hasCutout = it->second.cutout;
        return it->second.tex;
    }
    bool cutout = false;
    GLuint tex = glutil::loadTexture(path, &cutout);
    cache[path] = {tex, cutout};
    if (hasCutout)
        *hasCutout = cutout;
    return tex;
}

// ---------------------------------------------------------------------------
// Model
// ---------------------------------------------------------------------------
bool Model::load(const std::string& path) {
    Assimp::Importer importer;
    const unsigned flags = aiProcess_Triangulate | aiProcess_GenSmoothNormals |
                           aiProcess_CalcTangentSpace | aiProcess_JoinIdenticalVertices;
    const aiScene* scene = importer.ReadFile(path, flags);
    if (!scene || !scene->mRootNode) {
        std::cerr << "[Model] failed to load " << path << ": " << importer.GetErrorString() << "\n";
        return false;
    }

    const fs::path modelDir = fs::path(path).parent_path();

    // --- materials -----------------------------------------------------------
    materials.resize(scene->mNumMaterials);
    for (unsigned i = 0; i < scene->mNumMaterials; i++) {
        const aiMaterial* am = scene->mMaterials[i];
        Material& m = materials[i];

        aiString name;
        if (am->Get(AI_MATKEY_NAME, name) == AI_SUCCESS)
            m.name = name.C_Str();

        aiColor3D c;
        if (am->Get(AI_MATKEY_COLOR_AMBIENT, c) == AI_SUCCESS)
            m.Ka = glm::vec3(c.r, c.g, c.b);
        // Most materials in Grey_White_Room.mtl have no "Ka" line (Blender default is Ka 1).
        // Treat a missing / black Ka as 1 so ambient light keeps the surface color visible.
        if (m.Ka == glm::vec3(0.0f))
            m.Ka = glm::vec3(1.0f);
        if (am->Get(AI_MATKEY_COLOR_DIFFUSE, c) == AI_SUCCESS)
            m.Kd = glm::vec3(c.r, c.g, c.b);
        if (am->Get(AI_MATKEY_COLOR_SPECULAR, c) == AI_SUCCESS)
            m.Ks = glm::vec3(c.r, c.g, c.b);
        float ns;
        if (am->Get(AI_MATKEY_SHININESS, ns) == AI_SUCCESS)
            m.Ns = std::max(ns, 1.0f);

        aiString tex;
        if (am->GetTexture(aiTextureType_DIFFUSE, 0, &tex) == AI_SUCCESS) {
            m.diffuseMap = loadTextureCached(resolveTexturePath(modelDir, tex.C_Str()),
                                             &m.alphaCutout);
        }
        // OBJ "map_Bump" is imported as HEIGHT, "norm" as NORMALS. Both hold a normal map here.
        if (am->GetTexture(aiTextureType_NORMALS, 0, &tex) == AI_SUCCESS ||
            am->GetTexture(aiTextureType_HEIGHT, 0, &tex) == AI_SUCCESS) {
            m.normalMap = loadTextureCached(resolveTexturePath(modelDir, tex.C_Str()), nullptr);
        }
    }

    // --- meshes ----------------------------------------------------------------
    meshes.reserve(scene->mNumMeshes);
    for (unsigned mi = 0; mi < scene->mNumMeshes; mi++) {
        const aiMesh* am = scene->mMeshes[mi];
        std::vector<Vertex> vertices(am->mNumVertices);
        for (unsigned v = 0; v < am->mNumVertices; v++) {
            Vertex& vx = vertices[v];
            vx.position = glm::vec3(am->mVertices[v].x, am->mVertices[v].y, am->mVertices[v].z);
            vx.normal = am->HasNormals()
                            ? glm::vec3(am->mNormals[v].x, am->mNormals[v].y, am->mNormals[v].z)
                            : glm::vec3(0, 1, 0);
            vx.uv = am->HasTextureCoords(0)
                        ? glm::vec2(am->mTextureCoords[0][v].x, am->mTextureCoords[0][v].y)
                        : glm::vec2(0.0f);
            if (am->HasTangentsAndBitangents()) {
                glm::vec3 t(am->mTangents[v].x, am->mTangents[v].y, am->mTangents[v].z);
                glm::vec3 b(am->mBitangents[v].x, am->mBitangents[v].y, am->mBitangents[v].z);
                float sign = glm::dot(glm::cross(vx.normal, t), b) < 0.0f ? -1.0f : 1.0f;
                if (!std::isfinite(t.x) || glm::length(t) < 1e-6f)
                    t = glm::vec3(1, 0, 0);
                vx.tangent = glm::vec4(t, sign);
            } else {
                vx.tangent = glm::vec4(1, 0, 0, 1);
            }
        }
        std::vector<unsigned> indices;
        indices.reserve(am->mNumFaces * 3);
        for (unsigned f = 0; f < am->mNumFaces; f++) {
            const aiFace& face = am->mFaces[f];
            if (face.mNumIndices != 3)
                continue;
            indices.push_back(face.mIndices[0]);
            indices.push_back(face.mIndices[1]);
            indices.push_back(face.mIndices[2]);
        }

        Mesh mesh;
        mesh.materialIndex = am->mMaterialIndex;
        mesh.upload(vertices, indices);
        meshes.push_back(mesh);
    }

    std::cout << "[Model] " << path << ": " << meshes.size() << " meshes, " << materials.size()
              << " materials\n";
    return true;
}

void Model::draw(const std::function<void(const Material&)>& bindMaterial) const {
    for (const Mesh& mesh : meshes) {
        if (bindMaterial)
            bindMaterial(materials[mesh.materialIndex]);
        mesh.draw();
    }
}

Model Model::makeSphere(int stacks, int slices) {
    std::vector<Vertex> vertices;
    std::vector<unsigned> indices;
    const float PI = 3.14159265358979f;
    for (int i = 0; i <= stacks; i++) {
        float v = (float)i / stacks;
        float phi = v * PI;
        for (int j = 0; j <= slices; j++) {
            float u = (float)j / slices;
            float theta = u * 2.0f * PI;
            glm::vec3 n(std::sin(phi) * std::cos(theta), std::cos(phi), std::sin(phi) * std::sin(theta));
            Vertex vx;
            vx.position = n;
            vx.normal = n;
            vx.uv = glm::vec2(u, 1.0f - v);
            vx.tangent = glm::vec4(-std::sin(theta), 0.0f, std::cos(theta), 1.0f);
            vertices.push_back(vx);
        }
    }
    for (int i = 0; i < stacks; i++) {
        for (int j = 0; j < slices; j++) {
            unsigned a = i * (slices + 1) + j;
            unsigned b = a + slices + 1;
            indices.insert(indices.end(), {a, b, a + 1, a + 1, b, b + 1});
        }
    }

    Model m;
    Mesh mesh;
    mesh.upload(vertices, indices);
    m.meshes.push_back(mesh);
    m.materials.push_back(Material{});
    return m;
}

Model Model::makeQuad() {
    const glm::vec3 n(0.0f, 0.0f, 1.0f);
    const glm::vec4 t(1.0f, 0.0f, 0.0f, 1.0f);
    std::vector<Vertex> vertices = {
        {{-0.5f, -0.5f, 0.0f}, n, {0.0f, 0.0f}, t},
        {{0.5f, -0.5f, 0.0f}, n, {1.0f, 0.0f}, t},
        {{0.5f, 0.5f, 0.0f}, n, {1.0f, 1.0f}, t},
        {{-0.5f, 0.5f, 0.0f}, n, {0.0f, 1.0f}, t},
    };
    std::vector<unsigned> indices = {0, 1, 2, 0, 2, 3};

    Model m;
    Mesh mesh;
    mesh.upload(vertices, indices);
    m.meshes.push_back(mesh);
    m.materials.push_back(Material{});
    return m;
}
