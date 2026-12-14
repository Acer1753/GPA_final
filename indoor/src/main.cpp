// Indoor final project - Part A: scene setup, deferred shading (G-buffer), Blinn-Phong,
// normal mapping and bloom.
//
// Frame overview (see renderFrame):
//   0. shadowPasses   : directional shadow map + point light cube map         (Shadow.cpp)
//   1. geometryPass   : room + trice + emissive sphere + area light quad -> G-buffer
//   2. lightingPass   : Blinn-Phong + shadows + area light + toon -> HDR      (shaders/lighting.frag)
//   3. volumetric     : occlusion mask + radial scatter                        (Volumetric.cpp)
//   4. bloom          : bright pass + ping-pong Gaussian blur                  (Bloom.cpp)
//   5. compositePass  : HDR + bloom + volumetric -> LDR target                 (shaders/composite.frag)
//   6. nprEdgePass    : Sobel contour lines                                    (shaders/npr_edge.frag)
//   7. presentPass    : FXAA (or plain copy) -> screen                         (shaders/fxaa.frag)
//
// Where teammates plug in:
//   - Screen-space effects (SSAO, SSR): read the G-buffer textures (g_gbuffer.*)
//     and/or g_hdr.color, add a pass between lightingPass and compositePass.

#define _CRT_SECURE_NO_WARNINGS
#include <glad/glad.h>
#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>
#define GL_SILENCE_DEPRECATION
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "Bloom.h"
#include "Camera.h"
#include "GBuffer.h"
#include "GLUtil.h"
#include "Model.h"
#include "ScreenSpace.h"
#include "Shadow.h"
#include "Volumetric.h"

// ============================================================================
// Settings (all editable from ImGui)
// ============================================================================
enum DisplayMode {
    DISPLAY_FINAL = 0,
    DISPLAY_POSITION,
    DISPLAY_NORMAL,
    DISPLAY_AMBIENT,
    DISPLAY_DIFFUSE,
    DISPLAY_SPECULAR,
    DISPLAY_EMISSIVE,
    DISPLAY_BLOOM,
    DISPLAY_DIR_SHADOW_MAP,
    DISPLAY_VOL_OCCLUSION,
    DISPLAY_VOL_SCATTER,
    DISPLAY_SSAO,
    DISPLAY_SSR,
};
static const char* kDisplayModeNames[] = {
    "Final", "G-buffer: world position", "G-buffer: world normal", "G-buffer: ambient",
    "G-buffer: diffuse", "G-buffer: specular", "G-buffer: emissive", "Bloom (blurred)",
    "Directional shadow map", "Volumetric: occlusion", "Volumetric: scattering",
    "SSAO", "SSR: reflections only",
};
static const char* kEdgeModeNames[] = {"None", "Objects only (G-buffer)", "Final result (color)"};

struct Settings {
    int displayMode = DISPLAY_FINAL;
    glm::vec3 background{0.2f, 0.2f, 0.2f};

    // Blinn-Phong (spec values)
    bool dirLightEnabled = true;
    glm::vec3 dirLightPos{-2.845f, 2.028f, -1.293f};
    glm::vec3 dirLightTarget{0.542f, -0.141f, -0.422f};
    glm::vec3 Ia{0.1f};
    glm::vec3 Id{0.7f};
    glm::vec3 Is{0.2f};

    // Point light + emissive sphere (spec: bloom effect)
    bool pointLightEnabled = true;
    glm::vec3 pointLightPos{1.87659f, 0.4625f, 0.103928f};
    glm::vec3 pointLightColor{1.0f, 1.0f, 1.0f};
    glm::vec3 pointLightAtten{1.0f, 0.7f, 0.14f};
    float sphereRadius = 0.22f;
    float emissiveStrength = 4.0f;

    // Normal mapping (spec: trice)
    bool normalMapping = true;

    // Bloom
    bool bloomEnabled = true;

    bool dirShadowEnabled = true;
    float dirShadowRange = 5.0f;
    float dirShadowNear = 0.1f;
    float dirShadowFar = 10.0f;
    float dirShadowBias = 0.005f;
    float dirShadowNormalOffset = 0.01f;
    int dirShadowPCF = 2;

    bool pointShadowEnabled = true;
    float pointShadowNear = 0.22f;
    float pointShadowFar = 10.0f;
    float pointShadowBias = 0.03f;

    bool areaLightEnabled = true;
    glm::vec3 areaPos{1.0f, 0.5f, -0.5f};
    glm::vec3 areaRotation{90.0f, 0.0f, 0.0f};
    glm::vec2 areaSize{0.6f, 1.0f};
    glm::vec3 areaColor{0.8f, 0.6f, 0.0f};
    float areaIntensity = 3.0f;

    bool volumetricEnabled = true;
    bool volumetricFollowDirLight = true;
    glm::vec3 volumetricLightPos{-2.845f * 5.0f, 2.028f * 2.5f, -1.293f * 5.0f};

    bool ssaoEnabled = true;
    bool ssaoAllLights = false;
    bool ssrEnabled = true;

