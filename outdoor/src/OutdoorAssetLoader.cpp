#define GLM_ENABLE_EXPERIMENTAL
#define TINYOBJLOADER_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION

#include "OutdoorAssetLoader.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/packing.hpp>
#include <glm/gtx/quaternion.hpp>
#include <stb_image.h>
#include <tiny_obj_loader.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "MyPoissonSample.h"
#include "OutdoorState.h"

namespace {

    struct IndexKeyHash {
        size_t operator()(const std::tuple<int, int, int>& k) const noexcept {
            const size_t h1 = std::hash<int>{}(std::get<0>(k));
            const size_t h2 = std::hash<int>{}(std::get<1>(k));
            const size_t h3 = std::hash<int>{}(std::get<2>(k));
            return h1 ^ (h2 << 1) ^ (h3 << 2);
        }
    };

    struct ParsedObjMesh {
        std::vector<MeshVertex> vertices;
        std::vector<GLuint> indices;
    };

    uint32_t packSnorm10(const glm::vec3& n) {
        const glm::vec3 safeN =
            (glm::dot(n, n) > 1e-12f) ? glm::normalize(n) : glm::vec3(0.0f, 1.0f, 0.0f);
        auto quant = [](float v) -> uint32_t {
            const int32_t q = static_cast<int32_t>(std::lround(v * 511.0f));
            return static_cast<uint32_t>(std::clamp(q, -511, 511)) & 0x3FFu;
        };
        return quant(safeN.x) | (quant(safeN.y) << 10) | (quant(safeN.z) << 20);
    }

    std::vector<GLuint> reorderTrianglesForVertexCache(const std::vector<GLuint>& rawIndices,
                                                       GLuint vertCount) {
        const size_t numTris = rawIndices.size() / 3;
        std::vector<std::vector<size_t>> vertToTris(vertCount);
        for (size_t t = 0; t < numTris; ++t) {
            vertToTris[rawIndices[3 * t + 0]].push_back(t);
            vertToTris[rawIndices[3 * t + 1]].push_back(t);
            vertToTris[rawIndices[3 * t + 2]].push_back(t);
        }

        std::vector<bool> triUsed(numTris, false);
        std::vector<GLuint> cache;
        cache.reserve(32);

        auto inCache = [&](GLuint v) {
            return std::find(cache.begin(), cache.end(), v) != cache.end();
        };
        auto pushCache = [&](GLuint v) {
            if (!inCache(v)) {
                if (cache.size() == 32) {
                    cache.erase(cache.begin());
                }
                cache.push_back(v);
            }
        };

        std::vector<GLuint> ordered;
        ordered.reserve(rawIndices.size());

        for (size_t startT = 0; startT < numTris; ++startT) {
            if (triUsed[startT]) {
                continue;
            }
            int currT = static_cast<int>(startT);
            while (currT != -1) {
                triUsed[currT] = true;
                for (int k = 0; k < 3; ++k) {
                    const GLuint v = rawIndices[3 * currT + k];
                    ordered.push_back(v);
                    pushCache(v);
                }

                int bestT = -1;
                int bestScore = -1;
                for (int ci = static_cast<int>(cache.size()) - 1; ci >= 0; --ci) {
                    for (size_t cand : vertToTris[cache[ci]]) {
                        if (triUsed[cand]) {
                            continue;
                        }
                        const int sc = (inCache(rawIndices[3 * cand + 0]) ? 1 : 0) +
                                       (inCache(rawIndices[3 * cand + 1]) ? 1 : 0) +
                                       (inCache(rawIndices[3 * cand + 2]) ? 1 : 0);
                        if (sc > bestScore) {
                            bestScore = sc;
                            bestT = static_cast<int>(cand);
                            if (sc == 3) {
                                break;
                            }
                        }
                    }
                    if (bestScore == 3) {
                        break;
                    }
                }
                currT = bestT;
            }
        }
        return ordered;
    }

