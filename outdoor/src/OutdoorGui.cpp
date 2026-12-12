#define GLM_ENABLE_EXPERIMENTAL

#include "OutdoorGui.h"

#include <imgui.h>

#include <algorithm>
#include <iostream>

#include "MyCameraManager.h"
#include "OutdoorState.h"
#include "framework/Framework.h"

void renderOutdoorGui(OutdoorState& state, INANOA::MyCameraManager* cameras) {
    ImGui::Separator();
    ImGui::Text("Teleportation:");
    if (ImGui::Button("Teleport 0")) {
        cameras->teleport(0);
    }
    ImGui::SameLine();
    if (ImGui::Button("Teleport 1")) {
        cameras->teleport(1);
    }
    ImGui::SameLine();
    if (ImGui::Button("Teleport 2")) {
        cameras->teleport(2);
    }

    ImGui::Separator();
    const char* displayModes[] = {"Final Lit Scene",
                                  "G-Buffer: World Space Vertex",
                                  "G-Buffer: World Space Normal",
                                  "G-Buffer: Ambient",
                                  "G-Buffer: Diffuse",
                                  "G-Buffer: Specular",
                                  "Hi-Z Depth Mipmap"};
    ImGui::Combo("Display Mode", &state.displayMode, displayModes, IM_ARRAYSIZE(displayModes));

    if (ImGui::CollapsingHeader("Rendering Techniques", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox("Normal Mapping (Magic Stone)", &state.enableNormalMap);
        ImGui::Checkbox("Frustum Culling", &state.enableFrustumCulling);
        ImGui::Checkbox("Hi-Z Occlusion Culling", &state.enableHiZCulling);

        if (state.numHizLevels > 0) {
            ImGui::SliderInt("Hi-Z Mip Level", &state.hizDisplayLevel, 0, state.numHizLevels - 1);
            const int lw = std::max(1, state.hizWidth >> state.hizDisplayLevel);
            const int lh = std::max(1, state.hizHeight >> state.hizDisplayLevel);
            ImGui::Text("Hi-Z Mip Resolution: %dx%d (levels: %d)", lw, lh, state.numHizLevels);
        }

        ImGui::Checkbox("Cascade Shadow Mapping", &state.enableCSM);
        ImGui::Checkbox("Visualize Cascades (R/G/B)", &state.visualizeCSM);

        ImGui::Checkbox("Firefly Point Lights", &state.enableFireflies);
        int lightCount = Framework::frame.lightCount;
        if (ImGui::SliderInt("Firefly Count", &lightCount, 0, Framework::MaxFireflies)) {
            Framework::frame.lightCount = lightCount;
        }
        if (ImGui::Button("4 Fireflies")) {
            Framework::frame.lightCount = 4;
        }
        ImGui::SameLine();
        if (ImGui::Button("1000 Fireflies")) {
            Framework::frame.lightCount = Framework::MaxFireflies;
        }

        ImGui::Checkbox("Bloom Effect", &state.enableBloom);
        ImGui::SliderFloat("Bloom Strength", &state.bloomStrength, 0.0f, 2.0f);
    }
}

void configureOutdoorSmokeFrame(OutdoorState& state, int frame, INANOA::MyCameraManager* cameras) {
    if (frame == 0) {
        cameras->teleport(0);
        state.displayMode = DisplayFinalLit;
        state.enableNormalMap = true;
        state.enableFrustumCulling = true;
        state.enableHiZCulling = true;
        state.enableCSM = true;
        state.visualizeCSM = false;
        state.enableFireflies = true;
        state.enableBloom = true;
        Framework::frame.lightCount = 4;
    } else if (frame == 2) {
        state.enableHiZCulling = false;
    } else if (frame == 3) {
        state.enableHiZCulling = true;
        cameras->teleport(1);
    } else if (frame == 5) {
        cameras->teleport(2);
    } else if (frame == 7) {
        cameras->teleport(0);
        state.displayMode = DisplayGBufPos;
    } else if (frame == 8) {
        state.displayMode = DisplayGBufNorm;
    } else if (frame == 9) {
        state.displayMode = DisplayGBufAmbient;
    } else if (frame == 10) {
        state.displayMode = DisplayGBufDiffuse;
    } else if (frame == 11) {
        state.displayMode = DisplayGBufSpecular;
    } else if (frame == 12) {
        state.displayMode = DisplayHiZDepth;
    } else if (frame == 13) {
        state.displayMode = DisplayFinalLit;
        state.visualizeCSM = true;
    } else if (frame == 14) {
        state.visualizeCSM = false;
        state.enableNormalMap = false;
    } else if (frame == 16) {
        state.enableNormalMap = true;
        state.enableFireflies = false;
    } else if (frame == 17) {
        state.enableFireflies = true;
        state.enableBloom = false;
        Framework::frame.lightCount = Framework::MaxFireflies;
    } else if (frame == 18) {
        state.enableBloom = true;
        state.displayMode = DisplayFinalLit;
        Framework::frame.lightCount = Framework::MaxFireflies;
    }
}

bool checkOutdoorSmokeFrame(const OutdoorState& state, int) {
    bool ok = (state.totalInstances > 0);
    // Read back only in smoke mode. No command may overlap its neighbor or exceed the VBO.
    DrawCommand commands[kInstancedDrawCmdCount]{};
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetNamedBufferSubData(state.drawCmdSSBO, 0, sizeof(commands), commands);
    GLuint end = 0;
    for (const auto& cmd : commands) {
        if (cmd.baseInstance != end || cmd.instanceCount > state.totalInstances - end) {
            std::cerr << "Invalid indirect instance range during smoke check\n";
            ok = false;
            break;
        }
        end += cmd.instanceCount;
    }
    while (GLenum err = glGetError()) {
        std::cerr << "OpenGL error during smoke check: 0x" << std::hex << err << std::dec << "\n";
        ok = false;
    }
    return ok;
}