    bool nprEnabled = false;
    bool nprCelShading = true;
    int nprToonSteps = 3;
    int nprEdgeMode = 1;
    float nprEdgeThickness = 1.0f;
    float nprDepthThreshold = 0.1f;
    float nprNormalThreshold = 0.8f;
    float nprLumaThreshold = 0.3f;

    bool fxaaEnabled = true;
    bool fxaaShowEdges = false;
    float fxaaEdgeMin = 0.0312f;
    float fxaaEdgeMax = 0.125f;
    float fxaaSubpixel = 0.75f;

    // Output
    bool toneMapping = false;
    float exposure = 1.0f;
    bool gamma = false;

    // Camera
    float moveSpeed = 1.5f;   // metres per second
    float rotateSpeed = 0.004f; // radians per pixel
};

// ============================================================================
// Scene / renderer state
// ============================================================================
static Settings g;
static Camera g_camera;

static Model g_room;
static Model g_trice;
static Model g_sphere;
static Model g_quad;
static const glm::vec3 kTricePosition{2.05f, 0.628725f, -1.9f};
static const float kTriceScale = 0.001f;
static const int kShadowResolution = 1024;

static GBuffer g_gbuffer;
static ColorTarget g_hdr; // lit HDR scene (shares the G-buffer depth)
static Bloom g_bloom;
static DirShadowMap g_dirShadow;
static CubeShadowMap g_pointShadow;
static Volumetric g_volumetric;
static Ssao g_ssao;
static Ssr g_ssr;
static ColorTarget g_ldr[2];

static Program g_geometryProgram;
static Program g_lightingProgram;
static Program g_compositeProgram;
static Program g_shadowDirProgram;
static Program g_shadowCubeProgram;
static Program g_nprProgram;
static Program g_fxaaProgram;

static bool g_dirShadowDirty = true;
static bool g_pointShadowDirty = true;

static int g_width = 0, g_height = 0;

// ============================================================================
// Initialisation
// ============================================================================
static void locateProjectRoot(const char* argv0) {
    // Allow running the exe from build/Release etc.: walk up until assets/ is found.
    namespace fs = std::filesystem;
    if (fs::exists("assets/indoor_model"))
        return;
    fs::path folder = fs::absolute(argv0).parent_path();
    for (int i = 0; i < 4 && !folder.empty(); ++i, folder = folder.parent_path()) {
        if (fs::exists(folder / "assets/indoor_model")) {
            fs::current_path(folder);
            return;
        }
    }
}

static bool loadShaders() {
    bool ok = true;
    ok = g_geometryProgram.load("shaders/gbuffer.vert", "shaders/gbuffer.frag") && ok;
    ok = g_lightingProgram.load("shaders/fullscreen.vert", "shaders/lighting.frag") && ok;
    ok = g_compositeProgram.load("shaders/fullscreen.vert", "shaders/composite.frag") && ok;
    ok = g_bloom.init() && ok;
    ok = g_shadowDirProgram.load("shaders/shadow.vert", "shaders/shadow_dir.frag") && ok;
    ok = g_shadowCubeProgram.load("shaders/shadow.vert", "shaders/shadow_cube.frag") && ok;
    ok = g_nprProgram.load("shaders/fullscreen.vert", "shaders/npr_edge.frag") && ok;
    ok = g_fxaaProgram.load("shaders/fullscreen.vert", "shaders/fxaa.frag") && ok;
    ok = g_volumetric.init() && ok;
    ok = g_ssao.init() && ok;
    ok = g_ssr.init() && ok;
    g_dirShadowDirty = g_pointShadowDirty = true;
    return ok;
}

static bool initScene() {
    if (!loadShaders())
        return false;

    if (!g_room.load("assets/indoor_model/Grey_White_Room.obj"))
        return false;
    if (!g_trice.load("assets/indoor_model/trice.obj"))
        return false;
    g_trice.modelMatrix = glm::translate(glm::mat4(1.0f), kTricePosition) *
                          glm::scale(glm::mat4(1.0f), glm::vec3(kTriceScale));
    g_sphere = Model::makeSphere();
    g_quad = Model::makeQuad();
    g_dirShadow.init(kShadowResolution);
    g_pointShadow.init(kShadowResolution);
    return true;
}

static void resizeTargets(int w, int h) {
    if (w <= 0 || h <= 0 || (w == g_width && h == g_height))
        return;
    g_width = w;
    g_height = h;
    g_gbuffer.resize(w, h);
    g_hdr.resize(w, h, GL_RGBA16F, g_gbuffer.depth);
    g_bloom.resize(w, h);
    g_volumetric.resize(w, h, g_gbuffer.depth);
    g_ssao.resize(w, h);
    g_ssr.resize(w, h);
    g_ldr[0].resize(w, h, GL_RGBA8);
    g_ldr[1].resize(w, h, GL_RGBA8);
}