    void computeTangents(std::vector<MeshVertex>& verts, const std::vector<GLuint>& indices) {
        std::vector<glm::vec3> tanAccum(verts.size(), glm::vec3(0.0f));
        std::vector<glm::vec3> bitanAccum(verts.size(), glm::vec3(0.0f));

        for (size_t t = 0; t + 2 < indices.size(); t += 3) {
            const GLuint i0 = indices[t + 0];
            const GLuint i1 = indices[t + 1];
            const GLuint i2 = indices[t + 2];

            const MeshVertex& v0 = verts[i0];
            const MeshVertex& v1 = verts[i1];
            const MeshVertex& v2 = verts[i2];

            const glm::vec3 e1 = v1.pos - v0.pos;
            const glm::vec3 e2 = v2.pos - v0.pos;
            const glm::vec2 duv1 = glm::vec2(v1.uv) - glm::vec2(v0.uv);
            const glm::vec2 duv2 = glm::vec2(v2.uv) - glm::vec2(v0.uv);

            const float det = duv1.x * duv2.y - duv2.x * duv1.y;
            if (std::abs(det) > 1e-8f) {
                const float invDet = 1.0f / det;
                const glm::vec3 tangent = invDet * (duv2.y * e1 - duv1.y * e2);
                const glm::vec3 bitangent = invDet * (-duv2.x * e1 + duv1.x * e2);
                tanAccum[i0] += tangent;
                tanAccum[i1] += tangent;
                tanAccum[i2] += tangent;
                bitanAccum[i0] += bitangent;
                bitanAccum[i1] += bitangent;
                bitanAccum[i2] += bitangent;
            }
        }

        for (size_t i = 0; i < verts.size(); ++i) {
            MeshVertex& v = verts[i];
            const glm::vec3 n = glm::length(v.normal) > 1e-6f ? glm::normalize(v.normal)
                                                              : glm::vec3(0.0f, 1.0f, 0.0f);
            glm::vec3 t = tanAccum[i];
            if (glm::length(t) < 1e-6f) {
                const glm::vec3 up = (std::abs(n.y) < 0.999f) ? glm::vec3(0.0f, 1.0f, 0.0f)
                                                              : glm::vec3(1.0f, 0.0f, 0.0f);
                t = glm::normalize(glm::cross(up, n));
            } else {
                t = glm::normalize(t - n * glm::dot(n, t));
            }
            const float sign = (glm::dot(glm::cross(n, t), bitanAccum[i]) < 0.0f) ? -1.0f : 1.0f;
            v.tangent = glm::vec4(t, sign);
        }
    }

    void remapVerticesByFirstUse(ParsedObjMesh& mesh, std::vector<GLuint>* objVertToParsed) {
        std::vector<GLuint> remap(mesh.vertices.size(), UINT32_MAX);
        std::vector<MeshVertex> orderedVerts;
        orderedVerts.reserve(mesh.vertices.size());

        for (GLuint& idx : mesh.indices) {
            if (remap[idx] == UINT32_MAX) {
                remap[idx] = static_cast<GLuint>(orderedVerts.size());
                orderedVerts.push_back(mesh.vertices[idx]);
            }
            idx = remap[idx];
        }
        mesh.vertices = std::move(orderedVerts);

        if (objVertToParsed) {
            for (GLuint& mapped : *objVertToParsed) {
                if (mapped != UINT32_MAX && mapped < remap.size()) {
                    mapped = remap[mapped];
                }
            }
        }
    }

    bool loadParsedObj(const std::string& path, bool calcTangents, ParsedObjMesh& outMesh,
                       std::vector<GLuint>* outObjVertToParsed = nullptr) {
        tinyobj::attrib_t attrib;
        std::vector<tinyobj::shape_t> shapes;
        std::vector<tinyobj::material_t> materials;
        std::string warn;
        std::string err;

        if (!tinyobj::LoadObj(&attrib, &shapes, &materials, &warn, &err, path.c_str(), nullptr,
                              true)) {
            std::cerr << "Failed to load OBJ: " << path << " (" << err << ")\n";
            return false;
        }

        outMesh.vertices.clear();
        std::vector<GLuint> rawIndices;
        std::unordered_map<std::tuple<int, int, int>, GLuint, IndexKeyHash> uniqueVerts;
        if (outObjVertToParsed) {
            outObjVertToParsed->assign(attrib.vertices.size() / 3, UINT32_MAX);
        }

        for (const auto& shape : shapes) {
            for (const auto& idx : shape.mesh.indices) {
                const auto key =
                    std::make_tuple(idx.vertex_index, idx.normal_index, idx.texcoord_index);
                const auto it = uniqueVerts.find(key);
                GLuint vertIdx = 0;
                if (it == uniqueVerts.end()) {
                    MeshVertex v{};
                    v.pos = glm::vec3(attrib.vertices[3 * idx.vertex_index + 0],
                                      attrib.vertices[3 * idx.vertex_index + 1],
                                      attrib.vertices[3 * idx.vertex_index + 2]);
                    if (idx.normal_index >= 0) {
                        v.normal = glm::vec3(attrib.normals[3 * idx.normal_index + 0],
                                             attrib.normals[3 * idx.normal_index + 1],
                                             attrib.normals[3 * idx.normal_index + 2]);
                    } else {
                        v.normal = glm::vec3(0.0f, 1.0f, 0.0f);
                    }
                    if (idx.texcoord_index >= 0) {
                        v.uv = glm::vec3(attrib.texcoords[2 * idx.texcoord_index + 0],
                                         attrib.texcoords[2 * idx.texcoord_index + 1], 0.0f);
                    } else {
                        v.uv = glm::vec3(0.0f);
                    }
                    v.tangent = glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);

                    vertIdx = static_cast<GLuint>(outMesh.vertices.size());
                    uniqueVerts.emplace(key, vertIdx);
                    outMesh.vertices.push_back(v);
                } else {
                    vertIdx = it->second;
                }
                if (outObjVertToParsed && idx.vertex_index >= 0) {
                    (*outObjVertToParsed)[idx.vertex_index] = vertIdx;
                }
                rawIndices.push_back(vertIdx);
            }
        }

