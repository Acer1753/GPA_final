#define GLM_ENABLE_EXPERIMENTAL

#include "OutdoorRenderer.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

#include "MyCameraManager.h"
#include "OutdoorState.h"
#include "SceneManager.h"
#include "ViewFrustumSceneObject.h"
#include "framework/Framework.h"
#include "terrain/MyTerrain.h"

namespace {

    void extractFrustumPlanes(const glm::mat4& vp, glm::vec4 planes[6]) {
        const glm::mat4 rows = glm::transpose(vp);
        for (int i = 0; i < 6; ++i) {
            planes[i] = rows[3] + ((i % 2 == 0) ? 1.0f : -1.0f) * rows[i / 2];
            const float len = glm::length(glm::vec3(planes[i]));
            if (len > 0.0f) {
                planes[i] /= len;
            }
        }
    }

    void configure2DTexture(GLuint tex, GLint internalFmt, int w, int h, GLenum fmt, GLenum type,
                            GLint filter) {
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, internalFmt, w, h, 0, fmt, type, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    void resizeFullTargets(OutdoorState& state, int fullW, int fullH) {
        if (fullW <= 0 || fullH <= 0 || (fullW == state.fullWidth && fullH == state.fullHeight)) {
            return;
        }
        state.fullWidth = fullW;
        state.fullHeight = fullH;

        if (!state.gbufferFbo) {
            glGenFramebuffers(1, &state.gbufferFbo);
            glGenTextures(1, &state.gLinearDepthTex);
            glGenTextures(1, &state.gNormTex);
            glGenTextures(1, &state.gMaterialTex);
            glGenTextures(1, &state.gDepthTex);
        }

        glBindFramebuffer(GL_FRAMEBUFFER, state.gbufferFbo);
        // Linear depth avoids precision loss from inverting the perspective depth buffer.
        configure2DTexture(state.gLinearDepthTex, GL_R32F, fullW, fullH, GL_RED, GL_FLOAT,
                           GL_NEAREST);
        configure2DTexture(state.gNormTex, GL_RG16_SNORM, fullW, fullH, GL_RG, GL_SHORT,
                           GL_NEAREST);
        configure2DTexture(state.gMaterialTex, GL_RGBA8, fullW, fullH, GL_RGBA, GL_UNSIGNED_BYTE,
                           GL_NEAREST);
        configure2DTexture(state.gDepthTex, GL_DEPTH_COMPONENT32F, fullW, fullH, GL_DEPTH_COMPONENT,
                           GL_FLOAT, GL_NEAREST);

        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                               state.gLinearDepthTex, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, state.gNormTex,
                               0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT2, GL_TEXTURE_2D,
                               state.gMaterialTex, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, state.gDepthTex,
                               0);
        const GLenum attachments[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1,
                                      GL_COLOR_ATTACHMENT2};
        glDrawBuffers(3, attachments);

        if (!state.lightingFbo) {
            glGenFramebuffers(1, &state.lightingFbo);
            glGenTextures(1, &state.lightingHdrTex);
            glGenTextures(1, &state.lightingBrightTex);
        }

        glBindFramebuffer(GL_FRAMEBUFFER, state.lightingFbo);
        configure2DTexture(state.lightingHdrTex, GL_RGBA16F, fullW, fullH, GL_RGBA, GL_FLOAT,
                           GL_LINEAR);
        configure2DTexture(state.lightingBrightTex, GL_RGBA16F, fullW, fullH, GL_RGBA, GL_FLOAT,
                           GL_LINEAR);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                               state.lightingHdrTex, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D,
                               state.lightingBrightTex, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, state.gDepthTex,
                               0);
        const GLenum lightAttachments[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
        glDrawBuffers(2, lightAttachments);

        state.bloomWidth = std::max(1, fullW / 2);
        state.bloomHeight = std::max(1, fullH / 2);
        if (!state.bloomFbo[0]) {
            glGenFramebuffers(2, state.bloomFbo);
            glGenTextures(2, state.bloomTex);
        }
        for (int i = 0; i < 2; ++i) {
            glBindFramebuffer(GL_FRAMEBUFFER, state.bloomFbo[i]);
            configure2DTexture(state.bloomTex[i], GL_RGBA16F, state.bloomWidth, state.bloomHeight,
                               GL_RGBA, GL_FLOAT, GL_LINEAR);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                   state.bloomTex[i], 0);
            glDrawBuffer(GL_COLOR_ATTACHMENT0);
        }

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    void resizeHizTarget(OutdoorState& state, int playerW, int playerH) {
        if (playerW <= 0 || playerH <= 0 ||
            (playerW == state.hizWidth && playerH == state.hizHeight)) {
            return;
        }
        state.hizWidth = playerW;
        state.hizHeight = playerH;
        state.numHizLevels = static_cast<int>(std::floor(
                                 std::log2(static_cast<double>(std::max(playerW, playerH))))) +
                             1;

        if (!state.hizFbo) {
            glGenFramebuffers(1, &state.hizFbo);
        }
        if (state.hizDepthTex) {
            glDeleteTextures(1, &state.hizDepthTex);
        }
        glGenTextures(1, &state.hizDepthTex);
        glBindTexture(GL_TEXTURE_2D, state.hizDepthTex);
        glTexStorage2D(GL_TEXTURE_2D, state.numHizLevels, GL_DEPTH_COMPONENT32F, playerW, playerH);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, state.numHizLevels - 1);
        glBindTexture(GL_TEXTURE_2D, 0);

