//
// Created by engin on 15.04.2019.
//

#include <ImGui/imgui.h>
#include <cctype>
#include <memory>
#include <set>
#include <nodeGraph/src/Node.h>
#include <nodeGraph/src/NodeGraph.h>
#include <Graphics/GraphicsPipeline.h>
#include <GameObjects/Light.h>
#include <algorithm>
#include "PipelineExtension.h"
#include "Graphics/Texture.h"
#include "PipelineStageExtension.h"
#include "limonAPI/Graphics/GraphicsProgram.h"
#include "Material.h"
#include "Utils/StringUtils.hpp"
#include "LimonFileSystem.h"


PipelineExtension::PipelineExtension(GraphicsInterface *graphicsWrapper, GenerateEditorElementsCallback generateEditorElementsForParameters, std::shared_ptr<GraphicsPipeline> currentGraphicsPipeline, std::shared_ptr<AssetManager> assetManager, OptionsUtil::Options* options,
                                     RenderMethods renderMethods)
        : graphicsWrapper(graphicsWrapper), generateEditorElementsForParameters(std::move(generateEditorElementsForParameters)), assetManager(assetManager), options(options), renderMethods(renderMethods) {
    {

        for(std::shared_ptr<Texture> texture:currentGraphicsPipeline->getLayout().getTextures()) {
            usedTextures[texture->getName()] = texture;
        }
        linearColorOutput = currentGraphicsPipeline->getLayout().isLinearColorOutput();
        colorTextureInput = currentGraphicsPipeline->getLayout().getColorTextureInput();

        //key must equal the texture's own name, they used to differ (Screen vs ScreenPlaceHolder) and that's how output selections drifted silently
        if(usedTextures.find(PipelineExtension::SCREEN_COLOR_TEXTURE_NAME) == usedTextures.end()) {
            auto texture = std::make_shared<Texture>(graphicsWrapper, GraphicsInterface::TextureTypes::T2D, GraphicsInterface::InternalFormatTypes::RGBA,
                                                     GraphicsInterface::FormatTypes::RGBA, GraphicsInterface::DataTypes::UNSIGNED_BYTE, 1, 1);
            texture->setName(PipelineExtension::SCREEN_COLOR_TEXTURE_NAME);
            usedTextures[PipelineExtension::SCREEN_COLOR_TEXTURE_NAME] = texture;
        }
        if(usedTextures.find(PipelineExtension::SCREEN_DEPTH_TEXTURE_NAME) == usedTextures.end()) {
            auto texture2 = std::make_shared<Texture>(graphicsWrapper, GraphicsInterface::TextureTypes::T2D, GraphicsInterface::InternalFormatTypes::DEPTH,
                                                      GraphicsInterface::FormatTypes::DEPTH, GraphicsInterface::DataTypes::UNSIGNED_BYTE, 1, 1);
            texture2->setName(PipelineExtension::SCREEN_DEPTH_TEXTURE_NAME);
            usedTextures[PipelineExtension::SCREEN_DEPTH_TEXTURE_NAME] = texture2;
        }
        if(usedTextures.find(PipelineExtension::IGNORED_TEXTURE_NAME) == usedTextures.end()) {
            auto texture3 = std::make_shared<Texture>(graphicsWrapper, GraphicsInterface::TextureTypes::T2D, GraphicsInterface::InternalFormatTypes::RGBA,
                                                      GraphicsInterface::FormatTypes::RGBA, GraphicsInterface::DataTypes::UNSIGNED_BYTE, 1, 1);
            texture3->setName(PipelineExtension::IGNORED_TEXTURE_NAME);
            usedTextures[PipelineExtension::IGNORED_TEXTURE_NAME] = texture3;
        }
    }
}

bool PipelineExtension::connectionTargetsScreen(const Connection* connection) {
    for(auto connectedNode:connection->getConnectedNodes()) {
        if(connectedNode->getName() == "Screen") {
            return true;
        }
    }
    return false;
}

bool PipelineExtension::isReservedTextureName(const std::string& candidateName) {
    size_t start = candidateName.find_first_not_of(" \t");
    if(start == std::string::npos) {
        return false;
    }
    size_t end = candidateName.find_last_not_of(" \t");
    std::string trimmed = candidateName.substr(start, end - start + 1);
    for(char& character:trimmed) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    const char* reservedNames[] = {PipelineExtension::SCREEN_COLOR_TEXTURE_NAME, PipelineExtension::SCREEN_DEPTH_TEXTURE_NAME, PipelineExtension::IGNORED_TEXTURE_NAME};
    for(const char* reservedNameRaw:reservedNames) {
        std::string reservedName = reservedNameRaw;
        for(char& character:reservedName) {
            character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
        }
        if(trimmed == reservedName) {
            return true;
        }
    }
    return false;
}

//This method is used only for ImGui texture name generation
bool PipelineExtension::getNameOfTexture(void* data, int index, const char** outText) {
    auto& textures = *static_cast<std::map<std::string, std::shared_ptr<Texture>>*>(data);
    if(index < 0 || (uint32_t)index >= textures.size()) {
        return false;
    }
    auto it = textures.begin();
    for (int i = 0; i < index; ++i) {
        it++;
    }

    *outText = it->first.c_str();
    return true;
}

void PipelineExtension::drawDetailPane(NodeGraph* nodeGraph, const std::vector<const Node *>& nodes, const Node* selectedNode [[gnu::unused]]) {
    ImGui::Text("Graphics Pipeline Details");

    ImGui::Checkbox("Linear color output", &linearColorOutput);
    ImGui::TextWrapped("Lighting is linear and every final write to the screen goes through linearToOutputColor. "
                       "The engine can't verify this: a final shader that skips the call shows too dark on a UNORM screen. "
                       "Unchecked, the pipeline writes colors to show as they are. On an sRGB screen it loads only if every stage that draws to the screen has sRGB encode off.");

    const char* colorTextureInputNames[] = {"Encoded", "Decoded", "Any"};
    int colorTextureInputIndex = static_cast<int>(colorTextureInput);
    if (ImGui::Combo("Color texture input", &colorTextureInputIndex, colorTextureInputNames, IM_ARRAYSIZE(colorTextureInputNames))) {
        colorTextureInput = static_cast<GraphicsPipelineLayout::ColorTextureInput>(colorTextureInputIndex);
    }
    ImGui::TextWrapped("What the shaders expect when they sample color images. Encoded: the image bytes, loads with render_colorTextureFormat UNORM. "
                       "Decoded: linear values from the sRGB sampler, loads with sRGB. Any: they sample through colorTextureToLinear, loads with both. "
                       "The engine can't verify this: a shader that expects the other kind shows too dark or washed out.");

    if(ImGui::CollapsingHeader("Textures")) {
        ImGui::Text("Current Textures");
        if(ImGui::ListBox("##CurrentTextures", &selectedTexture, PipelineExtension::getNameOfTexture,
                       static_cast<void *>(&this->usedTextures), this->usedTextures.size(), 10)) {
            //in case the selected texture is changed
            if(selectedTexture != -1) {
                //find the selected texture
                const char* selectedName;
                PipelineExtension::getNameOfTexture(static_cast<void *>(&this->usedTextures), selectedTexture, &selectedName);
                std::string selectedNameString(selectedName);
                std::map<std::string, std::shared_ptr<Texture>>::iterator it = usedTextures.find(selectedNameString);
                if(it == usedTextures.end()) {
                    std::cerr << "Selected texture not found. This seems like an error." << std::endl;
                } else {
                    //found texture case
                    this->currentTextureInfo = it->second->getTextureInfo();
                    //now set the ImGui char buffers with strings
                    strncpy(this->tempName,currentTextureInfo.name.c_str(), sizeof(tempName)/ sizeof(tempName[0]));
                    strncpy(this->tempHeightOption,currentTextureInfo.heightOption.c_str(), sizeof(tempHeightOption)/ sizeof(tempHeightOption[0]));
                    strncpy(this->tempWidthOption,currentTextureInfo.widthOption.c_str(), sizeof(tempWidthOption)/ sizeof(tempWidthOption[0]));
                }
            }
        }
        if(selectedTexture== -1) {
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.5f);
            ImGui::Button("View Texture");
            ImGui::PopStyleVar();

        } else {
            if (ImGui::Button("View Texture")) {
                ImGui::OpenPopup("create_texture_popup");
            }
        }
        if(ImGui::Button("Create Texture")) {
            currentTextureInfo = Texture::TextureInfo();
            //now set the ImGui char buffers with strings
            strncpy(this->tempName,currentTextureInfo.name.c_str(), sizeof(tempName)/ sizeof(tempName[0]));
            strncpy(this->tempHeightOption,currentTextureInfo.heightOption.c_str(), sizeof(tempHeightOption)/ sizeof(tempHeightOption[0]));
            strncpy(this->tempWidthOption,currentTextureInfo.widthOption.c_str(), sizeof(tempWidthOption)/ sizeof(tempWidthOption[0]));
            selectedTexture = -1;
            ImGui::OpenPopup("create_texture_popup");
        }
    }

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 8));
    if (ImGui::BeginPopup("create_texture_popup")) {
        drawTextureSettings();
    }
    ImGui::InputText("##renderPipelineFileName", fileName, sizeof(fileName), ImGuiInputTextFlags_CharsNoBlank);
    ImGui::SameLine();
    {
        static bool showVerify = false;
        const bool activateClicked = ImGui::Button("Activate");
        ImGui::SameLine();
        const bool saveClicked = ImGui::Button("Save");
        if (activateClicked && LimonFileSystem::normalizePath(fileName) == LimonFileSystem::normalizePath(SCRATCH_FILE_NAME)) {
            addError(std::string(SCRATCH_FILE_NAME) + " is overwritten by every Activate, enter the file name Keep should save to.");
        } else if (activateClicked || saveClicked) {
            orderingToActivate = activateClicked;
            orderedStages.clear();
            if(!isNodeGraphValid()) {
                if (orderingToActivate) {
                    addError("Node graph is not valid, it can't be activated.");
                } else {
                    saveRenderPipelineFile(fileName, nodeGraph, nullptr);
                    addError("Node graph is not valid, saved without a pipeline. It can't be rendered with until it builds.");
                }
            } else if(!buildRenderPipelineStages(nodes, orderedStages)) {
                if (orderingToActivate) {
                    addError("Build failed, it can't be activated.");
                } else {
                    saveRenderPipelineFile(fileName, nodeGraph, nullptr);
                    addError("Build failed, saved without a pipeline. It can't be rendered with until it builds.");
                }
            } else {
                showVerify = true;
                ImVec2 center = ImGui::GetMainViewport()->GetCenter();
                ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
            }
        }
        if(showVerify) {
            ImGui::OpenPopup("Verify");
            if (ImGui::BeginPopupModal("Verify", nullptr, ImGuiWindowFlags_Modal)) {
                ImGui::Text("Limon engine builds the pipeline based on render method priorities and dependencies.");
                ImGui::Text("\n");
                ImGui::Text("Since it can't detect run time behaviour, this order might not be optimal for your case.");
                ImGui::Text("You can reorder this list based on your knowledge of the intentions of each shader.");
                ImGui::Text("Please note, because it is possible to intentionally reverse dependency order to use ");
                ImGui::Text("previous frame results, your reorders are not verified for dependencies or any other sanity checks.");
                ImGui::Text("\n");
                std::vector<std::string> tempStringList;
                std::string tempString;

                ImDrawList* draw_list = ImGui::GetWindowDrawList();
                ImVec4 backgroundColor = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);

                backgroundColor.x +=0.5f;
                backgroundColor.y +=0.5f;
                backgroundColor.z +=0.5f;
                ImU32 newColor = ImGui::ColorConvertFloat4ToU32(backgroundColor);
                for (size_t n = 0; n < orderedStages.size(); n++) {
                    tempStringList.clear();
                    std::for_each(orderedStages[n].first.begin(), orderedStages[n].first.end(), [&tempStringList](const Node* node) {tempStringList.emplace_back(node->getDisplayName());});
                    tempString = StringUtils::join(tempStringList, ",");
                    draw_list->ChannelsSplit(2);
                    draw_list->ChannelsSetCurrent(1);

                    ImGui::Selectable(tempString.c_str());

                    if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {
                        ImGui::SetDragDropPayload(DRAG_AND_DROP_PIPELINE_STAGE, &n, sizeof(size_t));
                        ImGui::Text("Moving %s", tempString.c_str());
                        ImGui::EndDragDropSource();
                    }

                    if (ImGui::BeginDragDropTarget()) {
                        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(DRAG_AND_DROP_PIPELINE_STAGE)) {
                            IM_ASSERT(payload->DataSize == sizeof(size_t));
                            size_t source_n = *(const size_t*)payload->Data;

                            auto draggedItem = orderedStages[source_n];
                            orderedStages.erase(orderedStages.begin() + source_n);
                            orderedStages.insert(orderedStages.begin() + n, draggedItem);
                        }
                        ImGui::EndDragDropTarget();
                    }

                    draw_list->ChannelsSetCurrent(0);
                    ImVec2 p_min = ImGui::GetItemRectMin();
                    ImVec2 p_max = ImGui::GetItemRectMax();
                    ImGui::GetWindowDrawList()->AddRectFilled(p_min, p_max, newColor);
                    draw_list->ChannelsMerge();
                }
                if(ImGui::Button(orderingToActivate ? "Activate with this order" : "Save with this order")) {
                    GraphicsPipelineLayout* builtLayout = combineStagesToLayout();
                    if (!orderingToActivate) {
                        if (builtLayout == nullptr) {
                            addError("Pipeline can't be used on this GPU, saved without a pipeline.");
                        }
                        saveRenderPipelineFile(fileName, nodeGraph, builtLayout);
                    } else if (builtLayout == nullptr) {
                        addError("Pipeline can't be used on this GPU, it can't be activated.");
                    } else {
                        scratchFileReady = saveRenderPipelineFile(SCRATCH_FILE_NAME, nodeGraph, builtLayout);
                    }
                    delete builtLayout;//a world loads the file, the stages it shares stay with the graph
                    showVerify = false;
                }
                ImGui::SameLine();
                if(ImGui::Button("Cancel##BuildingPipelineCance")){
                    showVerify = false;//nothing is saved
                }

                ImGui::EndPopup();
            }
        }
    }
    ImGui::PopStyleVar();

    for(const std::string& message:errorMessages) {
        nodeGraph->addError(message);
    }
    errorMessages.clear();

    for(const std::string& message:messages) {
        nodeGraph->addMessage(message);
    }
    messages.clear();
}