        outMesh.indices = reorderTrianglesForVertexCache(
            rawIndices, static_cast<GLuint>(outMesh.vertices.size()));
        remapVerticesByFirstUse(outMesh, outObjVertToParsed);
        if (calcTangents) {
            computeTangents(outMesh.vertices, outMesh.indices);
        }
        return true;
    }

    void appendInstancedGeometry(const ParsedObjMesh& mesh, std::vector<InstancedVertex>& dstVerts,
                                 std::vector<GLuint>& dstIndices, DrawCommand& outCmd) {
        outCmd.baseVertex = static_cast<GLuint>(dstVerts.size());
        outCmd.firstIndex = static_cast<GLuint>(dstIndices.size());
        outCmd.count = static_cast<GLuint>(mesh.indices.size());
        outCmd.instanceCount = 0;

        dstVerts.reserve(dstVerts.size() + mesh.vertices.size());
        for (const MeshVertex& v : mesh.vertices) {
            InstancedVertex iv{};
            iv.pos = v.pos;
            iv.packedNormal = packSnorm10(v.normal);
            iv.uv[0] = glm::packHalf1x16(v.uv.x);
            iv.uv[1] = glm::packHalf1x16(v.uv.y);
            dstVerts.push_back(iv);
        }
        dstIndices.insert(dstIndices.end(), mesh.indices.begin(), mesh.indices.end());
    }

    bool buildGrassLods(const ParsedObjMesh& grassLod0, const std::vector<GLuint>& objVertToParsed,
                        ParsedObjMesh& outLod1, ParsedObjMesh& outLod2, ParsedObjMesh& outLod3) {
        constexpr size_t kBladeCount = 74;
        constexpr size_t kVertsPerBlade = 13;
        if (objVertToParsed.size() != kBladeCount * kVertsPerBlade) {
            std::cerr << "Unexpected grassB.obj vertex count for LOD generation: "
                      << objVertToParsed.size() << "\n";
            return false;
        }
        for (GLuint idx : objVertToParsed) {
            if (idx >= grassLod0.vertices.size()) {
                std::cerr << "Invalid vertex mapping in grassB.obj LOD generation\n";
                return false;
            }
        }

        auto buildSubset = [&](const int* keepOffsets, int vertsPerKeep, const GLuint* triOffsets,
                               int idxCount, ParsedObjMesh& dst) {
            dst.vertices.clear();
            dst.indices.clear();
            dst.vertices.reserve(kBladeCount * vertsPerKeep);
            dst.indices.reserve(kBladeCount * idxCount);

            for (size_t b = 0; b < kBladeCount; ++b) {
                const GLuint baseOut = static_cast<GLuint>(b * vertsPerKeep);
                const size_t baseOrig = b * kVertsPerBlade;
                for (int k = 0; k < vertsPerKeep; ++k) {
                    dst.vertices.push_back(
                        grassLod0.vertices[objVertToParsed[baseOrig + keepOffsets[k]]]);
                }
                for (int t = 0; t < idxCount; ++t) {
                    dst.indices.push_back(baseOut + triOffsets[t]);
                }
            }
            dst.indices = reorderTrianglesForVertexCache(dst.indices,
                                                         static_cast<GLuint>(dst.vertices.size()));
            remapVerticesByFirstUse(dst, nullptr);
        };

        // LOD 1: all 74 blades, 2 vertical quad segments + tip (5 tris/blade = 370 tris)
        const int lod1Verts[7] = {0, 1, 2, 5, 6, 11, 12};
        const GLuint lod1Tris[15] = {0, 1, 2, 3, 1, 0, 3, 4, 1, 5, 4, 3, 5, 6, 4};
        buildSubset(lod1Verts, 7, lod1Tris, 15, outLod1);

        // LOD 2: all 74 blades, 1 upper-mid quad segment + tip (3 tris/blade = 222 tris)
        const int lod2Verts[5] = {2, 3, 4, 9, 10};
        const GLuint lod2Tris[9] = {1, 2, 0, 3, 2, 1, 3, 4, 2};
        buildSubset(lod2Verts, 5, lod2Tris, 9, outLod2);

        // Keep the tip and both base vertices of every blade, with the original winding.
        const int lod3Verts[3] = {2, 9, 10};
        const GLuint lod3Tris[3] = {1, 2, 0};
        buildSubset(lod3Verts, 3, lod3Tris, 3, outLod3);
        return true;
    }

    MeshHandle createMeshFromObj(const std::string& path, bool calcTangents) {
        ParsedObjMesh parsed;
        if (!loadParsedObj(path, calcTangents, parsed)) {
            return {};
        }

        MeshHandle handle;
        handle.indexCount = static_cast<GLsizei>(parsed.indices.size());

        glGenVertexArrays(1, &handle.vao);
        glGenBuffers(1, &handle.vbo);
        glGenBuffers(1, &handle.ibo);

        glBindVertexArray(handle.vao);
        glBindBuffer(GL_ARRAY_BUFFER, handle.vbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(MeshVertex) * parsed.vertices.size(),
                     parsed.vertices.data(), GL_STATIC_DRAW);

        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex),
                              (void*)offsetof(MeshVertex, pos));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex),
                              (void*)offsetof(MeshVertex, normal));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex),
                              (void*)offsetof(MeshVertex, uv));
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(MeshVertex),
                              (void*)offsetof(MeshVertex, tangent));

        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, handle.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(GLuint) * parsed.indices.size(),
                     parsed.indices.data(), GL_STATIC_DRAW);
        glBindVertexArray(0);
        return handle;
    }

    MeshHandle createSubdividedIcosphere() {
        const float t = (1.0f + std::sqrt(5.0f)) * 0.5f;
        std::vector<glm::vec3> verts = {
            glm::normalize(glm::vec3(-1, t, 0)),  glm::normalize(glm::vec3(1, t, 0)),
            glm::normalize(glm::vec3(-1, -t, 0)), glm::normalize(glm::vec3(1, -t, 0)),
            glm::normalize(glm::vec3(0, -1, t)),  glm::normalize(glm::vec3(0, 1, t)),
            glm::normalize(glm::vec3(0, -1, -t)), glm::normalize(glm::vec3(0, 1, -t)),
            glm::normalize(glm::vec3(t, 0, -1)),  glm::normalize(glm::vec3(t, 0, 1)),
            glm::normalize(glm::vec3(-t, 0, -1)), glm::normalize(glm::vec3(-t, 0, 1))};
        const std::vector<GLuint> tris = {0, 11, 5, 0, 5,  1,  0,  1,  7,  0,  7, 10, 0, 10, 11,
                                          1, 5,  9, 5, 11, 4,  11, 10, 2,  10, 7, 6,  7, 1,  8,
                                          3, 9,  4, 3, 4,  2,  3,  2,  6,  3,  6, 8,  3, 8,  9,
                                          4, 9,  5, 2, 4,  11, 6,  2,  10, 8,  6, 7,  9, 8,  1};

        // One Loop-style midpoint subdivision (42 verts, 80 tris)
        std::unordered_map<uint64_t, GLuint> midCache;
        auto getMid = [&](GLuint a, GLuint b) -> GLuint {
            const uint64_t lo = std::min(a, b);
            const uint64_t hi = std::max(a, b);
            const uint64_t key = (lo << 32) | hi;
            const auto it = midCache.find(key);
            if (it != midCache.end()) {
                return it->second;
            }
            const GLuint idx = static_cast<GLuint>(verts.size());
            verts.push_back(glm::normalize(verts[a] + verts[b]));
            midCache.emplace(key, idx);
            return idx;
        };

        std::vector<GLuint> subTris;
        subTris.reserve(tris.size() * 4);
        for (size_t i = 0; i < tris.size(); i += 3) {
            const GLuint a = tris[i + 0], b = tris[i + 1], c = tris[i + 2];
            const GLuint ab = getMid(a, b), bc = getMid(b, c), ca = getMid(c, a);
            subTris.insert(subTris.end(), {a, ab, ca, b, bc, ab, c, ca, bc, ab, bc, ca});
        }

        // Guarantee outward CCW winding on every triangle
        for (size_t i = 0; i < subTris.size(); i += 3) {
            const glm::vec3 v0 = verts[subTris[i + 0]];
            const glm::vec3 v1 = verts[subTris[i + 1]];
            const glm::vec3 v2 = verts[subTris[i + 2]];
            if (glm::dot(glm::cross(v1 - v0, v2 - v0), v0 + v1 + v2) < 0.0f) {
                std::swap(subTris[i + 1], subTris[i + 2]);
            }
        }

        MeshHandle handle;
        handle.indexCount = static_cast<GLsizei>(subTris.size());
        glGenVertexArrays(1, &handle.vao);
        glGenBuffers(1, &handle.vbo);
        glGenBuffers(1, &handle.ibo);

        glBindVertexArray(handle.vao);
        glBindBuffer(GL_ARRAY_BUFFER, handle.vbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(glm::vec3) * verts.size(), verts.data(),
                     GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3), nullptr);

        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, handle.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(GLuint) * subTris.size(), subTris.data(),
                     GL_STATIC_DRAW);
        glBindVertexArray(0);
        return handle;
    }

    GLuint loadTexture2D(const std::string& path) {
        int w = 0, h = 0, ch = 0;
        unsigned char* img = stbi_load(path.c_str(), &w, &h, &ch, STBI_rgb_alpha);
        if (!img) {
            std::cerr << "Failed to load texture: " << path << "\n";
            return 0;
        }

        GLuint tex = 0;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
        stbi_image_free(img);

        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glBindTexture(GL_TEXTURE_2D, 0);
        return tex;
    }

    void setupInstancedVao(GLuint& vao, GLuint vbo, GLuint ibo, GLuint instanceBuf) {
        glGenVertexArrays(1, &vao);
        glBindVertexArray(vao);

        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(InstancedVertex),
                              (void*)offsetof(InstancedVertex, pos));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 4, GL_INT_2_10_10_10_REV, GL_TRUE, sizeof(InstancedVertex),
                              (void*)offsetof(InstancedVertex, packedNormal));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_HALF_FLOAT, GL_FALSE, sizeof(InstancedVertex),
                              (void*)offsetof(InstancedVertex, uv));

        glBindBuffer(GL_ARRAY_BUFFER, instanceBuf);
        glEnableVertexAttribArray(4);
        glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(InstanceTransform),
                              (void*)offsetof(InstanceTransform, posAndLayer));
        glVertexAttribDivisor(4, 1);
        glEnableVertexAttribArray(5);
        glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, sizeof(InstanceTransform),
                              (void*)offsetof(InstanceTransform, rotQuat));
        glVertexAttribDivisor(5, 1);

        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
        glBindVertexArray(0);
    }

    void destroyMesh(MeshHandle& m) {
        if (m.vao)
            glDeleteVertexArrays(1, &m.vao);
        if (m.vbo)
            glDeleteBuffers(1, &m.vbo);
        if (m.ibo)
            glDeleteBuffers(1, &m.ibo);
        m = {};
    }

    bool initInstancedAssets(OutdoorState& state) {
        const char* meshPaths[kInstancedMeshCount] = {
            "assets/outdoor/grassB.obj", "assets/outdoor/bush01_lod2.obj",
            "assets/outdoor/bush05_lod2.obj",
            "assets/outdoor/Medieval_Building_LowPoly/medieval_building_lowpoly_2.obj",
            "assets/outdoor/Medieval_Building_LowPoly/medieval_building_lowpoly_1.obj"};

        const char* texPaths[kInstancedMeshCount] = {
            "assets/outdoor/grassB_albedo.png", "assets/outdoor/bush01.png",
            "assets/outdoor/bush05.png",
            "assets/outdoor/Medieval_Building_LowPoly/Medieval_Building_LowPoly_V2_Albedo_small.png",
            "assets/outdoor/Medieval_Building_LowPoly/Medieval_Building_LowPoly_V1_Albedo_small.png"};

        const char* samplePaths[kInstancedMeshCount] = {
            "assets/outdoor/poissonPoints_621043_after.ppd2",
            "assets/outdoor/poissonPoints_1010.ppd2", "assets/outdoor/poissonPoints_2797.ppd2",
            "assets/outdoor/cityLots_sub_0.ppd2", "assets/outdoor/cityLots_sub_1.ppd2"};

        const glm::vec3 localSphereCenters[kInstancedMeshCount] = {{0.0f, 0.66f, 0.0f},
                                                                   {0.0f, 2.55f, 0.0f},
                                                                   {0.0f, 1.76f, 0.0f},
                                                                   {0.0f, 4.57f, 0.0f},
                                                                   {0.0f, 4.57f, 0.0f}};
        const float sphereRadii[kInstancedMeshCount] = {1.4f, 3.4f, 2.6f, 8.5f, 10.2f};

        // 1. Merge 5 meshes (+ grassB LODs 1-3) into a single compact 20B-vertex VBO + IBO
        std::vector<InstancedVertex> vertices;
        std::vector<GLuint> indices;
        ParsedObjMesh parsed;
        DrawCommand meshGeometries[kInstancedMeshCount]{};
        DrawCommand grassLodGeometries[3]{};

        for (int i = 0; i < kInstancedMeshCount; ++i) {
            std::vector<GLuint> objVertToParsed;
            if (!loadParsedObj(meshPaths[i], false, parsed,
                               (i == 0) ? &objVertToParsed : nullptr)) {
                return false;
            }
            appendInstancedGeometry(parsed, vertices, indices, meshGeometries[i]);

            if (i == 0) {
                ParsedObjMesh lod1;
                ParsedObjMesh lod2, lod3;
                if (!buildGrassLods(parsed, objVertToParsed, lod1, lod2, lod3)) {
                    return false;
                }
                appendInstancedGeometry(lod1, vertices, indices, grassLodGeometries[0]);
                appendInstancedGeometry(lod2, vertices, indices, grassLodGeometries[1]);
                appendInstancedGeometry(lod3, vertices, indices, grassLodGeometries[2]);
            }
        }

        glGenBuffers(1, &state.instancedVbo);
        glGenBuffers(1, &state.instancedIbo);
        glBindBuffer(GL_ARRAY_BUFFER, state.instancedVbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(InstancedVertex) * vertices.size(), vertices.data(),
                     GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, state.instancedIbo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(GLuint) * indices.size(), indices.data(),
                     GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

        // 2. Pack 5 1024x1024 RGBA textures into a single GL_TEXTURE_2D_ARRAY
        constexpr int imgW = 1024;
        constexpr int imgH = 1024;
        constexpr int imgCh = 4;
        const size_t layerBytes = static_cast<size_t>(imgW) * imgH * imgCh;
        std::vector<unsigned char> texData(layerBytes * kInstancedMeshCount);

        for (int i = 0; i < kInstancedMeshCount; ++i) {
            int w = 0, h = 0, ch = 0;
            unsigned char* img = stbi_load(texPaths[i], &w, &h, &ch, STBI_rgb_alpha);
            if (!img || w != imgW || h != imgH) {
                std::cerr << "Failed to load instanced texture: " << texPaths[i] << "\n";
                if (img)
                    stbi_image_free(img);
                return false;
            }
            // Layer 0 is grass. Keep the cutout path for replacement textures with transparency.
            if (i == 0) {
                state.grassIsOpaque = true;
                for (size_t alpha = 3; alpha < layerBytes; alpha += imgCh) {
                    if (img[alpha] != 255) {
                        state.grassIsOpaque = false;
                        break;
                    }
                }
            }
            std::memcpy(texData.data() + static_cast<size_t>(i) * layerBytes, img, layerBytes);
            stbi_image_free(img);
        }

        glGenTextures(1, &state.instancedTexArray);
        glBindTexture(GL_TEXTURE_2D_ARRAY, state.instancedTexArray);
        glTexStorage3D(GL_TEXTURE_2D_ARRAY, 11, GL_RGBA8, imgW, imgH, kInstancedMeshCount);
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, imgW, imgH, kInstancedMeshCount, GL_RGBA,
                        GL_UNSIGNED_BYTE, texData.data());
        glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glBindTexture(GL_TEXTURE_2D_ARRAY, 0);

        // 3. Load Poisson samples & build SSBO data
        std::vector<glm::vec4> cullSpheres;
        std::vector<InstanceTransform> transforms;
        DrawCommand buildingOccluderCmds[2]{};

        for (int i = 0; i < kInstancedMeshCount; ++i) {
            MyPoissonSample* sample = MyPoissonSample::fromFile(samplePaths[i]);
            if (!sample || sample->m_numSample <= 0) {
                std::cerr << "Failed to load sample: " << samplePaths[i] << "\n";
                delete sample;
                return false;
            }

            const GLuint startIdx = static_cast<GLuint>(transforms.size());
            state.meshStarts[i] = startIdx;

            const int n = sample->m_numSample;
            cullSpheres.reserve(startIdx + n);
            transforms.reserve(startIdx + n);

            for (int j = 0; j < n; ++j) {
                const glm::vec3 pos(sample->m_positions[j * 3 + 0], sample->m_positions[j * 3 + 1],
                                    sample->m_positions[j * 3 + 2]);
                const glm::vec3 rad(sample->m_radians[j * 3 + 0], sample->m_radians[j * 3 + 1],
                                    sample->m_radians[j * 3 + 2]);
                const glm::quat q(rad);

                const glm::vec3 worldCenter = pos + (glm::mat3_cast(q) * localSphereCenters[i]);
                cullSpheres.emplace_back(worldCenter, sphereRadii[i]);

                InstanceTransform tr{};
                tr.posAndLayer = glm::vec4(pos, static_cast<float>(i));
                tr.rotQuat = glm::vec4(q.x, q.y, q.z, q.w);
                transforms.push_back(tr);
            }

            if (i >= 3) {
                buildingOccluderCmds[i - 3] = meshGeometries[i];
                buildingOccluderCmds[i - 3].instanceCount = static_cast<GLuint>(n);
                buildingOccluderCmds[i - 3].baseInstance = startIdx;
            }

            delete[] sample->m_radians;
            delete sample;
        }

        state.totalInstances = static_cast<GLuint>(transforms.size());
        state.meshStarts[kInstancedMeshCount] = state.totalInstances;

        // Each bin's baseInstance is the exclusive prefix sum of this frame's visible counts.
        state.baseDrawCommands[0] = meshGeometries[3];
        state.baseDrawCommands[1] = meshGeometries[4];
        auto* bin = state.baseDrawCommands + kFirstGrass;
        bin = std::fill_n(bin, 4, meshGeometries[0]);
        bin = std::fill_n(bin, 3, grassLodGeometries[0]);
        bin = std::fill_n(bin, 6, grassLodGeometries[1]);
        *bin = grassLodGeometries[2];
        state.baseDrawCommands[kFirstBush] = meshGeometries[1];
        state.baseDrawCommands[kFirstBush + 1] = meshGeometries[2];

        state.shadowStart = state.meshStarts[1];
        state.shadowCount = state.totalInstances - state.shadowStart;
        for (int m = 0; m < 5; ++m) {
            state.shadowOffsets[m] = state.meshStarts[m + 1] - state.shadowStart;
        }

        DrawCommand csmBaseCommands[kCsmCascadeCount * 4]{};
        for (int c = 0; c < kCsmCascadeCount; ++c) {
            for (int m = 0; m < 4; ++m) {
                DrawCommand cmd = meshGeometries[m + 1];
                cmd.instanceCount = 0;
                cmd.baseInstance =
                    static_cast<GLuint>(c) * state.shadowCount + state.shadowOffsets[m];
                csmBaseCommands[c * 4 + m] = cmd;
            }
        }

        glGenBuffers(1, &state.drawCmdSSBO);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, state.drawCmdSSBO);
        glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(state.baseDrawCommands),
                     state.baseDrawCommands, GL_DYNAMIC_DRAW);

        glGenBuffers(1, &state.resetCmdBO);
        glBindBuffer(GL_COPY_READ_BUFFER, state.resetCmdBO);
        glBufferData(GL_COPY_READ_BUFFER, sizeof(state.baseDrawCommands), state.baseDrawCommands,
                     GL_STATIC_DRAW);

        glGenBuffers(1, &state.occluderBuildingCmdBO);
        glBindBuffer(GL_DRAW_INDIRECT_BUFFER, state.occluderBuildingCmdBO);
        glBufferData(GL_DRAW_INDIRECT_BUFFER, sizeof(buildingOccluderCmds), buildingOccluderCmds,
                     GL_STATIC_DRAW);
        glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);

        glGenBuffers(1, &state.csmDrawCmdSSBO);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, state.csmDrawCmdSSBO);
        glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(csmBaseCommands), csmBaseCommands,
                     GL_DYNAMIC_DRAW);

        glGenBuffers(1, &state.csmResetCmdBO);
        glBindBuffer(GL_COPY_READ_BUFFER, state.csmResetCmdBO);
        glBufferData(GL_COPY_READ_BUFFER, sizeof(csmBaseCommands), csmBaseCommands, GL_STATIC_DRAW);

        glGenBuffers(1, &state.cullSphereSSBO);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, state.cullSphereSSBO);
        glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(glm::vec4) * cullSpheres.size(),
                     cullSpheres.data(), GL_STATIC_DRAW);

        glGenBuffers(1, &state.instanceTransformSSBO);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, state.instanceTransformSSBO);
        glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(InstanceTransform) * transforms.size(),
                     transforms.data(), GL_STATIC_DRAW);

        // One (command, local slot) per input. The command also retains the previous grass LOD.
        glGenBuffers(1, &state.routingSSBO);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, state.routingSSBO);
        glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(glm::uvec2) * state.totalInstances, nullptr,
                     GL_DYNAMIC_DRAW);
        glClearBufferData(GL_SHADER_STORAGE_BUFFER, GL_RG32UI, GL_RG_INTEGER, GL_UNSIGNED_INT,
                          nullptr);

        glGenBuffers(1, &state.visibleInstancesSSBO);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, state.visibleInstancesSSBO);
        glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(InstanceTransform) * state.totalInstances,
                     nullptr, GL_DYNAMIC_DRAW);

        glGenBuffers(1, &state.csmVisibleInstancesSSBO);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, state.csmVisibleInstancesSSBO);
        glBufferData(GL_SHADER_STORAGE_BUFFER,
                     sizeof(InstanceTransform) * state.shadowCount * kCsmCascadeCount, nullptr,
                     GL_DYNAMIC_DRAW);

        glGenBuffers(1, &state.visibleLightsSSBO);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, state.visibleLightsSSBO);
        glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(Framework::Light) * Framework::MaxFireflies,
                     nullptr, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

        setupInstancedVao(state.instancedVao, state.instancedVbo, state.instancedIbo,
                          state.visibleInstancesSSBO);
        setupInstancedVao(state.occluderBuildingVao, state.instancedVbo, state.instancedIbo,
                          state.instanceTransformSSBO);
        setupInstancedVao(state.csmVao, state.instancedVbo, state.instancedIbo,
                          state.csmVisibleInstancesSSBO);

        state.visibleLightsScratch.reserve(Framework::MaxFireflies);
        return true;
    }

} // namespace

