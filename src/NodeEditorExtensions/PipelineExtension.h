//
// Created by engin on 15.04.2019.
//

#ifndef LIMONENGINE_PIPELINEEXTENSION_H
#define LIMONENGINE_PIPELINEEXTENSION_H


#include <nodeGraph/src/EditorExtension.h>
#include "limonAPI/Graphics/GraphicsInterface.h"
#include "Graphics/GraphicsPipeline.h"
#include "Editor/ImGuiRequest.h"
#include "OrderCorrectionRules/SkyAfterOpaqueBeforeBlendRule.h"

#include <vector>

class PipelineStageExtension;
class Connection;
inline const char* DRAG_AND_DROP_PIPELINE_STAGE = "DND_PIPELINE_STAGE";


class GraphicsPipelineStage;

class PipelineExtension : public EditorExtension {

public:
    //reserved, a user texture or a loaded file's own copy can never take these names (drawTextureSettings, deserialize)
    static constexpr const char* SCREEN_COLOR_TEXTURE_NAME = "Screen";
    static constexpr const char* SCREEN_DEPTH_TEXTURE_NAME = "ScreenDepth";
    static constexpr const char* IGNORED_TEXTURE_NAME = "Ignored"; //pick for a declared output you don't need, unset fails the build
    static constexpr const char* SCRATCH_FILE_NAME = "./Engine/scratch_renderPipeline.xml";//every Activate overwrites it, Keep copies it to the real file

private:
    Texture::TextureInfo currentTextureInfo;
    char tempName[256] = {0};           //
    char tempHeightOption[256] = {0};   // These 4 are used for ImGui strings.
    char tempWidthOption[256] = {0};    //
    char fileName[512] = {0};//the render pipeline file the graph came from, Save writes graph and pipeline back to it
    std::map<std::string, std::shared_ptr<Texture>> usedTextures;
    GraphicsInterface* graphicsWrapper = nullptr;
    GenerateEditorElementsCallback generateEditorElementsForParameters;//used to draw GenericParameter editor widgets for render methods
    std::shared_ptr<AssetManager> assetManager; //TODO: used for deserialize textures, maybe it would be possible to avoid.
    OptionsUtil::Options* options;//TODO: used for texture de/serialize, maybe it would be possible to avoid.
    std::vector<std::string> messages;
    std::vector<std::string> errorMessages;
    RenderMethods renderMethods;

    std::vector<std::pair<std::set<const Node*>, std::shared_ptr<GraphicsPipelineLayout::StageInfo>>> orderedStages; // used to keep the node order for stage so we can show it to the user

    static inline const SkyAfterOpaqueBeforeBlendRule skyRule;
    static inline const std::vector<const OrderCorrectionRule*> orderCorrectionRules = {&skyRule};//new rules are added here, they run in this order
    bool scratchFileReady = false;//the editor queues its activation and clears this
    bool orderingToActivate = false;//what the order popup was opened for, Activate or Save
    bool nodeGraphValid = true; //if there are nodes that are unknown, then we can't build.
    bool linearColorOutput = false;//goes to the built pipeline, GraphicsPipeline::isLinearColorOutput
    GraphicsPipelineLayout::ColorTextureInput colorTextureInput = GraphicsPipelineLayout::ColorTextureInput::Encoded;
    int32_t selectedTexture = -1;//-1 means it is not selected, there for we are building a new one

    static bool getNameOfTexture(void* data, int index, const char** outText);
    static bool isReservedTextureName(const std::string& candidateName); //trims and case-folds first, catches "screen", "Screen " too
    static bool connectionTargetsScreen(const Connection* connection); //wired to Screen in the graph, unlike a texture name this can't drift

    static bool isGraphCyclic(const std::vector<const Node*> &nodes);
    static bool depthFirstSearchForCycle(const Node *currentNode, std::set<const Node*> &visitedNodes, std::set<const Node*> &recursionStack);

    bool buildRenderPipelineRecursive(const Node *node, std::map<const Node*, std::shared_ptr<GraphicsPipelineLayout::StageInfo>>& nodeStages,
                                      const std::vector<std::pair<std::set<const Node*>, std::set<const Node*>>>& groupsByDependency,
                                      std::map<std::shared_ptr<GraphicsPipelineLayout::StageInfo>, std::set<const Node *>> &builtStages);//A stage can contain more than one node, so the nodes used to build it is also here.
    void buildDependencyInfoRecursive(const Node *node, std::unordered_map<const Node*, std::set<const Node*>>& dependencies);
    std::vector<std::pair<std::set<const Node*>, std::set<const Node*>>> buildGroupsByDependency(std::unordered_map<const Node*, std::set<const Node*>>);
    bool canBeJoined(const std::set<const Node*>& existingNodes, const std::set<const Node*>& existingDependencies, const Node* currentNode, const std::set<const Node*>& currentDependencies);

    static std::shared_ptr<GraphicsPipelineLayout::StageInfo>
    findSharedStage(const Node *currentNode, std::map<const Node *, std::shared_ptr<GraphicsPipelineLayout::StageInfo>> &builtStages,
                    const std::vector<std::pair<std::set<const Node *>, std::set<const Node *>>> &dependencyGroups);

    void drawTextureSettings();
    //layout nullptr saves the graph alone, that file can be loaded but not rendered with
    bool saveRenderPipelineFile(const std::string &targetFile, NodeGraph* nodeGraph, const GraphicsPipelineLayout* layout);

public:
    PipelineExtension(GraphicsInterface *graphicsWrapper, GenerateEditorElementsCallback generateEditorElementsForParameters, std::shared_ptr<GraphicsPipeline> currentGraphicsPipeline, std::shared_ptr<AssetManager> assetManager, OptionsUtil::Options* options,
                      RenderMethods renderMethods);

