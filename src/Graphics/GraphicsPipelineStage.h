//
// Created by engin on 5.03.2019.
//

#ifndef LIMONENGINE_GRAPHICSPIPELINESTAGE_H
#define LIMONENGINE_GRAPHICSPIPELINESTAGE_H


#include <cstdint>
#include <map>
#include "limonAPI/Graphics/GraphicsInterface.h"
#include "Texture.h"

class GraphicsPipelineStage {
    GraphicsInterface* graphicsWrapper = nullptr;
    std::string renderWidthOption;
    std::string renderHeightOption;
    std::string foundName;
    uint32_t defaultRenderWidth;
    uint32_t defaultRenderHeight;
    uint32_t renderWidth;
    uint32_t renderHeight;
    uint32_t frameBufferID;
    std::vector<std::string> cameraTags;//These tags are used to select which cameras are suppose to render in this stage.
    //TODO how multiple cameras will render to same input/output is not clear to me. For lights they can select different layers, but what else? Atlases etc. not clear yet.
    std::vector<std::string> objectTags;//These tags are used to select which cameras are suppose to render in this stage.
    bool blendEnabled = false;
    bool depthTestEnabled = false;
    bool depthWriteEnabled = true;
    bool scissorEnabled = false;
    bool framebufferSRGBEnabled = true;
    bool colorAttachment = false;
    bool depthAttachment = false;
    GraphicsInterface::CullModes cullMode = GraphicsInterface::CullModes::BACK;

    std::map<std::string, std::shared_ptr<Texture>> namedInputs;//sampler uniform name -> texture, this is what gets saved
    std::map<uint32_t, std::shared_ptr<Texture>> inputs;//unit -> texture, filled by GraphicsPipeline::assignTextureUnits on the running machine, never saved
    std::map<GraphicsInterface::FrameBufferAttachPoints, std::shared_ptr<Texture>> outputs;

public:

    GraphicsPipelineStage(GraphicsInterface* graphicsWrapper, uint32_t renderWidth, uint32_t renderHeight, const std::string& renderWidthOption, const std::string& renderHeightOption, bool blendEnabled, bool depthTestEnabled, bool depthWriteEnabled, bool scissorEnabled, bool toScreen = false) :
            graphicsWrapper(graphicsWrapper), renderWidthOption(renderWidthOption), renderHeightOption(renderHeightOption), defaultRenderWidth(renderWidth), defaultRenderHeight(renderHeight), renderWidth(renderWidth), renderHeight(renderHeight), blendEnabled(blendEnabled), depthTestEnabled(depthTestEnabled), depthWriteEnabled(depthWriteEnabled), scissorEnabled(scissorEnabled) {
        if(!renderHeightOption.empty()) {
            OptionsUtil::Options::Option<long> renderHeightOptionOption = graphicsWrapper->getOptions()->getOption<long>(hash(renderHeightOption));
            this->renderHeight = renderHeightOptionOption.getOrDefault(this->renderHeight);//if not found, it will not change, but we already set it to default
        }
        if(!renderWidthOption.empty()) {
            OptionsUtil::Options::Option<long> renderWidthOptionOption = graphicsWrapper->getOptions()->getOption<long>(hash(renderWidthOption));
            this->renderWidth = renderWidthOptionOption.getOrDefault(this->renderWidth);//if not found, it will not change, but we already set it to default
        }
        if(toScreen) {
            frameBufferID = 0;
            //since this is directly to screen, we should clear both color and depth, if clear is requested, because we will not get outputs set.
            colorAttachment = true;
            depthAttachment = true;
            foundName = "Screen";
        } else {
            frameBufferID = graphicsWrapper->createFrameBuffer(this->renderWidth, this->renderHeight);
        }
    }

    ~GraphicsPipelineStage() {
        graphicsWrapper->deleteFrameBuffer(frameBufferID);
    }

    //false if the stage already reads a different texture under this name, programs of one stage share the sampler unit
    bool setNamedInput(const std::string& samplerName, const std::shared_ptr<Texture>& texture) {
        std::map<std::string, std::shared_ptr<Texture>>::iterator existingInput = namedInputs.find(samplerName);
        if (existingInput != namedInputs.end() && existingInput->second != texture) {
            return false;
        }
        namedInputs[samplerName] = texture;
        return true;
    }

    const std::map<std::string, std::shared_ptr<Texture>>& getNamedInputs() const {
        return namedInputs;
    }

    void clearInputUnits() {
        this->inputs.clear();
    }