// ============================================================================
// Passes
// ============================================================================
static void bindMaterial(Program& p, const Material& m) {
    p.set("uKa", m.Ka);
    p.set("uKd", m.Kd);
    p.set("uKs", m.Ks);
    p.set("uNs", m.Ns);
    p.set("uEmissive", glm::vec3(0.0f));
    p.set("uHasDiffuseMap", m.diffuseMap != 0);
    p.set("uAlphaCutout", m.alphaCutout);
    p.setTexture("uDiffuseMap", 0, m.diffuseMap);
    p.set("uHasNormalMap", m.normalMap != 0);
    p.setTexture("uNormalMap", 1, m.normalMap);
}

static void drawModel(Program& p, const Model& model) {
    p.set("uModel", model.modelMatrix);
    p.set("uNormalMatrix", glm::transpose(glm::inverse(glm::mat3(model.modelMatrix))));
    model.draw([&](const Material& m) { bindMaterial(p, m); });
}

template <class T> static bool changed(T& last, const T& now) {
    if (last == now)
        return false;
    last = now;
    return true;
}

static void drawCasters(Program& p) {
    for (const Model* model : {&g_room, &g_trice}) {
        p.set("uModel", model->modelMatrix);
        model->draw([&](const Material& m) {
            p.set("uAlphaCutout", m.alphaCutout && m.diffuseMap != 0);
            p.setTexture("uDiffuseMap", 0, m.diffuseMap);
        });
    }
}

static glm::mat4 dirLightMatrix() {
    return DirShadowMap::lightMatrix(g.dirLightPos, g.dirLightTarget, g.dirShadowRange,
                                     g.dirShadowNear, g.dirShadowFar);
}

static void shadowPasses() {
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);

    static glm::mat4 lastDir(0.0f);
    if (g.dirLightEnabled && g.dirShadowEnabled) {
        const glm::mat4 lightMatrix = dirLightMatrix();
        if (changed(lastDir, lightMatrix) || g_dirShadowDirty) {
            g_dirShadow.begin();
            Program& p = g_shadowDirProgram;
            p.use();
            p.set("uViewProj", lightMatrix);
            drawCasters(p);
            g_dirShadow.end();
            g_dirShadowDirty = false;
        }
    }

    static glm::vec3 lastPointPos(0.0f);
    static glm::vec2 lastPointRange(0.0f);
    if (g.pointLightEnabled && g.pointShadowEnabled) {
        const bool moved = changed(lastPointPos, g.pointLightPos);
        const bool resized = changed(lastPointRange, glm::vec2(g.pointShadowNear, g.pointShadowFar));
        if (moved || resized || g_pointShadowDirty) {
            Program& p = g_shadowCubeProgram;
            p.use();
            p.set("uLightPos", g.pointLightPos);
            p.set("uFar", g.pointShadowFar);
            for (int face = 0; face < 6; face++) {
                g_pointShadow.beginFace(face);
                p.set("uViewProj", CubeShadowMap::faceMatrix(face, g.pointLightPos,
                                                             g.pointShadowNear, g.pointShadowFar));
                drawCasters(p);
            }
            g_pointShadow.end();
            g_pointShadowDirty = false;
        }
    }
}

struct AreaFrame {
    glm::vec3 right, up, normal;
    glm::mat4 model;
};

static AreaFrame areaFrame() {
    const glm::vec3 r = glm::radians(g.areaRotation);
    const glm::mat4 rot = glm::rotate(glm::mat4(1.0f), r.x, glm::vec3(0, 1, 0)) *
                          glm::rotate(glm::mat4(1.0f), r.y, glm::vec3(1, 0, 0)) *
                          glm::rotate(glm::mat4(1.0f), r.z, glm::vec3(0, 0, 1));
    AreaFrame f;
    f.right = glm::normalize(glm::vec3(rot * glm::vec4(1, 0, 0, 0)));
    f.up = glm::normalize(glm::vec3(rot * glm::vec4(0, 1, 0, 0)));
    f.normal = glm::normalize(glm::vec3(rot * glm::vec4(0, 0, 1, 0)));
    f.model = glm::translate(glm::mat4(1.0f), g.areaPos) * rot *
              glm::scale(glm::mat4(1.0f), glm::vec3(g.areaSize, 1.0f));
    return f;
}

