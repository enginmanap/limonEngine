//
// Created by engin on 18.04.2019.
//

#ifndef LIMONENGINE_PIPELINESTAGEEXTENSION_H
#define LIMONENGINE_PIPELINESTAGEEXTENSION_H

#include <memory>
#include <map>
#include <utility>

#include <nodeGraph/src/NodeExtension.h>

#include "limonAPI/Graphics/GraphicsInterface.h"
#include "PipelineExtension.h"

class Connection;
class PipelineStageExtension : public NodeExtension {
public:
    struct ProgramNameInfo {
        std::string vertexShaderName;
        std::string geometryShaderName;
        std::string fragmentShaderName;
        //mirrors GraphicsProgram::isMaterialRequired()/isModelBoneTransformUsed()/isShadowDirectionalUsed()/
        //isShadowPointUsed(), computed once when the program is built (see Editor::createNodeGraph) so
        //canBeJoined can check them without needing a GraphicsProgram instance.
        bool materialRequired = false;
        bool modelBoneTransformUsed = false;
        bool shadowDirectionalUsed = false;
        bool shadowPointUsed = false;
    };
    enum class ClearMode { FORCE, METHOD_CLEARS, COMBINE };//force: the stage clears all its attachments on activation. method clears: the render method clears the layers it draws
    struct OutputTextureInfo {
        std::string name;
        GraphicsInterface::FrameBufferAttachPoints attachPoint = GraphicsInterface::FrameBufferAttachPoints::NONE;
        std::shared_ptr<Texture> texture = nullptr;
    };
private:
    struct LightType {
        std::string name;
        std::string outputType;
    };
    PipelineExtension* pipelineExtension = nullptr;

    GraphicsInterface::CullModes cullMode = GraphicsInterface::CullModes::BACK;

    std::string currentMethodName = "";
    std::vector<LimonTypes::GenericParameter> methodParameters;//parameter values for currentMethodName, edited in the detail pane
    std::string originalOutputType;
    std::string renderWidthOption;
    std::string renderHeightOption;
    std::vector<std::string> cameraTags;
    std::vector<std::string> objectTags;
    static const LightType LIGHT_TYPES[];
    uint32_t iterateOverLightType = 0;
    std::map<uint32_t, OutputTextureInfo> outputTextures; // connectionId to output information
    ProgramNameInfo programNameInfo;
    int32_t defaultRenderResolution[2] = {1920, 1080};
    char tempHeightOption[256] = {0};   // These 3 are used for ImGui strings.
    char tempWidthOption[256] = {0};    //
    char tempTags[512] = {0};           //
    ClearMode clearMode = ClearMode::COMBINE;
    bool clearModeMissing = false;//loaded from a file without one
    std::string clearCapabilityMethodName;//the method methodCanClearOwnLayers was asked of, asking makes an instance
    bool methodCanClearOwnLayers = false;
    bool blendEnabled = false;
    bool depthTestEnabled = true;
    bool depthWriteEnabled = true;
    bool scissorTestEnabled = false;
    bool framebufferSRGBEnabled = true;
    bool anyOutputMultiLayered = false;

public:
    void setProgramNameInfo(const ProgramNameInfo &programNameInfo) {
        PipelineStageExtension::programNameInfo = programNameInfo;
    }

public:

    PipelineStageExtension(PipelineExtension* pipelineExtension, ProgramNameInfo programName)  : NodeExtension(nullptr),
    pipelineExtension(pipelineExtension), programNameInfo(std::move(programName)) {}
    explicit PipelineStageExtension(const NodeType* nodeType, PipelineExtension* pipelineExtension);
    void drawDetailPane(Node *node) override;

    ClearMode getClearMode() const {
        return clearMode;
    }

    bool isClearModeMissing() const {
        return clearModeMissing;
    }

    bool isBlendEnabled() const {
        return blendEnabled;
    }

    bool isFramebufferSRGBEnabled() const {
        return framebufferSRGBEnabled;
    }

    const std::string &getMethodName() const {
        return currentMethodName;
    }

    const std::vector<LimonTypes::GenericParameter> &getMethodParameters() const {
        return methodParameters;
    }

    GraphicsInterface::FrameBufferAttachPoints getOutputTextureIndex(const Connection* connection) const;

    std::shared_ptr<Texture> getOutputTexture(const Connection* connection) const;
    const OutputTextureInfo* getOutputTextureInfo(const Connection* connection) const;

    GraphicsInterface::CullModes getCullmode() const {
        return cullMode;
    }

    std::string getName() override {
        return "PipelineStageExtension";
    }

    const std::vector<std::string> &getCameraTags() const {
        return cameraTags;
    }

    const std::vector<std::string> &getObjectTags() const {
        return objectTags;
    }

    bool isDepthTestEnabled() const {
        return depthTestEnabled;
    }

    bool isDepthWriteEnabled() const {
        return depthWriteEnabled;
    }

    bool isScissorTestEnabled() const {
        return scissorTestEnabled;
    }

    const ProgramNameInfo &getProgramNameInfo() const {
        return programNameInfo;
    }

    const int32_t *getDefaultRenderResolution() const {
        return defaultRenderResolution;
    }

    const std::string &getRenderWidthOption() const {
        return renderWidthOption;
    }

    const std::string &getRenderHeightOption() const {
        return renderHeightOption;
    }

    void serialize(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *parentElement) override;

    void deserialize(const std::string &nodeName, tinyxml2::XMLElement *nodeExtensionElement) override;
};


#endif //LIMONENGINE_PIPELINESTAGEEXTENSION_H
