#define GLM_ENABLE_EXPERIMENTAL
// Student-owned renderer hooks: implement the outdoor specification here.
//
// Part A: deferred shading (G-buffer), Blinn-Phong, normal mapping (magic stone), bloom,
//         airplane / magic stone / firefly cubes, G-buffer display and teleport UI.
//
// Frame overview (outdoorRender):
//   1. geometry pass  - for each viewport: terrain, airplane, magic stone, firefly cubes
//                       TODO(C): instanced foliage + buildings (GPU-driven) go in drawSceneGeometry()
//   2. lighting pass  - for each viewport: shaders/deferred/lighting.frag
//                       TODO: cascade shadow map + firefly point lights plug into that shader
//   3. composite      - bloom + final HDR into Framework::outputFbo (framework tone maps it)
//   4. forward pass   - player frustum lines in the god view (not shaded, per spec)

#include "SceneRenderer.h"
#include "MyCameraManager.h"
#include "terrain/MyTerrain.h"
#include "ViewFrustumSceneObject.h"
#include "framework/Framework.h"

#include "deferred/DeferredPipeline.h"

#include <imgui.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <string>
#include <vector>

extern ShaderProgram* defaultShaderProgram;

namespace {
    DeferredPipeline g_pipeline;

    Model g_airplane;
    Model g_magicStone;
    Model g_fireflyCube;

    const glm::vec3 kMagicStonePosition(25.92f, 18.27f, 11.75f);

    bool g_fireflies = true;
    float g_fireflyEmissive = 8.0f; // emissive strength of the cubes (drives the bloom)

    const char* kDisplayNames[] = {
        "Final",          "G-buffer: world position", "G-buffer: world normal",
        "G-buffer: ambient", "G-buffer: diffuse",      "G-buffer: specular",
        "G-buffer: emissive", "Bloom (blurred)",
    };

    // Same values for every material of a model (the outdoor .obj files have no .mtl).
    void setMaterial(Model& model, const std::string& diffusePath, const std::string& normalPath,
                     const glm::vec3& Ks, float Ns) {
        bool cutout = false;
        GLuint diffuse = diffusePath.empty() ? 0 : glutil::loadTexture(diffusePath, &cutout);
        GLuint normal = normalPath.empty() ? 0 : glutil::loadTexture(normalPath);
        for (Material& m : model.materials) {
            m.Kd = glm::vec3(1.0f);
            m.Ks = Ks;
            m.Ns = Ns;
            m.diffuseMap = diffuse;
            m.normalMap = normal;
            m.alphaCutout = cutout;
        }
    }

    ViewParams makeView(const glm::ivec4& vp, const glm::mat4& view, const glm::mat4& proj) {
        ViewParams v;
        v.viewport = vp;
        v.view = view;
        v.proj = proj;
        v.eye = glm::vec3(glm::inverse(view)[3]);
        return v;
    }

    void drawSceneGeometry(MyTerrain* terrain, INANOA::MyCameraManager* cameras,
                           const ViewParams& v, const std::vector<int>& visibleFireflies) {
        g_pipeline.setView(v);
        g_pipeline.drawTerrain(terrain->sceneObject(), v);

        // spec table: airplane / magic stone use Ks = (1,1,1), Ns = 32
        g_pipeline.drawModel(g_airplane, cameras->airplaneModelMatrix(), v);
        g_pipeline.drawModel(g_magicStone, glm::translate(glm::mat4(1.0f), kMagicStonePosition), v);

        // Firefly cubes (emissive, so they bloom). Only fireflies whose light volume touches the
        // player frustum are drawn (Framework::visibleFireflies).
        if (g_fireflies) {
            for (int id : visibleFireflies) {
                const Framework::Light& l = Framework::frame.lights[id];
                g_pipeline.drawModel(g_fireflyCube, l.model, v,
                                     glm::vec3(l.colorIntensity) * g_fireflyEmissive);
            }
        }

        // TODO(C): GPU-driven foliage / buildings: draw them here with a shader that writes the
        //          same 6 G-buffer outputs as shaders/deferred/gbuffer_mesh.frag.
    }

    void drawShadowCasters(MyTerrain* terrain, INANOA::MyCameraManager* cameras) {
        DirectionalShadow& sh = g_pipeline.shadow;
        sh.drawTerrain(terrain->sceneObject());
        sh.drawModel(g_airplane, cameras->airplaneModelMatrix());
        sh.drawModel(g_magicStone, glm::translate(glm::mat4(1.0f), kMagicStonePosition));
    }

    void drawFrustumForward(ViewFrustumSceneObject* frustum, const ViewParams& v) {
        defaultShaderProgram->useProgram();
        SceneManager* sm = SceneManager::Instance();
        glViewport(v.viewport.x, v.viewport.y, v.viewport.z, v.viewport.w);
        glUniformMatrix4fv(sm->m_projMatHandle, 1, false, glm::value_ptr(v.proj));
        glUniformMatrix4fv(sm->m_viewMatHandle, 1, false, glm::value_ptr(v.view));
        glUniform1i(sm->m_vs_vertexProcessIdHandle, sm->m_vs_commonProcess);
        frustum->sceneObject()->update();
        glBindVertexArray(0);
    }
}

