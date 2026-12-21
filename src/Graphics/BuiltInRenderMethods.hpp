//
// Created by Engin Manap on 2/12/2026.
//

#ifndef LIMONENGINE_BUILTINRENDERMETHODS_HPP
#define LIMONENGINE_BUILTINRENDERMETHODS_HPP

#include <iostream>
#include <limonAPI/Graphics/RenderMethodInterface.h>
#include "PipelineRenderContext.h"
#include "../Camera/Camera.h"
#include "../Occlusion/RenderList.h"

//registered in RenderMethods.cpp, register nothing here: every file including this would register them again
namespace BuiltInRenderMethods {

//built-ins get the engine's context, whose types are all final, so their calls into it and the render lists are direct
template<typename Method>
class BuiltInRenderMethod : public RenderMethodInterface {
public:
    BuiltInRenderMethod(GraphicsInterface* graphicsInterface, LimonAPI* limonAPI) : RenderMethodInterface(graphicsInterface, limonAPI) {}

    std::vector<LimonTypes::GenericParameter> getParameters() const override { return {}; }
    bool canClearOwnLayers() const override { return false; }

    void renderFrame(GraphicsProgram* program, const RenderContext &context) final {
        static_cast<Method*>(this)->render(program, static_cast<const PipelineRenderContext&>(context));//the engine passes nothing else
    }

    bool hasWork(const RenderContext &context) const final {
        return static_cast<const Method*>(this)->wouldRender(static_cast<const PipelineRenderContext&>(context));
    }

    bool wouldRender(const PipelineRenderContext &context [[gnu::unused]]) const { return true; }//a method with its own hides this
};

class TaggedObjects final : public BuiltInRenderMethod<TaggedObjects> {
public:
    static constexpr const char* NAME = "Render Tagged Objects";
    using BuiltInRenderMethod::BuiltInRenderMethod;
    std::string getName() const override { return NAME; }
    uint32_t getPriority() const override { return 5; }

    bool wouldRender(const PipelineRenderContext &context) const {
        for (uint32_t entryIndex = 0; entryIndex < context.getCameraCount(); ++entryIndex) {
            const RenderList* renderList = context.getCameraEntry(entryIndex).renderList;
            if (renderList != nullptr && !renderList->isEmpty()) {
                return true;
            }
        }
        return false;
    }

    void render(GraphicsProgram* program, const PipelineRenderContext &context) {
        for (uint32_t renderListIndex = 0; renderListIndex < context.getRenderListCount(); ++renderListIndex) {
            RenderListInternals::RenderListAccess* renderList = context.getRenderList(renderListIndex);
            if (renderList == nullptr) {
                continue;
            }
            if (program->isMaterialRequired()) {
                for (RenderListInternals::MeshInstanceGroupWithMaterialImplementation& group : renderList->groupByMeshAndMaterial()) {
                    group.draw(program);
                }
            } else {
                for (RenderListInternals::MeshInstanceGroupImplementation& group : renderList->groupByMeshIgnoringMaterials()) {
                    group.draw(program);
                }
            }
        }
    }
};

class DirectionalShadows final : public BuiltInRenderMethod<DirectionalShadows> {
    OptionsUtil::Options::Option<long> cascadeCountOption;
public:
    static constexpr const char* NAME = "All directional shadows";
    DirectionalShadows(GraphicsInterface* graphicsInterface, LimonAPI* limonAPI) : BuiltInRenderMethod(graphicsInterface, limonAPI),
            cascadeCountOption(graphicsInterface->getOptions()->getOption<long>(HASH("shadow_cascadeCount"))) {}
    std::string getName() const override { return NAME; }
    uint32_t getPriority() const override { return 2; }
    bool canClearOwnLayers() const override { return true; }

    //a cascade without casters still counts, it has to be cleared
    bool wouldRender(const PipelineRenderContext &context) const {
        long cascadeCount = cascadeCountOption.get();
        for (uint32_t entryIndex = 0; entryIndex < context.getCameraCount(); ++entryIndex) {
            const PipelineRenderContext::CameraEntry& cameraEntry = context.getCameraEntry(entryIndex);
            if ((long)cameraEntry.lightLayer < cascadeCount && cameraEntry.camera->isDirty()) {
                return true;
            }
        }
        return false;
    }

    void render(GraphicsProgram* program [[gnu::unused]], const PipelineRenderContext &context) {
        long cascadeCount = cascadeCountOption.get();
        int32_t directionalLightIndex = -1;
        for (uint32_t entryIndex = 0; entryIndex < context.getCameraCount(); ++entryIndex) {
            const PipelineRenderContext::CameraEntry& cameraEntry = context.getCameraEntry(entryIndex);
            if (directionalLightIndex == -1) {
                directionalLightIndex = cameraEntry.lightIndex;
            } else if (cameraEntry.lightIndex != directionalLightIndex) {//entries come light by light, the first light's cascades are done
                std::cerr << "only one directional light is supported since CSM, this will not work correctly" << std::endl;
                break;
            }
            if ((long)cameraEntry.lightLayer >= cascadeCount) {//the light made its cameras with the count it had then
                continue;
            }
            if (!cameraEntry.camera->isDirty()) {//a cascade skipped by the stagger keeps its layer
                continue;
            }
            context.clearOwnLayers(entryIndex);
            context.attachOwnLayers(entryIndex);
            context.drawLight(entryIndex);
        }
    }
};

class PointShadows final : public BuiltInRenderMethod<PointShadows> {
public:
    static constexpr const char* NAME = "All point shadows";
    using BuiltInRenderMethod::BuiltInRenderMethod;
    std::string getName() const override { return NAME; }
    uint32_t getPriority() const override { return 1; }
    bool canClearOwnLayers() const override { return true; }