        if (!state.hizLevelInitialized) {
            state.hizDisplayLevel =
                static_cast<int>(std::ceil(static_cast<float>(state.numHizLevels) * 0.5f));
            state.hizLevelInitialized = true;
        }
        state.hizDisplayLevel = std::clamp(state.hizDisplayLevel, 0, state.numHizLevels - 1);
    }

    void updateCascadeMatrices(OutdoorState& state, const glm::mat4& playerView,
                               const glm::mat4& playerProj) {
        const glm::mat4 invPlayerView = glm::inverse(playerView);
        const float tanHalfFovY = 1.0f / playerProj[1][1];
        const float aspect = playerProj[1][1] / playerProj[0][0];

        for (int c = 0; c < kCsmCascadeCount; ++c) {
            const float nearD = kCascadeSplits[c];
            const float farD = kCascadeSplits[c + 1];

            const float hn = nearD * tanHalfFovY;
            const float wn = hn * aspect;
            const float hf = farD * tanHalfFovY;
            const float wf = hf * aspect;

            const glm::vec4 viewCorners[8] = {
                {-wn, -hn, -nearD, 1.0f}, {wn, -hn, -nearD, 1.0f}, {-wn, hn, -nearD, 1.0f},
                {wn, hn, -nearD, 1.0f},   {-wf, -hf, -farD, 1.0f}, {wf, -hf, -farD, 1.0f},
                {-wf, hf, -farD, 1.0f},   {wf, hf, -farD, 1.0f},
            };

            glm::vec3 center(0.0f);
            glm::vec3 worldCorners[8];
            for (int i = 0; i < 8; ++i) {
                worldCorners[i] = glm::vec3(invPlayerView * viewCorners[i]);
                center += worldCorners[i];
            }
            center /= 8.0f;

            float radius = 0.0f;
            for (int i = 0; i < 8; ++i) {
                radius = std::max(radius, glm::length(worldCorners[i] - center));
            }
            radius = std::ceil(radius * 16.0f) / 16.0f;

            const glm::mat4 lightView =
                glm::lookAt(center + kDirLightDir, center, glm::vec3(0.0f, 1.0f, 0.0f));

            // Texel-snap light-space origin to prevent shadow shimmering during camera motion
            const float worldUnitsPerTexel = (2.0f * radius) / static_cast<float>(kCsmResolution);
            glm::vec3 centerLight = glm::vec3(lightView * glm::vec4(center, 1.0f));
            centerLight.x = std::floor(centerLight.x / worldUnitsPerTexel) * worldUnitsPerTexel;
            centerLight.y = std::floor(centerLight.y / worldUnitsPerTexel) * worldUnitsPerTexel;

            const float zNear = -(radius + 400.0f);
            const float zFar = radius + 200.0f;
            const glm::mat4 lightProj =
                glm::ortho(centerLight.x - radius, centerLight.x + radius, centerLight.y - radius,
                           centerLight.y + radius, zNear, zFar);

            state.lightVP[c] = lightProj * lightView;
        }
    }

    void drawSingleMesh(const MeshHandle& mesh) {
        glBindVertexArray(mesh.vao);
        glDrawElements(GL_TRIANGLES, mesh.indexCount, GL_UNSIGNED_INT, nullptr);
    }

    void runHiZDepthPass(OutdoorState& state, MyTerrain* terrain, const glm::mat4& playerVP,
                         const glm::ivec4& playerVPt, const glm::mat4& airplaneModelMat) {
        resizeHizTarget(state, playerVPt.z, playerVPt.w);

        // 1. Render occluders (terrain, magic stone, airplane, buildings) into Hi-Z mip level 0
        glBindFramebuffer(GL_FRAMEBUFFER, state.hizFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D,
                               state.hizDepthTex, 0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);

        glViewport(0, 0, state.hizWidth, state.hizHeight);
        glDisable(GL_SCISSOR_TEST);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
        glClearDepth(1.0);
        glClear(GL_DEPTH_BUFFER_BIT);

        state.depthProg->useProgram();
        glUniformMatrix4fv(state.uDepth.lightOrCamVP, 1, GL_FALSE, glm::value_ptr(playerVP));

        // Suppress framework pixelProcessId uniform updates into the empty depth FS
        SceneManager::Instance()->m_fs_pixelProcessIdHandle = static_cast<GLuint>(-1);
        glUniform1i(SceneManager::Instance()->m_vs_vertexProcessIdHandle, 3);
        terrain->sceneObject()->update();
        SceneManager::Instance()->m_fs_pixelProcessIdHandle = state.savedPixelProcessIdHandle;

        const glm::mat4 rockModel = glm::translate(glm::mat4(1.0f), kMagicStonePos);
        glUniform1i(SceneManager::Instance()->m_vs_vertexProcessIdHandle, 0);
        glUniformMatrix4fv(SceneManager::Instance()->m_modelMatHandle, 1, GL_FALSE,
                           glm::value_ptr(rockModel));
        drawSingleMesh(state.rockMesh);

        glUniformMatrix4fv(SceneManager::Instance()->m_modelMatHandle, 1, GL_FALSE,
                           glm::value_ptr(airplaneModelMat));
        drawSingleMesh(state.airplaneMesh);

        glUniform1i(SceneManager::Instance()->m_vs_vertexProcessIdHandle, 1);
        glBindVertexArray(state.occluderBuildingVao);
        glBindBuffer(GL_DRAW_INDIRECT_BUFFER, state.occluderBuildingCmdBO);
        glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT, nullptr, 2, 0);
        glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
        glBindVertexArray(0);

        // 2. Build Hi-Z max-depth mipmap pyramid
        state.hizMipProg->useProgram();
        glDepthFunc(GL_ALWAYS);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, state.hizDepthTex);
        glBindVertexArray(state.screenVao);

        int mipW = state.hizWidth;
        int mipH = state.hizHeight;
        for (int level = 1; level < state.numHizLevels; ++level) {
            mipW = std::max(1, mipW / 2);
            mipH = std::max(1, mipH / 2);

            glTextureBarrier();
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, level - 1);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, level - 1);

            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D,
                                   state.hizDepthTex, level);
            glViewport(0, 0, mipW, mipH);
            glUniform1i(state.uHizMip.prevLevel, level - 1);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }

        glTextureBarrier();
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, state.numHizLevels - 1);
        glBindVertexArray(0);
        glDepthFunc(GL_LESS);
    }

    void runComputeCulling(const OutdoorState& state, const glm::mat4& playerView,
                           const glm::mat4& playerProj, const glm::mat4& playerVP,
                           const glm::vec3& lodCameraPos, const glm::mat4& otherView,
                           float otherFocal) {
        glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
        glCopyNamedBufferSubData(state.resetCmdBO, state.drawCmdSSBO, 0, 0,
                                 sizeof(state.baseDrawCommands));

        glm::vec4 planes[6];
        extractFrustumPlanes(playerVP, planes);

        state.cullProg->useProgram();
        glUniform1ui(state.uCull.totalInstances, state.totalInstances);
        glUniform1uiv(state.uCull.meshStarts, kInstancedMeshCount + 1, state.meshStarts);
        glUniformMatrix4fv(state.uCull.playerView, 1, GL_FALSE, glm::value_ptr(playerView));
        glUniformMatrix4fv(state.uCull.playerProj, 1, GL_FALSE, glm::value_ptr(playerProj));
        glUniform4fv(state.uCull.frustumPlanes, 6, glm::value_ptr(planes[0]));
        glUniformMatrix4fv(state.uCull.otherView, 1, GL_FALSE, glm::value_ptr(otherView));
        glUniform1f(state.uCull.otherFocal, otherFocal);
        glUniform3fv(state.uCull.lodCameraPos, 1, glm::value_ptr(lodCameraPos));
        glUniform1i(state.uCull.enableFrustum, state.enableFrustumCulling ? 1 : 0);
        glUniform1i(state.uCull.enableHiZ, state.enableHiZCulling ? 1 : 0);
        glUniform1i(state.uCull.numHizLevels, state.numHizLevels);
        glUniform2i(state.uCull.hizSize, state.hizWidth, state.hizHeight);

        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, state.hizDepthTex);

        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, state.drawCmdSSBO);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, state.cullSphereSSBO);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, state.instanceTransformSSBO);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, state.visibleInstancesSSBO);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, state.routingSSBO);

        const GLuint groups = (state.totalInstances + 255u) / 256u;
        glDispatchCompute(groups, 1, 1);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        state.scatterProg->useProgram();
        glDispatchCompute(groups, 1, 1);
        glMemoryBarrier(GL_COMMAND_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT |
                        GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);
    }

    void runCascadeShadowPass(const OutdoorState& state, const glm::mat4& airplaneModelMat) {
        if (!state.enableCSM) {
            return;
        }

        // 1. Per-cascade GPU frustum culling of the 4,404 shadow casters across all 3 cascades
        glCopyNamedBufferSubData(state.csmResetCmdBO, state.csmDrawCmdSSBO, 0, 0,
                                 sizeof(DrawCommand) * kCsmCascadeCount * 4);
        glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);

        glm::vec4 csmPlanes[kCsmCascadeCount * 6];
        for (int c = 0; c < kCsmCascadeCount; ++c) {
            extractFrustumPlanes(state.lightVP[c], &csmPlanes[c * 6]);
        }

        state.csmCullProg->useProgram();
        glUniform1ui(state.uCsmCull.shadowStart, state.shadowStart);
        glUniform1ui(state.uCsmCull.shadowCount, state.shadowCount);
        glUniform1uiv(state.uCsmCull.shadowOffsets, 5, state.shadowOffsets);
        glUniform4fv(state.uCsmCull.csmPlanes, kCsmCascadeCount * 6, glm::value_ptr(csmPlanes[0]));

        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, state.csmDrawCmdSSBO);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, state.cullSphereSSBO);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, state.instanceTransformSSBO);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, state.csmVisibleInstancesSSBO);

        const GLuint csmGroups = (state.shadowCount * kCsmCascadeCount + 255u) / 256u;
        glDispatchCompute(csmGroups, 1, 1);
        glMemoryBarrier(GL_COMMAND_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT |
                        GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);

        // 2. Render shadow depth maps
        glBindFramebuffer(GL_FRAMEBUFFER, state.csmFbo);
        glViewport(0, 0, kCsmResolution, kCsmResolution);
        glDisable(GL_SCISSOR_TEST);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(2.0f, 4.0f);

        state.depthProg->useProgram();
        const glm::mat4 rockModel = glm::translate(glm::mat4(1.0f), kMagicStonePos);

        for (int c = 0; c < kCsmCascadeCount; ++c) {
            glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, state.csmDepthArrayTex,
                                      0, c);
            glClearDepth(1.0);
            glClear(GL_DEPTH_BUFFER_BIT);

            glUniformMatrix4fv(state.uDepth.lightOrCamVP, 1, GL_FALSE,
                               glm::value_ptr(state.lightVP[c]));

            glUniform1i(SceneManager::Instance()->m_vs_vertexProcessIdHandle, 0);
            glUniformMatrix4fv(SceneManager::Instance()->m_modelMatHandle, 1, GL_FALSE,
                               glm::value_ptr(rockModel));
            drawSingleMesh(state.rockMesh);

            glUniformMatrix4fv(SceneManager::Instance()->m_modelMatHandle, 1, GL_FALSE,
                               glm::value_ptr(airplaneModelMat));
            drawSingleMesh(state.airplaneMesh);

            glUniform1i(SceneManager::Instance()->m_vs_vertexProcessIdHandle, 1);
            glBindVertexArray(state.csmVao);
            glBindBuffer(GL_DRAW_INDIRECT_BUFFER, state.csmDrawCmdSSBO);
            const void* cmdOffset =
                reinterpret_cast<const void*>(static_cast<uintptr_t>(c * 4 * sizeof(DrawCommand)));
            glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT, cmdOffset, 4, 0);
            glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
            glBindVertexArray(0);
        }

        glDisable(GL_POLYGON_OFFSET_FILL);
    }

    void runGBufferPass(const OutdoorState& state, MyTerrain* terrain,
                        INANOA::MyCameraManager* cameras, const glm::mat4& airplaneModelMat) {
        glBindFramebuffer(GL_FRAMEBUFFER, state.gbufferFbo);
        glViewport(0, 0, state.fullWidth, state.fullHeight);
        glDisable(GL_SCISSOR_TEST);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClearDepth(1.0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        SceneManager::Instance()->m_fs_pixelProcessIdHandle = state.savedPixelProcessIdHandle;

        const glm::mat4 rockModel = glm::translate(glm::mat4(1.0f), kMagicStonePos);
        const int firstView = cameras->playerOnly() ? 1 : 0;

        // 1. Static geometry & terrain (Terrain uses GL_TEXTURE0/2/3; static meshes use 11/12)
        state.gbufferProg->useProgram();
        glUniform1i(state.uGbuffer.enableNormalMap, state.enableNormalMap ? 1 : 0);
        glActiveTexture(GL_TEXTURE12);
        glBindTexture(GL_TEXTURE_2D, state.rockNormalTex);

        for (int v = firstView; v < 2; ++v) {
            const glm::ivec4 vp = (v == 0) ? cameras->godViewport() : cameras->playerViewport();
            const glm::mat4 viewMat =
                (v == 0) ? cameras->godViewMatrix() : cameras->playerViewMatrix();
            const glm::mat4 projMat =
                (v == 0) ? cameras->godProjectionMatrix() : cameras->playerProjectionMatrix();

            glViewport(vp.x, vp.y, vp.z, vp.w);
            glEnable(GL_SCISSOR_TEST);
            glScissor(vp.x, vp.y, vp.z, vp.w);

            glUniformMatrix4fv(SceneManager::Instance()->m_viewMatHandle, 1, GL_FALSE,
                               glm::value_ptr(viewMat));
            glUniformMatrix4fv(SceneManager::Instance()->m_projMatHandle, 1, GL_FALSE,
                               glm::value_ptr(projMat));

            glUniform1i(SceneManager::Instance()->m_vs_vertexProcessIdHandle, 3);
            terrain->sceneObject()->update();

            glUniform1i(SceneManager::Instance()->m_vs_vertexProcessIdHandle, 0);
            glUniform1i(SceneManager::Instance()->m_fs_pixelProcessIdHandle, 1);
            glUniformMatrix4fv(SceneManager::Instance()->m_modelMatHandle, 1, GL_FALSE,
                               glm::value_ptr(rockModel));
            glActiveTexture(GL_TEXTURE11);
            glBindTexture(GL_TEXTURE_2D, state.rockAlbedoTex);
            drawSingleMesh(state.rockMesh);

            glUniform1i(SceneManager::Instance()->m_fs_pixelProcessIdHandle, 2);
            glUniformMatrix4fv(SceneManager::Instance()->m_modelMatHandle, 1, GL_FALSE,
                               glm::value_ptr(airplaneModelMat));
            glActiveTexture(GL_TEXTURE11);
            glBindTexture(GL_TEXTURE_2D, state.airplaneAlbedoTex);
            drawSingleMesh(state.airplaneMesh);
        }

        // 2. Slim dedicated instanced G-buffer pass (Foliage & Buildings)
        state.instancedGbufferProg->useProgram();
        glActiveTexture(GL_TEXTURE4);
        glBindTexture(GL_TEXTURE_2D_ARRAY, state.instancedTexArray);
        glBindVertexArray(state.instancedVao);
        glBindBuffer(GL_DRAW_INDIRECT_BUFFER, state.drawCmdSSBO);

        for (int v = firstView; v < 2; ++v) {
            const glm::ivec4 vp = (v == 0) ? cameras->godViewport() : cameras->playerViewport();
            const glm::mat4 viewMat =
                (v == 0) ? cameras->godViewMatrix() : cameras->playerViewMatrix();
            const glm::mat4 projMat =
                (v == 0) ? cameras->godProjectionMatrix() : cameras->playerProjectionMatrix();

            glViewport(vp.x, vp.y, vp.z, vp.w);
            glEnable(GL_SCISSOR_TEST);
            glScissor(vp.x, vp.y, vp.z, vp.w);

            glUniformMatrix4fv(SceneManager::Instance()->m_viewMatHandle, 1, GL_FALSE,
                               glm::value_ptr(viewMat));
            glUniformMatrix4fv(SceneManager::Instance()->m_projMatHandle, 1, GL_FALSE,
                               glm::value_ptr(projMat));

            if (!state.grassIsOpaque) {
                glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT, nullptr,
                                            kInstancedDrawCmdCount, 0);
                continue;
            }

            // Buildings, front-to-back grass bins, then cutout bushes.
            glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT, nullptr, kFirstGrass, 0);
            state.grassGbufferProg->useProgram();
            glUniformMatrix4fv(SceneManager::Instance()->m_viewMatHandle, 1, GL_FALSE,
                               glm::value_ptr(viewMat));
            glUniformMatrix4fv(SceneManager::Instance()->m_projMatHandle, 1, GL_FALSE,
                               glm::value_ptr(projMat));
            glMultiDrawElementsIndirect(
                GL_TRIANGLES, GL_UNSIGNED_INT,
                reinterpret_cast<const void*>(kFirstGrass * sizeof(DrawCommand)),
                kFirstBush - kFirstGrass, 0);
            state.instancedGbufferProg->useProgram();
            glMultiDrawElementsIndirect(
                GL_TRIANGLES, GL_UNSIGNED_INT,
                reinterpret_cast<const void*>(kFirstBush * sizeof(DrawCommand)),
                kInstancedDrawCmdCount - kFirstBush, 0);
        }

        glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
        glBindVertexArray(0);
        glDisable(GL_SCISSOR_TEST);
    }

    void bindGBuffer(const OutdoorState& state) {
        glActiveTexture(GL_TEXTURE5);
        glBindTexture(GL_TEXTURE_2D, state.gLinearDepthTex);
        glActiveTexture(GL_TEXTURE6);
        glBindTexture(GL_TEXTURE_2D, state.gNormTex);
        glActiveTexture(GL_TEXTURE7);
        glBindTexture(GL_TEXTURE_2D, state.gMaterialTex);
    }

    // Map (pixel.x * depth, pixel.y * depth, depth, 1) to world space.
    glm::mat4 pixelToWorld(const glm::ivec4& vp, const glm::mat4& view, const glm::mat4& proj) {
        glm::mat4 ray(1.0f);
        ray[0][0] = 2.0f / (vp.z * proj[0][0]);
        ray[1][1] = 2.0f / (vp.w * proj[1][1]);
        ray[2][0] = -1.0f / proj[0][0] - vp.x * ray[0][0];
        ray[2][1] = -1.0f / proj[1][1] - vp.y * ray[1][1];
        ray[2][2] = -1.0f;
        return glm::inverse(view) * ray;
    }

    void runLightingAndForwardPass(OutdoorState& state, ViewFrustumSceneObject* frustum,
                                   INANOA::MyCameraManager* cameras, const glm::mat4& playerView,
                                   const glm::mat4& playerProj, const glm::mat4& playerVP) {
        state.visibleLightsScratch.clear();
        if (state.enableFireflies) {
            const std::vector<int> visibleIds = Framework::visibleFireflies(playerVP);
            for (int id : visibleIds) {
                state.visibleLightsScratch.push_back(Framework::frame.lights[id]);
            }
        }
        state.visibleFireflyCount = static_cast<int>(state.visibleLightsScratch.size());
        if (state.visibleFireflyCount > 0) {
            glBindBuffer(GL_SHADER_STORAGE_BUFFER, state.visibleLightsSSBO);
            glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                            sizeof(Framework::Light) * state.visibleLightsScratch.size(),
                            state.visibleLightsScratch.data());
            glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
        }

        glBindFramebuffer(GL_FRAMEBUFFER, state.lightingFbo);
        glViewport(0, 0, state.fullWidth, state.fullHeight);
        glDisable(GL_SCISSOR_TEST);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT); // Keep G-Buffer depth attachment intact

        bindGBuffer(state);
        glActiveTexture(GL_TEXTURE10);
        glBindTexture(GL_TEXTURE_2D_ARRAY, state.csmDepthArrayTex);

        const int firstView = cameras->playerOnly() ? 1 : 0;

        for (int v = firstView; v < 2; ++v) {
            const glm::ivec4 vp = (v == 0) ? cameras->godViewport() : cameras->playerViewport();
            const glm::mat4 viewMat =
                (v == 0) ? cameras->godViewMatrix() : cameras->playerViewMatrix();
            const glm::mat4 projMat =
                (v == 0) ? cameras->godProjectionMatrix() : cameras->playerProjectionMatrix();
            const glm::vec3 camPos =
                (v == 0) ? glm::vec3(glm::inverse(viewMat)[3]) : cameras->playerViewOrig();
            const glm::mat4 viewProj = projMat * viewMat;
            const glm::mat4 reconstruction = pixelToWorld(vp, viewMat, projMat);

            glViewport(vp.x, vp.y, vp.z, vp.w);
            glEnable(GL_SCISSOR_TEST);
            glScissor(vp.x, vp.y, vp.z, vp.w);

            // 1. Deferred directional light + CSM shadow + distance fog
            glDisable(GL_DEPTH_TEST);
            glDepthMask(GL_FALSE);

            state.lightingProg->useProgram();
            glUniformMatrix4fv(state.uLighting.pixelToWorld, 1, GL_FALSE,
                               glm::value_ptr(reconstruction));
            glUniform3fv(state.uLighting.cameraPos, 1, glm::value_ptr(camPos));
            glUniformMatrix4fv(state.uLighting.playerViewMat, 1, GL_FALSE,
                               glm::value_ptr(playerView));
            glUniformMatrix4fv(state.uLighting.playerProjMat, 1, GL_FALSE,
                               glm::value_ptr(playerProj));
            glUniformMatrix4fv(state.uLighting.lightVP, kCsmCascadeCount, GL_FALSE,
                               glm::value_ptr(state.lightVP[0]));
            glUniform1i(state.uLighting.enableCSM, state.enableCSM ? 1 : 0);
            glUniform1i(state.uLighting.visualizeCSM, state.visualizeCSM ? 1 : 0);

            glBindVertexArray(state.screenVao);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            glBindVertexArray(0);

            // 2. Deferred additive firefly point-light volumes (instanced spheres with back-face early-Z)
            if (state.enableFireflies && state.visibleFireflyCount > 0) {
                glEnable(GL_DEPTH_TEST);
                glDepthFunc(GL_GEQUAL);
                glDepthMask(GL_FALSE);
                glEnable(GL_CULL_FACE);
                glCullFace(GL_FRONT);
                glEnable(GL_DEPTH_CLAMP);
                glEnable(GL_BLEND);
                glBlendFunc(GL_ONE, GL_ONE);

                state.pointLightProg->useProgram();
                glUniformMatrix4fv(state.uPointLight.viewProjMat, 1, GL_FALSE,
                                   glm::value_ptr(viewProj));
                glUniformMatrix4fv(state.uPointLight.pixelToWorld, 1, GL_FALSE,
                                   glm::value_ptr(reconstruction));
                glUniform3fv(state.uPointLight.cameraPos, 1, glm::value_ptr(camPos));

                glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, state.visibleLightsSSBO);
                glBindVertexArray(state.sphereMesh.vao);
                glDrawElementsInstanced(GL_TRIANGLES, state.sphereMesh.indexCount, GL_UNSIGNED_INT,
                                        nullptr, state.visibleFireflyCount);
                glBindVertexArray(0);

                glDisable(GL_BLEND);
                glDisable(GL_DEPTH_CLAMP);
                glDisable(GL_CULL_FACE);
                glCullFace(GL_BACK);
                glDepthFunc(GL_LESS);
            }

            // 3. Forward pass: player view frustum wireframe + visible firefly cubes
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);

            state.forwardProg->useProgram();
            glUniformMatrix4fv(SceneManager::Instance()->m_viewMatHandle, 1, GL_FALSE,
                               glm::value_ptr(viewMat));
            glUniformMatrix4fv(SceneManager::Instance()->m_projMatHandle, 1, GL_FALSE,
                               glm::value_ptr(projMat));

            SceneManager::Instance()->m_fs_pixelProcessIdHandle = static_cast<GLuint>(-1);
            glUniform1i(state.uForward.forwardMode, 0);
            frustum->sceneObject()->update();
            SceneManager::Instance()->m_fs_pixelProcessIdHandle = state.savedPixelProcessIdHandle;

            if (state.enableFireflies && state.visibleFireflyCount > 0) {
                glUniform1i(state.uForward.forwardMode, 1);
                glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, state.visibleLightsSSBO);
                glBindVertexArray(state.cubeMesh.vao);
                glDrawElementsInstanced(GL_TRIANGLES, state.cubeMesh.indexCount, GL_UNSIGNED_INT,
                                        nullptr, state.visibleFireflyCount);
                glBindVertexArray(0);
            }
        }

        glDisable(GL_SCISSOR_TEST);
    }

    void runBloomAndComposite(const OutdoorState& state, const INANOA::MyCameraManager* cameras,
                              const glm::mat4& playerProj) {
        const bool bloomActive = (state.displayMode == DisplayFinalLit && state.enableBloom &&
                                  state.enableFireflies && state.visibleFireflyCount > 0);
        if (bloomActive) {
            glDisable(GL_DEPTH_TEST);
            glDepthMask(GL_FALSE);
            glDisable(GL_SCISSOR_TEST);
            glViewport(0, 0, state.bloomWidth, state.bloomHeight);

            const float splitX = cameras->playerOnly()
                                     ? 0.0f
                                     : static_cast<float>(cameras->playerViewport().x) /
                                           static_cast<float>(state.fullWidth);

            state.bloomBlurProg->useProgram();
            glUniform1f(state.uBloom.splitX, splitX);
            glBindVertexArray(state.screenVao);

            for (int pass = 0; pass < kBloomBlurPasses; ++pass) {
                const int dstIdx = pass % 2;
                const int srcIdx = 1 - dstIdx;
                const int horizontal = (pass % 2 == 0) ? 1 : 0;

                glBindFramebuffer(GL_FRAMEBUFFER, state.bloomFbo[dstIdx]);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D,
                              (pass == 0) ? state.lightingBrightTex : state.bloomTex[srcIdx]);
                glUniform1i(state.uBloom.horizontal, horizontal);
                glDrawArrays(GL_TRIANGLES, 0, 3);
            }
            glBindVertexArray(0);
        }

        Framework::rawDebug = (state.displayMode != DisplayFinalLit);

        glBindFramebuffer(GL_FRAMEBUFFER, Framework::outputFbo);
        glViewport(0, 0, state.fullWidth, state.fullHeight);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);

        const glm::ivec4 playerVP = cameras->playerViewport();
        const glm::vec4 playerNormRect(
            static_cast<float>(playerVP.x) / static_cast<float>(state.fullWidth),
            static_cast<float>(playerVP.y) / static_cast<float>(state.fullHeight),
            static_cast<float>(playerVP.z) / static_cast<float>(state.fullWidth),
            static_cast<float>(playerVP.w) / static_cast<float>(state.fullHeight));
        const glm::mat4 invPlayerProj = glm::inverse(playerProj);

        const GLuint finalBloomTex = state.bloomTex[(kBloomBlurPasses - 1) % 2];

        state.compositeProg->useProgram();
        if (state.displayMode == DisplayGBufPos) {
            const glm::mat4 player =
                pixelToWorld(playerVP, cameras->playerViewMatrix(), playerProj);
            const glm::mat4 transforms[2] = {cameras->playerOnly()
                                                 ? player
                                                 : pixelToWorld(cameras->godViewport(),
                                                                cameras->godViewMatrix(),
                                                                cameras->godProjectionMatrix()),
                                             player};
            glUniformMatrix4fv(state.uComposite.pixelToWorld, 2, GL_FALSE,
                               glm::value_ptr(transforms[0]));
        }
        glUniform1i(state.uComposite.displayMode, state.displayMode);
        glUniform1i(state.uComposite.enableBloom, bloomActive ? 1 : 0);
        glUniform1f(state.uComposite.bloomStrength, state.bloomStrength);
        glUniform1i(state.uComposite.hizDisplayLevel, state.hizDisplayLevel);
        glUniformMatrix4fv(state.uComposite.invPlayerProj, 1, GL_FALSE,
                           glm::value_ptr(invPlayerProj));
        glUniform4fv(state.uComposite.playerNormRect, 1, glm::value_ptr(playerNormRect));

        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, state.lightingHdrTex);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, finalBloomTex);
        bindGBuffer(state);
        glActiveTexture(GL_TEXTURE10);
        glBindTexture(GL_TEXTURE_2D, state.hizDepthTex);

        glBindVertexArray(state.screenVao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindVertexArray(0);

        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
    }

} // namespace