bool PipelineExtension::saveRenderPipelineFile(const std::string &targetFile, NodeGraph* nodeGraph, const GraphicsPipelineLayout* layout) {
    //graph and the pipeline built from it go in one file, so they can't drift apart
    tinyxml2::XMLDocument document;
    tinyxml2::XMLElement* renderPipelineElement = document.NewElement("RenderPipeline");
    document.InsertFirstChild(renderPipelineElement);
    nodeGraph->serialize(document, renderPipelineElement);
    if (layout != nullptr) {
        layout->serialize(document, renderPipelineElement, options);
    }
    if (document.SaveFile(targetFile.c_str()) != tinyxml2::XML_SUCCESS) {
        addError("Saving to " + targetFile + " failed: " + document.ErrorName());
        return false;
    }
    if (targetFile != SCRATCH_FILE_NAME) {//or it reads as if the user's file was saved
        addMessage((layout != nullptr ? "Saved graph and pipeline to " : "Saved graph to ") + targetFile);
    }
    return true;
}

void PipelineExtension::drawTextureSettings() {

    ImGui::Text("Texture type:");
    if(ImGui::RadioButton("2D##Texture_type_PipelineExtension", currentTextureInfo.textureType == GraphicsInterface::TextureTypes::T2D)) { currentTextureInfo.textureType = GraphicsInterface::TextureTypes::T2D; }
    ImGui::SameLine();
    if(ImGui::RadioButton("2D Array##Texture_type_PipelineExtension", currentTextureInfo.textureType == GraphicsInterface::TextureTypes::T2D_ARRAY)) { currentTextureInfo.textureType = GraphicsInterface::TextureTypes::T2D_ARRAY; }
    ImGui::SameLine();
    if(ImGui::RadioButton("Cubemap##Texture_type_PipelineExtension", currentTextureInfo.textureType == GraphicsInterface::TextureTypes::TCUBE_MAP)) { currentTextureInfo.textureType = GraphicsInterface::TextureTypes::TCUBE_MAP; }
    ImGui::SameLine();
    if(ImGui::RadioButton("Cubemap Array##Texture_type_PipelineExtension", currentTextureInfo.textureType == GraphicsInterface::TextureTypes::TCUBE_MAP_ARRAY)) { currentTextureInfo.textureType = GraphicsInterface::TextureTypes::TCUBE_MAP_ARRAY; }


    ImGui::Text("Internal Format type:");
    if(ImGui::RadioButton("RED##internalFormat_type_PipelineExtension", currentTextureInfo.internalFormatType == GraphicsInterface::InternalFormatTypes::RED)) { currentTextureInfo.internalFormatType = GraphicsInterface::InternalFormatTypes::RED; }
    ImGui::SameLine();
    if(ImGui::RadioButton("RG8##internalFormat_type_PipelineExtension", currentTextureInfo.internalFormatType == GraphicsInterface::InternalFormatTypes::RG8)) { currentTextureInfo.internalFormatType = GraphicsInterface::InternalFormatTypes::RG8; }
    ImGui::SameLine();
    if(ImGui::RadioButton("R32F##internalFormat_type_PipelineExtension", currentTextureInfo.internalFormatType == GraphicsInterface::InternalFormatTypes::R32F)) { currentTextureInfo.internalFormatType = GraphicsInterface::InternalFormatTypes::R32F; }
    ImGui::SameLine();
    if(ImGui::RadioButton("RGB##internalFormat_type_PipelineExtension", currentTextureInfo.internalFormatType == GraphicsInterface::InternalFormatTypes::RGB)) { currentTextureInfo.internalFormatType = GraphicsInterface::InternalFormatTypes::RGB; }
    ImGui::SameLine();
    if(ImGui::RadioButton("RGBA##internalFormat_type_PipelineExtension", currentTextureInfo.internalFormatType == GraphicsInterface::InternalFormatTypes::RGBA)) { currentTextureInfo.internalFormatType = GraphicsInterface::InternalFormatTypes::RGBA; }
    ImGui::SameLine();
    if(ImGui::RadioButton("SRGB8_ALPHA8##internalFormat_type_PipelineExtension", currentTextureInfo.internalFormatType == GraphicsInterface::InternalFormatTypes::SRGB8_ALPHA8)) { currentTextureInfo.internalFormatType = GraphicsInterface::InternalFormatTypes::SRGB8_ALPHA8; }
    ImGui::SameLine();
    if(ImGui::RadioButton("RGB16F##internalFormat_type_PipelineExtension", currentTextureInfo.internalFormatType == GraphicsInterface::InternalFormatTypes::RGB16F)) { currentTextureInfo.internalFormatType = GraphicsInterface::InternalFormatTypes::RGB16F; }
    ImGui::SameLine();
    if(ImGui::RadioButton("RGBA16F##internalFormat_type_PipelineExtension", currentTextureInfo.internalFormatType == GraphicsInterface::InternalFormatTypes::RGBA16F)) { currentTextureInfo.internalFormatType = GraphicsInterface::InternalFormatTypes::RGBA16F; }
    ImGui::SameLine();
    if(ImGui::RadioButton("RGB32F##internalFormat_type_PipelineExtension", currentTextureInfo.internalFormatType == GraphicsInterface::InternalFormatTypes::RGB32F)) { currentTextureInfo.internalFormatType = GraphicsInterface::InternalFormatTypes::RGB32F; }
    ImGui::SameLine();
    if(ImGui::RadioButton("RGBA32F##internalFormat_type_PipelineExtension", currentTextureInfo.internalFormatType == GraphicsInterface::InternalFormatTypes::RGBA32F)) { currentTextureInfo.internalFormatType = GraphicsInterface::InternalFormatTypes::RGBA32F; }
    ImGui::SameLine();
    if(ImGui::RadioButton("DEPTH##internalFormat_type_PipelineExtension", currentTextureInfo.internalFormatType == GraphicsInterface::InternalFormatTypes::DEPTH)) { currentTextureInfo.internalFormatType = GraphicsInterface::InternalFormatTypes::DEPTH; }
    ImGui::SameLine();
    if(ImGui::RadioButton("COMPRESSED_RGB##internalFormat_type_PipelineExtension", currentTextureInfo.internalFormatType == GraphicsInterface::InternalFormatTypes::COMPRESSED_RGB)) { currentTextureInfo.internalFormatType = GraphicsInterface::InternalFormatTypes::COMPRESSED_RGB; }
    ImGui::SameLine();
    if(ImGui::RadioButton("COMPRESSED_RGBA##internalFormat_type_PipelineExtension", currentTextureInfo.internalFormatType == GraphicsInterface::InternalFormatTypes::COMPRESSED_RGBA)) { currentTextureInfo.internalFormatType = GraphicsInterface::InternalFormatTypes::COMPRESSED_RGBA; }


    ImGui::Text("Format type:");
    if(ImGui::RadioButton("RED##format_type_PipelineExtension", currentTextureInfo.formatType == GraphicsInterface::FormatTypes::RED)) { currentTextureInfo.formatType = GraphicsInterface::FormatTypes::RED; }
    ImGui::SameLine();
    if(ImGui::RadioButton("RG##format_type_PipelineExtension", currentTextureInfo.formatType == GraphicsInterface::FormatTypes::RG)) { currentTextureInfo.formatType = GraphicsInterface::FormatTypes::RG; }
    ImGui::SameLine();
    if(ImGui::RadioButton("RGB##format_type_PipelineExtension", currentTextureInfo.formatType == GraphicsInterface::FormatTypes::RGB)) { currentTextureInfo.formatType = GraphicsInterface::FormatTypes::RGB; }
    ImGui::SameLine();
    if(ImGui::RadioButton("RGBA##format_type_PipelineExtension", currentTextureInfo.formatType == GraphicsInterface::FormatTypes::RGBA)) { currentTextureInfo.formatType = GraphicsInterface::FormatTypes::RGBA; }
    ImGui::SameLine();
    if(ImGui::RadioButton("DEPTH##format_type_PipelineExtension", currentTextureInfo.formatType == GraphicsInterface::FormatTypes::DEPTH)) { currentTextureInfo.formatType = GraphicsInterface::FormatTypes::DEPTH; }


    ImGui::Text("Data type:");
    if(ImGui::RadioButton("UNSIGNED_BYTE##data_type_PipelineExtension", currentTextureInfo.dataType == GraphicsInterface::DataTypes::UNSIGNED_BYTE)) { currentTextureInfo.dataType = GraphicsInterface::DataTypes::UNSIGNED_BYTE; }
    ImGui::SameLine();
    if(ImGui::RadioButton("UNSIGNED_SHORT##data_type_PipelineExtension", currentTextureInfo.dataType == GraphicsInterface::DataTypes::UNSIGNED_SHORT)) { currentTextureInfo.dataType = GraphicsInterface::DataTypes::UNSIGNED_SHORT; }
    ImGui::SameLine();
    if(ImGui::RadioButton("UNSIGNED_INT##data_type_PipelineExtension", currentTextureInfo.dataType == GraphicsInterface::DataTypes::UNSIGNED_INT)) { currentTextureInfo.dataType = GraphicsInterface::DataTypes::UNSIGNED_INT; }
    ImGui::SameLine();
    if(ImGui::RadioButton("FLOAT##data_type_PipelineExtension", currentTextureInfo.dataType == GraphicsInterface::DataTypes::FLOAT)) { currentTextureInfo.dataType = GraphicsInterface::DataTypes::FLOAT; }


    ImGui::Text("Wrap Mode S:");
    if(ImGui::RadioButton("NONE##wrap_mode_PipelineExtension", currentTextureInfo.textureWrapModeS == GraphicsInterface::TextureWrapModes::NONE)) { currentTextureInfo.textureWrapModeS = GraphicsInterface::TextureWrapModes::NONE; }
    ImGui::SameLine();
    if(ImGui::RadioButton("REPEAT##wrap_mode_PipelineExtension", currentTextureInfo.textureWrapModeS == GraphicsInterface::TextureWrapModes::REPEAT)) { currentTextureInfo.textureWrapModeS = GraphicsInterface::TextureWrapModes::REPEAT; }
    ImGui::SameLine();
    if(ImGui::RadioButton("BORDER##wrap_mode_PipelineExtension", currentTextureInfo.textureWrapModeS == GraphicsInterface::TextureWrapModes::BORDER)) { currentTextureInfo.textureWrapModeS = GraphicsInterface::TextureWrapModes::BORDER; }
    ImGui::SameLine();
    if(ImGui::RadioButton("EDGE##wrap_mode_PipelineExtension", currentTextureInfo.textureWrapModeS == GraphicsInterface::TextureWrapModes::EDGE)) { currentTextureInfo.textureWrapModeS = GraphicsInterface::TextureWrapModes::EDGE; }

    ImGui::Text("Wrap Mode T:");
    if(ImGui::RadioButton("NONE##wrap_mode_PipelineExtension", currentTextureInfo.textureWrapModeT == GraphicsInterface::TextureWrapModes::NONE)) { currentTextureInfo.textureWrapModeT = GraphicsInterface::TextureWrapModes::NONE; }
    ImGui::SameLine();
    if(ImGui::RadioButton("REPEAT##wrap_mode_PipelineExtension", currentTextureInfo.textureWrapModeT == GraphicsInterface::TextureWrapModes::REPEAT)) { currentTextureInfo.textureWrapModeT = GraphicsInterface::TextureWrapModes::REPEAT; }
    ImGui::SameLine();
    if(ImGui::RadioButton("BORDER##wrap_mode_PipelineExtension", currentTextureInfo.textureWrapModeT == GraphicsInterface::TextureWrapModes::BORDER)) { currentTextureInfo.textureWrapModeT = GraphicsInterface::TextureWrapModes::BORDER; }
    ImGui::SameLine();
    if(ImGui::RadioButton("EDGE##wrap_mode_PipelineExtension", currentTextureInfo.textureWrapModeT == GraphicsInterface::TextureWrapModes::EDGE)) { currentTextureInfo.textureWrapModeT = GraphicsInterface::TextureWrapModes::EDGE; }

    ImGui::Text("Wrap Mode R:");
    if(ImGui::RadioButton("NONE##wrap_mode_PipelineExtension", currentTextureInfo.textureWrapModeR == GraphicsInterface::TextureWrapModes::NONE)) { currentTextureInfo.textureWrapModeR = GraphicsInterface::TextureWrapModes::NONE; }
    ImGui::SameLine();
    if(ImGui::RadioButton("REPEAT##wrap_mode_PipelineExtension", currentTextureInfo.textureWrapModeR == GraphicsInterface::TextureWrapModes::REPEAT)) { currentTextureInfo.textureWrapModeR = GraphicsInterface::TextureWrapModes::REPEAT; }
    ImGui::SameLine();
    if(ImGui::RadioButton("BORDER##wrap_mode_PipelineExtension", currentTextureInfo.textureWrapModeR == GraphicsInterface::TextureWrapModes::BORDER)) { currentTextureInfo.textureWrapModeR = GraphicsInterface::TextureWrapModes::BORDER; }
    ImGui::SameLine();
    if(ImGui::RadioButton("EDGE##wrap_mode_PipelineExtension", currentTextureInfo.textureWrapModeR == GraphicsInterface::TextureWrapModes::EDGE)) { currentTextureInfo.textureWrapModeR = GraphicsInterface::TextureWrapModes::EDGE; }

    ImGui::Text("Filter Mode:");
    if(ImGui::RadioButton("NEAREST##wrap_mode_PipelineExtension", currentTextureInfo.filterMode == GraphicsInterface::FilterModes::NEAREST)) { currentTextureInfo.filterMode = GraphicsInterface::FilterModes::NEAREST; }
    ImGui::SameLine();
    if(ImGui::RadioButton("LINEAR##wrap_mode_PipelineExtension", currentTextureInfo.filterMode == GraphicsInterface::FilterModes::LINEAR)) { currentTextureInfo.filterMode = GraphicsInterface::FilterModes::LINEAR; }
    ImGui::SameLine();
    if(ImGui::RadioButton("TRILINEAR##wrap_mode_PipelineExtension", currentTextureInfo.filterMode == GraphicsInterface::FilterModes::TRILINEAR)) { currentTextureInfo.filterMode = GraphicsInterface::FilterModes::TRILINEAR; }


    if(ImGui::InputInt2("Size##texture_size_PipelineExtension", currentTextureInfo.defaultSize)) {
        for (int i = 0; i < 2; ++i) {
            if (currentTextureInfo.defaultSize[i] < 1) {
                currentTextureInfo.defaultSize[i] = 1;
            }
            if (currentTextureInfo.defaultSize[i] > 8192) {
                currentTextureInfo.defaultSize[i] = 8192;
            }
        }
    }

    if(currentTextureInfo.textureType == GraphicsInterface::TextureTypes::T2D_ARRAY || currentTextureInfo.textureType == GraphicsInterface::TextureTypes::TCUBE_MAP_ARRAY) {
        if(ImGui::InputInt("Depth##texture_depth_PipelineExtension", &currentTextureInfo.depth)) {
            if(currentTextureInfo.depth < 0 ) {
                currentTextureInfo.depth = 0;
            }
            if(currentTextureInfo.depth > 1024) {
                currentTextureInfo.depth = 1024;
            }
        }
    }

    ImGui::InputText("##texture_Height_Option_PipelineExtension",tempHeightOption, sizeof(tempHeightOption)-1, ImGuiInputTextFlags_CharsNoBlank);
    ImGui::SameLine();
    ImGui::Text("TextureHeightOption");
    ImGui::InputText("##texture_Width_Option_PipelineExtension",tempWidthOption, sizeof(tempWidthOption)-1, ImGuiInputTextFlags_CharsNoBlank);
    ImGui::SameLine();
    ImGui::Text("TextureWidthOption");

    if(ImGui::InputFloat4("Border Color##texture_borderColor_PipelineExtension", currentTextureInfo.borderColor)) {
        for (int i = 0; i < 4; ++i) {
            if (currentTextureInfo.borderColor[i] < 0) {
                currentTextureInfo.borderColor[i] = 0;
            }
            if (currentTextureInfo.borderColor[i] > 1.0) {
                currentTextureInfo.borderColor[i] = 1;
            }
        }
    }
    ImGui::InputText("##texture_name_PipelineExtension",tempName, sizeof(tempName)-1, ImGuiInputTextFlags_CharsNoBlank);
    ImGui::SameLine();
    if(currentTextureInfo.name.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
        ImGui::Text("TextureName");
        ImGui::PopStyleColor();
    } else {
        ImGui::Text("TextureName");
    }
    if(selectedTexture == -1 ) {
        if (ImGui::Button("Create Texture##create_button_PipelineExtension")) {
            if (strnlen(tempName, sizeof(tempName) / sizeof tempName[0]) != 0) {
                if(PipelineExtension::isReservedTextureName(tempName)) {
                    addError(std::string("Texture name [") + tempName + "] is reserved for the screen placeholder, pick another name.");
                } else {
                    currentTextureInfo.name = std::string(tempName);
                    currentTextureInfo.heightOption = std::string(tempHeightOption);
                    currentTextureInfo.widthOption = std::string(tempWidthOption);
                    std::shared_ptr<Texture> texture = std::make_shared<Texture>(graphicsWrapper, currentTextureInfo);
                    usedTextures[currentTextureInfo.name] = texture;
                    memset(tempName, 0, sizeof(currentTextureInfo.name));
                    currentTextureInfo = Texture::TextureInfo();
                    ImGui::CloseCurrentPopup();
                }
            }
        }
    }
    ImGui::EndPopup();
}