bool outdoorInitialize(GLuint) {
    if (!g_pipeline.init())
        return false;

    if (!g_airplane.load("assets/outdoor/airplane.obj") ||
        !g_magicStone.load("assets/outdoor/MagicRock/magicRock.obj") ||
        !g_fireflyCube.load("assets/outdoor/cube.obj"))
        return false;

    setMaterial(g_airplane, "assets/outdoor/Airplane_smooth_DefaultMaterial_BaseMap.jpg", "",
                glm::vec3(1.0f), 32.0f);
    setMaterial(g_magicStone, "assets/outdoor/MagicRock/StylMagicRocks_AlbedoTransparency.png",
                "assets/outdoor/MagicRock/StylMagicRocks_NormalOpenGL.png", glm::vec3(1.0f), 32.0f);
    for (Material& m : g_fireflyCube.materials) {
        m.Kd = glm::vec3(0.0f);
        m.Ks = glm::vec3(0.0f);
        m.Ns = 1.0f;
    }
    return true;
}

void outdoorGui(INANOA::MyCameraManager* cameras) {
    DeferredSettings& s = g_pipeline.settings;

    ImGui::Separator();
    ImGui::Text("Teleport:");
    for (int i = 0; i < 3; i++) {
        ImGui::SameLine();
        if (ImGui::Button(("  " + std::to_string(i) + "  ").c_str()))
            cameras->teleport(i);
    }

    if (ImGui::CollapsingHeader("Deferred / G-buffer", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Combo("Show", &s.display, kDisplayNames, IM_ARRAYSIZE(kDisplayNames));
        ImGui::Checkbox("Normal mapping (magic stone)", &s.normalMapping);
        ImGui::Checkbox("Fog", &s.fog);
        ImGui::DragFloat3("Light direction", &s.lightDir.x, 0.01f);
    }

    if (ImGui::CollapsingHeader("Bloom", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox("Bloom", &s.bloom);
        ImGui::SliderFloat("Threshold", &g_pipeline.bloom.threshold, 0.1f, 5.0f);
        ImGui::SliderInt("Blur iterations", &g_pipeline.bloom.iterations, 1, 20);
        ImGui::SliderFloat("Strength", &g_pipeline.bloom.strength, 0.0f, 3.0f);
        ImGui::Checkbox("Firefly cubes", &g_fireflies);
        ImGui::SliderFloat("Firefly emissive", &g_fireflyEmissive, 0.0f, 20.0f);
    }

    if (ImGui::CollapsingHeader("Directional shadow", ImGuiTreeNodeFlags_DefaultOpen)) {
        DirectionalShadow& sh = g_pipeline.shadow;
        ImGui::Checkbox("Shadow", &sh.enabled);
        static const int kSizes[] = {1024, 2048, 4096, 8192};
        static const char* kSizeNames[] = {"1024", "2048", "4096", "8192"};
        int sizeIndex = 0;
        for (int i = 0; i < 4; i++)
            if (kSizes[i] == sh.size)
                sizeIndex = i;
        if (ImGui::Combo("Map size", &sizeIndex, kSizeNames, 4))
            sh.size = kSizes[sizeIndex];
        ImGui::SliderFloat("Shadow distance", &sh.distance, 20.0f, 400.0f);
        ImGui::SliderFloat("Depth bias", &sh.bias, 0.0f, 0.005f, "%.5f");
        ImGui::SliderFloat("Normal offset", &sh.normalOffset, 0.0f, 1.0f);
        ImGui::SliderInt("PCF radius", &sh.pcfRadius, 0, 3);
    }
}

void outdoorDestroy() {}

void outdoorSmokeConfigure(int, INANOA::MyCameraManager*) {}

bool outdoorSmokeCheck(int) {
    return true;
}

void outdoorRender(MyTerrain* terrain, ViewFrustumSceneObject* frustum,
                   INANOA::MyCameraManager* cameras) {
    // Framework::begin() has set the viewport to the full output size.
    GLint fullViewport[4];
    glGetIntegerv(GL_VIEWPORT, fullViewport);
    g_pipeline.resize(fullViewport[2], fullViewport[3]);

    // View 0 is the god view (left), view 1 is the player view (right).
    std::vector<ViewParams> views;
    if (!cameras->playerOnly())
        views.push_back(makeView(cameras->godViewport(), cameras->godViewMatrix(),
                                 cameras->godProjectionMatrix()));
    const ViewParams player = makeView(cameras->playerViewport(), cameras->playerViewMatrix(),
                                       cameras->playerProjectionMatrix());
    views.push_back(player);

    const std::vector<int> visibleFireflies =
        Framework::visibleFireflies(player.proj * player.view);

    if (g_pipeline.shadow.enabled) {
        g_pipeline.shadow.fit(g_pipeline.settings.lightDir, player.view, player.proj);
        g_pipeline.shadow.begin();
        drawShadowCasters(terrain, cameras);
        g_pipeline.shadow.end();
    }

    // 1. geometry
    g_pipeline.beginGeometryPass();
    for (const ViewParams& v : views)
        drawSceneGeometry(terrain, cameras, v, visibleFireflies);

    // 2. lighting
    for (const ViewParams& v : views)
        g_pipeline.lightingPass(v);

    // 3. composite into the framework output (raw debug = no tone mapping / gamma for G-buffers)
    const bool showFinal = g_pipeline.settings.display == (int)GBufferView::Final;
    Framework::rawDebug = !showFinal;
    g_pipeline.composite(Framework::outputFbo);

    // 4. forward: player frustum in the god view only
    if (showFinal && !cameras->playerOnly())
        drawFrustumForward(frustum, views[0]);
}

// Optional renderer-history reset hook for instructor-host integration.
void outdoorReset() {}