bool initOutdoorTargets(OutdoorState& state) {
    glGenFramebuffers(1, &state.csmFbo);
    glGenTextures(1, &state.csmDepthArrayTex);
    glBindTexture(GL_TEXTURE_2D_ARRAY, state.csmDepthArrayTex);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_DEPTH_COMPONENT32F, kCsmResolution, kCsmResolution,
                   kCsmCascadeCount);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    const float borderColor[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    glTexParameterfv(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_BORDER_COLOR, borderColor);
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);

    glBindFramebuffer(GL_FRAMEBUFFER, state.csmFbo);
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, state.csmDepthArrayTex, 0, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        std::cerr << "CSM FBO incomplete\n";
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return false;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return true;
}

void destroyOutdoorTargets(OutdoorState& state) {
    if (state.gbufferFbo)
        glDeleteFramebuffers(1, &state.gbufferFbo);
    if (state.gLinearDepthTex)
        glDeleteTextures(1, &state.gLinearDepthTex);
    if (state.gNormTex)
        glDeleteTextures(1, &state.gNormTex);
    if (state.gMaterialTex)
        glDeleteTextures(1, &state.gMaterialTex);
    if (state.gDepthTex)
        glDeleteTextures(1, &state.gDepthTex);

    if (state.lightingFbo)
        glDeleteFramebuffers(1, &state.lightingFbo);
    if (state.lightingHdrTex)
        glDeleteTextures(1, &state.lightingHdrTex);
    if (state.lightingBrightTex)
        glDeleteTextures(1, &state.lightingBrightTex);

    if (state.bloomFbo[0])
        glDeleteFramebuffers(2, state.bloomFbo);
    if (state.bloomTex[0])
        glDeleteTextures(2, state.bloomTex);

    if (state.hizFbo)
        glDeleteFramebuffers(1, &state.hizFbo);
    if (state.hizDepthTex)
        glDeleteTextures(1, &state.hizDepthTex);

    if (state.csmFbo)
        glDeleteFramebuffers(1, &state.csmFbo);
    if (state.csmDepthArrayTex)
        glDeleteTextures(1, &state.csmDepthArrayTex);
}

