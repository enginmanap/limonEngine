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

#include "GraphicsPipelineStage.h"
#include "../GameObjects/Light.h"
#include "RenderMethods.h"

class World;
class GraphicsProgram;
class RenderMethodInterface;
class RenderProfileScope;

class GraphicsPipeline {
public:
    //nothing verifies the shaders match it, missing in the file means Encoded
    enum class ColorTextureInput {Encoded, Decoded, Any};

    struct StageInfo {
        uint32_t highestPriority = 999;//keeps the highest priority, used for render ordering, which is lower. priority 1 is higher priority then priority 10.
        std::shared_ptr<GraphicsPipelineStage> stage;
        bool clear = false;
        std::vector<RenderMethods::RenderMethod> renderMethods;
        std::vector<std::string> cameraTags;
        std::vector<std::string> renderTags;

        void addRenderMethod(RenderMethods::RenderMethod method) {
            auto insertionIterator = renderMethods.begin();
            for (; insertionIterator != renderMethods.end(); ++insertionIterator) {
                if(method.isClearsOwnLayers() && !insertionIterator->isClearsOwnLayers()) {
                    break;//clearing methods first, or they wipe what the combining ones drew
                }
                if(method.isClearsOwnLayers() == insertionIterator->isClearsOwnLayers() && insertionIterator->getPriority() > method.getPriority()) {
                    break;
                }
            }
            if(insertionIterator == renderMethods.end()) {
                highestPriority = method.getPriority();
                renderMethods.emplace_back(std::move(method));
                return;
            }
            //RenderMethod holds a HashedString with const members, so it is not assignable. vector::insert()
            //shifts elements via assignment, so the vector is rebuilt via move-construction instead.
            std::vector<RenderMethods::RenderMethod> newRenderMethods;
            newRenderMethods.reserve(renderMethods.size() + 1);
            for (auto iterator = renderMethods.begin(); iterator != insertionIterator; ++iterator) {
                newRenderMethods.emplace_back(std::move(*iterator));
            }
            newRenderMethods.emplace_back(std::move(method));
            for (auto iterator = insertionIterator; iterator != renderMethods.end(); ++iterator) {
                newRenderMethods.emplace_back(std::move(*iterator));
            }
            renderMethods = std::move(newRenderMethods);
        }

        uint32_t getHighestPriority() const {
            return highestPriority;
        }

        //on activation, or by one of its methods
        bool clearsTarget() const {
            for (const RenderMethods::RenderMethod &renderMethod : renderMethods) {
                if (renderMethod.isClearsOwnLayers()) {
                    return true;
                }
            }
            return clear;
        }

        //the screen is not in the outputs, comparing only those misses every stage that draws to it
        bool sharesTargetWith(const StageInfo &other) const {
            if (stage->isToScreen() && other.stage->isToScreen()) {
                return true;
            }
            for (const std::pair<const GraphicsInterface::FrameBufferAttachPoints, std::shared_ptr<Texture>> &output : stage->getOutputs()) {
                for (const std::pair<const GraphicsInterface::FrameBufferAttachPoints, std::shared_ptr<Texture>> &otherOutput : other.stage->getOutputs()) {
                    if (output.second == otherOutput.second) {
                        return true;
                    }
                }
            }
            return false;
        }

        void setHighestPriority(uint32_t highestPriority) {
            //the value set by this implies a dependency of this stage has higher priority, so it raises this stages priority with it
            StageInfo::highestPriority = highestPriority;
        }

        bool serialize(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *parentNode, OptionsUtil::Options *options);
        static bool
        deserialize(tinyxml2::XMLElement *stageInfoElement,
                    std::shared_ptr<AssetManager> assetManager,
                    std::unique_ptr<GraphicsPipeline> &pipeline,
                    const std::vector<std::shared_ptr<Texture>> &textures,
                    GraphicsPipeline::StageInfo &newStageInfo,
                    std::vector<std::string> &errors);
        std::vector<std::shared_ptr<GraphicsProgram>> programs;
    };
private:
    friend class SDL3Helper;
    GraphicsPipeline() = default;//used for deserialize
    GraphicsPipeline::StageInfo* lastStageInfo = nullptr;
    GraphicsInterface* graphicsWrapper = nullptr;

    void activateStage(StageInfo &stageInfo, RenderProfileScope &stageScope);

public:
    explicit GraphicsPipeline(RenderMethods renderMethods) : renderMethods(std::move(renderMethods)) {}

