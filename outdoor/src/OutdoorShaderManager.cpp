#define GLM_ENABLE_EXPERIMENTAL

#include "OutdoorShaderManager.h"

#include <fstream>
#include <sstream>
#include <iostream>
#include <string>

#include "OutdoorState.h"

namespace {

    // Expand the shared G-buffer codec before submitting GLSL to OpenGL.
    bool compileFragment(Shader& shader, const std::string& path) {
        std::ifstream file(path);
        if (!file)
            return false;
        std::ostringstream source;
        std::string line;
        while (std::getline(file, line)) {
            if (line == "#include \"outdoor_gbuffer.glsl\"") {
                std::ifstream codec("shaders/outdoor_gbuffer.glsl");
                if (!codec)
                    return false;
                source << codec.rdbuf() << '\n';
            } else {
                source << line << '\n';
            }
        }
        shader.appendShaderCode(source.str());
        return shader.compileShader();
    }

    ShaderProgram* createGraphicsProgram(const std::string& vsPath, const std::string& fsPath) {
        Shader vs(GL_VERTEX_SHADER);
        if (!vs.createShaderFromFile(vsPath)) {
            std::cerr << "VS compile failed (" << vsPath << "):\n" << vs.shaderInfoLog() << "\n";
            return nullptr;
        }
        Shader fs(GL_FRAGMENT_SHADER);
        if (!compileFragment(fs, fsPath)) {
            std::cerr << "FS compile failed (" << fsPath << "):\n" << fs.shaderInfoLog() << "\n";
            return nullptr;
        }

        ShaderProgram* prog = new ShaderProgram();
        if (!prog->init() || !prog->attachShader(&vs) || !prog->attachShader(&fs) ||
            prog->checkStatus() != ShaderProgramStatus::READY) {
            delete prog;
            return nullptr;
        }
        prog->linkProgram();

        GLint linked = GL_FALSE;
        glGetProgramiv(prog->programId(), GL_LINK_STATUS, &linked);
        if (linked != GL_TRUE) {
            char log[2048];
            glGetProgramInfoLog(prog->programId(), sizeof(log), nullptr, log);
            std::cerr << "Link failed (" << vsPath << " + " << fsPath << "):\n" << log << "\n";
            delete prog;
            return nullptr;
        }

        vs.releaseShader();
        fs.releaseShader();
        return prog;
    }

    ShaderProgram* createComputeProgram(const std::string& csPath) {
        Shader cs(GL_COMPUTE_SHADER);
        if (!cs.createShaderFromFile(csPath)) {
            std::cerr << "CS compile failed (" << csPath << "):\n" << cs.shaderInfoLog() << "\n";
            return nullptr;
        }

        ShaderProgram* prog = new ShaderProgram();
        if (!prog->init() || !prog->attachShader(&cs) ||
            prog->checkStatus() != ShaderProgramStatus::READY) {
            delete prog;
            return nullptr;
        }
        prog->linkProgram();

        GLint linked = GL_FALSE;
        glGetProgramiv(prog->programId(), GL_LINK_STATUS, &linked);
        if (linked != GL_TRUE) {
            char log[2048];
            glGetProgramInfoLog(prog->programId(), sizeof(log), nullptr, log);
            std::cerr << "CS link failed (" << csPath << "):\n" << log << "\n";
            delete prog;
            return nullptr;
        }

        cs.releaseShader();
        return prog;
    }

} // namespace