//nothing wires two stages that draw to the same target, or a second writer of a texture to its reader
bool PipelineExtension::hasToRunBefore(const GraphicsPipelineLayout::StageInfo &first, const GraphicsPipelineLayout::StageInfo &second) {
    if (first.clearsTarget() && !second.clearsTarget() && first.sharesTargetWith(second)) {
        return true;//it would wipe what the second one draws
    }
    for (const std::pair<const GraphicsInterface::FrameBufferAttachPoints, std::shared_ptr<Texture>> &output : first.stage->getOutputs()) {
        for (const std::pair<const std::string, std::shared_ptr<Texture>> &input : second.stage->getNamedInputs()) {
            if (input.second == output.second) {
                return true;
            }
        }
    }
    return false;
}

//checks only the pairs the rule flipped, the wires can already disagree with hasToRunBefore for the others
bool PipelineExtension::keepsDependencies(const OrderCorrectionRule::OrderedStages &before, const OrderCorrectionRule::OrderedStages &after) {
    if (before.size() != after.size()) {
        return false;
    }
    for (size_t firstIndex = 0; firstIndex < after.size(); ++firstIndex) {
        for (size_t secondIndex = firstIndex + 1; secondIndex < after.size(); ++secondIndex) {
            const std::shared_ptr<GraphicsPipelineLayout::StageInfo> &first = after[firstIndex].second;
            const std::shared_ptr<GraphicsPipelineLayout::StageInfo> &second = after[secondIndex].second;
            bool flipped = false;
            for (const std::pair<std::set<const Node*>, std::shared_ptr<GraphicsPipelineLayout::StageInfo>> &stage : before) {
                if (stage.second == first || stage.second == second) {
                    flipped = stage.second == second;
                    break;
                }
            }
            if (!flipped) {
                continue;
            }
            if (hasToRunBefore(*second, *first)) {
                return false;
            }
            for (const Node* node : after[firstIndex].first) {
                for (const Connection* input : node->getInputConnections()) {
                    for (const Node* inputNode : input->getConnectedNodes()) {
                        if (after[secondIndex].first.find(inputNode) != after[secondIndex].first.end()) {
                            return false;
                        }
                    }
                }
            }
        }
    }
    return true;
}