static void geometryPass(const glm::mat4& view, const glm::mat4& proj) {
    g_gbuffer.bindForWriting();
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE); // leaves and some room meshes are single sided
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    Program& p = g_geometryProgram;
    p.use();
    p.set("uView", view);
    p.set("uProj", proj);
    p.set("uNormalMappingEnabled", g.normalMapping);
    p.set("uEmissiveFrontOnly", false);

    drawModel(p, g_room);
    drawModel(p, g_trice);

    // Emissive sphere at the point light position (radius 0.22 in the spec).
    if (g.pointLightEnabled) {
        g_sphere.modelMatrix = glm::translate(glm::mat4(1.0f), g.pointLightPos) *
                               glm::scale(glm::mat4(1.0f), glm::vec3(g.sphereRadius));
        p.set("uModel", g_sphere.modelMatrix);
        p.set("uNormalMatrix", glm::mat3(1.0f));
        g_sphere.draw([&](const Material&) {
            p.set("uKa", glm::vec3(0.0f));
            p.set("uKd", glm::vec3(0.0f));
            p.set("uKs", glm::vec3(0.0f));
            p.set("uNs", 1.0f);
            p.set("uEmissive", g.pointLightColor * g.emissiveStrength);
            p.set("uHasDiffuseMap", false);
            p.set("uAlphaCutout", false);
            p.set("uHasNormalMap", false);
        });
    }

    if (g.areaLightEnabled) {
        const AreaFrame f = areaFrame();
        p.set("uModel", f.model);
        p.set("uNormalMatrix", glm::transpose(glm::inverse(glm::mat3(f.model))));
        p.set("uEmissiveFrontOnly", true);
        g_quad.draw([&](const Material&) {
            p.set("uKa", glm::vec3(0.0f));
            p.set("uKd", glm::vec3(0.05f));
            p.set("uKs", glm::vec3(0.0f));
            p.set("uNs", 1.0f);
            p.set("uEmissive", g.areaColor * g.areaIntensity);
            p.set("uHasDiffuseMap", false);
            p.set("uAlphaCutout", false);
            p.set("uHasNormalMap", false);
        });
        p.set("uEmissiveFrontOnly", false);
    }
}

static void bindGBuffer(Program& p) {
    p.setTexture("gPosition", 0, g_gbuffer.position);
    p.setTexture("gNormal", 1, g_gbuffer.normal);
    p.setTexture("gAmbient", 2, g_gbuffer.ambient);
    p.setTexture("gDiffuse", 3, g_gbuffer.diffuse);
    p.setTexture("gSpecular", 4, g_gbuffer.specular);
    p.setTexture("gEmissive", 5, g_gbuffer.emissive);
}

static void lightingPass(GLuint ssaoTexture) {
    g_hdr.bind();
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);

    Program& p = g_lightingProgram;
    p.use();
    bindGBuffer(p); // texture units 0-5; use 6+ for shadow maps etc.
    p.set("uCameraPos", g_camera.eye);
    p.set("uBackground", g.background);

    p.set("uDirLightEnabled", g.dirLightEnabled);
    p.set("uDirLightPos", g.dirLightPos);
    p.set("uDirLightTarget", g.dirLightTarget);
    p.set("uIa", g.Ia);
    p.set("uId", g.Id);
    p.set("uIs", g.Is);

    p.set("uPointLightEnabled", g.pointLightEnabled);
    p.set("uPointLightPos", g.pointLightPos);
    p.set("uPointLightColor", g.pointLightColor);
    p.set("uPointLightAtten", g.pointLightAtten);

    p.set("uDirShadowEnabled", g.dirShadowEnabled);
    p.setTexture("uDirShadowMap", 6, g_dirShadow.depth);
    p.set("uLightSpaceMatrix", dirLightMatrix());
    p.set("uDirShadowBias", g.dirShadowBias);
    p.set("uDirShadowNormalOffset", g.dirShadowNormalOffset);
    p.set("uDirShadowPCF", g.dirShadowPCF);

    p.set("uPointShadowEnabled", g.pointShadowEnabled);
    p.setTexture("uPointShadowMap", 7, g_pointShadow.cube, GL_TEXTURE_CUBE_MAP);
    p.set("uPointShadowFar", g.pointShadowFar);
    p.set("uPointShadowBias", g.pointShadowBias);

    const AreaFrame area = areaFrame();
    p.set("uAreaLightEnabled", g.areaLightEnabled);
    p.set("uAreaCenter", g.areaPos);
    p.set("uAreaRight", area.right);
    p.set("uAreaUp", area.up);
    p.set("uAreaNormal", area.normal);
    p.set("uAreaHalfSize", g.areaSize * 0.5f);
    p.set("uAreaColor", g.areaColor * g.areaIntensity);

    p.set("uToonShading", g.nprEnabled && g.nprCelShading);
    p.set("uToonSteps", g.nprToonSteps);

    p.set("uSsaoEnabled", g.ssaoEnabled && ssaoTexture != 0);
    p.set("uSsaoAllLights", g.ssaoEnabled && ssaoTexture != 0 && g.ssaoAllLights);
    p.setTexture("uSsao", 8, ssaoTexture);

    glutil::drawFullscreenTriangle();
    glActiveTexture(GL_TEXTURE7);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    glActiveTexture(GL_TEXTURE0);

    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}

static GLuint volumetricPass(const glm::mat4& view, const glm::mat4& proj) {
    if (g.volumetricFollowDirLight)
        g.volumetricLightPos = g.dirLightPos * glm::vec3(5.0f, 2.5f, 5.0f);
    return g_volumetric.apply(g_gbuffer.position, g_sphere, g.volumetricLightPos, g_camera.eye, view,
                              proj);
}

