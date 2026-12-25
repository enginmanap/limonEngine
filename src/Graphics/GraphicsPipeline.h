//
// Created by engin on 31.03.2019.
//

#ifndef LIMONENGINE_GRAPHICSPIPELINE_H
#define LIMONENGINE_GRAPHICSPIPELINE_H


#include <utility>
#include <vector>
#include <functional>
#include <memory>
#include <Assets/AssetManager.h>
#include <Assets/GraphicsPipelineAsset.h>

#include "GraphicsPipelineLayout.h"
#include "GraphicsPipelineStage.h"
#include "../GameObjects/Light.h"
#include "RenderMethods.h"

class World;
class GraphicsProgram;
class RenderMethodInterface;
class RenderProfileScope;

//a pipeline file run by one world: the method instances are the world's, the textures, stages and programs are the asset's.
//Worlds share those, what a paused world left in the textures is gone when it resumes
class GraphicsPipeline {
    AssetManager* assetManager;
    std::shared_ptr<GraphicsPipelineAsset> pipelineAsset;
    uint32_t methodsMadeForBuild;//stageMethods fit the stages of this build only
    RenderMethods renderMethods;
    std::vector<std::vector<RenderMethods::RenderMethod>> stageMethods;//one list per layout stage, in its order
    const GraphicsPipelineLayout::StageInfo* lastStageInfo = nullptr;
    GraphicsInterface* graphicsWrapper;

    GraphicsPipeline(AssetManager* assetManager, std::shared_ptr<GraphicsPipelineAsset> pipelineAsset, RenderMethods renderMethods) :
            assetManager(assetManager), pipelineAsset(std::move(pipelineAsset)), methodsMadeForBuild(this->pipelineAsset->getBuildNumber()),
            renderMethods(std::move(renderMethods)), graphicsWrapper(assetManager->getGraphicsWrapper()) {}

    void activateStage(const GraphicsPipelineLayout::StageInfo &stageInfo, RenderProfileScope &stageScope);

public:
    //rebuilds a loaded file if its options changed, so only between frames. nullptr with errors if the file can't be used
    static std::unique_ptr<GraphicsPipeline> loadForWorld(const std::string &fileName, AssetManager *assetManager, RenderMethods renderMethods,
                                                          std::vector<std::string> &errors);

    //plugin render methods free their GPU resources here, so drop a pipeline only where its context is current
    ~GraphicsPipeline() {
        finalize();
        assetManager->freeAsset({pipelineAsset->getAssetName()});
    }

    GraphicsPipeline(const GraphicsPipeline&) = delete;
    GraphicsPipeline& operator=(const GraphicsPipeline&) = delete;

    const GraphicsPipelineLayout &getLayout() const {
        return *pipelineAsset->getLayout();
    }

    const std::string &getFileName() const {
        return pipelineAsset->getAssetName();
    }

    //true once the asset was built again or should be, load the file again instead of rendering with this one
    bool isOutdated() const {
        return methodsMadeForBuild != pipelineAsset->getBuildNumber() || !pipelineAsset->isBuiltWithCurrentOptions();
    }

    const RenderMethods &getRenderMethods() const {
        return renderMethods;
    }

    //built on each call, plugins can register render methods after a pipeline is made
    static std::vector<std::string> getRenderMethodNames() {
        std::vector<std::string> names = RenderMethods::getUnregisteredRenderMethodNames();
        std::vector<std::string> pluginNames = RenderMethodInterface::getRenderMethodNames();
        names.insert(names.end(), pluginNames.begin(), pluginNames.end());
        return names;
    }

    void initialize();

    void render();
    void markNeededCameras();//the culling request, sets draw pending on the cameras. Culling skips the rest

    void reActivateLastStage() {
        //if something injected some state changes (Like editor) this will be need
        lastStageInfo->stage->activate(false);
    }

    void finalize();
};

#endif //LIMONENGINE_GRAPHICSPIPELINE_H