void PipelineExtension::ruleBasedOrderCorrection(std::vector<std::pair<std::set<const Node *>, std::shared_ptr<GraphicsPipelineLayout::StageInfo>>> &orderedStages) {
    // Post-processing pass to adjust render order after priority-based ordering
    for (const OrderCorrectionRule* rule : orderCorrectionRules) {
        OrderCorrectionRule::OrderedStages correctedStages = orderedStages;
        rule->apply(correctedStages);
        if (keepsDependencies(orderedStages, correctedStages)) {
            orderedStages = correctedStages;
        } else {
            std::cerr << "Order rule [" << rule->getName() << "] would break a dependency between stages, it is not applied." << std::endl;
        }
    }
}

bool PipelineExtension::depthFirstSearchForCycle(const Node *currentNode, std::set<const Node*> &visitedNodes, std::set<const Node*> &recursionStack) {
    if (recursionStack.find(currentNode) != recursionStack.end()) {
        return true;//found same node, cycle
    }
    if (visitedNodes.find(currentNode) != visitedNodes.end()) {
        return false;//we put in visited if it is verified not cyclic. No need to do again.
    }
    visitedNodes.insert(currentNode);
    recursionStack.insert(currentNode);
    for (const Connection *connection:currentNode->getOutputConnections()) {
        for (Node *connectedNode:connection->getConnectedNodes()) {
            if (depthFirstSearchForCycle(connectedNode, visitedNodes, recursionStack)) {
                return true;
            }
        }
    }
    recursionStack.erase(currentNode);
    return false;
}

bool PipelineExtension::isGraphCyclic(const std::vector<const Node *> &nodes) {
    std::set<const Node*> visitedNodes;
    std::set<const Node*> recursionStack;
    for (const Node *node:nodes) {
        if (visitedNodes.find(node) == visitedNodes.end() && depthFirstSearchForCycle(node, visitedNodes, recursionStack)) {
            return true;
        }
    }
    return false;
}