    //plugin render methods free their GPU resources here, so drop a pipeline only where its context is current
    ~GraphicsPipeline() {
        finalize();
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

    void addNewStage(const StageInfo& stageInformation) {
        for (const std::string &cameraTag: stageInformation.cameraTags) {
            std::map<std::string, std::vector<std::set<std::string>>>::iterator cameraEntry = cameraTagToRenderTagMap.find(cameraTag);
            if(cameraEntry == cameraTagToRenderTagMap.end() || cameraEntry->second.empty()) {
                std::vector<std::set<std::string>> newTagStruct;
                std::set<std::string> tempRenderTags;
                for(const std::string& renderTag:stageInformation.renderTags) {
                    tempRenderTags.insert(renderTag);
                }
                newTagStruct.push_back(tempRenderTags);
                cameraTagToRenderTagMap[cameraTag] = newTagStruct;
            } else {
                //there is already a camera entry
                std::set<std::string> tempRenderTags;
                for(const std::string& renderTag:stageInformation.renderTags) {
                    tempRenderTags.insert(renderTag);
                }
                cameraTagToRenderTagMap[cameraTag].push_back(tempRenderTags);
            }
        }
        pipelineStages.push_back(stageInformation);
    }

    //culling gives each object tag of the stages one bit of a TagMask, a pipeline with more can't be culled
    bool fitsObjectTagLimit(std::string &error) const;

    void addTexture(const std::shared_ptr<Texture>& texture) {
        textures.emplace_back(texture);
    }

    std::vector<StageInfo>& getStages() {
        return pipelineStages;
    };

    std::shared_ptr<Texture> getTexture(uint32_t serializeID) {
        for(std::shared_ptr<Texture> texture:this->textures) {
            if(texture->getSerializeID() == serializeID) {
                return texture;
            }
        }
        return nullptr;
    }

    void initialize();

    void setGraphicsWrapper(GraphicsInterface* gw) { graphicsWrapper = gw; }

    void render();
    void markNeededCameras();//the culling request, sets draw pending on the cameras. Culling skips the rest

    void reActivateLastStage() {
        //if something injected some state changes (Like editor) this will be need
        lastStageInfo->stage->activate(false);
    }

    void finalize();

    //nothing verifies true, a final shader that skips linearToOutputColor shows dark on a UNORM screen
    bool isLinearColorOutput() const {
        return linearColorOutput;
    }

    void setLinearColorOutput(bool linearColorOutput) {
        this->linearColorOutput = linearColorOutput;
    }

    ColorTextureInput getColorTextureInput() const {
        return colorTextureInput;
    }

    void setColorTextureInput(ColorTextureInput colorTextureInput) {
        this->colorTextureInput = colorTextureInput;
    }

    static const char* colorTextureInputName(ColorTextureInput colorTextureInput);
    //missing gives the default silently, an unknown value logs and gives the default
    static ColorTextureInput parseColorTextureInput(const char* name, const std::string &fileName);
    static bool parseLinearColorOutput(const char* name, const std::string &fileName);

    static bool acceptsColorTextureFormat(ColorTextureInput colorTextureInput, GraphicsInterface::ColorTextureFormat colorTextureFormat);

    //needs the stages loaded, it checks which ones draw to the screen
    bool acceptsScreenColorFormat(GraphicsInterface::ScreenColorFormat screenColorFormat) const;

    //the file is written by the node editor, which puts the graph this was built from next to it
    void serialize(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *parentElement, OptionsUtil::Options *options);

    //nullptr if any stage can't be loaded, a pipeline missing a stage could be missing the one that draws to screen
    static std::unique_ptr<GraphicsPipeline> deserialize(const std::string &graphicsPipelineFileName, GraphicsInterface *graphicsWrapper,  std::shared_ptr<AssetManager>, OptionsUtil::Options *options, RenderMethods renderMethods,
                                                         std::vector<std::string> &errors);

    //run after the stage order is final, units are picked so a texture stays put across stages and its binds get skipped
    bool assignTextureUnits(GraphicsInterface* graphicsInterface, std::string &error);

    void printTextureUnits(GraphicsInterface* graphicsInterface, const std::string &pipelineName) const;

    const std::vector<std::shared_ptr<Texture>> &getTextures() {
        return textures;
    };

    /**
     * Key is the camera tag
     * Value is a list, with each element is one stage
     * In that list, there is a set of tags, that are active for the stage
     * @return
     */
    const std::map<std::string, std::vector<std::set<std::string>>>& getCameraTagToRenderTagSetMap() const {
        return cameraTagToRenderTagMap;
    }

private:
    static bool isEngineOwnedSampler(const std::string &samplerName);
    static bool isReadByMoreStages(const std::pair<std::shared_ptr<Texture>, std::vector<size_t>> &left, const std::pair<std::shared_ptr<Texture>, std::vector<size_t>> &right);

    std::map<std::string, std::vector<std::set<std::string>>> cameraTagToRenderTagMap;//Per stage, we configure camera name(tag) and renderTags(objects to render). We should combine them and make accessible so culling can use the info.
    RenderMethods renderMethods;
    bool linearColorOutput = false;//missing in the file means false
    ColorTextureInput colorTextureInput = ColorTextureInput::Encoded;
    std::vector<StageInfo> pipelineStages;
    std::vector<std::shared_ptr<Texture>> textures;
};

#endif //LIMONENGINE_GRAPHICSPIPELINE_H
