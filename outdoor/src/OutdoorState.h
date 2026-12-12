#pragma once

#include <glad/glad.h>
#include <glm/glm.hpp>
#include <cstdint>
#include <vector>

#include "Shader.h"
#include "framework/Framework.h"

struct MeshVertex {
    glm::vec3 pos;
    glm::vec3 normal;
    glm::vec3 uv;
    glm::vec4 tangent; // xyz: tangent, w: bitangent sign
};

// Compact 20-byte quantized vertex layout for merged indirect instanced meshes (-37.5% VBO fetch vs 32B)
struct InstancedVertex {
    glm::vec3 pos;         // 12 bytes (location 0: 3 x GL_FLOAT)
    uint32_t packedNormal; // 4 bytes  (location 1: GL_INT_2_10_10_10_REV, normalized)
    uint16_t uv[2];        // 4 bytes  (location 2: 2 x GL_HALF_FLOAT)
};

struct DrawCommand {
    GLuint count = 0;
    GLuint instanceCount = 0;
    GLuint firstIndex = 0;
    GLuint baseVertex = 0;
    GLuint baseInstance = 0;
};

struct InstanceTransform {
    glm::vec4 posAndLayer; // xyz: world position, w: texture layer index
    glm::vec4 rotQuat;     // xyzw unit quaternion
};

struct MeshHandle {
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint ibo = 0;
    GLsizei indexCount = 0;
};

enum DisplayMode {
    DisplayFinalLit = 0,
    DisplayGBufPos = 1,
    DisplayGBufNorm = 2,
    DisplayGBufAmbient = 3,
    DisplayGBufDiffuse = 4,
    DisplayGBufSpecular = 5,
    DisplayHiZDepth = 6
};

inline constexpr int kInstancedMeshCount = 5;
inline constexpr int kFirstGrass = 2;
inline constexpr int kFirstBush = kFirstGrass + 4 + 3 + 6 + 1; // LOD 0, 1, 2 bins and LOD 3
inline constexpr int kInstancedDrawCmdCount = kFirstBush + 2;
inline constexpr int kCsmCascadeCount = 3;
inline constexpr int kCsmResolution = 2048;
inline constexpr int kBloomBlurPasses = 14; // 7 horizontal + 7 vertical

inline const glm::vec3 kMagicStonePos(25.92f, 18.27f, 11.75f);
inline const glm::vec3 kDirLightDir = glm::normalize(glm::vec3(0.4f, 0.5f, 0.8f));
inline constexpr float kCascadeSplits[kCsmCascadeCount + 1] = {1.0f, 50.0f, 200.0f, 500.0f};

struct OutdoorState {
    // UI & Feature Toggles
    int displayMode = DisplayFinalLit;
    bool enableNormalMap = true;
    bool enableFrustumCulling = true;
    bool enableHiZCulling = true;
    bool enableCSM = true;
    bool visualizeCSM = false;
    bool enableFireflies = true;
    bool enableBloom = true;
    float bloomStrength = 0.75f;
    int hizDisplayLevel = 0;
    bool hizLevelInitialized = false;

    // Shader Programs
    ShaderProgram* cullProg = nullptr;
    ShaderProgram* scatterProg = nullptr;
    ShaderProgram* csmCullProg = nullptr;
    ShaderProgram* depthProg = nullptr;
    ShaderProgram* hizMipProg = nullptr;
    ShaderProgram* gbufferProg = nullptr;
    ShaderProgram* instancedGbufferProg = nullptr;
    ShaderProgram* grassGbufferProg = nullptr;
    bool grassIsOpaque = false;
    ShaderProgram* lightingProg = nullptr;
    ShaderProgram* pointLightProg = nullptr;
    ShaderProgram* forwardProg = nullptr;
    ShaderProgram* bloomBlurProg = nullptr;
    ShaderProgram* compositeProg = nullptr;

    // Cached Uniform Locations
    struct {
        GLint totalInstances = -1;
        GLint meshStarts = -1;
        GLint playerView = -1;
        GLint playerProj = -1;
        GLint frustumPlanes = -1;
        GLint otherView = -1;
        GLint otherFocal = -1;
        GLint lodCameraPos = -1;
        GLint enableFrustum = -1;
        GLint enableHiZ = -1;
        GLint numHizLevels = -1;
        GLint hizSize = -1;
    } uCull;