    //a light without casters still counts, it has to be cleared
    bool wouldRender(const PipelineRenderContext &context) const {
        for (uint32_t entryIndex = 0; entryIndex < context.getCameraCount(); ++entryIndex) {
            if (context.getCameraEntry(entryIndex).camera->isDirty()) {
                return true;
            }
        }
        return false;
    }

    void render(GraphicsProgram* program [[gnu::unused]], const PipelineRenderContext &context) {
        for (uint32_t entryIndex = 0; entryIndex < context.getCameraCount(); ++entryIndex) {
            if (!context.getCameraEntry(entryIndex).camera->isDirty()) {
                continue;
            }
            context.clearOwnLayers(entryIndex);
            context.attachOwnLayers(entryIndex);
            context.drawLight(entryIndex);
        }
    }
};

class Quad final : public BuiltInRenderMethod<Quad> {
public:
    static constexpr const char* NAME = "Render quad";
    using BuiltInRenderMethod::BuiltInRenderMethod;
    std::string getName() const override { return NAME; }
    uint32_t getPriority() const override { return 10; }
    void render(GraphicsProgram* program [[gnu::unused]], const PipelineRenderContext &context) {
        context.drawFullScreenQuad();
    }
};

class ParticleEmitters final : public BuiltInRenderMethod<ParticleEmitters> {
public:
    static constexpr const char* NAME = "Render Particle Emitters";
    using BuiltInRenderMethod::BuiltInRenderMethod;
    std::string getName() const override { return NAME; }
    uint32_t getPriority() const override { return 13; }
    bool wouldRender(const PipelineRenderContext &context) const { return context.hasParticleEmitters(); }
    void render(GraphicsProgram* program [[gnu::unused]], const PipelineRenderContext &context) {
        context.drawParticleEmitters();
    }
};

class GPUParticleEmitters final : public BuiltInRenderMethod<GPUParticleEmitters> {
public:
    static constexpr const char* NAME = "Render GPU Particle Emitters";
    using BuiltInRenderMethod::BuiltInRenderMethod;
    std::string getName() const override { return NAME; }
    uint32_t getPriority() const override { return 14; }
    bool wouldRender(const PipelineRenderContext &context) const { return context.hasGPUParticleEmitters(); }
    void render(GraphicsProgram* program [[gnu::unused]], const PipelineRenderContext &context) {
        context.drawGPUParticleEmitters();
    }
};

class Sky final : public BuiltInRenderMethod<Sky> {
public:
    static constexpr const char* NAME = "Render Sky";
    using BuiltInRenderMethod::BuiltInRenderMethod;
    std::string getName() const override { return NAME; }
    uint32_t getPriority() const override { return 20; }
    bool wouldRender(const PipelineRenderContext &context) const { return context.hasSky(); }
    void render(GraphicsProgram* program [[gnu::unused]], const PipelineRenderContext &context) {
        context.drawSky();
    }
};

class GUIImages final : public BuiltInRenderMethod<GUIImages> {
public:
    static constexpr const char* NAME = "Render GUI Images";
    using BuiltInRenderMethod::BuiltInRenderMethod;
    std::string getName() const override { return NAME; }
    uint32_t getPriority() const override { return 21; }
    void render(GraphicsProgram* program [[gnu::unused]], const PipelineRenderContext &context) {
        context.drawGUIImages();
    }
};

class GUITexts final : public BuiltInRenderMethod<GUITexts> {
public:
    static constexpr const char* NAME = "Render GUI Texts";
    using BuiltInRenderMethod::BuiltInRenderMethod;
    std::string getName() const override { return NAME; }
    uint32_t getPriority() const override { return 22; }
    void render(GraphicsProgram* program [[gnu::unused]], const PipelineRenderContext &context) {
        context.drawGUITexts();
    }
};

class DebugInformation final : public BuiltInRenderMethod<DebugInformation> {
public:
    static constexpr const char* NAME = "Render Debug Information";
    using BuiltInRenderMethod::BuiltInRenderMethod;
    std::string getName() const override { return NAME; }
    uint32_t getPriority() const override { return 24; }
    bool wouldRender(const PipelineRenderContext &context) const { return context.hasDebugInformation(); }
    void render(GraphicsProgram* program [[gnu::unused]], const PipelineRenderContext &context) {
        context.drawDebugInformation();
    }
};

class Editor final : public BuiltInRenderMethod<Editor> {
public:
    static constexpr const char* NAME = "Render Editor";
    using BuiltInRenderMethod::BuiltInRenderMethod;
    std::string getName() const override { return NAME; }
    uint32_t getPriority() const override { return 90; }
    bool wouldRender(const PipelineRenderContext &context) const { return context.hasEditorWork(); }
    void render(GraphicsProgram* program [[gnu::unused]], const PipelineRenderContext &context) {
        context.drawEditor();
    }
};

}

#endif //LIMONENGINE_BUILTINRENDERMETHODS_HPP
