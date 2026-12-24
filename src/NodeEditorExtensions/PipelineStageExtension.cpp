//
// Created by engin on 18.04.2019.
//

#include <nodeGraph/src/Connection.h>
#include <nodeGraph/src/Node.h>
#include "PipelineStageExtension.h"
#include "../Graphics/Texture.h"
#include "../Graphics/GraphicsPipeline.h"
#include "../Utils/StringUtils.hpp"
#include "../GamePlay/APISerializer.h"
#include "limonAPI/Graphics/RenderMethodInterface.h"
#include <ImGuiHelper.h>

const PipelineStageExtension::LightType PipelineStageExtension::LIGHT_TYPES[] = {
        {"NONE", ""},
        {"DIRECTIONAL", "Texture array"},
        {"POINT", "Cubemap array"} };

void PipelineStageExtension::drawDetailPane(Node *node) {
    ImGui::Indent( 16.0f );
    if (ImGui::CollapsingHeader("Output Textures##PipelineStageExtension")) {

        ImGui::BeginChild("Output Textures##PipelineStageExtensionOutputRegion", ImVec2(0, 120), true, ImGuiWindowFlags_HorizontalScrollbar);
        auto usedTextures = this->pipelineExtension->getUsedTextures();
        for (const Connection *connection:node->getOutputConnections()) {
            //frameBufferID is one value per stage, drop the Screen wire when a sibling output already writes real data
            bool wiredToScreen = false;
            for(auto connectedNode:connection->getConnectedNodes()) {
                if(connectedNode->getName() == "Screen") {
                    wiredToScreen = true;
                    break;
                }
            }
            if(wiredToScreen) {
                for(const Connection *sibling:node->getOutputConnections()) {
                    if(sibling == connection) {
                        continue;
                    }
                    auto siblingIt = outputTextures.find(sibling->getId());
                    if(siblingIt != outputTextures.end() && siblingIt->second.texture != nullptr) {
                        std::string siblingTextureName = siblingIt->second.texture->getName();
                        if(siblingTextureName != PipelineExtension::SCREEN_COLOR_TEXTURE_NAME &&
                           siblingTextureName != PipelineExtension::SCREEN_DEPTH_TEXTURE_NAME &&
                           siblingTextureName != PipelineExtension::IGNORED_TEXTURE_NAME) {
                            pipelineExtension->addError("Disconnected [" + connection->getName() + "] from Screen: sibling output [" +
                                sibling->getName() + "] on this node already writes to texture [" + siblingTextureName +
                                "]. A node can't both go to Screen and write a real texture.");
                            const_cast<Connection*>(connection)->clearConnections();
                            break;
                        }
                    }
                }
            }
            //Ignored is never attached, drop any wire still reading it instead of feeding it the dummy texture
            auto ownSelectionIt = outputTextures.find(connection->getId());
            if(ownSelectionIt != outputTextures.end() && ownSelectionIt->second.texture != nullptr &&
               ownSelectionIt->second.texture->getName() == PipelineExtension::IGNORED_TEXTURE_NAME) {
                std::vector<Node*> consumers = connection->getConnectedNodes();
                if(!consumers.empty()) {
                    pipelineExtension->addError("Disconnected [" + connection->getName() + "] on this node from its consumer(s): "
                        "this output is marked Ignored, so nothing may read it.");
                    const_cast<Connection*>(connection)->clearConnections();
                }
            }
            std::string currentTextureName = "None";
            if (outputTextures.find(connection->getId()) != outputTextures.end()) {
                currentTextureName = outputTextures[connection->getId()].name;
            }
            if (ImGui::BeginCombo(connection->getName().c_str(), currentTextureName.c_str())) {
                for (auto & usedTexture : usedTextures) {
                    if (ImGui::Selectable((usedTexture.first + "##PipelineStageExtensionUsedTexture").c_str())) {
                        OutputTextureInfo textureInfo;
                        textureInfo.name = usedTexture.first;
                        textureInfo.texture = usedTexture.second;
                        outputTextures[connection->getId()] = textureInfo;
                        //On output change, lets check if any of the outputs is multi layered
                        for(auto & outputTexture : outputTextures) {
                            this->anyOutputMultiLayered = false;
                            if(outputTexture.second.texture != nullptr && (
                                  outputTexture.second.texture->getType() == GraphicsInterface::TextureTypes::T2D_ARRAY ||
                                  outputTexture.second.texture->getType() == GraphicsInterface::TextureTypes::TCUBE_MAP ||
                                  outputTexture.second.texture->getType() == GraphicsInterface::TextureTypes::TCUBE_MAP_ARRAY)
                            ) {
                                this->anyOutputMultiLayered = true;
                                break;
                            }
                        }
                    }
                    if (currentTextureName == usedTexture.first) {
                        ImGui::SetItemDefaultFocus();
                    }
                }

                ImGui::EndCombo();
            }
        }
        ImGui::EndChild();
    }
    if (ImGui::CollapsingHeader("Camera to use##PipelineStageExtension")) {
        //shaders read one camera's matrices, so a stage draws one camera's culling results
        const std::string cameraChoices[] = {HardCodedTags::CAMERA_PLAYER, HardCodedTags::CAMERA_LIGHT_DIRECTIONAL, HardCodedTags::CAMERA_LIGHT_POINT};
        const std::string currentCamera = cameraTags.size() == 1 ? cameraTags[0] : (cameraTags.empty() ? std::string("None") : StringUtils::join(cameraTags, ","));
        if (ImGui::BeginCombo("Camera##perPipelineStage", currentCamera.c_str())) {
            for (const std::string &cameraChoice : cameraChoices) {
                if (ImGui::Selectable(cameraChoice.c_str(), currentCamera == cameraChoice)) {
                    cameraTags = {cameraChoice};
                }
            }
            ImGui::EndCombo();
        }
        if (cameraTags.size() != 1) {
            ImGui::TextColored(ImVec4(1.0f, 0.0f, 0.0f, 1.0f), "Pick one camera, the pipeline doesn't build without it.");
        }
    }

    if (ImGui::CollapsingHeader("Object Tags to render##PipelineStageExtension")) {
        std::string joinedString = StringUtils::join(objectTags, ",");
        memset(tempTags, 0, sizeof(tempTags));
        strncpy(tempTags, joinedString.c_str(), joinedString.length());
        ImGui::InputText("Object Tags##perPipelineStage", tempTags, sizeof(tempTags), ImGuiInputTextFlags_CharsNoBlank);
        if(ImGui::IsItemHovered()) {
            ImGui::BeginTooltip();
            ImGui::Text("Builtin Object tags are:");
            ImGui::Text("   %s", HardCodedTags::OBJECT_MODEL_PHYSICAL.c_str());
            ImGui::Text("   %s", HardCodedTags::OBJECT_MODEL_STATIC.c_str());
            ImGui::Text("   ");
            ImGui::Text("   %s",HardCodedTags::OBJECT_MODEL_BASIC.c_str());
            ImGui::Text("   %s",HardCodedTags::OBJECT_MODEL_ANIMATED.c_str());
            ImGui::Text("   %s",HardCodedTags::OBJECT_MODEL_TRANSPARENT.c_str());
            ImGui::Text("   %s",HardCodedTags::OBJECT_MODEL_AMBIENT.c_str());
            ImGui::Text("   %s",HardCodedTags::OBJECT_MODEL_SPECULAR.c_str());
            ImGui::Text("   %s",HardCodedTags::OBJECT_MODEL_NON_OCCLUDER.c_str());
            ImGui::Text("   ");
            ImGui::Text("   %s",HardCodedTags::OBJECT_PLAYER_BASIC.c_str());
            ImGui::Text("   %s",HardCodedTags::OBJECT_PLAYER_ANIMATED.c_str());
            ImGui::Text("   %s",HardCodedTags::OBJECT_PLAYER_TRANSPARENT.c_str());
            ImGui::Text("   ");
            ImGui::Text("A mesh is drawn if any of its tags is listed here");
            ImGui::EndTooltip();
        }
        objectTags = StringUtils::split(std::string(tempTags), ",");
    }

    if (ImGui::CollapsingHeader("Render Settings##PipelineStageExtension")) {
        //ImGui::Text("Cull Mode##FromNodeExtensionSetting");
        ImGui::Text("Cull Mode");//FIXME this is possibly a bug, but it doesn't allow adding escaped text
        if (ImGui::RadioButton("None##CullModeFromNodeExtension", cullMode == GraphicsInterface::CullModes::NONE)) { cullMode = GraphicsInterface::CullModes::NONE; }
        ImGui::SameLine();
        if (ImGui::RadioButton("Front##CullModeFromNodeExtension", cullMode == GraphicsInterface::CullModes::FRONT)) { cullMode = GraphicsInterface::CullModes::FRONT; }
        ImGui::SameLine();
        if (ImGui::RadioButton("Back##CullModeFromNodeExtension", cullMode == GraphicsInterface::CullModes::BACK)) { cullMode = GraphicsInterface::CullModes::BACK; }

        ImGui::Checkbox("Blend", &blendEnabled);
        ImGui::Checkbox("Depth Test", &depthTestEnabled);
        ImGui::Checkbox("Depth Write", &depthWriteEnabled);
        if(depthWriteEnabled && !depthTestEnabled) {
            ImGui::TextColored(ImVec4(1.0f, 0.0f, 0.0f, 1.0f), "Warning: Depth Write enabled but Depth Test disabled. This will not work as expected.");
        }
        ImGui::Checkbox("Scissor Test", &scissorTestEnabled);
        ImGui::Checkbox("sRGB Framebuffer Encode", &framebufferSRGBEnabled);
        ImGui::SameLine();
        ImGuiHelper::ShowHelpMarker("Linear colors written by this stage get encoded to sRGB by the framebuffer. Turn it off for stages that write colors already encoded, like the GUI.");
        if (clearCapabilityMethodName != currentMethodName) {
            clearCapabilityMethodName = currentMethodName;
            methodCanClearOwnLayers = false;
            RenderMethodInterface *methodInterface = RenderMethodInterface::createRenderMethodInterfaceInstance(currentMethodName, this->pipelineExtension->getGraphicsWrapper(), this->pipelineExtension->getLimonAPI());
            if (methodInterface != nullptr) {
                methodCanClearOwnLayers = methodInterface->canClearOwnLayers();
                delete methodInterface;
            }
        }
        ImGui::Text("Clear");
        if (ImGui::RadioButton("Force##ClearModeFromNodeExtension", !clearModeMissing && clearMode == ClearMode::FORCE)) { clearMode = ClearMode::FORCE; clearModeMissing = false; }
        ImGui::SameLine();
        ImGui::BeginDisabled(!methodCanClearOwnLayers);//kept shown when set, so the build error has something to point at
        if (ImGui::RadioButton("Method clears##ClearModeFromNodeExtension", !clearModeMissing && clearMode == ClearMode::METHOD_CLEARS)) { clearMode = ClearMode::METHOD_CLEARS; clearModeMissing = false; }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::RadioButton("Combine##ClearModeFromNodeExtension", !clearModeMissing && clearMode == ClearMode::COMBINE)) { clearMode = ClearMode::COMBINE; clearModeMissing = false; }
        ImGui::SameLine();
        ImGuiHelper::ShowHelpMarker("Force: every output is cleared when the stage starts.\nMethod clears: the render method clears the layers it draws, others are kept. Only for methods that support it.\nCombine: nothing is cleared, the stage draws on top.\nForce and Method clears nodes are never joined into one stage.");

        ImGui::InputInt2("Render Resolution##perPipelineStage", defaultRenderResolution);
        if(defaultRenderResolution[0] < 1) {
            defaultRenderResolution[0] = 1920;
        };
        if(defaultRenderResolution[1] < 1) {
            defaultRenderResolution[1] = 1080;
        };

        ImGui::InputText("Height Option##perPipelineStage",tempHeightOption, sizeof(tempHeightOption)-1, ImGuiInputTextFlags_CharsNoBlank);
        ImGui::InputText("Width Option##perPipelineStage",tempWidthOption, sizeof(tempWidthOption)-1, ImGuiInputTextFlags_CharsNoBlank);

        if (ImGui::BeginCombo("Render Method##RenderMethodCombo", currentMethodName.c_str())) {
            const std::vector<std::string> methodNames = GraphicsPipeline::getRenderMethodNames();
            for (size_t i = 0; i < methodNames.size(); ++i) {
                const std::string &methodName = methodNames.at(i);
                if (ImGui::Selectable(methodName.c_str())) {
                    if(currentMethodName != methodName) {
                        currentMethodName = methodName;
                        //seed the parameter values from the method's schema. Built in methods have no instance, so clear.
                        methodParameters.clear();
                        RenderMethodInterface *methodInterface = RenderMethodInterface::createRenderMethodInterfaceInstance(methodName, this->pipelineExtension->getGraphicsWrapper(), this->pipelineExtension->getLimonAPI());
                        if(methodInterface != nullptr) {
                            methodParameters = methodInterface->getParameters();
                            delete methodInterface;
                        }
                    }
                }
                if (currentMethodName == methodName) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }

        if(!methodParameters.empty() && this->pipelineExtension->getGenerateEditorElementsForParameters() != nullptr) {
            this->pipelineExtension->getGenerateEditorElementsForParameters()(methodParameters, node->getId());
        }

        if(anyOutputMultiLayered) {
            ImGui::Text("The output is layered, what Limon should iterate over? ");
            if (ImGui::BeginCombo("Iterate of##RenderMethodCombo", LIGHT_TYPES[iterateOverLightType].name.c_str())) {
                for (size_t i = 0; i < sizeof(LIGHT_TYPES) / sizeof(LIGHT_TYPES[0]); ++i) {
                    const std::string &methodName = LIGHT_TYPES[i].name;
                    if (ImGui::Selectable(methodName.c_str())) {
                        std::vector<Connection *> outputs = node->getNonConstOutputConnections();
                        if(outputs.size() != 1) {
                            std::cerr << "Multiple outputs can't be handled by the iteration logic." << std::endl;
                            this->pipelineExtension->addError("Multiple outputs can't be handled by the iteration logic.");
                        } else {
                            iterateOverLightType = i;
                            if(originalOutputType.empty()) {
                                originalOutputType = outputs[0]->getDataType();
                            }
                            if(LIGHT_TYPES[i].outputType.empty()) {
                                outputs[0]->setDataType(originalOutputType);
                            } else {
                                outputs[0]->setDataType(LIGHT_TYPES[i].outputType);
                            }


                        }

                    }
                    if (iterateOverLightType == i) {
                        ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }
        }

    }

    ImGui::Unindent( 16.0f );
}

void PipelineStageExtension::serialize(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *parentElement) {
    tinyxml2::XMLElement *stageExtensionElement = document.NewElement("NodeExtension");
    parentElement->InsertEndChild(stageExtensionElement);

    tinyxml2::XMLElement *nameElement = document.NewElement("Name");
    nameElement->SetText(getName().c_str());
    stageExtensionElement->InsertEndChild(nameElement);

    tinyxml2::XMLElement *cullModeElement = document.NewElement("CullMode");
    switch (this->cullMode) {
        case GraphicsInterface::CullModes::FRONT:       cullModeElement->SetText("Front"); break;
        case GraphicsInterface::CullModes::BACK:        cullModeElement->SetText("Back"); break;
        case GraphicsInterface::CullModes::NONE:        cullModeElement->SetText("None"); break;
    }
    stageExtensionElement->InsertEndChild(cullModeElement);

    if(!clearModeMissing) {//saving a guess would hide that nobody chose one
        tinyxml2::XMLElement *clearModeElement = document.NewElement("ClearMode");
        switch (this->clearMode) {
            case ClearMode::FORCE:          clearModeElement->SetText("Force"); break;
            case ClearMode::METHOD_CLEARS:  clearModeElement->SetText("MethodClears"); break;
            case ClearMode::COMBINE:        clearModeElement->SetText("Combine"); break;
        }
        stageExtensionElement->InsertEndChild(clearModeElement);
    }

    tinyxml2::XMLElement *blendEnabledElement = document.NewElement("BlendEnabled");
    blendEnabledElement->SetText(blendEnabled ? "True" : "False");
    stageExtensionElement->InsertEndChild(blendEnabledElement);

    tinyxml2::XMLElement *framebufferSRGBEnabledElement = document.NewElement("FramebufferSRGBEnabled");
    framebufferSRGBEnabledElement->SetText(framebufferSRGBEnabled ? "True" : "False");
    stageExtensionElement->InsertEndChild(framebufferSRGBEnabledElement);

    tinyxml2::XMLElement *depthTestEnabledElement = document.NewElement("DepthTestEnabled");
    depthTestEnabledElement->SetText(depthTestEnabled ? "True" : "False");
    stageExtensionElement->InsertEndChild(depthTestEnabledElement);

    tinyxml2::XMLElement *depthWriteEnabledElement = document.NewElement("DepthWriteEnabled");
    depthWriteEnabledElement->SetText(depthWriteEnabled ? "True" : "False");
    stageExtensionElement->InsertEndChild(depthWriteEnabledElement);

    tinyxml2::XMLElement *scissorTestEnabledElement = document.NewElement("ScissorTestEnabled");
    scissorTestEnabledElement->SetText(scissorTestEnabled ? "True" : "False");
    stageExtensionElement->InsertEndChild(scissorTestEnabledElement);

    tinyxml2::XMLElement *anyOutputMultilayeredElement = document.NewElement("AnyOutputMultiLayered");
    anyOutputMultilayeredElement->SetText(anyOutputMultiLayered ? "True" : "False");
    stageExtensionElement->InsertEndChild(anyOutputMultilayeredElement);

    tinyxml2::XMLElement *cameraTagsElement = document.NewElement("CameraTags");
    cameraTagsElement->SetText(StringUtils::join(cameraTags, ",").c_str());
    stageExtensionElement->InsertEndChild(cameraTagsElement);

    tinyxml2::XMLElement *objectTagsElement = document.NewElement("ObjectTags");
    objectTagsElement->SetText(StringUtils::join(objectTags, ",").c_str());
    stageExtensionElement->InsertEndChild(objectTagsElement);

    tinyxml2::XMLElement *renderResolutionElement = document.NewElement("DefaultRenderResolution");
    stageExtensionElement->InsertEndChild(renderResolutionElement);

    tinyxml2::XMLElement *resolutionXElement = document.NewElement("X");
    resolutionXElement->SetText(defaultRenderResolution[0]);
    renderResolutionElement->InsertEndChild(resolutionXElement);

    tinyxml2::XMLElement *resolutionYElement = document.NewElement("Y");
    resolutionYElement->SetText(defaultRenderResolution[1]);
    renderResolutionElement->InsertEndChild(resolutionYElement);

    renderHeightOption = tempHeightOption;
    renderWidthOption = tempWidthOption;
    tinyxml2::XMLElement *heightOptionElement = document.NewElement("RenderHeightOption");
    heightOptionElement->SetText(renderHeightOption.c_str());
    stageExtensionElement->InsertEndChild(heightOptionElement);

    tinyxml2::XMLElement *widthOptionElement = document.NewElement("RenderWidthOption");
    widthOptionElement->SetText(renderWidthOption.c_str());
    stageExtensionElement->InsertEndChild(widthOptionElement);

    tinyxml2::XMLElement *iterateOverLightTypeElement = document.NewElement("IterateLightType");
    iterateOverLightTypeElement->SetText(iterateOverLightType);
    stageExtensionElement->InsertEndChild(iterateOverLightTypeElement);

    tinyxml2::XMLElement *renderMethodNameElement = document.NewElement("RenderMethodName");
    renderMethodNameElement->SetText(currentMethodName.c_str());
    stageExtensionElement->InsertEndChild(renderMethodNameElement);

    tinyxml2::XMLElement *renderMethodParametersElement = document.NewElement("RenderMethodParameters");
    for (size_t parameterIndex = 0; parameterIndex < methodParameters.size(); ++parameterIndex) {
        APISerializer::serializeParameterRequest(methodParameters[parameterIndex], document, renderMethodParametersElement, parameterIndex);
    }
    stageExtensionElement->InsertEndChild(renderMethodParametersElement);

    tinyxml2::XMLElement *originalOutputTypeElement = document.NewElement("OriginalOutputType");
    originalOutputTypeElement->SetText(originalOutputType.c_str());
    stageExtensionElement->InsertEndChild(originalOutputTypeElement);

    tinyxml2::XMLElement *outputTexturesElements = document.NewElement("OutputTextures");
    stageExtensionElement->InsertEndChild(outputTexturesElements);

    for(const auto& outputIt:outputTextures) {
        OutputTextureInfo outputInfo = outputIt.second;
        tinyxml2::XMLElement *outputInfoElement = document.NewElement("OutputInfo");
        outputTexturesElements->InsertEndChild(outputInfoElement);

        tinyxml2::XMLElement *connectionElement = document.NewElement("Connection");
        connectionElement->SetText(outputIt.first);
        outputInfoElement->InsertEndChild(connectionElement);

        tinyxml2::XMLElement *outputInfoNameElement = document.NewElement("Name");
        outputInfoNameElement->SetText(outputInfo.name.c_str());
        outputInfoElement->InsertEndChild(outputInfoNameElement);

        tinyxml2::XMLElement *outputInfoAttachPointElement = document.NewElement("AttachPoint");
        std::string attachPointName;
        switch (outputInfo.attachPoint) {
            case GraphicsInterface::FrameBufferAttachPoints::NONE: attachPointName = "NONE"; break;
            case GraphicsInterface::FrameBufferAttachPoints::COLOR0: attachPointName = "COLOR0"; break;
            case GraphicsInterface::FrameBufferAttachPoints::COLOR1: attachPointName = "COLOR1"; break;
            case GraphicsInterface::FrameBufferAttachPoints::COLOR2: attachPointName = "COLOR2"; break;
            case GraphicsInterface::FrameBufferAttachPoints::COLOR3: attachPointName = "COLOR3"; break;
            case GraphicsInterface::FrameBufferAttachPoints::COLOR4: attachPointName = "COLOR4"; break;
            case GraphicsInterface::FrameBufferAttachPoints::COLOR5: attachPointName = "COLOR5"; break;
            case GraphicsInterface::FrameBufferAttachPoints::COLOR6: attachPointName = "COLOR6"; break;
            case GraphicsInterface::FrameBufferAttachPoints::DEPTH: attachPointName = "DEPTH"; break;
        }
        outputInfoAttachPointElement->SetText(attachPointName.c_str());
        outputInfoElement->InsertEndChild(outputInfoAttachPointElement);
        if(outputInfo.texture != nullptr) {
            tinyxml2::XMLElement *outputInfoTextureNameElement = document.NewElement("TextureName");
            outputInfoTextureNameElement->SetText(outputInfo.texture->getName().c_str());
            outputInfoElement->InsertEndChild(outputInfoTextureNameElement);
        }
    }

    //serialize program info.

    tinyxml2::XMLElement *programInfoNameElement = document.NewElement("ProgramInfo");
    stageExtensionElement->InsertEndChild(programInfoNameElement);

    tinyxml2::XMLElement *vertexNameElement = document.NewElement("VertexShaderName");
    vertexNameElement->SetText(programNameInfo.vertexShaderName.c_str());
    programInfoNameElement->InsertEndChild(vertexNameElement);

    tinyxml2::XMLElement *geometryNameElement = document.NewElement("GeometryShaderName");
    geometryNameElement->SetText(programNameInfo.geometryShaderName.c_str());
    programInfoNameElement->InsertEndChild(geometryNameElement);

    tinyxml2::XMLElement *fragmentNameElement = document.NewElement("FragmentShaderName");
    fragmentNameElement->SetText(programNameInfo.fragmentShaderName.c_str());
    programInfoNameElement->InsertEndChild(fragmentNameElement);

    tinyxml2::XMLElement *materialRequiredElement = document.NewElement("MaterialRequired");
    materialRequiredElement->SetText(programNameInfo.materialRequired ? "True" : "False");
    programInfoNameElement->InsertEndChild(materialRequiredElement);

    tinyxml2::XMLElement *modelBoneTransformUsedElement = document.NewElement("ModelBoneTransformUsed");
    modelBoneTransformUsedElement->SetText(programNameInfo.modelBoneTransformUsed ? "True" : "False");
    programInfoNameElement->InsertEndChild(modelBoneTransformUsedElement);

    tinyxml2::XMLElement *shadowDirectionalUsedElement = document.NewElement("ShadowDirectionalUsed");
    shadowDirectionalUsedElement->SetText(programNameInfo.shadowDirectionalUsed ? "True" : "False");
    programInfoNameElement->InsertEndChild(shadowDirectionalUsedElement);

    tinyxml2::XMLElement *shadowPointUsedElement = document.NewElement("ShadowPointUsed");
    shadowPointUsedElement->SetText(programNameInfo.shadowPointUsed ? "True" : "False");
    programInfoNameElement->InsertEndChild(shadowPointUsedElement);
}

void PipelineStageExtension::deserialize(const std::string &nodeName, tinyxml2::XMLElement *nodeExtensionElement) {
    tinyxml2::XMLElement *cullModeElement = nodeExtensionElement->FirstChildElement("CullMode");
    this->cullMode = GraphicsInterface::CullModes::NONE;
    if (cullModeElement == nullptr || cullModeElement->GetText() == nullptr) {
        std::cerr << "Pipeline stage extension doesn't have CullMode. Defaulting to none" << std::endl;
    } else {
        std::string cullModeString = cullModeElement->GetText();
        if(cullModeString == "Front") {
            this->cullMode = GraphicsInterface::CullModes::FRONT;
        } else if(cullModeString == "Back") {
            this->cullMode = GraphicsInterface::CullModes::BACK;
        } else if(cullModeString == "None") {
            this->cullMode = GraphicsInterface::CullModes::NONE;
        } else if(cullModeString == "NoChange") {
            //loaded so the graph can still be opened and fixed, the built pipeline of the same file is rejected
            this->cullMode = GraphicsInterface::CullModes::BACK;
            std::cerr << "Pipeline stage node " << nodeName << " has cull mode NoChange, which no longer exists. Loaded as Back, check it and save the pipeline again" << std::endl;
        } else {
            std::cerr << "Pipeline stage extension cullMode is unknown. Defaulting to none" << std::endl;
        }
    }

    //loaded so the graph can still be opened and fixed, the builder refuses the node until a mode is picked
    this->clearMode = ClearMode::COMBINE;
    this->clearModeMissing = true;
    tinyxml2::XMLElement *clearModeElement = nodeExtensionElement->FirstChildElement("ClearMode");
    if(clearModeElement != nullptr && clearModeElement->GetText() != nullptr) {
        std::string clearModeString = clearModeElement->GetText();
        if(clearModeString == "Force") {
            clearMode = ClearMode::FORCE;
            clearModeMissing = false;
        } else if(clearModeString == "MethodClears") {
            clearMode = ClearMode::METHOD_CLEARS;
            clearModeMissing = false;
        } else if(clearModeString == "Combine") {
            clearMode = ClearMode::COMBINE;
            clearModeMissing = false;
        }
    }
    if(clearModeMissing) {
        std::cerr << "Pipeline stage node " << nodeName << " has no known ClearMode, set it before building the pipeline" << std::endl;
    }
    
    tinyxml2::XMLElement *blendEnabledElement = nodeExtensionElement->FirstChildElement("BlendEnabled");
    this->blendEnabled = true;
    if(blendEnabledElement == nullptr || blendEnabledElement->GetText() == nullptr) {
        std::cerr << "Pipeline stage extension doesn't have BlendEnabled flag. Defaulting to true" << std::endl;
    } else {
        std::string blendEnabledString = blendEnabledElement->GetText();
        if(blendEnabledString == "True") {
            blendEnabled = true;
        } else if(blendEnabledString == "False") {
            blendEnabled =false;
        } else {
            std::cerr << "Pipeline stage extension doesn't BlendEnabled flag value is unknown. Defaulting to true" << std::endl;    
        }
    }

    tinyxml2::XMLElement *framebufferSRGBEnabledElement = nodeExtensionElement->FirstChildElement("FramebufferSRGBEnabled");
    this->framebufferSRGBEnabled = true;
    if(framebufferSRGBEnabledElement == nullptr || framebufferSRGBEnabledElement->GetText() == nullptr) {
        std::cerr << "Pipeline stage extension doesn't have FramebufferSRGBEnabled flag. Defaulting to true" << std::endl;
    } else {
        std::string framebufferSRGBEnabledString = framebufferSRGBEnabledElement->GetText();
        if(framebufferSRGBEnabledString == "True") {
            framebufferSRGBEnabled = true;
        } else if(framebufferSRGBEnabledString == "False") {
            framebufferSRGBEnabled = false;
        } else {
            std::cerr << "Pipeline stage extension FramebufferSRGBEnabled flag value is unknown. Defaulting to true" << std::endl;
        }
    }

    tinyxml2::XMLElement *depthTestEnabledElement = nodeExtensionElement->FirstChildElement("DepthTestEnabled");
    this->depthTestEnabled = true;
    if(depthTestEnabledElement == nullptr || depthTestEnabledElement->GetText() == nullptr) {
        std::cerr << "Pipeline stage extension doesn't have DepthTestEnabled flag. Defaulting to true" << std::endl;
    } else {
        std::string depthTestEnabledString = depthTestEnabledElement->GetText();
        if(depthTestEnabledString == "True") {
            depthTestEnabled = true;
        } else if(depthTestEnabledString == "False") {
            depthTestEnabled =false;
        } else {
            std::cerr << "Pipeline stage extension doesn't DepthTestEnabled flag value is unknown. Defaulting to true" << std::endl;
        }
    }

    tinyxml2::XMLElement *depthWriteEnabledElement = nodeExtensionElement->FirstChildElement("DepthWriteEnabled");
    this->depthWriteEnabled = true;
    if(depthWriteEnabledElement == nullptr || depthWriteEnabledElement->GetText() == nullptr) {
        std::cerr << "Pipeline stage extension doesn't have Depth Write Enabled flag. Defaulting to true" << std::endl;
    } else {
        std::string depthWriteEnabledString = depthWriteEnabledElement->GetText();
        if(depthWriteEnabledString == "True") {
            depthWriteEnabled = true;
        } else if(depthWriteEnabledString == "False") {
            depthWriteEnabled =false;
        } else {
            std::cerr << "Pipeline stage extension doesn't Depth Write Enabled flag value is unknown. Defaulting to true" << std::endl;
        }
    }

    tinyxml2::XMLElement *scissorTestEnabledElement = nodeExtensionElement->FirstChildElement("ScissorTestEnabled");
    this->scissorTestEnabled = true;
    if(scissorTestEnabledElement == nullptr || scissorTestEnabledElement->GetText() == nullptr) {
        std::cerr << "Pipeline stage extension doesn't have ScissorTestEnabled flag. Defaulting to true" << std::endl;
    } else {
        std::string scissorTestEnabledString = scissorTestEnabledElement->GetText();
        if(scissorTestEnabledString == "True") {
            scissorTestEnabled = true;
        } else if(scissorTestEnabledString == "False") {
            scissorTestEnabled =false;
        } else {
            std::cerr << "Pipeline stage extension doesn't ScissorTestEnabled flag value is unknown. Defaulting to true" << std::endl;
        }
    }

    tinyxml2::XMLElement *renderResolutionElement = nodeExtensionElement->FirstChildElement("DefaultRenderResolution");
    if(renderResolutionElement == nullptr) {
        std::cerr << "Pipeline stage extension doesn't have RenderResolution saved. Defaulting to 1920x1080" << std::endl;
    } else {
        tinyxml2::XMLElement *resolutionXElement = renderResolutionElement->FirstChildElement("X");
        if(resolutionXElement == nullptr || resolutionXElement->GetText() == nullptr) {
            std::cerr << "Pipeline stage extension doesn't have resolution X set. Defaulting to 1920" << std::endl;
        } else {
            defaultRenderResolution[0] = std::stoi(resolutionXElement->GetText());
        }
        tinyxml2::XMLElement *resolutionYElement = renderResolutionElement->FirstChildElement("Y");
        if(resolutionYElement == nullptr || resolutionYElement->GetText() == nullptr) {
            std::cerr << "Pipeline stage extension doesn't have resolution X set. Defaulting to 1080" << std::endl;
        } else {
            defaultRenderResolution[1] = std::stoi(resolutionYElement->GetText());
        }
    }

    tinyxml2::XMLElement *renderWidthOptionElement = nodeExtensionElement->FirstChildElement("RenderWidthOption");
    if(renderWidthOptionElement == nullptr) {
        std::cout << "Pipeline stage extension for "<< nodeName << " doesn't have Render width option. " << std::endl;
    } else {
        if( renderWidthOptionElement->GetText() != nullptr) {
            this->renderWidthOption = renderWidthOptionElement->GetText();
        }
    }

    tinyxml2::XMLElement *renderHeightOptionElement = nodeExtensionElement->FirstChildElement("RenderHeightOption");
    if(renderHeightOptionElement == nullptr) {
        std::cout << "Pipeline stage extension doesn't have Render height option. " << std::endl;
    } else {
        if( renderHeightOptionElement->GetText() != nullptr) {
            this->renderHeightOption = renderHeightOptionElement->GetText();
        }
    }
    strncpy(this->tempHeightOption,renderHeightOption.c_str(), sizeof(tempHeightOption)/ sizeof(tempHeightOption[0]) - 1);
    strncpy(this->tempWidthOption,renderWidthOption.c_str(), sizeof(tempWidthOption)/ sizeof(tempWidthOption[0]) - 1);


    tinyxml2::XMLElement *anyOutputMultilayeredElement = nodeExtensionElement->FirstChildElement("AnyOutputMultiLayered");
    this->anyOutputMultiLayered = true;
    if(anyOutputMultilayeredElement == nullptr || anyOutputMultilayeredElement->GetText() == nullptr) {
        std::cerr << "Pipeline stage extension doesn't have AnyOutputMultiLayered flag. Defaulting to true" << std::endl;
    } else {
        std::string anyOutputMultilayeredString = anyOutputMultilayeredElement->GetText();
        if(anyOutputMultilayeredString == "True") {
            anyOutputMultiLayered = true;
        } else if(anyOutputMultilayeredString == "False") {
            anyOutputMultiLayered =false;
        } else {
            std::cerr << "Pipeline stage extension doesn't AnyOutputMultiLayered flag value is unknown. Defaulting to true" << std::endl;
        }
    }

    tinyxml2::XMLElement *objectTagsElement = nodeExtensionElement->FirstChildElement("ObjectTags");
    if (objectTagsElement != nullptr) {
        if(objectTagsElement->GetText() == nullptr) {
            std::cout << "Pipeline Stage ObjectTags setting has no text, assuming empty!" << std::endl;
        } else {
            std::string objectTagsString = objectTagsElement->GetText();
            objectTags = StringUtils::split(objectTagsString, ",");
        }
    }

    tinyxml2::XMLElement *cameraTagsElement = nodeExtensionElement->FirstChildElement("CameraTags");
    if (cameraTagsElement != nullptr) {
        if(cameraTagsElement->GetText() == nullptr) {
            std::cerr << "Pipeline Stage CameraTags setting has no text, assuming empty!" << std::endl;
        } else {
            std::string cameraTagsString = cameraTagsElement->GetText();
            cameraTags = StringUtils::split(cameraTagsString, ",");
        }
    }

    tinyxml2::XMLElement *renderMethodNameElement = nodeExtensionElement->FirstChildElement("RenderMethodName");
    if(renderMethodNameElement == nullptr) {
        std::cerr << "Pipeline stage extension doesn't have Render method name. " << std::endl;
    } else {
        if( renderMethodNameElement->GetText() != nullptr) {
            this->currentMethodName = renderMethodNameElement->GetText();
        }
    }

    this->methodParameters.clear();
    tinyxml2::XMLElement *renderMethodParametersElement = nodeExtensionElement->FirstChildElement("RenderMethodParameters");
    if(renderMethodParametersElement != nullptr) {
        tinyxml2::XMLElement *parameterElement = renderMethodParametersElement->FirstChildElement("Parameter");
        while(parameterElement != nullptr) {
            uint32_t parameterIndex = 0;
            std::shared_ptr<LimonTypes::GenericParameter> request = APISerializer::deserializeParameterRequest(parameterElement, parameterIndex);
            if(request != nullptr) {
                if(parameterIndex >= this->methodParameters.size()) {
                    this->methodParameters.resize(parameterIndex + 1);
                }
                this->methodParameters[parameterIndex] = *request;
            }
            parameterElement = parameterElement->NextSiblingElement("Parameter");
        }
    }

    // Reconcile the saved values against the render method's current parameter list. A dynamic render
    // method may have gained (or changed) parameters since this node was saved; without this, an
    // already-selected method whose schema grew would never expose the new fields in the editor,
    // because methodParameters is only re-seeded when the combo selection changes. createRenderMethodInterfaceInstance
    // returns nullptr for built-in methods (they are not in the dynamic map), so they are left untouched.
    if(!this->currentMethodName.empty() && this->pipelineExtension != nullptr) {
        RenderMethodInterface *methodInterface = RenderMethodInterface::createRenderMethodInterfaceInstance(this->currentMethodName, this->pipelineExtension->getGraphicsWrapper(), this->pipelineExtension->getLimonAPI());
        if(methodInterface != nullptr) {
            std::vector<LimonTypes::GenericParameter> schemaParameters = methodInterface->getParameters();
            delete methodInterface;
            // overlay saved values onto the current schema, by index
            for(size_t parameterIndex = 0; parameterIndex < schemaParameters.size() && parameterIndex < this->methodParameters.size(); ++parameterIndex) {
                schemaParameters[parameterIndex].value = this->methodParameters[parameterIndex].value;
                schemaParameters[parameterIndex].isSet = this->methodParameters[parameterIndex].isSet;
            }
            this->methodParameters = schemaParameters;
        }
    }

    tinyxml2::XMLElement *iterateLightTypeElement = nodeExtensionElement->FirstChildElement("IterateLightType");
    this->iterateOverLightType = 0;
    if(iterateLightTypeElement == nullptr || iterateLightTypeElement->GetText() == nullptr) {
        std::cerr << "Pipeline stage extension doesn't have IterateLightType. Defaulting to 0. This might cause issues." << std::endl;
    } else {
        std::string iterateLightTypeString = iterateLightTypeElement->GetText();
        this->iterateOverLightType = std::stoul(iterateLightTypeString);
    }


    tinyxml2::XMLElement *originalOutputTypeElement = nodeExtensionElement->FirstChildElement("OriginalOutputType");
    if(originalOutputTypeElement == nullptr) {
        std::cerr << "Pipeline stage extension doesn't have OriginalOutputType flag. It would be assumed empty" << std::endl;
    } else {
        if(originalOutputTypeElement->GetText() != nullptr) {
            this->originalOutputType = originalOutputTypeElement->GetText();
        }
    }

    //deserialize the outputs.
    tinyxml2::XMLElement *outputTexturesElement = nodeExtensionElement->FirstChildElement("OutputTextures");
    if(outputTexturesElement == nullptr ) {
        std::cerr << "Pipeline stage extension doesn't have OutputTextures. This is most likely an error." << std::endl;
    } else {
        tinyxml2::XMLElement *outputInfoElement = outputTexturesElement->FirstChildElement("OutputInfo"); {
            while (outputInfoElement != nullptr) {
                OutputTextureInfo info;

                tinyxml2::XMLElement *nameElement = outputInfoElement->FirstChildElement("Name");
                if(nameElement == nullptr || nameElement->GetText() == nullptr) {
                    std::cerr << "Pipeline stage extension Output Info doesn't have name. This is most likely an error." << std::endl;
                } else {
                    info.name = nameElement->GetText();
                }

                tinyxml2::XMLElement *textureNameElement = outputInfoElement->FirstChildElement("TextureName");
                if(textureNameElement == nullptr || textureNameElement->GetText() == nullptr) {
                    std::cerr << "Pipeline stage extension Output Info doesn't have TextureName. This is most likely an error." << std::endl;
                } else {
                    std::string textureNameString = textureNameElement->GetText();
                    auto& usedTextures = this->pipelineExtension->getUsedTextures();
                    if(usedTextures.find(textureNameString) == usedTextures.end()) {
                        std::cerr << "Pipeline stage extension Output Info TextureName not found. This is most likely an error." << std::endl;
                    }  else {
                        info.texture = usedTextures.at(textureNameString);
                    }
                }

                tinyxml2::XMLElement *outputInfoNameElement = outputInfoElement->FirstChildElement("AttachPoint");
                if(outputInfoNameElement == nullptr || outputInfoNameElement->GetText() == nullptr) {
                    std::cerr << "Pipeline stage extension Output Info doesn't have AttachPoint. This is most likely an error." << std::endl;
                } else {
                    std::string attachPointString = outputInfoNameElement->GetText();
                    if (attachPointString == "NONE") { info.attachPoint = GraphicsInterface::FrameBufferAttachPoints::NONE; }
                    else if (attachPointString == "COLOR0") { info.attachPoint = GraphicsInterface::FrameBufferAttachPoints::COLOR0; }
                    else if (attachPointString == "COLOR1") { info.attachPoint = GraphicsInterface::FrameBufferAttachPoints::COLOR1; }
                    else if (attachPointString == "COLOR2") { info.attachPoint = GraphicsInterface::FrameBufferAttachPoints::COLOR2; }
                    else if (attachPointString == "COLOR3") { info.attachPoint = GraphicsInterface::FrameBufferAttachPoints::COLOR3; }
                    else if (attachPointString == "COLOR4") { info.attachPoint = GraphicsInterface::FrameBufferAttachPoints::COLOR4; }
                    else if (attachPointString == "COLOR5") { info.attachPoint = GraphicsInterface::FrameBufferAttachPoints::COLOR5; }
                    else if (attachPointString == "COLOR6") { info.attachPoint = GraphicsInterface::FrameBufferAttachPoints::COLOR6; }
                    else if (attachPointString == "DEPTH") { info.attachPoint = GraphicsInterface::FrameBufferAttachPoints::DEPTH; }
                    else {
                        std::cerr << "Pipeline stage extension Output Info AttachPoint unknown. This is most likely an error." << std::endl;
                        info.attachPoint = GraphicsInterface::FrameBufferAttachPoints::NONE;
                    }
                }

                tinyxml2::XMLElement *connectionElement = outputInfoElement->FirstChildElement("Connection");
                if(connectionElement == nullptr || connectionElement->GetText() == nullptr) {
                    std::cerr << "Pipeline stage extension Output Info doesn't have ConnectionId. This is most likely an error. Skipping" << std::endl;
                } else {
                     uint32_t connectionId = std::stoul(connectionElement->GetText());
                     this->outputTextures[connectionId] = info;
                }
                outputInfoElement = outputInfoElement->NextSiblingElement("OutputInfo");
            }
        }
    }

    tinyxml2::XMLElement *programInfoElement = nodeExtensionElement->FirstChildElement("ProgramInfo");
    if(programInfoElement == nullptr) {
        std::cerr << "No Program Info found for node, most likely an error." << std::endl;
    } else {
        ProgramNameInfo tempProgramNameInfo;
        tinyxml2::XMLElement *vertexShaderNameElement = programInfoElement->FirstChildElement("VertexShaderName");
        if(vertexShaderNameElement == nullptr || vertexShaderNameElement->GetText() == nullptr) {
            std::cerr << "Program Info has no vertex Shader Name, most likely an error." << std::endl;
        } else {
            tempProgramNameInfo.vertexShaderName = vertexShaderNameElement->GetText();
        }

        tinyxml2::XMLElement *geometryShaderNameElement = programInfoElement->FirstChildElement("GeometryShaderName");
        if(geometryShaderNameElement == nullptr || geometryShaderNameElement->GetText() == nullptr) {
            std::cerr << "Program Info has no geometry Shader Name." << std::endl;
        } else {
            tempProgramNameInfo.geometryShaderName = geometryShaderNameElement->GetText();
        }

        tinyxml2::XMLElement *fragmentShaderNameElement = programInfoElement->FirstChildElement("FragmentShaderName");
        if(fragmentShaderNameElement == nullptr || fragmentShaderNameElement->GetText() == nullptr) {
            std::cerr << "Program Info has no fragment Shader Name, most likely an error." << std::endl;
        } else {
            tempProgramNameInfo.fragmentShaderName = fragmentShaderNameElement->GetText();
        }

        //these 4 flags were added after the initial ProgramInfo format; default missing/unreadable ones to
        //true (i.e. "reserved unit needed") rather than false, so a save from before this existed keeps the
        //old, conservative texture-unit reservation behaviour instead of silently under-reserving.
        auto readReservedUnitFlag = [&](const char* elementName) -> bool {
            tinyxml2::XMLElement *flagElement = programInfoElement->FirstChildElement(elementName);
            if(flagElement == nullptr || flagElement->GetText() == nullptr) {
                return true;
            }
            std::string flagString = flagElement->GetText();
            if(flagString == "True") {
                return true;
            } else if(flagString == "False") {
                return false;
            } else {
                std::cerr << "Program Info " << elementName << " value is unknown, defaulting to true" << std::endl;
                return true;
            }
        };
        tempProgramNameInfo.materialRequired = readReservedUnitFlag("MaterialRequired");
        tempProgramNameInfo.modelBoneTransformUsed = readReservedUnitFlag("ModelBoneTransformUsed");
        tempProgramNameInfo.shadowDirectionalUsed = readReservedUnitFlag("ShadowDirectionalUsed");
        tempProgramNameInfo.shadowPointUsed = readReservedUnitFlag("ShadowPointUsed");

        if(!tempProgramNameInfo.vertexShaderName.empty() && !tempProgramNameInfo.fragmentShaderName.empty()) {
            this->programNameInfo = tempProgramNameInfo;
        }
    }
}

GraphicsInterface::FrameBufferAttachPoints PipelineStageExtension::getOutputTextureIndex(const Connection* connection) const {
    auto indexIt = outputTextures.find(connection->getId());
    if(indexIt == outputTextures.end()) {
        return GraphicsInterface::FrameBufferAttachPoints::NONE;
    } else {
        return indexIt->second.attachPoint;
    }
}
std::shared_ptr<Texture> PipelineStageExtension::getOutputTexture(const Connection* connection) const {
    auto textureIt = outputTextures.find(connection->getId());
    if(textureIt == outputTextures.end()) {
        return nullptr;
    } else {
        return textureIt->second.texture;
    }
}

const PipelineStageExtension::OutputTextureInfo* PipelineStageExtension::getOutputTextureInfo(const Connection* connection) const {
    auto textureIt = outputTextures.find(connection->getId());
    if(textureIt == outputTextures.end()) {
        return nullptr;
    } else {
        return &(textureIt->second);
    }
}

PipelineStageExtension::PipelineStageExtension(const NodeType *nodeType, PipelineExtension *pipelineExtension) : NodeExtension(nodeType), pipelineExtension(pipelineExtension) {
    if(nodeType == nullptr) {
        std::cerr << "nodeType is not set, program info can't be used." << std::endl;
        return;
    }
    auto& extraVariables = nodeType->extraVariables;
    if(extraVariables.find("vertexShaderName") == extraVariables.end() ||
        extraVariables.find("geometryShaderName") == extraVariables.end()) {
        std::cerr << "Program info can't be found from nodeType " << nodeType->name << std::endl;
    } else {
        this->programNameInfo.vertexShaderName = extraVariables.at("vertexShaderName");
        this->programNameInfo.fragmentShaderName = extraVariables.at("fragmentShaderName");
        if(extraVariables.find("geometryShaderName") != extraVariables.end()) {
            this->programNameInfo.geometryShaderName = extraVariables.at("geometryShaderName");
        }
    }

}