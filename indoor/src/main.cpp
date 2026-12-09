// Indoor final project - Part A: scene setup, deferred shading (G-buffer), Blinn-Phong,
// normal mapping and bloom.
//
// Frame overview (see renderFrame):
//   1. geometryPass   : room + trice + emissive sphere -> G-buffer (GBuffer.h lists the layout)
//   2. lightingPass   : Blinn-Phong (directional + point light) -> HDR target  (shaders/lighting.frag)
//   3. bloom          : bright pass + ping-pong Gaussian blur                  (Bloom.cpp)
//   4. compositePass  : HDR + bloom -> screen, or show one G-buffer            (shaders/composite.frag)
//
// Where teammates plug in:
//   - Shadows (directional / point): fill the hooks in shaders/lighting.frag, render shadow maps
//     before lightingPass and bind them in lightingPass.
//   - Screen-space effects (SSAO, SSR, NPR, FXAA): read the G-buffer textures (g_gbuffer.*)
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
};
static const char* kDisplayModeNames[] = {
    "Final", "G-buffer: world position", "G-buffer: world normal", "G-buffer: ambient",
    "G-buffer: diffuse", "G-buffer: specular", "G-buffer: emissive", "Bloom (blurred)",
};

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
static const glm::vec3 kTricePosition{2.05f, 0.628725f, -1.9f};
static const float kTriceScale = 0.001f;

static GBuffer g_gbuffer;
static ColorTarget g_hdr; // lit HDR scene (shares the G-buffer depth)
static Bloom g_bloom;

static Program g_geometryProgram;
static Program g_lightingProgram;
static Program g_compositeProgram;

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
}

static void bindGBuffer(Program& p) {
    p.setTexture("gPosition", 0, g_gbuffer.position);
    p.setTexture("gNormal", 1, g_gbuffer.normal);
    p.setTexture("gAmbient", 2, g_gbuffer.ambient);
    p.setTexture("gDiffuse", 3, g_gbuffer.diffuse);
    p.setTexture("gSpecular", 4, g_gbuffer.specular);
    p.setTexture("gEmissive", 5, g_gbuffer.emissive);
}

static void lightingPass() {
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

    glutil::drawFullscreenTriangle();

    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}

static void compositePass(GLuint bloomTexture, int screenW, int screenH) {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, screenW, screenH);
    glDisable(GL_DEPTH_TEST);

    Program& p = g_compositeProgram;
    p.use();
    p.set("uDisplayMode", g.displayMode);
    bindGBuffer(p);
    p.setTexture("uScene", 6, g_hdr.color);
    p.setTexture("uBloom", 7, bloomTexture);
    p.set("uBloomEnabled", g.bloomEnabled);
    p.set("uBloomStrength", g_bloom.strength);
    p.set("uToneMapping", g.toneMapping);
    p.set("uExposure", g.exposure);
    p.set("uGamma", g.gamma);
    glutil::drawFullscreenTriangle();

    glEnable(GL_DEPTH_TEST);
}

static void renderFrame(int w, int h) {
    resizeTargets(w, h);
    if (g_width <= 0 || g_height <= 0)
        return;

    const glm::mat4 view = g_camera.view();
    const glm::mat4 proj = g_camera.projection((float)w / (float)h);

    geometryPass(view, proj);
    // TODO(B): shadow map passes go here (before lighting).
    lightingPass();
    // TODO: screen-space passes (SSAO / SSR / NPR) can go here, reading g_gbuffer and g_hdr.

    GLuint bloomTexture = 0;
    if (g.bloomEnabled || g.displayMode == DISPLAY_BLOOM)
        bloomTexture = g_bloom.apply(g_hdr.color);
    compositePass(bloomTexture, w, h);
    // TODO: FXAA can run on the composite output.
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

    // TODO(B / C): add your own CollapsingHeader sections here.

    if (ImGui::Button("Reload shaders"))
        loadShaders();
    ImGui::End();
}

// ============================================================================
// Command line screenshot (handy for the report):
//   main.exe --capture shot.ppm [--mode N] [--no-normal-map] [--no-bloom] [--frames K]
//            [--eye x,y,z] [--center x,y,z]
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