bool PipelineExtension::buildRenderPipelineStages(const std::vector<const Node *> &nodes, std::vector<
        std::pair<std::set<const Node *>, std::shared_ptr<GraphicsPipelineLayout::StageInfo>>> & orderedStages) {
    // Node editor already checks cycles and refuses to create pipeline. This check is for someone (me) manually editing the
    // pipeline, causing a cycle, and then getting mad.
    if (isGraphCyclic(nodes)) {
        addError("Node graph contains a cycle, cannot build pipeline. Please fix the connections before building.");
        std::cerr << "buildRenderPipelineStages failed because of cycles in render pipeline" << std::endl;
        return false;
    }
    const Node* rootNode = nullptr;
    for(const Node* node: nodes) {
        /**
         * what to do?
         * find node that outputs to screen, iterate back to find all other nodes that needs rendering
         */

         if(node->getName() == "Screen") {
             rootNode = node;
             break;
         }
    }
    if(rootNode == nullptr) {
        std::cout << "Screen output not found. cancelling." << std::endl;
        return false;
    } else {
        std::unordered_map<const Node*, std::set<const Node*>> dependencies;
        buildDependencyInfoRecursive(rootNode, dependencies);
        //only nodes that reach the screen are built, a stray one may stay unfinished
        bool everyStageHasOneCamera = true;
        for (const std::pair<const Node *const, std::set<const Node *>> &builtNode : dependencies) {
            const PipelineStageExtension *stageExtension = dynamic_cast<const PipelineStageExtension *>(builtNode.first->getExtension());
            if (stageExtension != nullptr && stageExtension->getCameraTags().size() != 1) {
                addError("Node " + builtNode.first->getDisplayName() + " needs exactly one camera, it has " + std::to_string(stageExtension->getCameraTags().size()) + ".");
                everyStageHasOneCamera = false;
            }
        }
        if (!everyStageHasOneCamera) {
            return false;
        }
        for(const auto& node:dependencies) {
            std::cerr << "Node: " <<  node.first->getName() << std::endl;
            for(auto dependency: node.second) {
                std::cerr << "\t\tfor depends: " <<  dependency->getName() << std::endl;
            }
        }
        //first element of the pair is what is required(dependencies, recursively filled, contains indirect), second is the group that can be rendered with them
        std::vector<std::pair<std::set<const Node*>, std::set<const Node*>>> dependencyGroups = buildGroupsByDependency(dependencies);
        std::map<const Node*, std::shared_ptr<GraphicsPipelineLayout::StageInfo>> nodeStages;
        std::map<std::shared_ptr<GraphicsPipelineLayout::StageInfo>, std::set<const Node *>> builtStages;//A stage can contain more than one node, so the nodes used to build it is also here.
        if(buildRenderPipelineRecursive(rootNode, nodeStages, dependencyGroups, builtStages)) {
            //we have dependency info, and the stage info. Stage info contains highest priority. Order based on that
            for(const auto& builtStageInfo:builtStages) {
                // Build stages are individual, but they have dependencies, and if a high priority node needs a low priority node, low priority should become high priority.
                // Also if a high priority node is rendered to frame buffer but not finished processing because a stage after is low priority, that one should get updated too
                // To figure this chain, we need to track them back to forward.
                recursiveUpdatePriorityForDependencies(dependencyGroups, builtStages, builtStageInfo);
                recursiveUpdatePriorityForDependents(dependencyGroups, builtStages,builtStageInfo);
            }
            //The source vector is ordered by pointer address, which results in different order on
            //Different runs. Moving to vector and sorting to get deterministic behaviour
            std::vector<std::pair<std::shared_ptr<GraphicsPipelineLayout::StageInfo>, std::set<const Node*>>> builtStagesVector;
            for (auto const& [stageInfo, nodeSet] : builtStages) {
                builtStagesVector.emplace_back(stageInfo, nodeSet);
            }
            std::sort(builtStagesVector.begin(), builtStagesVector.end(), [](const auto& a, const auto& b) {
                if (a.first->getHighestPriority() != b.first->getHighestPriority()) {
                    return a.first->getHighestPriority() < b.first->getHighestPriority();
                }
                if (a.first->cameraTags != b.first->cameraTags) {
                    return a.first->cameraTags < b.first->cameraTags;
                }
                if (a.first->renderTags != b.first->renderTags) {
                    return a.first->renderTags < b.first->renderTags;
                }

                // tie-breaker using node names
                std::string minNameA = "";
                for(const auto* node : a.second) {
                    if(minNameA.empty() || node->getDisplayName() < minNameA) minNameA = node->getDisplayName();
                }

                std::string minNameB = "";
                for(const auto* node : b.second) {
                    if(minNameB.empty() || node->getDisplayName() < minNameB) minNameB = node->getDisplayName();
                }

                return minNameA < minNameB;
            });

            for (auto& builtStageInfo : builtStagesVector) {
                //Special case, first one always gets inserted
                if(orderedStages.empty()) {
                    orderedStages.emplace_back(builtStageInfo.second, builtStageInfo.first);
                    continue;
                }
                //a stage can only be inserted in between things it is depending on, and things that depend on it.
                size_t maxDependencyIndex = 0; //last entry that this node is depending on
                size_t minDependentIndex = 999; //first entry that this node is depending on
                bool dependencyFound = false;

                //lets find which dependency group this stage  was in.
                for (const auto &dependencyGroup: dependencyGroups) {
                    // Select by minimum id, so always returns the same order
                    auto minNodeIt = std::min_element(builtStageInfo.second.begin(), builtStageInfo.second.end(), 
                        [](const Node* a, const Node* b) { return a->getId() < b->getId(); });
                    if (dependencyGroup.second.find(*minNodeIt) != dependencyGroup.second.end()) {
                        //this is the dependency group this stage belongs to, any stage that is required needs to be before
                        for (const auto &dependency: dependencyGroup.first) {
                            for (size_t i = 0; i < orderedStages.size(); ++i) {
                                if (orderedStages[i].first.find(dependency) != orderedStages[i].first.end()) {
                                    maxDependencyIndex = std::max(maxDependencyIndex, i);
                                    dependencyFound = true;
                                }
                            }
                        }
                    }
                }
                //we found what we are depending on in the current state. Lets find what depends on us
                std::set<const Node*> dependentNodes;
                for (const auto &dependencyGroup: dependencyGroups) {
                    // Select by minimum id, so always returns the same order
                    auto minNodeIt = std::min_element(builtStageInfo.second.begin(), builtStageInfo.second.end(), 
                        [](const Node* a, const Node* b) { return a->getId() < b->getId(); });
                    if (dependencyGroup.first.find(*minNodeIt) != dependencyGroup.first.end()) {
                        //This dependency group was depending on us. collect all nodes
                        dependentNodes.insert(dependencyGroup.second.begin(), dependencyGroup.second.end());
                    }
                }
                std::vector<const Node*> tempNodes;
                for (size_t i = 0; i < orderedStages.size(); ++i) {
                    std::set_intersection(dependentNodes.begin(), dependentNodes.end(), orderedStages[i].first.begin(), orderedStages[i].first.end(), std::back_inserter(tempNodes));
                    if(!tempNodes.empty()) {
                        minDependentIndex = i;
                        break;//since we are iterating forward, finding once is enough.
                    }
                }
                //now we need to insert this new stage in order of its priority, after the last dependency index
                bool inserted = false;
                const size_t wiredStart = dependencyFound ? maxDependencyIndex + 1 : 0;
                const size_t wiredEnd = minDependentIndex == 999 ? orderedStages.size() : minDependentIndex;
                size_t itStart = wiredStart;
                size_t itEnd = wiredEnd;
                for (size_t i = 0; i < orderedStages.size(); ++i) {//the wires win if they disagree
                    if (i < wiredEnd && hasToRunBefore(*orderedStages[i].second, *builtStageInfo.first)) {
                        itStart = std::max(itStart, i + 1);
                    }
                    if (i >= wiredStart && i < itEnd && hasToRunBefore(*builtStageInfo.first, *orderedStages[i].second)) {
                        itEnd = i;
                    }
                }
                for (size_t i = itStart; i < itEnd; ++i) {
                    uint32_t minPriorityOfStage = 999;
                    minPriorityOfStage = std::min(orderedStages[i].second->getHighestPriority(), minPriorityOfStage);
                    if(minPriorityOfStage > builtStageInfo.first->getHighestPriority()) {
                        //insert here
                        orderedStages.insert(orderedStages.begin() + i, {builtStageInfo.second, builtStageInfo.first});
                        inserted = true;
                        break;
                    }
                }
                if(!inserted) {
                    //so we are the last
                    orderedStages.insert(orderedStages.begin() + itEnd, {builtStageInfo.second, builtStageInfo.first});
                }
            }
        } else {
            return false;
        }//error message provided by recursive

        // Apply post-processing corrections to render order
        ruleBasedOrderCorrection(orderedStages);

        return true;
    }
}

void PipelineExtension::recursiveUpdatePriorityForDependencies(std::vector<std::pair<std::set<const Node *>, std::set<const Node *>>> &dependencyGroups,
                                                               std::map<std::shared_ptr<GraphicsPipelineLayout::StageInfo>, std::set<const Node *>> &builtStages,
                                                               const std::pair<const std::shared_ptr<GraphicsPipelineLayout::StageInfo>, std::set<const Node *>> &builtStageInfo) const {
    for (const auto &stageNode: builtStageInfo.second) {
        //a build stage might be combination of multiple nodes, for each of those nodes, update the priority of its dependencies
        for (const auto &dependencyGroup: dependencyGroups) {
            if (dependencyGroup.second.find(stageNode) != dependencyGroup.second.end()) {
                //this is the dependency group, and all dependencies are at the first entry of the pair
                for (const auto &nodeDependency: dependencyGroup.first) {
                    //search for them in the builtStages to update the requirement
                    for (const auto &builtStage2: builtStages) {
                        if (builtStage2.second.find(nodeDependency) != builtStage2.second.end()) {
                            // Only propagate priority if nodes share at least one camera tag
                            // This prevents nodes with different cameras (like shadow maps) from affecting each others priority by back propagate.
                            bool hasSharedCameraTag = false;
                            auto stageExtension1 = dynamic_cast<PipelineStageExtension*>(stageNode->getExtension());
                            auto stageExtension2 = dynamic_cast<PipelineStageExtension*>(nodeDependency->getExtension());
                            if (stageExtension1 && stageExtension2) {
                                for (const auto& tag1 : stageExtension1->getCameraTags()) {
                                    for (const auto& tag2 : stageExtension2->getCameraTags()) {
                                        if (tag1 == tag2) {
                                            hasSharedCameraTag = true;
                                            break;
                                        }
                                    }
                                    if (hasSharedCameraTag) break;
                                }
                            }
                            
                            if (hasSharedCameraTag) {
                                //this stage is a dependency for the one we were iterating over, update the priority
                                builtStage2.first->setHighestPriority(std::min(builtStage2.first->getHighestPriority(), builtStageInfo.first->getHighestPriority()));
                                //what about the nodes that were depending on this stage? we should update them too
                                recursiveUpdatePriorityForDependencies(dependencyGroups, builtStages, builtStage2);
                            }
                        }
                    }
                }
            }
        }
    }
}