bool initOutdoorAssets(OutdoorState& state) {
    stbi_set_flip_vertically_on_load(true);

    glGenVertexArrays(1, &state.screenVao);

    state.rockMesh = createMeshFromObj("assets/outdoor/MagicRock/magicRock.obj", true);
    state.airplaneMesh = createMeshFromObj("assets/outdoor/airplane.obj", false);
    state.cubeMesh = createMeshFromObj("assets/outdoor/cube.obj", false);
    state.sphereMesh = createSubdividedIcosphere();

    if (!state.rockMesh.vao || !state.airplaneMesh.vao || !state.cubeMesh.vao ||
        !state.sphereMesh.vao) {
        return false;
    }

    state.rockAlbedoTex =
        loadTexture2D("assets/outdoor/MagicRock/StylMagicRocks_AlbedoTransparency.png");
    state.rockNormalTex = loadTexture2D("assets/outdoor/MagicRock/StylMagicRocks_NormalOpenGL.png");
    state.airplaneAlbedoTex =
        loadTexture2D("assets/outdoor/Airplane_smooth_DefaultMaterial_BaseMap.jpg");

    if (!state.rockAlbedoTex || !state.rockNormalTex || !state.airplaneAlbedoTex) {
        return false;
    }

    return initInstancedAssets(state);
}