    void drawDetailPane(NodeGraph* nodeGraph, const std::vector<const Node *>& nodes, const Node* selectedNode) override;

    const std::map<std::string, std::shared_ptr<Texture>> &getUsedTextures() const {
        return usedTextures;
    }

    GraphicsInterface* getGraphicsWrapper() const {
        return graphicsWrapper;
    }

    LimonAPI* getLimonAPI() const {
        return renderMethods.getLimonAPI();
    }

    const GenerateEditorElementsCallback& getGenerateEditorElementsForParameters() const {
        return generateEditorElementsForParameters;
    }

    std::string getName() override {
        return "PipelineExtension";
    }

    std::string getFileName() const {
        return fileName;
    }

    void setFileName(const std::string& newFileName) {
        size_t copyLength = std::min(newFileName.size(), sizeof(fileName) - 1);
        newFileName.copy(fileName, copyLength);
        fileName[copyLength] = '\0';
    }

    void serialize(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *parentElement) override;

    void deserialize(const std::string &fileName, tinyxml2::XMLElement *editorExtensionElement) override;

    bool buildRenderPipelineStages(const std::vector<const Node *> &nodes, std::vector<
            std::pair<std::set<const Node *>, std::shared_ptr<GraphicsPipelineLayout::StageInfo>>> & orderedStages);

    //nullptr if it can't be used on this GPU, the caller owns it
    GraphicsPipelineLayout* combineStagesToLayout() {
        GraphicsPipelineLayout* builtLayout = new GraphicsPipelineLayout();
        //only textures the built stages actually reference, usedTextures itself has orphans from old sessions
        std::set<std::shared_ptr<Texture>> referencedTextures;
        for (size_t i = 0; i < orderedStages.size(); ++i) {
            for(const auto& input:orderedStages[i].second->stage->getNamedInputs()) {
                referencedTextures.insert(input.second);
            }
            for(const auto& output:orderedStages[i].second->stage->getOutputs()) {
                referencedTextures.insert(output.second);
            }
        }
        for(const auto& texture: referencedTextures) {
            if(texture != nullptr) {
                builtLayout->addTexture(texture);
            }
        }
        for (size_t i = 0; i < orderedStages.size(); ++i) {
            builtLayout->addNewStage(*(orderedStages[i].second));
        }
        std::string objectTagError;
        if (!builtLayout->fitsObjectTagLimit(objectTagError)) {
            addError("Pipeline " + objectTagError);
            delete builtLayout;
            return nullptr;
        }
        std::string assignmentError;
        if (!builtLayout->assignTextureUnits(graphicsWrapper, assignmentError)) {
            addError(assignmentError);
            delete builtLayout;
            return nullptr;
        }
        builtLayout->printTextureUnits(graphicsWrapper, "built in editor");
        builtLayout->setLinearColorOutput(linearColorOutput);
        builtLayout->setColorTextureInput(colorTextureInput);
        if (!builtLayout->acceptsScreenColorFormat(graphicsWrapper->getScreenColorFormat())) {
            addError("Pipeline doesn't have linear color output and a stage that draws to the screen has sRGB encode on, it won't load while render_screenColorFormat is sRGB.");
        }
        if (!GraphicsPipelineLayout::acceptsColorTextureFormat(colorTextureInput, graphicsWrapper->getColorTextureFormat())) {
            addError(std::string("Pipeline expects ") + GraphicsPipelineLayout::colorTextureInputName(colorTextureInput) + " color textures, it won't load with the current render_colorTextureFormat.");
        }
        addMessage("Built new Pipeline");
        return builtLayout;
    }

    void addError(const std::string& errorMessage) {
        this->errorMessages.emplace_back(errorMessage);
    }

    void addMessage(const std::string& message) {
        this->messages.emplace_back(message);
    }

    //true once Activate wrote a graph that built
    bool isScratchFileReady() const {
        return scratchFileReady;
    }

    void clearScratchFileReady() {
        scratchFileReady = false;
    }

    bool isNodeGraphValid() const {
        return nodeGraphValid;
    }

    void setNodeGraphValid(bool nodeGraphValid) {
        PipelineExtension::nodeGraphValid = nodeGraphValid;
        if(!nodeGraphValid) {
            addError("Node Graph is not valid, can't build pipeline!");
        }
    }

    void recursiveUpdatePriorityForDependencies(std::vector<std::pair<std::set<const Node *>, std::set<const Node *>>> &dependencyGroups,
                                                std::map<std::shared_ptr<GraphicsPipelineLayout::StageInfo>, std::set<const Node *>> &builtStages,
                                                const std::pair<const std::shared_ptr<GraphicsPipelineLayout::StageInfo>, std::set<const Node *>> &builtStageInfo) const;
    void recursiveUpdatePriorityForDependents(std::vector<std::pair<std::set<const Node *>, std::set<const Node *>>> &dependencyGroups,
                                                std::map<std::shared_ptr<GraphicsPipelineLayout::StageInfo>, std::set<const Node *>> &builtStages,
                                                const std::pair<const std::shared_ptr<GraphicsPipelineLayout::StageInfo>, std::set<const Node *>> &builtStageInfo) const;
    static bool hasToRunBefore(const GraphicsPipelineLayout::StageInfo &first, const GraphicsPipelineLayout::StageInfo &second);
    static bool keepsDependencies(const OrderCorrectionRule::OrderedStages &before, const OrderCorrectionRule::OrderedStages &after);
    void ruleBasedOrderCorrection(std::vector<std::pair<std::set<const Node*>, std::shared_ptr<GraphicsPipelineLayout::StageInfo>>> &orderedStages);
};


#endif //LIMONENGINE_PIPELINEEXTENSION_H
