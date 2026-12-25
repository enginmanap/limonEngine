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

#include "GraphicsPipelineLayout.h"
#include "GraphicsPipelineStage.h"
#include "../GameObjects/Light.h"
#include "RenderMethods.h"

class World;
class GraphicsProgram;
class RenderMethodInterface;
class RenderProfileScope;

//a layout run for one world: the method instances are the world's, the textures, stages and programs the layout's
class GraphicsPipeline {
    GraphicsPipelineLayout* layout;//owned
    RenderMethods renderMethods;
    std::vector<std::vector<RenderMethods::RenderMethod>> stageMethods;//one list per layout stage, in its order
    const GraphicsPipelineLayout::StageInfo* lastStageInfo = nullptr;
    GraphicsInterface* graphicsWrapper;

    GraphicsPipeline(GraphicsPipelineLayout* layout, RenderMethods renderMethods, GraphicsInterface* graphicsWrapper) :
            layout(layout), renderMethods(std::move(renderMethods)), graphicsWrapper(graphicsWrapper) {}

    void activateStage(const GraphicsPipelineLayout::StageInfo &stageInfo, RenderProfileScope &stageScope);

public:
    //takes the layout, nullptr with errors if a method can't be made
    static std::unique_ptr<GraphicsPipeline> create(GraphicsPipelineLayout* layout, RenderMethods renderMethods, GraphicsInterface* graphicsWrapper, std::vector<std::string> &errors);

    //nullptr with errors if the file doesn't load or a method can't be made
    static std::unique_ptr<GraphicsPipeline> deserialize(const std::string &graphicsPipelineFileName, GraphicsInterface *graphicsWrapper, AssetManager *assetManager, OptionsUtil::Options *options,
                                         RenderMethods renderMethods, std::vector<std::string> &errors);

    //plugin render methods free their GPU resources here, so drop a pipeline only where its context is current
    ~GraphicsPipeline() {
        finalize();
        delete layout;
    }

    GraphicsPipeline(const GraphicsPipeline&) = delete;
    GraphicsPipeline& operator=(const GraphicsPipeline&) = delete;

    const GraphicsPipelineLayout &getLayout() const {
        return *layout;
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