void destroyOutdoorAssets(OutdoorState& state) {
    destroyMesh(state.rockMesh);
    destroyMesh(state.airplaneMesh);
    destroyMesh(state.cubeMesh);
    destroyMesh(state.sphereMesh);

    if (state.instancedVao)
        glDeleteVertexArrays(1, &state.instancedVao);
    if (state.occluderBuildingVao)
        glDeleteVertexArrays(1, &state.occluderBuildingVao);
    if (state.csmVao)
        glDeleteVertexArrays(1, &state.csmVao);
    if (state.instancedVbo)
        glDeleteBuffers(1, &state.instancedVbo);
    if (state.instancedIbo)
        glDeleteBuffers(1, &state.instancedIbo);
    if (state.screenVao)
        glDeleteVertexArrays(1, &state.screenVao);

    if (state.drawCmdSSBO)
        glDeleteBuffers(1, &state.drawCmdSSBO);
    if (state.resetCmdBO)
        glDeleteBuffers(1, &state.resetCmdBO);
    if (state.occluderBuildingCmdBO)
        glDeleteBuffers(1, &state.occluderBuildingCmdBO);
    if (state.csmDrawCmdSSBO)
        glDeleteBuffers(1, &state.csmDrawCmdSSBO);
    if (state.csmResetCmdBO)
        glDeleteBuffers(1, &state.csmResetCmdBO);
    if (state.cullSphereSSBO)
        glDeleteBuffers(1, &state.cullSphereSSBO);
    if (state.instanceTransformSSBO)
        glDeleteBuffers(1, &state.instanceTransformSSBO);
    if (state.routingSSBO)
        glDeleteBuffers(1, &state.routingSSBO);
    if (state.visibleInstancesSSBO)
        glDeleteBuffers(1, &state.visibleInstancesSSBO);
    if (state.csmVisibleInstancesSSBO)
        glDeleteBuffers(1, &state.csmVisibleInstancesSSBO);
    if (state.visibleLightsSSBO)
        glDeleteBuffers(1, &state.visibleLightsSSBO);

    if (state.rockAlbedoTex)
        glDeleteTextures(1, &state.rockAlbedoTex);
    if (state.rockNormalTex)
        glDeleteTextures(1, &state.rockNormalTex);
    if (state.airplaneAlbedoTex)
        glDeleteTextures(1, &state.airplaneAlbedoTex);
    if (state.instancedTexArray)
        glDeleteTextures(1, &state.instancedTexArray);
}
