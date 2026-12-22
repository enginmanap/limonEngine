//
// Created by Engin Manap on 2/12/2026.
//

#ifndef LIMONENGINE_BUILTINRENDERMETHODS_HPP
#define LIMONENGINE_BUILTINRENDERMETHODS_HPP

#include <iostream>
#include <algorithm>
#include <vector>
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
        for (uint32_t cameraIndex = 0; cameraIndex < context.getCameraCount(); ++cameraIndex) {
            const RenderList* renderList = context.getCameraEntry(cameraIndex).renderList;
            if (renderList != nullptr && !renderList->isEmpty()) {
                return true;
            }
        }
        return false;
    }

    void render(GraphicsProgram* program, const PipelineRenderContext &context) {
        for (uint32_t cameraIndex = 0; cameraIndex < context.getRenderListCount(); ++cameraIndex) {
            RenderListInternals::RenderListAccess* renderList = context.getRenderList(cameraIndex);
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

//the stagger is this method's: cascade 0 on every tick, the others on their turn
class DirectionalShadows final : public BuiltInRenderMethod<DirectionalShadows> {
    OptionsUtil::Options::Option<long> cascadeCountOption;
    OptionsUtil::Options::Option<std::vector<long>> staggerIntervalsOption;
    OptionsUtil::Options::Option<std::vector<long>> staggerOffsetsOption;
    std::vector<long> staggerIntervals;
    std::vector<long> staggerOffsets;

    bool shouldDraw(const PipelineRenderContext &context, uint32_t cameraIndex) const {
        if ((long)context.getLightLayer(cameraIndex) >= cascadeCountOption.get()) {//the light made its cameras with the count it had then
            return false;
        }
        return context.isDrawPending(cameraIndex) || !context.shouldClearOwnLayers();
    }

public:
    static constexpr const char* NAME = "All directional shadows";
    DirectionalShadows(GraphicsInterface* graphicsInterface, LimonAPI* limonAPI) : BuiltInRenderMethod(graphicsInterface, limonAPI),
            cascadeCountOption(graphicsInterface->getOptions()->getOption<long>(HASH("shadow_cascadeCount"))),
            staggerIntervalsOption(graphicsInterface->getOptions()->getOption<std::vector<long>>(HASH("shadow_cascadeStaggerIntervals"))),
            staggerOffsetsOption(graphicsInterface->getOptions()->getOption<std::vector<long>>(HASH("shadow_cascadeStaggerOffsets"))) {}
    std::string getName() const override { return NAME; }
    uint32_t getPriority() const override { return 2; }
    bool canClearOwnLayers() const override { return true; }

    bool needsCulling(const RenderContext &context, uint32_t cameraIndex) override {
        if (cameraIndex == 0) {//read once per request, the options can change in between
            staggerIntervals = staggerIntervalsOption.isUsable() ? staggerIntervalsOption.get() : std::vector<long>();
            staggerOffsets = staggerOffsetsOption.isUsable() ? staggerOffsetsOption.get() : std::vector<long>();
        }
        if (!context.shouldClearOwnLayers()) {
            return true;//the stage clears every cascade every frame, a skipped one would lose its depth
        }
        const int64_t ticksSinceDrawn = context.getTicksSinceDrawn(cameraIndex);
        const uint32_t cascadeIndex = context.getLightLayer(cameraIndex);
        if (ticksSinceDrawn == -1 || cascadeIndex == 0) {
            return true;
        }
        if (cascadeIndex - 1 >= staggerIntervals.size() || cascadeIndex - 1 >= staggerOffsets.size() || staggerIntervals[cascadeIndex - 1] <= 0) {
            return true;//no stagger set for it
        }
        //a frame can cover more than one tick, a turn that came in any of them counts
        const int64_t interval = staggerIntervals[cascadeIndex - 1];
        const int64_t ticksSinceTurn = (((int64_t)context.getTick() - staggerOffsets[cascadeIndex - 1]) % interval + interval) % interval;//% keeps the sign, early ticks are below the offset
        return ticksSinceTurn < ticksSinceDrawn;
    }

    //a cascade without casters still counts, it has to be cleared
    bool wouldRender(const PipelineRenderContext &context) const {
        for (uint32_t cameraIndex = 0; cameraIndex < context.getCameraCount(); ++cameraIndex) {
            if (shouldDraw(context, cameraIndex)) {
                return true;
            }
        }
        return false;
    }

    void render(GraphicsProgram* program [[gnu::unused]], const PipelineRenderContext &context) {
        int32_t directionalLightIndex = -1;
        for (uint32_t cameraIndex = 0; cameraIndex < context.getCameraCount(); ++cameraIndex) {
            if (directionalLightIndex == -1) {
                directionalLightIndex = context.getLightIndex(cameraIndex);
            } else if (context.getLightIndex(cameraIndex) != directionalLightIndex) {//cameras come light by light, the first light's cascades are done
                std::cerr << "only one directional light is supported since CSM, this will not work correctly" << std::endl;
                break;
            }
            if (!shouldDraw(context, cameraIndex)) {
                continue;
            }
            context.clearOwnLayers(cameraIndex);
            context.attachOwnLayers(cameraIndex);
            context.drawLight(cameraIndex);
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

    //every active light is drawn every frame, one without casters still has to be cleared
    bool wouldRender(const PipelineRenderContext &context) const {
        return context.getCameraCount() != 0;
    }

    void render(GraphicsProgram* program [[gnu::unused]], const PipelineRenderContext &context) {
        for (uint32_t cameraIndex = 0; cameraIndex < context.getCameraCount(); ++cameraIndex) {
            context.clearOwnLayers(cameraIndex);
            context.attachOwnLayers(cameraIndex);
            context.drawLight(cameraIndex);
        }
    }
};

class Quad final : public BuiltInRenderMethod<Quad> {
public:
    static constexpr const char* NAME = "Render quad";
    using BuiltInRenderMethod::BuiltInRenderMethod;
    std::string getName() const override { return NAME; }
    uint32_t getPriority() const override { return 10; }
    bool needsCulling(const RenderContext &context [[gnu::unused]], uint32_t cameraIndex [[gnu::unused]]) override { return false; }//draws no list
    void render(GraphicsProgram* program [[gnu::unused]], const PipelineRenderContext &context) {
        context.drawFullScreenQuad();
    }
};

struct WorldContentMethodInfo {
    WorldContent content;
    const char* name;//saved in pipeline files, never rename
    uint32_t priority;
};

//one row per WorldContent, in its order
constexpr WorldContentMethodInfo WORLD_CONTENT_METHODS[] = {
        {WorldContent::SKY,                   "Render Sky",                   20},
        {WorldContent::PARTICLE_EMITTERS,     "Render Particle Emitters",     13},
        {WorldContent::GPU_PARTICLE_EMITTERS, "Render GPU Particle Emitters", 14},
        {WorldContent::GUI_IMAGES,            "Render GUI Images",            21},
        {WorldContent::GUI_TEXTS,             "Render GUI Texts",             22},
        {WorldContent::DEBUG_INFORMATION,     "Render Debug Information",     24},
        {WorldContent::EDITOR,                "Render Editor",                90},
};

template<WorldContent CONTENT>
class WorldContentMethod final : public BuiltInRenderMethod<WorldContentMethod<CONTENT>> {
    static_assert(WORLD_CONTENT_METHODS[static_cast<size_t>(CONTENT)].content == CONTENT, "WORLD_CONTENT_METHODS rows must follow the WorldContent order");
public:
    static constexpr const char* NAME = WORLD_CONTENT_METHODS[static_cast<size_t>(CONTENT)].name;
    using BuiltInRenderMethod<WorldContentMethod<CONTENT>>::BuiltInRenderMethod;
    std::string getName() const override { return NAME; }
    uint32_t getPriority() const override { return WORLD_CONTENT_METHODS[static_cast<size_t>(CONTENT)].priority; }
    bool wouldRender(const PipelineRenderContext &context) const { return context.hasWorldContent(CONTENT); }
    bool needsCulling(const RenderContext &context [[gnu::unused]], uint32_t cameraIndex [[gnu::unused]]) override { return false; }//draws no list
    void render(GraphicsProgram* program [[gnu::unused]], const PipelineRenderContext &context) {
        context.drawWorldContent(CONTENT);
    }
};

}

#endif //LIMONENGINE_BUILTINRENDERMETHODS_HPP