    struct {
        GLint shadowStart = -1;
        GLint shadowCount = -1;
        GLint shadowOffsets = -1;
        GLint csmPlanes = -1;
    } uCsmCull;

    struct {
        GLint lightOrCamVP = 10;
    } uDepth;

    struct {
        GLint prevLevel = -1;
    } uHizMip;

    struct {
        GLint enableNormalMap = -1;
    } uGbuffer;

    struct {
        GLint pixelToWorld = -1;
        GLint cameraPos = -1;
        GLint playerViewMat = -1;
        GLint playerProjMat = -1;
        GLint lightVP = -1;
        GLint enableCSM = -1;
        GLint visualizeCSM = -1;
    } uLighting;

    struct {
        GLint viewProjMat = -1;
        GLint pixelToWorld = -1;
        GLint cameraPos = -1;
    } uPointLight;

    struct {
        GLint forwardMode = 10;
    } uForward;

    struct {
        GLint horizontal = -1;
        GLint splitX = -1;
    } uBloom;

    struct {
        GLint displayMode = -1;
        GLint enableBloom = -1;
        GLint bloomStrength = -1;
        GLint hizDisplayLevel = -1;
        GLint invPlayerProj = -1;
        GLint pixelToWorld = -1;
        GLint playerNormRect = -1;
    } uComposite;

    // Single-Object Meshes & Textures
    MeshHandle rockMesh;
    MeshHandle airplaneMesh;
    MeshHandle cubeMesh;
    MeshHandle sphereMesh;
    GLuint rockAlbedoTex = 0;
    GLuint rockNormalTex = 0;
    GLuint airplaneAlbedoTex = 0;
    GLuint screenVao = 0;

    // Merged Indirect Instanced Meshes (grassB, bush01, bush05, buildingV2, buildingV1)
    GLuint instancedVao = 0;
    GLuint occluderBuildingVao = 0;
    GLuint csmVao = 0;
    GLuint instancedVbo = 0;
    GLuint instancedIbo = 0;
    GLuint instancedTexArray = 0;

    // GPU Culling & Indirect Draw Buffers
    GLuint routingSSBO = 0;
    GLuint drawCmdSSBO = 0;
    GLuint resetCmdBO = 0;
    GLuint occluderBuildingCmdBO = 0;
    GLuint csmDrawCmdSSBO = 0;
    GLuint csmResetCmdBO = 0;
    GLuint cullSphereSSBO = 0;
    GLuint instanceTransformSSBO = 0;
    GLuint visibleInstancesSSBO = 0;
    GLuint csmVisibleInstancesSSBO = 0;
    GLuint visibleLightsSSBO = 0;

    DrawCommand baseDrawCommands[kInstancedDrawCmdCount]{};
    GLuint meshStarts[kInstancedMeshCount + 1]{};
    GLuint totalInstances = 0;
    GLuint shadowStart = 0;
    GLuint shadowCount = 0;
    GLuint shadowOffsets[5]{};
    int visibleFireflyCount = 0;
    std::vector<Framework::Light> visibleLightsScratch;
    GLuint savedPixelProcessIdHandle = 2;

    // Full-Window G-Buffer & Lighting FBOs
    int fullWidth = 0;
    int fullHeight = 0;
    GLuint gbufferFbo = 0;
    GLuint gLinearDepthTex = 0;
    GLuint gNormTex = 0;
    GLuint gMaterialTex = 0;
    GLuint gDepthTex = 0;

    GLuint lightingFbo = 0;
    GLuint lightingHdrTex = 0;
    GLuint lightingBrightTex = 0;

    int bloomWidth = 0;
    int bloomHeight = 0;
    GLuint bloomFbo[2] = {0, 0};
    GLuint bloomTex[2] = {0, 0};

    // Player-Viewport Hi-Z Pyramid
    int hizWidth = 0;
    int hizHeight = 0;
    int numHizLevels = 1;
    GLuint hizFbo = 0;
    GLuint hizDepthTex = 0;

    // Cascade Shadow Map
    GLuint csmFbo = 0;
    GLuint csmDepthArrayTex = 0;
    glm::mat4 lightVP[kCsmCascadeCount]{};
};