static void compositePass(GLuint sceneTexture, GLuint bloomTexture, GLuint volumetricTexture,
                          GLuint ssaoTexture) {
    g_ldr[0].bind();
    glDisable(GL_DEPTH_TEST);

    GLuint debugTexture = 0;
    if (g.displayMode == DISPLAY_SSAO)
        debugTexture = ssaoTexture;
    else if (g.displayMode == DISPLAY_SSR)
        debugTexture = sceneTexture;
    if (g.displayMode == DISPLAY_DIR_SHADOW_MAP)
        debugTexture = g_dirShadow.depth;
    else if (g.displayMode == DISPLAY_VOL_OCCLUSION)
        debugTexture = g_volumetric.occlusion.color;
    else if (g.displayMode == DISPLAY_VOL_SCATTER)
        debugTexture = volumetricTexture;

    Program& p = g_compositeProgram;
    p.use();
    p.set("uDisplayMode", g.displayMode);
    bindGBuffer(p);
    p.setTexture("uScene", 6, sceneTexture);
    p.setTexture("uBloom", 7, bloomTexture);
    p.setTexture("uVolumetric", 8, volumetricTexture);
    p.setTexture("uDebug", 9, debugTexture);
    p.set("uBloomEnabled", g.bloomEnabled);
    p.set("uBloomStrength", g_bloom.strength);
    p.set("uVolumetricEnabled", g.volumetricEnabled && volumetricTexture != 0);
    p.set("uVolumetricWeight", g_volumetric.sampleWeight);
    p.set("uToneMapping", g.toneMapping);
    p.set("uExposure", g.exposure);
    p.set("uGamma", g.gamma);
    glutil::drawFullscreenTriangle();
}

static GLuint nprEdgePass(GLuint input) {
    if (!g.nprEnabled || g.nprEdgeMode == 0 || g.displayMode != DISPLAY_FINAL)
        return input;
    g_ldr[1].bind();
    Program& p = g_nprProgram;
    p.use();
    p.setTexture("uImage", 0, input);
    p.setTexture("gPosition", 1, g_gbuffer.position);
    p.setTexture("gNormal", 2, g_gbuffer.normal);
    p.set("uCameraPos", g_camera.eye);
    p.set("uMode", g.nprEdgeMode);
    p.set("uThickness", g.nprEdgeThickness);
    p.set("uDepthThreshold", g.nprDepthThreshold);
    p.set("uNormalThreshold", g.nprNormalThreshold);
    p.set("uLumaThreshold", g.nprLumaThreshold);
    p.set("uEdgeColor", glm::vec3(0.0f));
    glutil::drawFullscreenTriangle();
    return g_ldr[1].color;
}

static void presentPass(GLuint input, int screenW, int screenH) {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, screenW, screenH);
    Program& p = g_fxaaProgram;
    p.use();
    p.setTexture("uImage", 0, input);
    p.set("uEnabled", g.fxaaEnabled);
    p.set("uShowEdges", g.fxaaShowEdges);
    p.set("uEdgeThresholdMin", g.fxaaEdgeMin);
    p.set("uEdgeThresholdMax", g.fxaaEdgeMax);
    p.set("uSubpixelQuality", g.fxaaSubpixel);
    glutil::drawFullscreenTriangle();
    glEnable(GL_DEPTH_TEST);
}

static void renderFrame(int w, int h) {
    resizeTargets(w, h);
    if (g_width <= 0 || g_height <= 0)
        return;

    const glm::mat4 view = g_camera.view();
    const glm::mat4 proj = g_camera.projection((float)w / (float)h);

    shadowPasses();
    geometryPass(view, proj);

    GLuint ssaoTexture = 0;
    if (g.ssaoEnabled || g.displayMode == DISPLAY_SSAO)
        ssaoTexture = g_ssao.apply(g_gbuffer, view, proj);
    lightingPass(ssaoTexture);

    GLuint sceneTexture = g_hdr.color;
    if (g.ssrEnabled || g.displayMode == DISPLAY_SSR) {
        g_ssr.reflectionOnly = g.displayMode == DISPLAY_SSR;
        sceneTexture = g_ssr.apply(g_gbuffer, g_hdr.color, view, proj);
    }

    GLuint volumetricTexture = 0;
    if (g.volumetricEnabled || g.displayMode == DISPLAY_VOL_OCCLUSION ||
        g.displayMode == DISPLAY_VOL_SCATTER)
        volumetricTexture = volumetricPass(view, proj);

    GLuint bloomTexture = 0;
    if (g.bloomEnabled || g.displayMode == DISPLAY_BLOOM)
        bloomTexture = g_bloom.apply(sceneTexture);
    compositePass(sceneTexture, bloomTexture, volumetricTexture, ssaoTexture);
    presentPass(nprEdgePass(g_ldr[0].color), w, h);
}