    void setInputUnit(uint32_t textureUnit, const std::shared_ptr<Texture>& texture) {
        this->inputs[textureUnit] = texture;
    }
    void
    setOutput(GraphicsInterface::FrameBufferAttachPoints attachmentPoint, std::shared_ptr<Texture> texture, bool clear = false, uint32_t layer = -1) {
        if (this->frameBufferID != 0) {
            graphicsWrapper->attachDrawTextureToFrameBuffer(this->frameBufferID, texture->getType(), texture->getTextureID(),
                                                     attachmentPoint, layer, clear);
        } else {
            std::cerr << "trying to attach textures to default frame buffer. This indicate using old RenderPipeline, please regenerate. " << std::endl;
        }
        switch (attachmentPoint) {
            case GraphicsInterface::FrameBufferAttachPoints::DEPTH: depthAttachment = true; break;
            case GraphicsInterface::FrameBufferAttachPoints::COLOR0:/*fallthrough*/
            case GraphicsInterface::FrameBufferAttachPoints::COLOR1:/*fallthrough*/
            case GraphicsInterface::FrameBufferAttachPoints::COLOR2:/*fallthrough*/
            case GraphicsInterface::FrameBufferAttachPoints::COLOR3:/*fallthrough*/
            case GraphicsInterface::FrameBufferAttachPoints::COLOR4:/*fallthrough*/
            case GraphicsInterface::FrameBufferAttachPoints::COLOR5:/*fallthrough*/
            case GraphicsInterface::FrameBufferAttachPoints::COLOR6: colorAttachment = true; break;
            case GraphicsInterface::FrameBufferAttachPoints::NONE: break;
        }
        this->outputs[attachmentPoint] = texture;
        if(this->foundName != "Screen" && texture->getName() != "") {
            this->foundName = texture->getName();
        }
    }

    GraphicsInterface::CullModes getCullMode() const {
        return cullMode;
    }

    void setCullMode(GraphicsInterface::CullModes cullMode) {
        GraphicsPipelineStage::cullMode = cullMode;
    }
    std::shared_ptr<Texture> getOutput(GraphicsInterface::FrameBufferAttachPoints attachPoint) {
        if(outputs.find(attachPoint) != outputs.end()) {
            return outputs[attachPoint];
        }
        std::cerr << "Requested output can't be found, exiting" << std::endl;
        exit(1);
    }

    const std::map<GraphicsInterface::FrameBufferAttachPoints, std::shared_ptr<Texture>>& getOutputs() const {
        return outputs;
    }

    //attaches one layer of an output, -1 for all of it. The output stays the whole texture
    void attachOutputLayer(GraphicsInterface::FrameBufferAttachPoints attachPoint, const std::shared_ptr<Texture>& texture, int32_t layer) {
        if (this->frameBufferID == 0) {
            return;//the screen has no textures to attach
        }
        graphicsWrapper->attachDrawTextureToFrameBuffer(this->frameBufferID, texture->getType(), texture->getTextureID(), attachPoint, layer, false);
    }

    void clearAttachment(GraphicsInterface::FrameBufferAttachPoints attachPoint) {
        graphicsWrapper->clearFrameBufferAttachment(this->frameBufferID, attachPoint);
    }

    const std::map<uint32_t, std::shared_ptr<Texture>>& getInputs() const {
        return inputs;
    }

    uint32_t getRenderWidth() const {
        return renderWidth;
    }

    uint32_t getRenderHeight() const {
        return renderHeight;
    }

    bool isBlendEnabled() const {
        return blendEnabled;
    }

    void setBlendEnabled(bool blendEnabled) {
        GraphicsPipelineStage::blendEnabled = blendEnabled;
    }

    bool isDepthTestEnabled() const {
        return depthTestEnabled;
    }

    void setDepthTestEnabled(bool depthTestEnabled) {
        GraphicsPipelineStage::depthTestEnabled = depthTestEnabled;
    }

    bool isDepthWriteEnabled() const {
        return depthWriteEnabled;
    }

    void setDepthWriteEnabled(bool depthWriteEnabled) {
        GraphicsPipelineStage::depthWriteEnabled = depthWriteEnabled;
    }

    bool isScissorEnabled() const {
        return scissorEnabled;
    }

    void setScissorEnabled(bool scissorEnabled) {
        GraphicsPipelineStage::scissorEnabled = scissorEnabled;
    }

    bool isFramebufferSRGBEnabled() const {
        return framebufferSRGBEnabled;
    }

    bool isToScreen() const {
        return frameBufferID == 0;
    }

    void setFramebufferSRGBEnabled(bool framebufferSRGBEnabled) {
        GraphicsPipelineStage::framebufferSRGBEnabled = framebufferSRGBEnabled;
    }

    void activate(bool clear = false);

    void activate(const std::map<std::shared_ptr<Texture>, std::pair<GraphicsInterface::FrameBufferAttachPoints, int>> &attachmentLayerMap, bool clear = false);


    const std::string& getFoundName() const { return foundName; }

    std::vector<std::string> getCameraTags() const {
        return cameraTags;
    }

    void setCameraTags(const std::vector<std::string> &cameraTags) {
        GraphicsPipelineStage::cameraTags = cameraTags;
    }

    //read once, when the stage is made
    const std::string &getRenderWidthOption() const {
        return renderWidthOption;
    }

    const std::string &getRenderHeightOption() const {
        return renderHeightOption;
    }

    const std::vector<std::string> &getObjectTags() const {
        return objectTags;
    }

    void setObjectTags(const std::vector<std::string> &objectTags) {
        GraphicsPipelineStage::objectTags = objectTags;
    }

    bool serialize(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *parentNode, OptionsUtil::Options *options);

    //legacyInputs gets the unit -> texture entries of files saved before inputs were keyed by sampler name
    static std::shared_ptr<GraphicsPipelineStage> deserialize(tinyxml2::XMLElement *stageNode, GraphicsInterface* graphicsWrapper, const std::vector<std::shared_ptr<Texture>>& textures,
                                                              std::map<uint32_t, std::shared_ptr<Texture>>& legacyInputs, std::vector<std::string>& errors);

};


#endif //LIMONENGINE_GRAPHICSPIPELINESTAGE_H
