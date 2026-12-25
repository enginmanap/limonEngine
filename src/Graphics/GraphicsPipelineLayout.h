//
// Created by engin on 24.12.2026.
//

#ifndef LIMONENGINE_GRAPHICSPIPELINELAYOUT_H
#define LIMONENGINE_GRAPHICSPIPELINELAYOUT_H

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include <tinyxml2.h>
#include "GraphicsPipelineStage.h"
#include "limonAPI/LimonTypes.h"

class AssetManager;
class GraphicsProgram;
class GraphicsInterface;
class Texture;
namespace OptionsUtil {
    class Options;
}

//what a render pipeline file describes: textures, stages, their programs and the methods they run. It can't render,
//a GraphicsPipeline makes the method instances for one world from it
class GraphicsPipelineLayout {
public:
    //nothing verifies the shaders match it, missing in the file means Encoded
    enum class ColorTextureInput {Encoded, Decoded, Any};

    struct RenderMethodDescription {
        std::string name;
        std::shared_ptr<GraphicsProgram> program;
        std::vector<LimonTypes::GenericParameter> parameters;
        uint32_t priority = 0;//from the method's registration
        bool clearsOwnLayers = false;//the node's Method clears
    };

    struct StageInfo {
        uint32_t highestPriority = 999;//keeps the highest priority, used for render ordering, which is lower. priority 1 is higher priority then priority 10.
        std::shared_ptr<GraphicsPipelineStage> stage;
        bool clear = false;
        std::vector<RenderMethodDescription> methods;
        std::vector<std::string> cameraTags;
        std::vector<std::string> renderTags;
        std::vector<std::shared_ptr<GraphicsProgram>> programs;

        void addMethod(const RenderMethodDescription &method) {
            std::vector<RenderMethodDescription>::iterator insertionIterator = methods.begin();
            for (; insertionIterator != methods.end(); ++insertionIterator) {
                if(method.clearsOwnLayers && !insertionIterator->clearsOwnLayers) {
                    break;//clearing methods first, or they wipe what the combining ones drew
                }
                if(method.clearsOwnLayers == insertionIterator->clearsOwnLayers && insertionIterator->priority > method.priority) {
                    break;
                }
            }
            if(insertionIterator == methods.end()) {
                highestPriority = method.priority;
            }
            methods.insert(insertionIterator, method);
        }

        uint32_t getHighestPriority() const {
            return highestPriority;
        }

        //on activation, or by one of its methods
        bool clearsTarget() const {
            for (const RenderMethodDescription &method : methods) {
                if (method.clearsOwnLayers) {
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

        bool serialize(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *parentNode, OptionsUtil::Options *options) const;
        static bool deserialize(tinyxml2::XMLElement *stageInfoElement, AssetManager *assetManager, const std::vector<std::shared_ptr<Texture>> &textures,
                                StageInfo &newStageInfo, std::vector<std::string> &errors);
    };

    //false with an error for a name no method is registered with, or Method clears on one that can't clear its own layers
    static bool describeMethod(const std::string &methodName, const std::shared_ptr<GraphicsProgram> &program,
                               const std::vector<LimonTypes::GenericParameter> &parameters, bool clearsOwnLayers,
                               RenderMethodDescription &description, std::string &error);

    void addNewStage(const StageInfo& stageInformation);

    //culling gives each object tag of the stages one bit of a TagMask, a pipeline with more can't be culled
    bool fitsObjectTagLimit(std::string &error) const;

    void addTexture(const std::shared_ptr<Texture>& texture) {
        textures.emplace_back(texture);
    }

    std::vector<StageInfo>& getStages() {
        return pipelineStages;
    }

    const std::vector<StageInfo>& getStages() const {
        return pipelineStages;
    }

    const std::vector<std::shared_ptr<Texture>> &getTextures() const {
        return textures;
    }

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
    void serialize(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *parentElement, OptionsUtil::Options *options) const;

    //nullptr with errors if any stage can't be loaded, a pipeline missing a stage could be missing the one that draws to screen. The caller owns it
    static GraphicsPipelineLayout* deserialize(const std::string &graphicsPipelineFileName, const std::string &fileContent, GraphicsInterface *graphicsWrapper,
                                               AssetManager *assetManager, OptionsUtil::Options *options, std::vector<std::string> &errors);

    //run after the stage order is final, units are picked so a texture stays put across stages and its binds get skipped
    bool assignTextureUnits(GraphicsInterface* graphicsInterface, std::string &error);

    void printTextureUnits(GraphicsInterface* graphicsInterface, const std::string &pipelineName) const;

    //texture and stage sizes, and what the shaders define with #define_option
    std::set<std::string> collectUsedOptionNames() const;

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
    bool linearColorOutput = false;//missing in the file means false
    ColorTextureInput colorTextureInput = ColorTextureInput::Encoded;
    std::vector<StageInfo> pipelineStages;
    std::vector<std::shared_ptr<Texture>> textures;
};

#endif //LIMONENGINE_GRAPHICSPIPELINELAYOUT_H