// ============================================================================
// Input
// ============================================================================
static void processInput(GLFWwindow* window, float dt) {
    ImGuiIO& io = ImGui::GetIO();

    static double lastX = 0, lastY = 0;
    static bool dragging = false;
    double x, y;
    glfwGetCursorPos(window, &x, &y);
    const bool mouseDown = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS ||
                           glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
    if (mouseDown && (dragging || !io.WantCaptureMouse)) {
        if (dragging) {
            g_camera.rotate(-(float)(x - lastX) * g.rotateSpeed, -(float)(y - lastY) * g.rotateSpeed);
        }
        dragging = true;
    } else {
        dragging = false;
    }
    lastX = x;
    lastY = y;

    if (io.WantCaptureKeyboard)
        return;
    float speed = g.moveSpeed * dt;
    if (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS)
        speed *= 3.0f;
    glm::vec3 d(0.0f);
    if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) d.z += speed;
    if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) d.z -= speed;
    if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) d.x += speed;
    if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) d.x -= speed;
    if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS) d.y += speed;
    if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS) d.y -= speed;
    if (d != glm::vec3(0.0f))
        g_camera.move(d);
}

// ============================================================================
// GUI
// ============================================================================
static void on_gui() {
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(10, 10), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(380, 0), ImGuiCond_FirstUseEver);
    ImGui::Begin("Indoor Renderer");
    ImGui::Text("%.2f ms/frame (%.1f FPS)", 1000.0f / io.Framerate, io.Framerate);

    if (ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::DragFloat3("Eye", &g_camera.eye.x, 0.01f);
        ImGui::DragFloat3("Center", &g_camera.center.x, 0.01f);
        if (ImGui::Button("Reset camera"))
            g_camera.reset();
        ImGui::SameLine();
        ImGui::SliderFloat("Speed", &g.moveSpeed, 0.1f, 5.0f);
        ImGui::TextDisabled("Drag mouse: rotate | WASD: move | Q/E: down/up | Shift: fast");
    }

    if (ImGui::CollapsingHeader("Display / G-buffer", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Combo("Show", &g.displayMode, kDisplayModeNames, IM_ARRAYSIZE(kDisplayModeNames));
        ImGui::Checkbox("Tone mapping", &g.toneMapping);
        if (g.toneMapping) {
            ImGui::SameLine();
            ImGui::SliderFloat("Exposure", &g.exposure, 0.1f, 5.0f);
        }
        ImGui::Checkbox("Gamma correction", &g.gamma);
    }

    if (ImGui::CollapsingHeader("Blinn-Phong", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox("Directional light", &g.dirLightEnabled);
        ImGui::DragFloat3("Light position", &g.dirLightPos.x, 0.01f);
        ImGui::DragFloat3("Light look-at", &g.dirLightTarget.x, 0.01f);
        ImGui::ColorEdit3("Ia (ambient)", &g.Ia.x);
        ImGui::ColorEdit3("Id (diffuse)", &g.Id.x);
        ImGui::ColorEdit3("Is (specular)", &g.Is.x);
        ImGui::Checkbox("Normal mapping (trice)", &g.normalMapping);
    }

    if (ImGui::CollapsingHeader("Point light + Bloom", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox("Point light", &g.pointLightEnabled);
        ImGui::DragFloat3("Point position", &g.pointLightPos.x, 0.01f);
        ImGui::ColorEdit3("Point color", &g.pointLightColor.x);
        ImGui::DragFloat3("Attenuation (c,l,q)", &g.pointLightAtten.x, 0.01f, 0.0f, 10.0f);
        ImGui::SliderFloat("Emissive strength", &g.emissiveStrength, 0.0f, 20.0f);
        ImGui::Separator();
        ImGui::Checkbox("Bloom", &g.bloomEnabled);
        ImGui::SliderFloat("Threshold", &g_bloom.threshold, 0.1f, 5.0f);
        ImGui::SliderInt("Blur iterations", &g_bloom.iterations, 1, 20);
        ImGui::SliderFloat("Bloom strength", &g_bloom.strength, 0.0f, 3.0f);
    }

    if (ImGui::CollapsingHeader("SSAO")) {
        ImGui::Checkbox("Enable##ssao", &g.ssaoEnabled);
        ImGui::Checkbox("Apply to all lights", &g.ssaoAllLights);
        ImGui::SliderInt("Kernel size", &g_ssao.kernelSize, 1, 64);
        ImGui::SliderFloat("Radius##ssao", &g_ssao.radius, 0.01f, 2.0f);
        ImGui::SliderFloat("Bias##ssao", &g_ssao.bias, 0.0f, 0.2f, "%.3f");
        ImGui::SliderFloat("Power##ssao", &g_ssao.power, 0.5f, 4.0f);
    }

    if (ImGui::CollapsingHeader("Screen space reflection")) {
        ImGui::Checkbox("Enable##ssr", &g.ssrEnabled);
        ImGui::Checkbox("Horizontal surfaces only", &g_ssr.horizontalOnly);
        ImGui::SliderFloat("Strength##ssr", &g_ssr.strength, 0.0f, 1.0f);
        ImGui::SliderFloat("Max distance", &g_ssr.maxDistance, 0.5f, 10.0f);
        ImGui::SliderInt("Steps##ssr", &g_ssr.steps, 8, 256);
        ImGui::SliderInt("Refine steps", &g_ssr.refineSteps, 0, 16);
        ImGui::SliderFloat("Thickness", &g_ssr.thickness, 0.01f, 1.0f);
    }

    if (ImGui::CollapsingHeader("Directional light shadow")) {
        ImGui::Checkbox("Enable##dirshadow", &g.dirShadowEnabled);
        ImGui::DragFloat3("Light position##dirshadow", &g.dirLightPos.x, 0.01f);
        ImGui::DragFloat3("Light look-at##dirshadow", &g.dirLightTarget.x, 0.01f);
        ImGui::SliderFloat("Range", &g.dirShadowRange, 1.0f, 10.0f);
        ImGui::SliderFloat("Near##dir", &g.dirShadowNear, 0.01f, 2.0f);
        ImGui::SliderFloat("Far##dir", &g.dirShadowFar, 2.0f, 30.0f);
        ImGui::SliderFloat("Bias##dir", &g.dirShadowBias, 0.0f, 0.05f, "%.4f");
        ImGui::SliderFloat("Normal offset", &g.dirShadowNormalOffset, 0.0f, 0.05f, "%.4f");
        ImGui::SliderInt("PCF radius", &g.dirShadowPCF, 0, 4);
    }

    if (ImGui::CollapsingHeader("Point light shadow")) {
        ImGui::Checkbox("Enable##pointshadow", &g.pointShadowEnabled);
        ImGui::DragFloat3("Point position##pointshadow", &g.pointLightPos.x, 0.01f);
        ImGui::SliderFloat("Near##point", &g.pointShadowNear, 0.01f, 1.0f);
        ImGui::SliderFloat("Far##point", &g.pointShadowFar, 1.0f, 30.0f);
        ImGui::SliderFloat("Bias##point", &g.pointShadowBias, 0.0f, 0.2f, "%.3f");
    }

    if (ImGui::CollapsingHeader("Area light")) {
        ImGui::Checkbox("Enable##area", &g.areaLightEnabled);
        ImGui::DragFloat3("Position##area", &g.areaPos.x, 0.01f);
        ImGui::DragFloat3("Yaw / pitch / roll", &g.areaRotation.x, 0.5f, -360.0f, 360.0f);
        ImGui::DragFloat2("Size (w, h)", &g.areaSize.x, 0.01f, 0.01f, 5.0f);
        ImGui::ColorEdit3("Color##area", &g.areaColor.x);
        ImGui::SliderFloat("Intensity##area", &g.areaIntensity, 0.0f, 20.0f);
    }

    if (ImGui::CollapsingHeader("Volumetric light")) {
        ImGui::Checkbox("Enable##vol", &g.volumetricEnabled);
        ImGui::Checkbox("Follow directional light (x5, x2.5, x5)", &g.volumetricFollowDirLight);
        ImGui::BeginDisabled(g.volumetricFollowDirLight);
        ImGui::DragFloat3("Light position##vol", &g.volumetricLightPos.x, 0.05f);
        ImGui::EndDisabled();
        ImGui::SliderFloat("Sphere radius", &g_volumetric.sphereRadius, 0.1f, 5.0f);
        ImGui::SliderInt("Samples", &g_volumetric.samples, 1, 256);
        ImGui::SliderFloat("Exposure##vol", &g_volumetric.exposure, 0.0f, 1.0f, "%.4f");
        ImGui::SliderFloat("Decay", &g_volumetric.decay, 0.8f, 1.0f, "%.5f");
        ImGui::SliderFloat("Weight", &g_volumetric.weight, 0.0f, 2.0f, "%.5f");
        ImGui::SliderFloat("Density", &g_volumetric.density, 0.0f, 2.0f, "%.4f");
        ImGui::SliderFloat("Sample weight", &g_volumetric.sampleWeight, 0.0f, 2.0f);
        ImGui::ColorEdit3("Background##vol", &g_volumetric.background.x);
    }

    if (ImGui::CollapsingHeader("NPR")) {
        ImGui::Checkbox("Enable##npr", &g.nprEnabled);
        ImGui::Checkbox("Cel (step) shading", &g.nprCelShading);
        ImGui::SliderInt("Steps", &g.nprToonSteps, 1, 8);
        ImGui::Combo("Edges", &g.nprEdgeMode, kEdgeModeNames, IM_ARRAYSIZE(kEdgeModeNames));
        ImGui::SliderFloat("Line thickness", &g.nprEdgeThickness, 0.5f, 3.0f);
        ImGui::SliderFloat("Depth threshold", &g.nprDepthThreshold, 0.01f, 1.0f);
        ImGui::SliderFloat("Normal threshold", &g.nprNormalThreshold, 0.1f, 3.0f);
        ImGui::SliderFloat("Color threshold", &g.nprLumaThreshold, 0.05f, 2.0f);
    }

    if (ImGui::CollapsingHeader("FXAA")) {
        ImGui::Checkbox("Enable##fxaa", &g.fxaaEnabled);
        ImGui::Checkbox("Highlight processed edges", &g.fxaaShowEdges);
        ImGui::SliderFloat("Edge threshold min", &g.fxaaEdgeMin, 0.0f, 0.1f, "%.4f");
        ImGui::SliderFloat("Edge threshold max", &g.fxaaEdgeMax, 0.03f, 0.5f, "%.4f");
        ImGui::SliderFloat("Subpixel quality", &g.fxaaSubpixel, 0.0f, 1.0f);
    }

    if (ImGui::Button("Reload shaders"))
        loadShaders();
    ImGui::End();
}

// ============================================================================
// Command line screenshot (handy for the report):
//   main.exe --capture shot.ppm [--mode N] [--no-normal-map] [--no-bloom] [--frames K]
//            [--eye x,y,z] [--center x,y,z] [--no-fxaa] [--npr] [--edge-mode 1|2]
//            [--no-volumetric] [--no-area-light] [--no-shadows]
// Renders K frames (default 5), saves the window as a binary PPM and exits.
// ============================================================================
struct CaptureOptions {
    std::string path;
    int frames = 5;
};

static void saveScreenshotPPM(const std::string& path, int w, int h) {
    std::vector<unsigned char> pixels((size_t)w * h * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) {
        std::cerr << "cannot write " << path << "\n";
        return;
    }
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = h - 1; y >= 0; y--)
        fwrite(&pixels[(size_t)y * w * 3], 1, (size_t)w * 3, f);
    fclose(f);
    std::cout << "saved " << path << "\n";
}

static CaptureOptions parseArgs(int argc, char** argv) {
    CaptureOptions c;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--capture" && i + 1 < argc) c.path = argv[++i];
        else if (a == "--frames" && i + 1 < argc) c.frames = std::atoi(argv[++i]);
        else if (a == "--mode" && i + 1 < argc) g.displayMode = std::atoi(argv[++i]);
        else if (a == "--no-normal-map") g.normalMapping = false;
        else if (a == "--no-bloom") g.bloomEnabled = false;
        else if (a == "--no-fxaa") g.fxaaEnabled = false;
        else if (a == "--npr") g.nprEnabled = true;
        else if (a == "--edge-mode" && i + 1 < argc) g.nprEdgeMode = std::atoi(argv[++i]);
        else if (a == "--no-volumetric") g.volumetricEnabled = false;
        else if (a == "--no-ssao") g.ssaoEnabled = false;
        else if (a == "--no-ssr") g.ssrEnabled = false;
        else if (a == "--no-area-light") g.areaLightEnabled = false;
        else if (a == "--no-shadows") g.dirShadowEnabled = g.pointShadowEnabled = false;
        else if ((a == "--eye" || a == "--center") && i + 1 < argc) {
            glm::vec3 v;
            if (sscanf(argv[++i], "%f,%f,%f", &v.x, &v.y, &v.z) == 3)
                (a == "--eye" ? g_camera.eye : g_camera.center) = v;
        }
    }
    return c;
}

