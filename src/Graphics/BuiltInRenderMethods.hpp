//
// Created by Engin Manap on 2/12/2026.
//

#ifndef LIMONENGINE_BUILTINRENDERMETHODS_HPP
#define LIMONENGINE_BUILTINRENDERMETHODS_HPP

#include <limonAPI/Graphics/RenderMethodInterface.h>
#include "PipelineRenderContext.h"

//registered in RenderMethods.cpp, register nothing here: every file including this would register them again
namespace BuiltInRenderMethods {

//built-ins get the engine's context, whose types are all final, so their calls into it and the render lists are direct
template<typename Method>
class BuiltInRenderMethod : public RenderMethodInterface {
public:
    BuiltInRenderMethod(GraphicsInterface* graphicsInterface, LimonAPI* limonAPI) : RenderMethodInterface(graphicsInterface, limonAPI) {}

    std::vector<LimonTypes::GenericParameter> getParameters() const override { return {}; }

    void renderFrame(GraphicsProgram* program, const RenderContext &context) final {
        static_cast<Method*>(this)->render(program, static_cast<const PipelineRenderContext&>(context));//the engine passes nothing else
    }
};

class TaggedObjects final : public BuiltInRenderMethod<TaggedObjects> {
public:
    static constexpr const char* NAME = "Render Tagged Objects";
    using BuiltInRenderMethod::BuiltInRenderMethod;
    std::string getName() const override { return NAME; }
    uint32_t getPriority() const override { return 5; }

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
    void render(GraphicsProgram* program [[gnu::unused]], const PipelineRenderContext &context) {
        context.drawEditor();
    }
};

}

#endif //LIMONENGINE_BUILTINRENDERMETHODS_HPP