bool initOutdoorShaders(OutdoorState& state) {
    state.cullProg = createComputeProgram("shaders/outdoor_cull.comp.glsl");
    state.scatterProg = createComputeProgram("shaders/outdoor_scatter.comp.glsl");
    state.csmCullProg = createComputeProgram("shaders/outdoor_csm_cull.comp.glsl");
    state.depthProg =
        createGraphicsProgram("shaders/outdoor_depth.vs.glsl", "shaders/outdoor_depth.fs.glsl");
    state.hizMipProg =
        createGraphicsProgram("shaders/outdoor_screen.vs.glsl", "shaders/outdoor_hiz_mip.fs.glsl");
    state.gbufferProg =
        createGraphicsProgram("shaders/outdoor_gbuffer.vs.glsl", "shaders/outdoor_gbuffer.fs.glsl");
    state.instancedGbufferProg = createGraphicsProgram("shaders/outdoor_instanced_gbuffer.vs.glsl",
                                                       "shaders/outdoor_instanced_gbuffer.fs.glsl");
    state.grassGbufferProg = createGraphicsProgram("shaders/outdoor_instanced_gbuffer.vs.glsl",
                                                   "shaders/outdoor_grass_gbuffer.fs.glsl");
    state.lightingProg =
        createGraphicsProgram("shaders/outdoor_screen.vs.glsl", "shaders/outdoor_lighting.fs.glsl");
    state.pointLightProg = createGraphicsProgram("shaders/outdoor_point_light.vs.glsl",
                                                 "shaders/outdoor_point_light.fs.glsl");
    state.forwardProg =
        createGraphicsProgram("shaders/outdoor_forward.vs.glsl", "shaders/outdoor_forward.fs.glsl");
    state.bloomBlurProg = createGraphicsProgram("shaders/outdoor_screen.vs.glsl",
                                                "shaders/outdoor_bloom_blur.fs.glsl");
    state.compositeProg = createGraphicsProgram("shaders/outdoor_screen.vs.glsl",
                                                "shaders/outdoor_composite.fs.glsl");

    if (!state.cullProg || !state.scatterProg || !state.csmCullProg || !state.depthProg ||
        !state.hizMipProg || !state.gbufferProg || !state.instancedGbufferProg ||
        !state.grassGbufferProg || !state.lightingProg || !state.pointLightProg ||
        !state.forwardProg || !state.bloomBlurProg || !state.compositeProg) {
        return false;
    }

    GLuint p = state.cullProg->programId();
    state.uCull.totalInstances = glGetUniformLocation(p, "u_totalInstances");
    state.uCull.meshStarts = glGetUniformLocation(p, "u_meshStarts");
    state.uCull.playerView = glGetUniformLocation(p, "u_playerView");
    state.uCull.playerProj = glGetUniformLocation(p, "u_playerProj");
    state.uCull.frustumPlanes = glGetUniformLocation(p, "u_frustumPlanes");
    state.uCull.otherView = glGetUniformLocation(p, "u_otherView");
    state.uCull.otherFocal = glGetUniformLocation(p, "u_otherFocal");
    state.uCull.lodCameraPos = glGetUniformLocation(p, "u_lodCameraPos");
    state.uCull.enableFrustum = glGetUniformLocation(p, "u_enableFrustum");
    state.uCull.enableHiZ = glGetUniformLocation(p, "u_enableHiZ");
    state.uCull.numHizLevels = glGetUniformLocation(p, "u_numHizLevels");
    state.uCull.hizSize = glGetUniformLocation(p, "u_hizSize");

    p = state.csmCullProg->programId();
    state.uCsmCull.shadowStart = glGetUniformLocation(p, "u_shadowStart");
    state.uCsmCull.shadowCount = glGetUniformLocation(p, "u_shadowCount");
    state.uCsmCull.shadowOffsets = glGetUniformLocation(p, "u_shadowOffsets");
    state.uCsmCull.csmPlanes = glGetUniformLocation(p, "u_csmPlanes");

    state.uHizMip.prevLevel = glGetUniformLocation(state.hizMipProg->programId(), "u_prevLevel");

    state.uGbuffer.enableNormalMap =
        glGetUniformLocation(state.gbufferProg->programId(), "u_enableNormalMap");

    p = state.lightingProg->programId();
    state.uLighting.pixelToWorld = glGetUniformLocation(p, "u_pixelToWorld");
    state.uLighting.cameraPos = glGetUniformLocation(p, "u_cameraPos");
    state.uLighting.playerViewMat = glGetUniformLocation(p, "u_playerViewMat");
    state.uLighting.playerProjMat = glGetUniformLocation(p, "u_playerProjMat");
    state.uLighting.lightVP = glGetUniformLocation(p, "u_lightVP");
    state.uLighting.enableCSM = glGetUniformLocation(p, "u_enableCSM");
    state.uLighting.visualizeCSM = glGetUniformLocation(p, "u_visualizeCSM");

    p = state.pointLightProg->programId();
    state.uPointLight.viewProjMat = glGetUniformLocation(p, "u_viewProjMat");
    state.uPointLight.pixelToWorld = glGetUniformLocation(p, "u_pixelToWorld");
    state.uPointLight.cameraPos = glGetUniformLocation(p, "u_cameraPos");

    p = state.bloomBlurProg->programId();
    state.uBloom.horizontal = glGetUniformLocation(p, "u_horizontal");
    state.uBloom.splitX = glGetUniformLocation(p, "u_splitX");

    p = state.compositeProg->programId();
    state.uComposite.pixelToWorld = glGetUniformLocation(p, "u_pixelToWorld[0]");
    state.uComposite.displayMode = glGetUniformLocation(p, "u_displayMode");
    state.uComposite.enableBloom = glGetUniformLocation(p, "u_enableBloom");
    state.uComposite.bloomStrength = glGetUniformLocation(p, "u_bloomStrength");
    state.uComposite.hizDisplayLevel = glGetUniformLocation(p, "u_hizDisplayLevel");
    state.uComposite.invPlayerProj = glGetUniformLocation(p, "u_invPlayerProj");
    state.uComposite.playerNormRect = glGetUniformLocation(p, "u_playerNormRect");

    return true;
}

void destroyOutdoorShaders(OutdoorState& state) {
    ShaderProgram** progs[] = {&state.scatterProg,          &state.cullProg,
                               &state.csmCullProg,          &state.depthProg,
                               &state.hizMipProg,           &state.gbufferProg,
                               &state.instancedGbufferProg, &state.lightingProg,
                               &state.pointLightProg,       &state.forwardProg,
                               &state.bloomBlurProg,        &state.compositeProg,
                               &state.grassGbufferProg};
    for (ShaderProgram** p : progs) {
        delete *p;
        *p = nullptr;
    }
}