// ============================================================================
// Main
// ============================================================================
static void glfw_error_callback(int error, const char* description) {
    fprintf(stderr, "GLFW Error %d: %s\n", error, description);
}

int main(int argc, char** argv) {
    locateProjectRoot(argc > 0 ? argv[0] : "");
    const CaptureOptions capture = parseArgs(argc, argv);

    glfwSetErrorCallback(glfw_error_callback);
    if (!glfwInit())
        return 1;

    const char* glsl_version = "#version 410";
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);

    float main_scale = ImGui_ImplGlfw_GetContentScaleForMonitor(glfwGetPrimaryMonitor());
    GLFWwindow* window = glfwCreateWindow((int)(1280 * main_scale), (int)(800 * main_scale),
                                          "Indoor Final Project", nullptr, nullptr);
    if (window == nullptr)
        return 1;
    glfwMakeContextCurrent(window);
    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
        std::cerr << "Failed to initialize GLAD\n";
        return -1;
    }
    glfwSwapInterval(1); // vsync

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    (void)io;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.ScaleAllSizes(main_scale);
    style.FontScaleDpi = main_scale;
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init(glsl_version);

    if (!initScene()) {
        std::cerr << "Scene initialisation failed (check that shaders/ and assets/ are next to the exe)\n";
        glfwTerminate();
        return 1;
    }

    double lastTime = glfwGetTime();
    int frameIndex = 0;
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        if (glfwGetWindowAttrib(window, GLFW_ICONIFIED) != 0) {
            ImGui_ImplGlfw_Sleep(10);
            continue;
        }
        const double now = glfwGetTime();
        const float dt = (float)(now - lastTime);
        lastTime = now;

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        processInput(window, dt);
        on_gui();

        int display_w, display_h;
        glfwGetFramebufferSize(window, &display_w, &display_h);
        renderFrame(display_w, display_h);

        ImGui::Render();
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, display_w, display_h);
        if (capture.path.empty())
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (!capture.path.empty() && ++frameIndex >= capture.frames) {
            glutil::checkError("frame");
            saveScreenshotPPM(capture.path, display_w, display_h);
            glfwSetWindowShouldClose(window, GLFW_TRUE);
        }
        glfwSwapBuffers(window);
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
