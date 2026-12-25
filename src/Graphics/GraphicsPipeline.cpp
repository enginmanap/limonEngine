//
// Created by engin on 31.03.2019.
//

#include "GraphicsPipeline.h"
#include "limonAPI/Graphics/GraphicsProgram.h"
#include "limonAPI/Graphics/RenderMethodInterface.h"
#include "Utils/StringUtils.hpp"
#include "../LimonFileSystem.h"
#include "../Profiler/RenderProfileScope.h"
#include "../Profiler/ProfilerMacros.h"

std::unique_ptr<GraphicsPipeline> GraphicsPipeline::loadForWorld(const std::string &fileName, AssetManager *assetManager, RenderMethods renderMethods,
                                                                 std::vector<std::string> &errors) {
    const std::vector<std::string> files = {LimonFileSystem::normalizePath(fileName)};//the editor's file name is typed, a second spelling would be a second asset
    std::shared_ptr<GraphicsPipelineAsset> pipelineAsset = assetManager->loadAsset<GraphicsPipelineAsset>(files);
    if (pipelineAsset->getLayout() == nullptr) {
        errors.insert(errors.end(), pipelineAsset->getLoadErrors().begin(), pipelineAsset->getLoadErrors().end());
        assetManager->freeAsset(files);
        return nullptr;
    }
    if (!pipelineAsset->isBuiltWithCurrentOptions()) {
        pipelineAsset->rebuildWithCurrentOptions();
    }

    GraphicsInterface* graphicsWrapper = assetManager->getGraphicsWrapper();
    std::unique_ptr<GraphicsPipeline> pipeline(new GraphicsPipeline(assetManager, std::move(pipelineAsset), std::move(renderMethods)));
    for (const GraphicsPipelineLayout::StageInfo &stageInfo : pipeline->getLayout().getStages()) {
        std::vector<HashUtil::HashedString> hashedRenderTags;
        for (const std::string &renderTag : stageInfo.renderTags) {
            hashedRenderTags.emplace_back(renderTag);
        }
        const std::string cameraName = StringUtils::join(stageInfo.cameraTags, ",");
        const RenderOrder renderOrder = stageInfo.stage->isBlendEnabled() ? RenderOrder::BACK_TO_FRONT : RenderOrder::FRONT_TO_BACK;
        std::vector<RenderMethods::RenderMethod> methods;
        for (const GraphicsPipelineLayout::RenderMethodDescription &description : stageInfo.methods) {
            bool isFound = true;
            RenderMethods::RenderMethod method = pipeline->renderMethods.getRenderMethod(graphicsWrapper, description.name, description.program, isFound);
            if (!isFound) {//the layout checked the registration, so its factory returned nothing
                std::cerr << "Render method '" << description.name << "' is registered but can't be created. Exiting." << std::endl;
                exit(-1);
            }
            method.setRenderTags(hashedRenderTags);
            method.setCameraName(cameraName);
            method.setRenderOrder(renderOrder);
            method.setParameters(description.parameters);
            method.setClearsOwnLayers(description.clearsOwnLayers);
            methods.emplace_back(std::move(method));
        }
        pipeline->stageMethods.emplace_back(std::move(methods));
    }
    return pipeline;//not initialized, World::makePipelineCurrent does that
}

void GraphicsPipeline::initialize() {
    const std::vector<GraphicsPipelineLayout::StageInfo> &stages = getLayout().getStages();
    for (size_t stageIndex = 0; stageIndex < stages.size(); ++stageIndex) {
        stages[stageIndex].stage->activate(stages[stageIndex].clear);
        for (RenderMethods::RenderMethod &renderMethod : stageMethods[stageIndex]) {
            if (!renderMethod.getInitialized()) {//initRender runs once per finalize
                renderMethod.initialize();
            }
        }
    }
}

void GraphicsPipeline::markNeededCameras() {
    PROFILE_VISIBILITY("GraphicsPipeline::markNeededCameras");
    const std::vector<GraphicsPipelineLayout::StageInfo> &stages = getLayout().getStages();
    for (size_t stageIndex = 0; stageIndex < stages.size(); ++stageIndex) {
        for (RenderMethods::RenderMethod &renderMethod : stageMethods[stageIndex]) {
            PipelineRenderContext& context = renderMethods.fillRenderContextFor(renderMethod, stages[stageIndex].stage.get(), false);
            for (uint32_t cameraIndex = 0; cameraIndex < context.getCameraCount(); ++cameraIndex) {
                if (renderMethod.needsCulling(context, cameraIndex)) {
                    context.getCameraEntry(cameraIndex).camera->setDrawPending(true);//never set to false here, one still pending from a request no frame followed has to be culled again
                }
            }
            context.clear();
        }
    }
}

void GraphicsPipeline::activateStage(const GraphicsPipelineLayout::StageInfo &stageInfo, RenderProfileScope &stageScope) {
    lastStageInfo = &stageInfo;//previews reactivate it, so only a stage that ran
    stageScope.beginStage(*stageInfo.stage, stageInfo.clear);
    PROFILE_RENDERING("GraphicsPipeline::activateStage");//framebuffer switch and clear, apart from what the methods draw
    stageInfo.stage->activate(stageInfo.clear);
}

void GraphicsPipeline::render() {
    const std::vector<GraphicsPipelineLayout::StageInfo> &stages = getLayout().getStages();
    for (size_t stageIndex = 0; stageIndex < stages.size(); ++stageIndex) {
        const GraphicsPipelineLayout::StageInfo &stageInfo = stages[stageIndex];
        //a stage that nothing draws to and nothing clears is never activated, its outputs stay as they are
        RenderProfileScope stageScope(graphicsWrapper);
        bool isActivated = false;
        if (stageInfo.clear) {
            activateStage(stageInfo, stageScope);//a Force stage clears even with no work, its readers may need the clear
            isActivated = true;
        }
        for (RenderMethods::RenderMethod &renderMethod : stageMethods[stageIndex]) {
            PipelineRenderContext& context = renderMethods.fillRenderContextFor(renderMethod, stageInfo.stage.get(), true);
            if (!renderMethod.hasWork(context)) {
                context.clear();
                continue;
            }
            if (!isActivated) {
                activateStage(stageInfo, stageScope);
                isActivated = true;
            }
            RenderProfileScope methodScope(graphicsWrapper, renderMethod.getName(), renderMethod.getGlslProgram().get(),
                                           renderMethod.getCameraName(), renderMethod.getRenderTags());
            renderMethod(context);
            context.clear();
        }
    }
}

void GraphicsPipeline::finalize() {
    for (std::vector<RenderMethods::RenderMethod> &methods : stageMethods) {//no stage activation, the pipeline that replaced this one may be the bound one
        for (RenderMethods::RenderMethod &renderMethod : methods) {
            renderMethod.finalize();
        }
    }
}