void PipelineExtension::recursiveUpdatePriorityForDependents(std::vector<std::pair<std::set<const Node *>, std::set<const Node *>>> &dependencyGroups,
                                                               std::map<std::shared_ptr<GraphicsPipelineLayout::StageInfo>, std::set<const Node *>> &builtStages,
                                                               const std::pair<const std::shared_ptr<GraphicsPipelineLayout::StageInfo>, std::set<const Node *>> &builtStageInfo) const {
    for (const auto &stageNode: builtStageInfo.second) {
        //a build stage might be combination of multiple nodes, for each of those nodes, update the dependents so the output will reach the screen before others
        for (const auto &dependencyGroup: dependencyGroups) {
            if (dependencyGroup.first.find(stageNode) != dependencyGroup.first.end()) {
                //this is the dependency group, and all dependencies are at the first entry of the pair
                for (const auto &nodeDependent: dependencyGroup.second) {
                    //search for them in the builtStages to update the requirement
                    if (nodeDependent->getName() != "Screen") {
                        for (const auto &builtStage2: builtStages) {
                            if (builtStage2.second.find(nodeDependent) != builtStage2.second.end()) {
                                // Only propagate priority if nodes share at least one camera tag
                                // This prevents nodes with different cameras (like shadow maps) from affecting each other
                                bool hasSharedCameraTag = false;
                                auto stageExtension1 = dynamic_cast<PipelineStageExtension*>(stageNode->getExtension());
                                auto stageExtension2 = dynamic_cast<PipelineStageExtension*>(nodeDependent->getExtension());
                                if (stageExtension1 && stageExtension2) {
                                    for (const auto& tag1 : stageExtension1->getCameraTags()) {
                                        for (const auto& tag2 : stageExtension2->getCameraTags()) {
                                            if (tag1 == tag2) {
                                                hasSharedCameraTag = true;
                                                break;
                                            }
                                        }
                                        if (hasSharedCameraTag) break;
                                    }
                                }
                                
                                if (hasSharedCameraTag) {
                                    //this stage is a dependency for the one we were iterating over, update the priority
                                    builtStage2.first->setHighestPriority(std::min(builtStage2.first->getHighestPriority(), builtStageInfo.first->getHighestPriority()));
                                    //what about the nodes that are dependents  on this stage? we should update them too
                                    recursiveUpdatePriorityForDependents(dependencyGroups, builtStages, builtStage2);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

void PipelineExtension::buildDependencyInfoRecursive(const Node *node, std::unordered_map<const Node*, std::set<const Node*>>& dependencies) {
    std::set<const Node*> currentNodeDependencies;
    for(auto inputConnection:node->getInputConnections()) {
        for(auto inputNode:inputConnection->getConnectedNodes()){
            if(dependencies.find(inputNode) == dependencies.end()) {
                buildDependencyInfoRecursive(inputNode, dependencies);
            }
            currentNodeDependencies.insert(dependencies.at(inputNode).begin(), dependencies.at(inputNode).end());
            currentNodeDependencies.insert(inputNode);
        }
    }
    dependencies[node] = currentNodeDependencies;
}

bool PipelineExtension::canBeJoined(const std::set<const Node*>& existingNodes, const std::set<const Node*>& existingDependencies, const Node* currentNode, const std::set<const Node*>& currentDependencies) {
    std::string existingNodeName = "emptyList";
    if(!existingNodes.empty()) {
        // Use deterministic selection: find node with minimum ID to ensure consistency
        auto minNodeIt = std::min_element(existingNodes.begin(), existingNodes.end(), 
            [](const Node* a, const Node* b) { return a->getId() < b->getId(); });
        existingNodeName = (*minNodeIt)->getDisplayName();
    }
    if(existingDependencies.find(currentNode) != existingDependencies.end()) {
        std::cerr << "Failed to join because existing set "<< existingNodeName <<"depends to current " << std::endl;
        return false;//existing nodes depend on this node
    }
    std::set<const Node*> intersection;
    std::set_intersection(currentDependencies.begin(), currentDependencies.end(), existingNodes.begin(), existingNodes.end(), std::inserter(intersection, intersection.begin()));
    if(!intersection.empty()) {
        std::cerr << "Failed to join because current node depends to existing set "<< existingNodeName <<" " << std::endl;
        return false;//current node is depending on one of the nodes. can't merge
    }
    //old and new don't depend each other.

    //now get if this node outputs any depth map, and if it does, what is it.
    auto currentStageExtension = dynamic_cast<PipelineStageExtension*>(currentNode->getExtension());
    if(currentStageExtension == nullptr) {
        //stage extension not found, can't take the chance. fail
        std::cerr << "Failed to join because current node have no extension " << std::endl;
        return false;
    }
    for (const OrderCorrectionRule* rule : orderCorrectionRules) {
        for (const Node* existingNode : existingNodes) {
            const PipelineStageExtension* existingExtension = dynamic_cast<const PipelineStageExtension*>(existingNode->getExtension());
            if (existingExtension != nullptr && !rule->canShareStage(existingExtension->getMethodName(), currentStageExtension->getMethodName())) {
                std::cerr << "Failed to join because order rule [" << rule->getName() << "] keeps current node apart from existing set " << existingNodeName << std::endl;
                return false;
            }
        }
    }
    std::shared_ptr<Texture> newDepthMap;

    for(auto outputConnection:currentNode->getOutputConnections()) {
        auto outputTextureInfo = currentStageExtension->getOutputTextureInfo(outputConnection);
        if(outputTextureInfo == nullptr ) {
            //there is an output that is not set. We allow it if it is depth, and depth read/write are disabled
            if(outputConnection->getName() !="Depth") {
                std::cerr << "Failed to join because current node have not set output  " << std::endl;
                return false;
            }
            //now we know it is depth, but we don't know if depth read write is enabled, lets check
            currentStageExtension = dynamic_cast<PipelineStageExtension*>(currentNode->getExtension());
            if(currentStageExtension == nullptr ) {
                std::cerr << "ERROR: Limon should not have any other extension type then PipelineStageExtension!" << std::endl;
                return false;
            }
            if(currentStageExtension->isDepthTestEnabled() || currentStageExtension->isDepthWriteEnabled()) {
                std::cerr << "Failed to join because current node have not set Depth output but uses Depth." << std::endl;
                return false;
            }

        } else {
            if (outputTextureInfo->texture != nullptr && outputTextureInfo->texture->getFormat() == GraphicsInterface::FormatTypes::DEPTH) {
                newDepthMap = outputTextureInfo->texture;
                break;
            }
        }
    }

    //frameBufferID is one value per stage, a Screen node joined with a real-texture node would silently drop one of their outputs
    bool currentToScreen = false;
    for(auto outputConnection:currentNode->getOutputConnections()) {
        if(PipelineExtension::connectionTargetsScreen(outputConnection)) {
            currentToScreen = true;
            break;
        }
    }

    //now find what depthmap is used by existing set. Current Depth map might be null.
    std::shared_ptr<Texture> existingDepthMap = nullptr;
    int32_t existingRenderResolution[2];
    GraphicsInterface::CullModes existingCullMode = GraphicsInterface::CullModes::BACK;
    bool existingScissorTestState = false;
    bool existingDepthReadState = false;
    bool existingDepthWriteState = false;
    bool existingBlendingState = false;
    bool existingFramebufferSRGBState = true;
    bool existingMaterialRequired = false;
    bool existingModelBoneTransformUsed = false;
    bool existingShadowDirectionalUsed = false;
    bool existingShadowPointUsed = false;
    std::vector<std::string> existingCameraTags;
    std::vector<std::string> existingObjectTags;
    for(auto existingNode:existingNodes) {
        auto stageExtension = dynamic_cast<PipelineStageExtension*>(existingNode->getExtension());
        if(stageExtension == nullptr) {
            //stage extension not found, can't take the chance. fail
            std::cerr << "Failed to join because existing node have no extension " << std::endl;
            return false;
        }
        existingRenderResolution[0] = stageExtension->getDefaultRenderResolution()[0];
        existingRenderResolution[1] = stageExtension->getDefaultRenderResolution()[1];
        existingCullMode = stageExtension->getCullmode();
        existingScissorTestState = stageExtension->isScissorTestEnabled();
        existingDepthReadState = stageExtension->isDepthTestEnabled();
        existingDepthWriteState = stageExtension->isDepthWriteEnabled();
        existingBlendingState = stageExtension->isBlendEnabled();
        existingFramebufferSRGBState = stageExtension->isFramebufferSRGBEnabled();
        existingMaterialRequired = stageExtension->getProgramNameInfo().materialRequired;
        existingModelBoneTransformUsed = stageExtension->getProgramNameInfo().modelBoneTransformUsed;
        existingShadowDirectionalUsed = stageExtension->getProgramNameInfo().shadowDirectionalUsed;
        existingShadowPointUsed = stageExtension->getProgramNameInfo().shadowPointUsed;
        existingCameraTags = stageExtension->getCameraTags();
        existingObjectTags = stageExtension->getObjectTags();
        for (auto outputConnection:existingNode->getOutputConnections()) {
            auto outputTextureInfo = stageExtension->getOutputTextureInfo(outputConnection);
            if (outputTextureInfo == nullptr) {
                //there is an output that is not set. Return false
                std::cerr << "Failed to join because existing set "<< existingNodeName <<" have not set outputs" << std::endl;
                return false;
            }
            if(outputTextureInfo->texture != nullptr && outputTextureInfo->texture->getFormat() == GraphicsInterface::FormatTypes::DEPTH) {
                existingDepthMap = outputTextureInfo->texture;
                break;
            }
        }
        if(existingDepthMap != nullptr) {
            //already found the output, break
            break;
        }
    }

    bool existingToScreen = false;
    for(auto existingNode:existingNodes) {
        for(auto outputConnection:existingNode->getOutputConnections()) {
            if(PipelineExtension::connectionTargetsScreen(outputConnection)) {
                existingToScreen = true;
                break;
            }
        }
        if(existingToScreen) {
            break;
        }
    }

    //the force clear on activation would wipe the layers a method clearing its own layers means to keep
    //a set never holds both, so the first one that isn't Combine speaks for the set
    PipelineStageExtension::ClearMode existingClearMode = PipelineStageExtension::ClearMode::COMBINE;
    for(auto existingNode:existingNodes) {
        auto stageExtension = dynamic_cast<PipelineStageExtension*>(existingNode->getExtension());
        if(stageExtension != nullptr && stageExtension->getClearMode() != PipelineStageExtension::ClearMode::COMBINE) {
            existingClearMode = stageExtension->getClearMode();
            break;
        }
    }
    PipelineStageExtension::ClearMode currentClearMode = currentStageExtension->getClearMode();
    if(existingClearMode != PipelineStageExtension::ClearMode::COMBINE && currentClearMode != PipelineStageExtension::ClearMode::COMBINE &&
       existingClearMode != currentClearMode) {
        std::cerr << "Failed to join because existing set "<< existingNodeName <<" and current node mix Force and Method clears" << std::endl;
        return false;
    }

    if(currentStageExtension->getCameraTags().size() != existingCameraTags.size()) {
        std::cerr << "Failed to join because existing camera tags "<< StringUtils::join(existingCameraTags,",") << " is not same as " << StringUtils::join(currentStageExtension->getCameraTags(),",") << std::endl;
        return false;
    }
    if(currentStageExtension->getObjectTags().size() != existingObjectTags.size()) {
        std::cerr << "Failed to join because existing object tags "<< StringUtils::join(existingObjectTags,",") << " is not same as " << StringUtils::join(currentStageExtension->getObjectTags(),",") << std::endl;
        return false;
    }

    for (const std::string &tag: currentStageExtension->getCameraTags()) {
        if(std::find(existingCameraTags.begin(), existingCameraTags.end(),tag) == existingCameraTags.end()) {
            std::cerr << "Failed to join because existing camera tags "<< StringUtils::join(existingCameraTags,",") << " is not same as " << StringUtils::join(currentStageExtension->getCameraTags(),",") << std::endl;
            return false;
        }
    }

    for (const std::string &tag: currentStageExtension->getObjectTags()) {
        if(std::find(existingObjectTags.begin(), existingObjectTags.end(),tag) == existingObjectTags.end()) {
            std::cerr << "Failed to join because existing object tags "<< StringUtils::join(existingObjectTags,",") << " is not same as " << StringUtils::join(currentStageExtension->getObjectTags(),",") << std::endl;
            return false;
        }
    }

    /* left for debug */
    if(existingDepthMap == nullptr) {
        std::cerr << "Success to join because existing set "<< existingNodeName <<" has no depth map" << std::endl;
    }
    if(newDepthMap == nullptr) {
        std::cerr << "Success to join because current node "<< currentNode->getDisplayName() <<" has no depth map" << std::endl;
    }
    if(existingDepthMap == newDepthMap) {
        std::cerr << "Success to join because current node and existing "<< existingNodeName <<" has same depth map" << std::endl;
    }
    /* left for debug */
    if(existingDepthMap != nullptr && newDepthMap != nullptr && existingDepthMap != newDepthMap) {
        std::cerr << "Failed to join because existing set " << existingNodeName << " have other depth map" << std::endl;
        return false;
    }
    if(existingRenderResolution[0] != currentStageExtension->getDefaultRenderResolution()[0] ||
            existingRenderResolution[1] != currentStageExtension->getDefaultRenderResolution()[1] ) {
        std::cerr << "Failed because Render Resolution is different" << std::endl;
        return false;
    }

    //they should have the same cull mode for joining.
    if(existingCullMode != currentStageExtension->getCullmode()) {
        std::cerr << "Failed because Cull Mode is different" << std::endl;
        return false;
    }

    if(existingScissorTestState != currentStageExtension->isScissorTestEnabled()) {
        std::cerr << "Failed because Scissor Mode is different" << std::endl;
        return false;
    }
    if(existingDepthReadState != currentStageExtension->isDepthTestEnabled()) {
        std::cerr << "Failed because DepthReadState is different" << std::endl;
        return false;
    }
    if(existingDepthWriteState != currentStageExtension->isDepthWriteEnabled()) {
        std::cerr << "Failed because DepthWriteState is different" << std::endl;
        return false;
    }
    if(existingBlendingState != currentStageExtension->isBlendEnabled()) {
        std::cerr << "Failed because BlendState is different" << std::endl;
        return false;
    }
    if(existingFramebufferSRGBState != currentStageExtension->isFramebufferSRGBEnabled()) {
        std::cerr << "Failed because FramebufferSRGBState is different" << std::endl;
        return false;
    }

    //these determine which of the reserved texture-unit bands this joined stage actually needs
    //(see the layout in GraphicsInterface.h); nodes that disagree must not share a stage or that
    //determination would be wrong for one of them.
    if(existingMaterialRequired != currentStageExtension->getProgramNameInfo().materialRequired) {
        std::cerr << "Failed because Material Required is different" << std::endl;
        return false;
    }
    if(existingModelBoneTransformUsed != currentStageExtension->getProgramNameInfo().modelBoneTransformUsed) {
        std::cerr << "Failed because Model/Bone Transform usage is different" << std::endl;
        return false;
    }
    if(existingShadowDirectionalUsed != currentStageExtension->getProgramNameInfo().shadowDirectionalUsed) {
        std::cerr << "Failed because Shadow Directional usage is different" << std::endl;
        return false;
    }
    if(existingShadowPointUsed != currentStageExtension->getProgramNameInfo().shadowPointUsed) {
        std::cerr << "Failed because Shadow Point usage is different" << std::endl;
        return false;
    }
    if(existingToScreen != currentToScreen) {
        //mirrors the toScreen check above, for the existing side
        std::cerr << "Failed to join because ToScreen status is different between existing set "<< existingNodeName <<" and current node " << currentNode->getDisplayName() << std::endl;
        return false;
    }

    return true;
}

/**
 * groups node so they can be rendered in without expensive GPU state changes. Rules:
 *
 * 1) they can't be outputting different depth maps
 * 2) they can't be depending one another, neither directly or indirectly
 *
 * This method might take some time to finish
 *
 */
std::vector<std::pair<std::set<const Node*>, std::set<const Node*>>> PipelineExtension::buildGroupsByDependency(std::unordered_map<const Node*, std::set<const Node*>> dependencies_unordered) {
    std::vector<std::pair<const Node*, std::set<const Node*>>> nodes_to_process;
    for(const auto& pair : dependencies_unordered) {
        nodes_to_process.push_back(pair);
    }
    std::sort(nodes_to_process.begin(), nodes_to_process.end(), [](const auto& a, const auto& b){
        if (a.second.size() != b.second.size()) {
            return a.second.size() < b.second.size();
        }
        if (a.first->getDisplayName() != b.first->getDisplayName()) {
            return a.first->getDisplayName() < b.first->getDisplayName();
        }
        // Final deterministic tie-breaker using node ID
        return a.first->getId() < b.first->getId();
    });

    std::vector<std::pair<std::set<const Node*>, std::set<const Node*>>> resultGroup;
    for (const auto& node_pair : nodes_to_process) {
        const Node* currentNode = node_pair.first;
        const std::set<const Node*>& currentDependencies = node_pair.second;

        bool merged = false;
        for (auto& group : resultGroup) {
            if (canBeJoined(group.second, group.first, currentNode, currentDependencies)) {
                group.first.insert(currentDependencies.begin(), currentDependencies.end());
                group.second.insert(currentNode);
                merged = true;
                break;
            }
        }

        if (!merged) {
            resultGroup.push_back({currentDependencies, {currentNode}});
        }
    }

    for(auto result: resultGroup) {
        std::cerr << "Nodes: ";
        for(auto node:result.second) {
            std::cerr << node->getDisplayName() << ", ";
        }
        std::cerr << "\n\t\t depends: ";
        for(auto depends:result.first) {
            std::cerr << depends->getDisplayName() << ", ";
        }
        std::cerr << std::endl;
    }
    return resultGroup;
}

bool PipelineExtension::buildRenderPipelineRecursive(const Node *node,
                                                     std::map<const Node*, std::shared_ptr<GraphicsPipelineLayout::StageInfo>>& nodeStages,
                                                     const std::vector<std::pair<std::set<const Node*>, std::set<const Node*>>>& groupsByDependency,
                                                     std::map<std::shared_ptr<GraphicsPipelineLayout::StageInfo>, std::set<const Node *>> &builtStages) {

    if(nodeStages.find(node) != nodeStages.end()) {
        return true;
    }
    for(const Connection* connection:node->getInputConnections()) {
        //each connection can also have multiple inputs.
        for(Connection* connectionInputs:connection->getInputConnections()) {
            Node *inputNode = connectionInputs->getParent();
            if(nodeStages.find(inputNode) == nodeStages.end()) {
                if(!buildRenderPipelineRecursive(inputNode, nodeStages, groupsByDependency, builtStages)) {
                    return false;//if failed in stack, fail.
                }
            }
        }
    }

    //after all inputs are put in graphics pipeline, or no input case
    auto stageExtension = dynamic_cast<PipelineStageExtension*>(node->getExtension());

    if(node->getExtension() != nullptr && stageExtension == nullptr) {
        std::cerr << " extension type of node [" << node->getDisplayName() << "] is " << node->getName() << std::endl;
    }

    if(stageExtension != nullptr) {
        bool toScreen = false;
        for (auto connection:node->getOutputConnections()) {
            if (PipelineExtension::connectionTargetsScreen(connection)) {
                toScreen = true;
                break;
            }
        }
        std::shared_ptr<GraphicsProgram> stageProgram;
        if (stageExtension->getProgramNameInfo().geometryShaderName.empty()) {
            stageProgram = std::make_shared<GraphicsProgram>(assetManager.get(),
                                                             stageExtension->getProgramNameInfo().vertexShaderName,
                                                             stageExtension->getProgramNameInfo().fragmentShaderName);
        } else {
            stageProgram = std::make_shared<GraphicsProgram>(assetManager.get(),
                                                             stageExtension->getProgramNameInfo().vertexShaderName,
                                                             stageExtension->getProgramNameInfo().geometryShaderName,
                                                             stageExtension->getProgramNameInfo().fragmentShaderName);
        }
        Material::configureProgram(stageProgram);

        std::shared_ptr<GraphicsPipelineLayout::StageInfo> stageInfo;
        stageInfo = findSharedStage(node, nodeStages, groupsByDependency);
        if (stageInfo == nullptr) {
            stageInfo = std::make_shared<GraphicsPipelineLayout::StageInfo>();
            stageInfo->clear = stageExtension->getClearMode() == PipelineStageExtension::ClearMode::FORCE;
            stageInfo->stage = std::make_shared<GraphicsPipelineStage>(graphicsWrapper,
                                                                       stageExtension->getDefaultRenderResolution()[0],
                                                                       stageExtension->getDefaultRenderResolution()[1],
                                                               stageExtension->getRenderWidthOption(),
                                                               stageExtension->getRenderHeightOption(),
                                                               stageExtension->isBlendEnabled(),
                                                               stageExtension->isDepthTestEnabled(),
                                                               stageExtension->isDepthWriteEnabled(),
                                                               stageExtension->isScissorTestEnabled(),
                                                               toScreen);
            stageInfo->renderTags = stageExtension->getObjectTags();
            stageInfo->stage->setObjectTags(stageExtension->getObjectTags());

            stageInfo->cameraTags = stageExtension->getCameraTags();
            stageInfo->stage->setCameraTags(stageExtension->getCameraTags());
            stageInfo->stage->setCullMode(stageExtension->getCullmode());
            stageInfo->stage->setFramebufferSRGBEnabled(stageExtension->isFramebufferSRGBEnabled());
            std::set<const Node*> nodeList{node};
            builtStages[stageInfo] = nodeList;//only add the stage at the first time. Because this method works from back to front, the order in the vector will be correct.
        } else {
            builtStages[stageInfo].insert(node);
            stageInfo->clear = stageInfo->clear || stageExtension->getClearMode() == PipelineStageExtension::ClearMode::FORCE;
            stageInfo->stage->setBlendEnabled(stageInfo->stage->isBlendEnabled() || stageExtension->isBlendEnabled());
            stageInfo->stage->setDepthTestEnabled(stageInfo->stage->isDepthTestEnabled() || stageExtension->isDepthTestEnabled());
            stageInfo->stage->setScissorEnabled(stageInfo->stage->isScissorEnabled() || stageExtension->isScissorTestEnabled());
        }

        for (const Connection *connection:node->getInputConnections()) { //connect the inputs to current stage, since all of them now have a Stage build.
            std::shared_ptr<Texture> inputTexture = nullptr;
            for (Connection *inputConnection:connection->getInputConnections()) {

                Node *inputNode = inputConnection->getParent();
                //TODO: Extension should force all connections to use the same texture.
                PipelineStageExtension *inputNodeExtension = inputNode->getExtension() != nullptr ?
                        dynamic_cast<PipelineStageExtension *>(inputNode->getExtension()) : nullptr;
                if (inputNodeExtension == nullptr) {
                    addError("Input node [" + inputNode->getDisplayName() + "] feeding node " + node->getDisplayName() +
                              " is not a PipelineStageExtension, this is not handled!");
                    return false;
                }
                std::shared_ptr<Texture> connectedTexture = inputNodeExtension->getOutputTexture(inputConnection);
                if(connectedTexture != nullptr && connectedTexture->getName() == PipelineExtension::IGNORED_TEXTURE_NAME) {
                    //Ignored was never attached to anything, treat as unset instead of silently binding the 1x1 dummy
                    connectedTexture = nullptr;
                }
                if (inputTexture == nullptr) {
                    inputTexture = connectedTexture;
                } else if (connectedTexture == nullptr || inputTexture->getTextureID() != connectedTexture->getTextureID()) {
                    addError("Different textures are set for the same connection [" + connection->getName() +
                              "] on node " + node->getDisplayName() + ". This is illegal.");
                    return false;
                }
            }
            if (inputTexture != nullptr) {
                auto stageProgramUniforms = stageProgram->getUniformMap();
                if (stageProgramUniforms.find(connection->getName()) != stageProgramUniforms.end()) {
                    //units are assigned by GraphicsPipeline::assignTextureUnits once the stage order is final
                    if (!stageInfo->stage->setNamedInput(connection->getName(), inputTexture)) {
                        addError("Stage of node " + node->getDisplayName() + " already reads a different texture as [" + connection->getName() + "], nodes sharing a stage must agree.");
                        return false;
                    }
                } else {
                    addError("Pipeline Stage " + node->getDisplayName() + " tried to set a preset " + connection->getName() + " that is not a uniform in program.");
                    return false;
                }
            } else {
                std::cerr << "Pipeline Stage " << node->getDisplayName() << " skipping connection, because of null texture. at connection "<< connection->getName()  << std::endl;
            }
        }

        //now handle outputs
        for (const Connection *connection:node->getOutputConnections()) {
            auto programOutputsMap = stageProgram->getOutputMap();
            if (programOutputsMap.find(connection->getName()) != programOutputsMap.end()) {
                auto frameBufferAttachmentPoint = programOutputsMap.find(connection->getName())->second.second;
                if (stageExtension->getOutputTextureInfo(connection) == nullptr) {
                    //We add depth automatically to all programs, but it is possible that depth is not written. We can check it with the flag
                    if(connection->getName() == "Depth" && !stageExtension->isDepthWriteEnabled() && !stageExtension->isDepthTestEnabled()) {
                        continue;
                    }
                    addError("Output [" + connection->getName() + "] of node " + node->getDisplayName() +
                              " is not set. If this output is not needed, you can use the Ignored texture.");
                    return false;
                }
                bool outputIsIgnored = stageExtension->getOutputTexture(connection)->getName() == PipelineExtension::IGNORED_TEXTURE_NAME;
                if (!outputIsIgnored && !PipelineExtension::connectionTargetsScreen(connection)) {//for screen or ignored we don't need to attach anything
                    // at this point, we have a problem. All programs have depth output mapped, because it is not possible at program level whether it should or not.
                    // but for some programs, it should not be, and it should be skipped.
                    if (frameBufferAttachmentPoint == GraphicsInterface::FrameBufferAttachPoints::DEPTH &&
                            (!stageInfo->stage->isDepthWriteEnabled() && !stageInfo->stage->isDepthTestEnabled())) {
                        //means depth is not used, don't set it
                        continue;
                    }
                    stageInfo->stage->setOutput(frameBufferAttachmentPoint, stageExtension->getOutputTexture(connection));

                }
            } else {
                addError("Pipeline Stage " + node->getDisplayName() + " tried to set an output " + connection->getName() + " that is not mapped in the program.");
                return false;
            }
        }
        stageInfo->cameraTags = stageExtension->getCameraTags();
        stageInfo->renderTags = stageExtension->getObjectTags();
        if(stageExtension->isClearModeMissing()) {
            addError("Node " + node->getDisplayName() + " has no clear mode. Pick Force, Method clears or Combine.");
            return false;
        }
        const bool clearsOwnLayers = stageExtension->getClearMode() == PipelineStageExtension::ClearMode::METHOD_CLEARS;
        GraphicsPipelineLayout::RenderMethodDescription methodDescription;
        std::string describeError;
        if (!GraphicsPipelineLayout::describeMethod(stageExtension->getMethodName(), stageProgram, stageExtension->getMethodParameters(), clearsOwnLayers,
                                                    methodDescription, describeError)) {
            addError("Node " + node->getDisplayName() + ": " + describeError);
            return false;
        }
        stageInfo->addMethod(methodDescription);
        if(stageInfo->stage->isBlendEnabled()) {
            stageInfo->setHighestPriority(stageInfo->getHighestPriority() + 1);//if 2 stage with same priority is present, we want blending one later
        }
        nodeStages[node] = stageInfo;//contains newStage
    } else {
        if(node->getName() != "Screen") {//Screen is a special case
            std::cerr << "Extension of the node [" << node->getDisplayName() << "] is not PipelineStageExtension, this is not handled! " << std::endl;
            return false;
        }
    }
    return true;
}

void PipelineExtension::serialize(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *parentElement) {
    tinyxml2::XMLElement *graphicsExtensionElement = document.NewElement("EditorExtension");
    parentElement->InsertEndChild(graphicsExtensionElement);

    tinyxml2::XMLElement *nameElement = document.NewElement("Name");
    nameElement->SetText(getName().c_str());
    graphicsExtensionElement->InsertEndChild(nameElement);

    tinyxml2::XMLElement *linearColorOutputElement = document.NewElement("LinearColorOutput");
    linearColorOutputElement->SetText(linearColorOutput ? "True" : "False");
    graphicsExtensionElement->InsertEndChild(linearColorOutputElement);

    tinyxml2::XMLElement *colorTextureInputElement = document.NewElement("ColorTextureInput");
    colorTextureInputElement->SetText(GraphicsPipelineLayout::colorTextureInputName(colorTextureInput));
    graphicsExtensionElement->InsertEndChild(colorTextureInputElement);
/*
    std::map<std::string, std::shared_ptr<Texture>> usedTextures;
*/

    tinyxml2::XMLElement *usedTexturesElement = document.NewElement("UsedTextures");
    graphicsExtensionElement->InsertEndChild(usedTexturesElement);
    uint32_t textureSerializeID = 1;
    for(auto textureIt:usedTextures) {
        std::shared_ptr<Texture>& usedTexture = textureIt.second;
        if(usedTexture == nullptr) {
            std::cerr << "There is a texture entry with name " << textureIt.first << " without a texture, skipping" << std::endl;
            continue;
        }
        textureSerializeID++;
        if(usedTexture->getSerializeID() == 0 ) {
            usedTexture->setSerializeID(textureSerializeID);
        }
        usedTexture->serialize(document, usedTexturesElement, options);
        std::cout << "Texture entry with name " << textureIt.first << " is serialized with id " << usedTexture->getSerializeID() << std::endl;
    }
}

void PipelineExtension::deserialize(const std::string &fileName, tinyxml2::XMLElement *editorExtensionElement) {
    //missing means the baseline, same as GraphicsPipelineLayout::deserialize
    tinyxml2::XMLElement *linearColorOutputElement = editorExtensionElement->FirstChildElement("LinearColorOutput");
    linearColorOutput = GraphicsPipelineLayout::parseLinearColorOutput(linearColorOutputElement == nullptr ? nullptr : linearColorOutputElement->GetText(), fileName);
    tinyxml2::XMLElement *colorTextureInputElement = editorExtensionElement->FirstChildElement("ColorTextureInput");
    colorTextureInput = GraphicsPipelineLayout::parseColorTextureInput(colorTextureInputElement == nullptr ? nullptr : colorTextureInputElement->GetText(), fileName);

    tinyxml2::XMLElement *usedTexturesElement = editorExtensionElement->FirstChildElement("UsedTextures");
    if (usedTexturesElement == nullptr) {
        std::cerr << "Pipeline extension doesn't have Used Textures. It is invalid" << std::endl;
        return;
    }
    tinyxml2::XMLElement *textureElement = usedTexturesElement->FirstChildElement("Texture");
    while(textureElement != nullptr) {
        std::shared_ptr<Texture> texture = Texture::deserialize(textureElement,this->graphicsWrapper, assetManager.get(), options);
        if(PipelineExtension::isReservedTextureName(texture->getName())) {
            //constructor already built the canonical one, this exact overwrite is how ScreenPlaceHolder ended up duplicated
            std::cout << "Skipping loaded texture [" << texture->getName() << "], it is a reserved placeholder name" << std::endl;
            textureElement = textureElement->NextSiblingElement("Texture");
            continue;
        }
        usedTextures[texture->getName()] = texture;
        std::cout << "read texture with name [" << texture->getName() << "] and id " << texture->getSerializeID() << std::endl;
        textureElement = textureElement->NextSiblingElement("Texture");
    }
}

std::shared_ptr<GraphicsPipelineLayout::StageInfo> PipelineExtension::findSharedStage(const Node *currentNode,
                                                                          std::map<const Node *, std::shared_ptr<GraphicsPipelineLayout::StageInfo>> &builtStages,
                                                                          const std::vector<std::pair<std::set<const Node *>, std::set<const Node *>>> &dependencyGroups) {
    for (auto dependencyGroup:dependencyGroups) {
        if(dependencyGroup.second.find(currentNode) != dependencyGroup.second.end()) {
            //this is the group we should process, lets search for a stage that this node can share
            for(auto groupNode:dependencyGroup.second) {
                auto foundElementIt = builtStages.find(groupNode);
                if(foundElementIt != builtStages.end()) {
                    //we found a match. return the match
                    std::cerr << "found sharable node " << currentNode->getDisplayName() << " will re use " << groupNode->getDisplayName() << std::endl;
                    return foundElementIt->second;
                }
            }
        }
    }
    std::cerr << "not found sharable node " << currentNode->getDisplayName() << std::endl;
    return nullptr;
}