void renderOutdoorScene(OutdoorState& state, MyTerrain* terrain, ViewFrustumSceneObject* frustum,
                        INANOA::MyCameraManager* cameras) {
    const glm::ivec4 playerVPt = cameras->playerViewport();
    const int fullW = playerVPt.x + playerVPt.z;
    const int fullH = playerVPt.w;
    if (fullW <= 0 || fullH <= 0 || playerVPt.z <= 0 || playerVPt.w <= 0) {
        return;
    }

    resizeFullTargets(state, fullW, fullH);

    const glm::mat4 playerView = cameras->playerViewMatrix();
    const glm::mat4 playerProj = cameras->playerProjectionMatrix();
    const glm::mat4 playerVP = playerProj * playerView;
    const glm::mat4 airplaneModelMat = cameras->airplaneModelMatrix();
    const glm::vec3 lodCameraPos = cameras->playerOnly()
                                       ? cameras->playerViewOrig()
                                       : glm::vec3(glm::inverse(cameras->godViewMatrix())[3]);
    const bool isGBufferDebug =
        (state.displayMode >= DisplayGBufPos && state.displayMode <= DisplayGBufSpecular);

    // 1. Hi-Z Occluder Depth Pre-Pass + Mipmap Pyramid
    runHiZDepthPass(state, terrain, playerVP, playerVPt, airplaneModelMat);

    // 2. GPU-Driven Compute Culling (distance, view-frustum, Hi-Z, and grass LOD routing)
    const float otherFocal = cameras->playerOnly() ? 0.0f
                                                   : 0.5f * cameras->godViewport().w *
                                                         cameras->godProjectionMatrix()[1][1];
    runComputeCulling(state, playerView, playerProj, playerVP, lodCameraPos,
                      cameras->playerOnly() ? playerView : cameras->godViewMatrix(), otherFocal);

    // 3. Cascade Shadow Mapping Depth Pass
    if (!isGBufferDebug) {
        updateCascadeMatrices(state, playerView, playerProj);
        runCascadeShadowPass(state, airplaneModelMat);
    }

    // 4. Deferred G-Buffer Pass
    runGBufferPass(state, terrain, cameras, airplaneModelMat);

    // 5. Deferred Lighting + Additive Point Lights + Forward ViewFrustum & Firefly Cubes
    if (!isGBufferDebug) {
        runLightingAndForwardPass(state, frustum, cameras, playerView, playerProj, playerVP);
    }

    // 6. Half-Res Gaussian Bloom & Final Composite into Framework::outputFbo
    runBloomAndComposite(state, cameras, playerProj);
}
