//
// Created by engin on 28/09/2021.
//

#include <algorithm>
#include "../Assets/AssetTreeManager.h"
#include <cmath>
#include <climits>
#include <Assets/Animations/AnimationLoader.h>
#include "Editor.h"
#include "../LimonFileSystem.h"
#include "PreviewRenderer.h"
#include "World.h"
#include "../WorldAPIAccessor.h"
#include "ImGuiHelper.h"
#include "Camera/PerspectiveCamera.h"
#include "GameObjects/Model.h"
#include "GameObjects/ModelGroup.h"
#include "GameObjects/Players/PhysicalPlayer.h"
#include "GameObjects/Players/MenuPlayer.h"
#include "GameObjects/Players/FreeCursorPlayer.h"
#include "GameObjects/Players/FreeMovingPlayer.h"
#include "limonAPI/CameraExtensionInterface.h"
#include "GameObjects/CameraRig.h"
#include "GameObjects/TriggerObject.h"
#include "GUI/GUICursor.h"
#include "GUI/GUILayer.h"
#include "Assets/Animations/AnimationCustom.h"
#include "AnimationSequencer.h"
#include "WorldSaver.h"
#include "Package/PackageBuilder.h"
#include "Package/EngineDataFiles.h"
#include <filesystem>
#include <SDL3/SDL_misc.h>
#include "AI/AIMovementGrid.h"
#include "../Utils/ClosestNotMeConvexResultCallback.h"
#include "../Utils/GhostAwareQuery.h"
#include "Graphics/Particles/Emitter.h"
#include "Graphics/Particles/GPUParticleEmitter.h"
#include "GamePlay/APISerializer.h"
#include "nodeGraph/src/NodeGraph.h"
#include "NodeEditorExtensions/PipelineExtension.h"
#include "NodeEditorExtensions/IterationExtension.h"
#include "NodeEditorExtensions/PipelineStageExtension.h"
#include "GameObjects/GUIText.h"
#include "Utils/HardCodedTags.h"
#include "Graphics/GraphicsPipeline.h"
#include "GameObjects/GUIImage.h"
#include "GameObjects/GUIButton.h"
#include "GameObjects/GUIAnimation.h"
#include "Occlusion/VisibilityManager.h"
#include "ProfilerUI.h"
#include "Utils/GLMConverter.h"
#include <glm/gtx/matrix_decompose.hpp>
#include <glm/gtx/euler_angles.hpp>

Editor::Editor(World *world) : world(world){
    occlusionDebugReverseOption = world->options->getOption<bool>(HASH("occlusion_debugReverse"));
    occlusionDebugOverlayOpacityOption = world->options->getOption<double>(HASH("occlusion_debugOverlayOpacity"));
    imgGuiHelper = new ImGuiHelper(world->assetManager, world->options);
    previewRenderer = std::make_unique<PreviewRenderer>(world, imgGuiHelper);

    world->getName().copy(worldSaveNameBuffer, sizeof(worldSaveNameBuffer));

}

Editor::~Editor() {
    //~World resets us while its objects are still alive, so the mesh keeping the alteration is still valid
    releaseAlteredMaterialEdit();
    holdSelectedMaterial(nullptr);
    delete nodeGraph;
    delete pipelineExtension;
    delete iterationExtension;
    delete imgGuiHelper;
    delete request;
}

bool Editor::generateEditorElementsForParameters(std::vector<LimonTypes::GenericParameter> &runParameters, uint32_t index) {
    bool isAllSet = true;
    std::set<std::string> passDescriptions;
    for (size_t i = 0; i < runParameters.size(); ++i) {
        LimonTypes::GenericParameter& parameter = runParameters[i];
        if(passDescriptions.find(parameter.description) != passDescriptions.end()) {
            continue;
        }
        switch(parameter.requestType) {

            case LimonTypes::GenericParameter::RequestParameterTypes::MULTI_SELECT: {
                parameter.valueType = LimonTypes::GenericParameter::ValueTypes::STRING;
                if (ImGui::BeginCombo((parameter.description + "##triggerParam" + std::to_string(i) + "##" + std::to_string(index)).c_str(), parameter.value.stringValue)) {
                    for (size_t j = i+1; j < runParameters.size(); ++j) {
                        if(runParameters[j].requestType == LimonTypes::GenericParameter::RequestParameterTypes::MULTI_SELECT && runParameters[j].description == runParameters[i].description) {
                            bool isThisElementSelected = (std::strcmp(runParameters[j].value.stringValue,parameter.value.stringValue) == 0);

                            if (ImGui::Selectable(runParameters[j].value.stringValue, isThisElementSelected)) {
                                strncpy(parameter.value.stringValue,runParameters[j].value.stringValue, sizeof(runParameters[j].value.stringValue));
                                parameter.isSet = true;
                            }
                            if(isThisElementSelected) {
                                ImGui::SetItemDefaultFocus();
                            }
                        }
                    }
                    ImGui::EndCombo();
                }
            }
            passDescriptions.insert(parameter.description);
            break;
            case LimonTypes::GenericParameter::RequestParameterTypes::MODEL: {
                parameter.valueType = LimonTypes::GenericParameter::ValueTypes::LONG;
                std::string currentObject;
                Model* foundModel = nullptr;
                if (parameter.isSet) {
                    auto objectIt = world->objects.find((uint32_t)(parameter.value.longValue));
                    foundModel = (objectIt != world->objects.end()) ? objectIt->second : nullptr;
                    if (foundModel != nullptr) {
                        currentObject = foundModel->getName();
                    } else {
                        parameter.isSet = false;
                        currentObject = "Not selected";
                        isAllSet = false;
                    }
                } else {
                    currentObject = "Not selected";
                    isAllSet = false;
                }
                if (ImGui::BeginCombo((parameter.description + "##triggerParam" + std::to_string(i) + "##" + std::to_string(index)).c_str(),
                                      currentObject.c_str())) {
                    for (auto it = world->objects.begin(); it != world->objects.end(); it++) {
                        Model* currentModel = it->second;
                        bool isThisModelSelected = (currentObject == currentModel->getName());

                        if (ImGui::Selectable(currentModel->getName().c_str(), isThisModelSelected)) {
                            parameter.value.longValue = static_cast<long>(currentModel->getWorldObjectID());
                            parameter.isSet = true;
                        }
                        if(isThisModelSelected) {
                            ImGui::SetItemDefaultFocus();
                        }
                    }
                    ImGui::EndCombo();
                }
                putPickReferencedObjectButton(foundModel, "##triggerParam" + std::to_string(i) + "##" + std::to_string(index));
            }
                break;
            case LimonTypes::GenericParameter::RequestParameterTypes::ANIMATION: {
                parameter.valueType = LimonTypes::GenericParameter::ValueTypes::LONG;
                std::string currentAnimation;
                if (parameter.isSet) {
                    uint32_t animIndex = static_cast<uint32_t>(parameter.value.longValue);
                    if (animIndex < world->loadedAnimations.size()) {
                        currentAnimation = world->loadedAnimations[animIndex].getName();
                    } else {
                        parameter.isSet = false;
                        currentAnimation = "Not selected";
                        isAllSet = false;
                    }
                } else {
                    currentAnimation = "Not selected";
                    isAllSet = false;
                }
                if (ImGui::BeginCombo((parameter.description + "##triggerParam" + std::to_string(i) + "##" + std::to_string(index)).c_str(),
                                      currentAnimation.c_str())) {
                    for (uint32_t j = 0; j < world->loadedAnimations.size(); ++j) {

                        bool isThisAnimationSelected = (currentAnimation == world->loadedAnimations[j].getName().c_str());

                        if (ImGui::Selectable(world->loadedAnimations[j].getName().c_str(), isThisAnimationSelected)) {
                            parameter.value.longValue = static_cast<long>(j);
                            parameter.isSet = true;
                        }

                        if(isThisAnimationSelected) {
                            ImGui::SetItemDefaultFocus();
                        }

                    }
                    ImGui::EndCombo();
                }
                break;
            }
            case LimonTypes::GenericParameter::RequestParameterTypes::GUI_TEXT: {
                parameter.valueType = LimonTypes::GenericParameter::ValueTypes::LONG;
                std::string currentGUIText;
                GameObject* referencedGUIText = nullptr;
                if (parameter.isSet) {
                    if(world->guiElements.find(static_cast<uint32_t>(parameter.value.longValue)) != world->guiElements.end()) {
                        GameObject* guiGameObject = dynamic_cast<GameObject*>(world->guiElements[static_cast<uint32_t>(parameter.value.longValue)]);
                        if(guiGameObject != nullptr && guiGameObject->getTypeID() == GameObject::ObjectTypes::GUI_TEXT) {
                            currentGUIText = guiGameObject->getName();
                            referencedGUIText = guiGameObject;
                        }
                    } else {
                        parameter.isSet = false;
                        currentGUIText = "Not selected";
                        isAllSet = false;
                    }
                } else {
                    currentGUIText = "Not selected";
                    isAllSet = false;
                }
                if (ImGui::BeginCombo((parameter.description + "##triggerParam" + std::to_string(i) + "##" + std::to_string(index)).c_str(),
                                      currentGUIText.c_str())) {
                    for(auto it = world->guiElements.begin(); it != world->guiElements.end(); it++) {
                        bool isThisGUITextSelected = false;
                        GameObject* guiGameObject = dynamic_cast<GameObject*>(it->second);
                        if(guiGameObject != nullptr && guiGameObject->getTypeID() == GameObject::ObjectTypes::GUI_TEXT) {
                            isThisGUITextSelected = currentGUIText == guiGameObject->getName();
                            if (ImGui::Selectable(guiGameObject->getName().c_str(), isThisGUITextSelected)) {
                                parameter.value.longValue = static_cast<long>(it->first);
                                parameter.isSet = true;
                            }

                            if(isThisGUITextSelected) {
                                ImGui::SetItemDefaultFocus();
                            }
                        }
                    }
                    ImGui::EndCombo();
                }
                putPickReferencedObjectButton(referencedGUIText, "##triggerParam" + std::to_string(i) + "##" + std::to_string(index));
            }
                break;
            case LimonTypes::GenericParameter::RequestParameterTypes::SWITCH: {
                parameter.valueType = LimonTypes::GenericParameter::ValueTypes::BOOLEAN;
                bool isSelected;
                if (parameter.isSet) {
                    isSelected = parameter.value.boolValue;
                } else {
                    isSelected = false;
                    isAllSet = false;
                }
                if (ImGui::Checkbox((parameter.description + "##triggerParam" + std::to_string(i) + "##" + std::to_string(index)).c_str(),
                                    &isSelected)) {
                    parameter.isSet = true;
                    parameter.value.boolValue = isSelected;
                };
            }
                break;
            case LimonTypes::GenericParameter::RequestParameterTypes::FREE_TEXT: {
                parameter.valueType = LimonTypes::GenericParameter::ValueTypes::STRING;
                if (!parameter.isSet) {
                    isAllSet = false;
                }
                if (ImGui::InputText((parameter.description + "##triggerParam" + std::to_string(i) + "##" + std::to_string(index)).c_str(),
                                     parameter.value.stringValue, sizeof(parameter.value.stringValue))) {
                    parameter.isSet = true;
                };
            }
                break;
            case LimonTypes::GenericParameter::RequestParameterTypes::FREE_NUMBER: {
                switch (parameter.valueType) {
                    case LimonTypes::GenericParameter::ValueTypes::DOUBLE: {
                        if (!parameter.isSet) {
                            isAllSet = false;
                        }
                        double value = parameter.value.doubleValue;
                        if (ImGui::InputDouble((parameter.description + "##triggerParam" + std::to_string(i) + "##" +
                                               std::to_string(index)).c_str(), &value)) {
                            parameter.value.doubleValue = value;
                            parameter.isSet = true;
                        };
                    }
                    break;
                    case LimonTypes::GenericParameter::ValueTypes::LONG: {
                        if (!parameter.isSet) {
                            isAllSet = false;
                        }
                        int value = static_cast<int>(parameter.value.longValue);
                        if (ImGui::DragInt((parameter.description + "##triggerParam" + std::to_string(i) + "##" +
                                            std::to_string(index)).c_str(), &value, 1)) {
                            parameter.value.longValue = value;
                            parameter.isSet = true;
                        };
                    }
                    break;
                    default: {
                        std::cerr << "FREE_NUMBER with unhandled value type " << parameter.valueType << std::endl;
                    }
                    break;
                }
            }
            break;
            case LimonTypes::GenericParameter::RequestParameterTypes::TRIGGER: {
                parameter.valueType = LimonTypes::GenericParameter::ValueTypes::LONG_ARRAY;
                parameter.value.longValues[0] = 3;
                std::string currentObject;
                TriggerObject* foundTrigger = nullptr;
                if (parameter.isSet) {
                    auto triggerIt = world->triggers.find((uint32_t)(parameter.value.longValues[1]));
                    if (triggerIt != world->triggers.end()) {
                        foundTrigger = triggerIt->second;
                        currentObject = foundTrigger->getName();
                    } else {
                        parameter.isSet = false;
                        currentObject = "Not selected";
                        isAllSet = false;
                    }
                } else {
                    currentObject = "Not selected";
                    isAllSet = false;
                }
                std::string label = parameter.description + "##triggerParam" + std::to_string(i) + "##" + std::to_string(index);
                if (ImGui::BeginCombo(label.c_str(), currentObject.c_str())) {
                    for (auto it = world->triggers.begin(); it != world->triggers.end(); it++) {

                        bool isThisTriggerSelected = currentObject == it->second->getName();

                        if (ImGui::Selectable((it->second)->getName().c_str(), isThisTriggerSelected)) {
                            parameter.value.longValues[1] = static_cast<long>((it->second)->getWorldObjectID());
                            parameter.isSet = true;
                        }

                        if(isThisTriggerSelected) {
                            ImGui::SetItemDefaultFocus();
                        }

                    }
                    ImGui::EndCombo();

                }
                putPickReferencedObjectButton(foundTrigger, label);
                int RadioButtonValue = parameter.value.longValues[2];
                ImGui::BeginGroup();
                ImGui::RadioButton(("First Enter##" + label).c_str(), &RadioButtonValue, 1);
                ImGui::RadioButton(("Enter##" + label).c_str(), &RadioButtonValue, 2);
                ImGui::RadioButton(("Exit##" + label).c_str(), &RadioButtonValue, 3);
                ImGui::EndGroup();
                parameter.value.longValues[2] = RadioButtonValue;
            }
            break;

            case LimonTypes::GenericParameter::RequestParameterTypes::LIGHT: {
                parameter.valueType = LimonTypes::GenericParameter::ValueTypes::LONG;
                std::string currentLight;
                Light* foundLight = nullptr;
                if (parameter.isSet) {
                    for (Light* light : world->lights) {
                        if (light->getWorldObjectID() == (uint32_t)(parameter.value.longValue)) {
                            foundLight = light;
                            break;
                        }
                    }
                    if (foundLight != nullptr) {
                        currentLight = foundLight->getName();
                    } else {
                        parameter.isSet = false;
                        currentLight = "Not selected";
                        isAllSet = false;
                    }
                } else {
                    currentLight = "Not selected";
                    isAllSet = false;
                }
                if (ImGui::BeginCombo((parameter.description + "##triggerParam" + std::to_string(i) + "##" + std::to_string(index)).c_str(),
                                      currentLight.c_str())) {
                    for (Light* light : world->lights) {
                        bool isThisLightSelected = (currentLight == light->getName());
                        if (ImGui::Selectable(light->getName().c_str(), isThisLightSelected)) {
                            parameter.value.longValue = static_cast<long>(light->getWorldObjectID());
                            parameter.isSet = true;
                        }
                        if (isThisLightSelected) {
                            ImGui::SetItemDefaultFocus();
                        }
                    }
                    ImGui::EndCombo();
                }
                putPickReferencedObjectButton(foundLight, "##triggerParam" + std::to_string(i) + "##" + std::to_string(index));
            }
            break;

            case LimonTypes::GenericParameter::RequestParameterTypes::SOUND: {
                parameter.valueType = LimonTypes::GenericParameter::ValueTypes::LONG;
                std::string currentSound;
                Sound* foundSound = nullptr;
                if (parameter.isSet) {
                    auto soundIt = world->sounds.find((uint32_t)(parameter.value.longValue));
                    if (soundIt != world->sounds.end()) {
                        foundSound = soundIt->second.get();
                        currentSound = foundSound->getName();
                    } else {
                        parameter.isSet = false;
                        currentSound = "Not selected";
                        isAllSet = false;
                    }
                } else {
                    currentSound = "Not selected";
                    isAllSet = false;
                }
                if (ImGui::BeginCombo((parameter.description + "##triggerParam" + std::to_string(i) + "##" + std::to_string(index)).c_str(),
                                      currentSound.c_str())) {
                    for (auto it = world->sounds.begin(); it != world->sounds.end(); ++it) {
                        bool isThisSoundSelected = (currentSound == it->second->getName());
                        if (ImGui::Selectable(it->second->getName().c_str(), isThisSoundSelected)) {
                            parameter.value.longValue = static_cast<long>(it->first);
                            parameter.isSet = true;
                        }
                        if (isThisSoundSelected) {
                            ImGui::SetItemDefaultFocus();
                        }
                    }
                    ImGui::EndCombo();
                }
                putPickReferencedObjectButton(foundSound, "##triggerParam" + std::to_string(i) + "##" + std::to_string(index));
            }
            break;

            case LimonTypes::GenericParameter::RequestParameterTypes::CAMERA_RIG: {
                parameter.valueType = LimonTypes::GenericParameter::ValueTypes::LONG;
                std::string currentRig;
                CameraRig* foundRig = nullptr;
                if (parameter.isSet) {
                    foundRig = world->findCameraRigByID((uint32_t)(parameter.value.longValue));
                    if (foundRig != nullptr) {
                        currentRig = foundRig->getName();
                    } else {
                        parameter.isSet = false;
                        currentRig = "Not selected";
                        isAllSet = false;
                    }
                } else {
                    currentRig = "Not selected";
                    isAllSet = false;
                }
                if (ImGui::BeginCombo((parameter.description + "##triggerParam" + std::to_string(i) + "##" + std::to_string(index)).c_str(),
                                      currentRig.c_str())) {
                    for (const std::unique_ptr<CameraRig>& rig : world->cameraRigs) {
                        bool isThisRigSelected = (currentRig == rig->getName());
                        if (ImGui::Selectable(rig->getName().c_str(), isThisRigSelected)) {
                            parameter.value.longValue = static_cast<long>(rig->getWorldObjectID());
                            parameter.isSet = true;
                        }
                        if (isThisRigSelected) {
                            ImGui::SetItemDefaultFocus();
                        }
                    }
                    ImGui::EndCombo();
                }
                putPickReferencedObjectButton(foundRig, "##triggerParam" + std::to_string(i) + "##" + std::to_string(index));
            }
            break;

            case LimonTypes::GenericParameter::RequestParameterTypes::COORDINATE: {
                parameter.valueType = LimonTypes::GenericParameter::ValueTypes::VEC4;
                if (!parameter.isSet) {
                    isAllSet = false;
                }
                std::string coordLabel = "##triggerParam" + std::to_string(i) + "##" + std::to_string(index);
                if (ImGui::DragFloat((parameter.description + " X" + coordLabel).c_str(), &parameter.value.vectorValue.x, 1.0f)) { parameter.isSet = true; }
                if (ImGui::DragFloat((parameter.description + " Y" + coordLabel).c_str(), &parameter.value.vectorValue.y, 1.0f)) { parameter.isSet = true; }
                if (ImGui::DragFloat((parameter.description + " Z" + coordLabel).c_str(), &parameter.value.vectorValue.z, 1.0f)) { parameter.isSet = true; }
            }
            break;

            case LimonTypes::GenericParameter::RequestParameterTypes::TRANSFORM: {
                parameter.valueType = LimonTypes::GenericParameter::ValueTypes::MAT4;
                if (!parameter.isSet) {
                    parameter.value.matrixValue = GLMConverter::GLMToLimon(glm::mat4(1.0f));
                    isAllSet = false;
                }
                glm::mat4 currentMatrix = GLMConverter::LimonToGLM(parameter.value.matrixValue);
                glm::vec3 translate, scale, skew;
                glm::quat orientation;
                glm::vec4 perspective;
                glm::decompose(currentMatrix, scale, orientation, translate, skew, perspective);
                glm::vec3 euler = glm::degrees(glm::eulerAngles(orientation));

                std::string transformLabel = "##triggerParam" + std::to_string(i) + "##" + std::to_string(index);
                bool transformChanged = false;
                ImGui::Text("%s", parameter.description.c_str());
                if (ImGui::DragFloat(("Pos X" + transformLabel).c_str(), &translate.x, 1.0f)) { transformChanged = true; }
                if (ImGui::DragFloat(("Pos Y" + transformLabel).c_str(), &translate.y, 1.0f)) { transformChanged = true; }
                if (ImGui::DragFloat(("Pos Z" + transformLabel).c_str(), &translate.z, 1.0f)) { transformChanged = true; }
                if (ImGui::DragFloat(("Rot X" + transformLabel).c_str(), &euler.x, 1.0f)) { transformChanged = true; }
                if (ImGui::DragFloat(("Rot Y" + transformLabel).c_str(), &euler.y, 1.0f)) { transformChanged = true; }
                if (ImGui::DragFloat(("Rot Z" + transformLabel).c_str(), &euler.z, 1.0f)) { transformChanged = true; }
                if (ImGui::DragFloat(("Scale X" + transformLabel).c_str(), &scale.x, 0.01f)) { transformChanged = true; }
                if (ImGui::DragFloat(("Scale Y" + transformLabel).c_str(), &scale.y, 0.01f)) { transformChanged = true; }
                if (ImGui::DragFloat(("Scale Z" + transformLabel).c_str(), &scale.z, 0.01f)) { transformChanged = true; }
                if (transformChanged) {
                    glm::quat newOrientation = glm::quat(glm::radians(euler));
                    glm::mat4 newMatrix = glm::translate(glm::mat4(1.0f), translate)
                                       * glm::mat4_cast(newOrientation)
                                       * glm::scale(glm::mat4(1.0f), scale);
                    parameter.value.matrixValue = GLMConverter::GLMToLimon(newMatrix);
                    parameter.isSet = true;
                }
            }
            break;

        }
    }
    return isAllSet;
}

//This method is used only for ImGui loaded animations list generation
bool getNameOfLoadedAnimation(void* data, int index, const char** outText) {
    auto& animations = *static_cast<std::vector<AnimationCustom> *>(data);
    if(index < 0 || (uint32_t)index >= animations.size()) {
        return false;
    }
    *outText = animations.at(index).getName().c_str();
    return true;

}

void Editor::beginAlteredMaterialEdit(Model* model, int32_t meshIndex) {
    releaseAlteredMaterialEdit();//only one panel at a time, the previous alteration stands
    if (model == nullptr || meshIndex < 0 || static_cast<size_t>(meshIndex) >= model->getMeshMetaData().size()) {
        return;
    }
    /*
     * The copy carries the base's content, so registering it would dedup it straight back into the base and
     * we would be editing the base for every model using it. Give it its own slot and keep it out of the
     * registry until it actually differs - dedup then happens at that point, on real content.
     */
    std::shared_ptr<const Material> sourceMaterial = model->getMeshMetaData()[meshIndex]->material;
    std::shared_ptr<Material> copiedMaterial = world->assetManager->getMaterialRegistry().createScratchCopy(sourceMaterial);
    world->setModelMeshMaterial(model, meshIndex, copiedMaterial);

    alteredMaterialEdit.objectID = model->getWorldObjectID();
    alteredMaterialEdit.meshIndex = meshIndex;
    alteredMaterialEdit.material = copiedMaterial;
    alteredMaterialEdit.sourceMaterial = std::const_pointer_cast<Material>(sourceMaterial);
    //point the global pane at the copy too, so both panes edit the same material rather than this one and
    //the material it was copied from. Also commits whatever the global pane was holding
    selectedMeshMaterial = copiedMaterial;
}

/*
 * The Revert button: throw the alteration away and put the mesh back on what it had. It has to be the
 * recorded source rather than the asset's material - the mesh may have been carrying an override already, and
 * dropping to the asset's would discard that too.
 */
void Editor::revertAlteredMaterialEdit() {
    if (alteredMaterialEdit.material == nullptr) {
        return;
    }
    std::shared_ptr<Material> sourceMaterial = alteredMaterialEdit.sourceMaterial;
    if (sourceMaterial != nullptr) {
        // world->object don't have player attachments, we need to use findModelByID
        Model* model = world->findModelByID(alteredMaterialEdit.objectID);
        if (model != nullptr) {
            world->setModelMeshMaterial(model, alteredMaterialEdit.meshIndex, sourceMaterial);
        }
    }
    releaseAlteredMaterialEdit();
    if (sourceMaterial != nullptr) {
        //release left the list on the copy we just threw away, which is about to be erased. Follow the
        //material the mesh actually ended up on instead
        selectedRegistrationID = sourceMaterial->getRegistrationID();
    }
}

/*
 * The panel is going away for some reason other than Revert - another object picked, the editor shutting
 * down. The alteration stands; we only drop the reference createScratchCopy took for us and forget the panel
 * state. The mesh holds its own reference, so the material stays alive exactly as long as it is in use.
 */
void Editor::releaseAlteredMaterialEdit() {
    if (alteredMaterialEdit.material == nullptr) {
        return;
    }
    selectedRegistrationID = alteredMaterialEdit.material->getRegistrationID();//keep the list on what we made
    world->assetManager->getMaterialRegistry().unregisterMaterial(alteredMaterialEdit.material);
    alteredMaterialEdit = AlteredMaterialEdit();
}

void Editor::resetModelMaterials(Model* model) {
    if (model == nullptr) {
        return;
    }
    int32_t alteredMeshIndex = -1;
    if (alteredMaterialEdit.material != nullptr && alteredMaterialEdit.objectID == model->getWorldObjectID()) {
        alteredMeshIndex = alteredMaterialEdit.meshIndex;
        releaseAlteredMaterialEdit();//before the reset, or the copy stays registered
    }
    world->resetModelMaterials(model);
    if (alteredMeshIndex >= 0) {
        //the list is on the copy that just went away
        selectedRegistrationID = model->getMeshMetaData()[alteredMeshIndex]->material->getRegistrationID();
    }
}

void Editor::holdSelectedMaterial(const std::shared_ptr<Material> &material) {
    if (material == heldSelectedMaterial) {
        return;
    }
    MaterialRegistry &materialRegistry = world->assetManager->getMaterialRegistry();
    //new one first, they may share textures
    if (material != nullptr) {
        materialRegistry.registerMaterial(material);//the list only has registered ones, this is just another holder
        materialRegistry.loadMaterial(material);
    }
    if (heldSelectedMaterial != nullptr) {
        materialRegistry.unloadMaterial(heldSelectedMaterial);
        materialRegistry.unregisterMaterial(heldSelectedMaterial);
    }
    heldSelectedMaterial = material;
}

//the player's placeholder is drawn but never joins objects, every other model, attachments included, is in objects
void Editor::collectMaterialsInUse(std::unordered_set<uint32_t> &registrationIDs) const {
    for (std::unordered_map<uint32_t, Model *>::const_iterator objectIt = world->objects.begin(); objectIt != world->objects.end(); ++objectIt) {
        for (const Model::MeshMeta *meshMeta : objectIt->second->getMeshMetaData()) {
            registrationIDs.insert(meshMeta->material->getRegistrationID());
        }
    }
    if (world->playerPlaceHolder != nullptr) {
        for (const Model::MeshMeta *meshMeta : world->playerPlaceHolder->getMeshMetaData()) {
            registrationIDs.insert(meshMeta->material->getRegistrationID());
        }
    }
}

//moves iconX past what it drew, so the next icon goes beside it
void Editor::drawMaterialRowIcon(ImDrawList *rowDrawList, ImGuiImageWrapper *iconWrapper, float &iconX, float rowY, float iconSize) {
    if (iconWrapper != nullptr) {
        rowDrawList->AddImage((ImTextureID)(intptr_t)iconWrapper, ImVec2(iconX, rowY), ImVec2(iconX + iconSize, rowY + iconSize));
    }
    iconX += iconSize + 2.0f;
}

void Editor::showMaterialRows(const std::vector<std::pair<uint32_t, std::shared_ptr<Material>>> &rows, const char *listBoxID,
                              std::shared_ptr<Material> &selectedMaterial) {
    if (!ImGui::BeginListBox(listBoxID)) {
        return;
    }
    for (std::vector<std::pair<uint32_t, std::shared_ptr<Material>>>::const_iterator it = rows.begin(); it != rows.end(); ++it) {
        bool isSelected = selectedRegistrationID == it->first;
        if (isSelected) {
            selectedMaterial = it->second;//keyed by identity, so a selection can not go stale
        }
        std::unordered_map<uint32_t, std::string>::const_iterator knownLabel = materialRowLabels.find(it->first);
        const std::string &rowLabel = knownLabel != materialRowLabels.end() ? knownLabel->second : it->second->getName();
        //the text is drawn by hand so the icons have a column, the ID after ### keeps the row's identity
        std::unordered_map<uint32_t, MaterialTextureProblem>::const_iterator textureProblem = materialTextureProblems.find(it->first);
        const bool hasTextureProblem = textureProblem != materialTextureProblems.end();
        const float iconSize = std::min(ImGui::GetTextLineHeight(), 16.0f);
        const float iconColumnWidth = materialTextureProblems.empty() ? 0.0f : 2.0f * (iconSize + 2.0f);
        if (ImGui::Selectable(("###" + std::to_string(it->first)).c_str(), isSelected)) {
            selectedRegistrationID = it->first;
            selectedMaterial = it->second;
        }
        ImVec2 rowMin = ImGui::GetItemRectMin();
        ImDrawList *rowDrawList = ImGui::GetWindowDrawList();
        rowDrawList->AddText(ImVec2(rowMin.x + iconColumnWidth, rowMin.y), ImGui::GetColorU32(ImGuiCol_Text),
                             (rowLabel + " -> " + std::to_string(it->first)).c_str());
        if (hasTextureProblem) {
            float iconX = rowMin.x;
            if (!textureProblem->second.missingFiles.empty()) {
                drawMaterialRowIcon(rowDrawList, imgGuiHelper->getIcon(ImGuiHelper::Icon::ERROR_SIGN), iconX, rowMin.y, iconSize);
            }
            if (!textureProblem->second.textureRepairs.empty()) {
                drawMaterialRowIcon(rowDrawList, imgGuiHelper->getIcon(ImGuiHelper::Icon::WARNING_SIGN), iconX, rowMin.y, iconSize);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                for (const std::string &missingFile : textureProblem->second.missingFiles) {
                    ImGui::Text("No file at %s, loads the not found texture", missingFile.c_str());
                }
                for (const std::pair<std::string, std::string> &repair : textureProblem->second.textureRepairs) {
                    ImGui::Text("Asked for %s, using %s", repair.first.c_str(), repair.second.c_str());
                }
                ImGui::EndTooltip();
            }
        }
        //a split or the model selection can pick a row that is scrolled out of view
        if (isSelected && lastScrolledRegistrationID != it->first) {
            lastScrolledRegistrationID = it->first;
            if (!ImGui::IsItemVisible()) {
                ImGui::SetScrollHereY(0.5f);
            }
        }
    }
    ImGui::EndListBox();
}

//points every mesh in this world that uses baseMaterial at overrideMaterial
void Editor::reseatWorldMeshes(const std::shared_ptr<const Material> &baseMaterial, const std::shared_ptr<Material> &overrideMaterial) {
    for (std::unordered_map<uint32_t, Model *>::iterator objectIt = world->objects.begin(); objectIt != world->objects.end(); ++objectIt) {
        Model *model = objectIt->second;
        const std::vector<Model::MeshMeta *> &meshMetas = model->getMeshMetaData();
        for (size_t meshIndex = 0; meshIndex < meshMetas.size(); ++meshIndex) {
            if (meshMetas[meshIndex]->material == baseMaterial) {
                world->setModelMeshMaterial(model, meshIndex, overrideMaterial);
            }
        }
    }
}

//a texture or tag edit changes the tags of every model on the material
void Editor::refreshTagsOfMaterialUsers(const std::shared_ptr<const Material> &material) {
    for (auto objectIt = world->objects.begin(); objectIt != world->objects.end(); ++objectIt) {
        for (const Model::MeshMeta *meshMeta : objectIt->second->getMeshMetaData()) {
            if (meshMeta->material == material) {
                objectIt->second->refreshTags();
                break;
            }
        }
    }
}

/**
 * Splits an asset owned material into a world owned one carrying the edit, so the pane never leaves an edit
 * on an object ModelAsset owns and other worlds point at.
 *
 * Called on the first frame the material reports dirty, which is why there is no commit anywhere: by then
 * the copy already differs, so there is nothing provisional left to finalise later.
 */
std::shared_ptr<Material> Editor::ensureWorldOwnedMaterial(const std::shared_ptr<Material> &material) {
    /*
     * Already ours, so edit it in place. This is what stops copy_copy_ chains.
     *
     * originalHash names whatever a material replaces, so it covers both an override this world's table no
     * longer lists and a private copy left on a mesh after its panel closed. An asset's own material always
     * carries 0, so it can never be mistaken for either.
     */
    if (world->isMaterialOverride(material) || material == alteredMaterialEdit.material || material->getOriginalHash() != 0) {
        return material;
    }
    if (selectedMaterialSnapshot == nullptr) {
        std::cerr << "Material " << material->getName() << " went dirty with no snapshot, can not split it off." << std::endl;
        return material;
    }
    std::shared_ptr<Material> overrideMaterial = world->assetManager->getMaterialRegistry().splitOffOverride(material, selectedMaterialSnapshot);
    //not the override's originalHash, if it deduped into another base's override that one names the other base
    world->addMaterialOverride(selectedMaterialSnapshot->getHash(), overrideMaterial);
    //the meshes stay on the base until the next tick, reseating may unload its textures
    EditorCommand reseatCommand(EditorCommand::Kind::RESEAT_WORLD_MESHES);
    reseatCommand.baseMaterial = material;
    reseatCommand.material = overrideMaterial;
    pendingCommands.push_back(reseatCommand);
    return overrideMaterial;
}

std::unique_ptr<ClosestNotMeConvexResultCallback> Editor::convexSweepTestDown(Model * selectedObject) const {
    std::unique_ptr<ClosestNotMeConvexResultCallback> resultCallback = std::make_unique<ClosestNotMeConvexResultCallback>(selectedObject->getRigidBody());
    std::vector<btCollisionShape *> sweepChildShapes;
    btCompoundShape *compoundShape = selectedObject->getCompoundShapeForSweepTest(sweepChildShapes);//Creates a new shape, that is convex hull of the compound shape or the shape itself if it is convex.
    btTransform originalTransform = selectedObject->getRigidBody()->getWorldTransform();
    originalTransform.setOrigin(originalTransform.getOrigin()  + btVector3(0, 1.0f, 0));
    for (int i = 0; i < compoundShape->getNumChildShapes(); ++i) {
        btCompoundShapeChild child = compoundShape->getChildList()[i];
        btTransform childBaseTransform = child.m_transform;
        btConvexShape *childConvexShape = dynamic_cast<btConvexShape *>(compoundShape->getChildShape(i));
        btVector3 scaling;
        scaling.setX(childBaseTransform.getBasis().getColumn(0).getX());
        scaling.setY(childBaseTransform.getBasis().getColumn(1).getY());
        scaling.setZ(childBaseTransform.getBasis().getColumn(2).getZ());
        childConvexShape->setLocalScaling(scaling * childConvexShape->getLocalScaling());
        btTransform fromTransform;
        fromTransform.setBasis(childBaseTransform.getBasis() * originalTransform.getBasis());
        fromTransform.setOrigin(childBaseTransform.getOrigin() + originalTransform.getOrigin());
        btTransform toTransform = fromTransform;
        toTransform.setOrigin(toTransform.getOrigin() + btVector3(0, -10, 0));
        GhostAwareQuery::convexSweepTest(*world->dynamicsWorld, childConvexShape, fromTransform, toTransform, *resultCallback);
    }
    delete compoundShape;
    for (btCollisionShape *shape : sweepChildShapes) {
        delete shape;
    }
    return resultCallback;
}

void Editor::applyPendingPick() {
    // hasPendingPick distinguishes "no pick happened this frame" from "user clicked empty space"
    if (!hasPendingPick) {
        return;
    }
    hasPendingPick = false;
    if (pickedObject != nullptr) {
        pickedObject->removeTag(HardCodedTags::PICKED_OBJECT);
    }
    if (alteredMaterialEdit.material != nullptr && pendingPickedObject != pickedObject) {
        //selecting away closes the panel. The alteration stands, we just stop tracking it
        releaseAlteredMaterialEdit();
    }
    pickedObject = pendingPickedObject;
    pendingPickedObject = nullptr;
    if (pickedObject != nullptr) {
        pickedObject->addTag(HardCodedTags::PICKED_OBJECT);
    }
}

void Editor::putPickReferencedObjectButton(GameObject* referencedObject, const std::string& label) {
    ImGui::SameLine();
    ImGui::BeginDisabled(referencedObject == nullptr);
    if (ImGui::SmallButton(("->##pick" + label).c_str())) {
        //changing pickedObject here would swap the panel we are in the middle of drawing
        pendingPickedObject = referencedObject;
        hasPendingPick = true;
    }
    ImGui::EndDisabled();
}

void Editor::renderOcclusionDebugOverlay(const std::shared_ptr<GraphicsProgram> &graphicsProgram) const {
    if (!occlusionDebugReverseOption.getOrDefault(false)) {
        return;
    }
    const RenderList* overlayRenderList = world->visibilityManager->getDebugOverlayRenderList();
    if (overlayRenderList == nullptr) {
        return;
    }
    PROFILE_RENDERING("Editor::renderOcclusionDebugOverlay");
    const double opacity = std::min(1.0, std::max(0.0, occlusionDebugOverlayOpacityOption.getOrDefault(0.25)));
    if (opacity <= 0.0) {
        return;
    }
    graphicsProgram->setUniform("renderModelIMGUI", 1);
    graphicsProgram->setUniform("renderModelTransparency", (float)(1.0 - opacity));
    overlayRenderList->render(world->graphicsWrapper, graphicsProgram);
    graphicsProgram->setUniform("renderModelTransparency", 0.0f);
    graphicsProgram->setUniform("renderModelIMGUI", 0);
}

void Editor::renderEditor(std::shared_ptr<GraphicsProgram> graphicsProgram) {
    if (!knownTagsCollected) {
        collectKnownTags();
    }
    request->knownTags = &knownTags;
    request->pipelineStages = &pipelineStageTags;
    request->suggestedTags = &suggestedTags;
    imgGuiHelper->NewFrame(graphicsProgram);
    drawExportWindow();
    if(this->showNodeGraph) {
        this->drawNodeEditor();
        imgGuiHelper->RenderDrawLists(graphicsProgram);
        return;
    }
    /* window definitions */
    {
        ImGui::Begin("World Editor");
        ImGui::BeginDisabled(isPacking());//nothing that could load an asset may run while the packer loads
        ImGuiIO& io = ImGui::GetIO();
        if(world->guiPickMode == false) {
            if (ImGui::Button("Switch to GUI selection mode")) {
                world->guiPickMode = true;
            }
        } else {
            if (ImGui::Button("Switch to World selection mode")) {
                world->guiPickMode = false;
            }
        }
        ImGui::Checkbox("Show Profiler Window", &world->showProfilerOverlay);

        if (world->assetManager->getTree()->isReloadingAssetList()) {
            ImGui::Text("Refreshing assets...");
        } else {
            if (ImGui::Button("Refresh Asset View")) {
                world->assetManager->getTree()->beginReloadAssetList();
            }
        }

        if (world->assetManager->getTree()->applyPendingAssetListReload()) {
            world->assetManager->getMaterialRegistry().reresolveLoadedTextures();//a texture added or moved is what a repaired request finds now
        }

        //list available elements
        static uint32_t lastAssetListVersion = 0;
        static const AssetTreeManager::AvailableAssetsNode* selectedAsset = nullptr;
        static std::string selectedAssetPath;
        uint32_t currentAssetListVersion = world->assetManager->getTree()->getAssetListVersion();
        if (lastAssetListVersion != currentAssetListVersion) {
            if (selectedAsset != nullptr) {
                const AssetTreeManager::AvailableAssetsNode* foundNode = world->assetManager->getTree()->getAvailableAssetsTree()->findNode(selectedAssetPath);
                selectedAsset = foundNode; // null if no longer present, new pointer if still present
            }
            lastAssetListVersion = currentAssetListVersion;
        }
        if (selectedAsset != nullptr) {
            selectedAssetPath = selectedAsset->fullPath;
        }
        glm::vec3 newObjectPosition = world->playerCamera->getPosition() + 10.0f * world->playerCamera->getCenter();


        if (ImGui::CollapsingHeader("Add New Object")) {
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
            static char modelAssetFilter[32] = {0};
            ImGui::InputText("Filter Assets ##ModelsAssetTreeFilter", modelAssetFilter, sizeof(modelAssetFilter), ImGuiInputTextFlags_CharsNoBlank);
            std::string modelAssetFilterStr = modelAssetFilter;
            std::transform(modelAssetFilterStr.begin(), modelAssetFilterStr.end(), modelAssetFilterStr.begin(), ::tolower);
            const AssetTreeManager::AvailableAssetsNode* filteredAssets = world->assetManager->getTree()->getAvailableAssetsTreeFiltered(AssetTreeManager::Asset_type_MODEL, modelAssetFilterStr);
            imgGuiHelper->buildTreeFromAssets(filteredAssets, AssetTreeManager::Asset_type_MODEL,
                                              "Model",
                                              &selectedAsset);
            io.ConfigFlags |= !ImGuiConfigFlags_NavEnableKeyboard;
            static float newObjectWeight;
            ImGui::NewLine();
            ImGuiImageWrapper* assetPreviewWrapper = previewRenderer->getAssetPreviewWrapper();
            ImVec2 size;
            size.x = assetPreviewWrapper->texture->getWidth();
            size.y = assetPreviewWrapper->texture->getHeight();
            // 3 lines to convince ImGUI to our scrool behaviour
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));                       // Hide the next element
            ImGui::BeginChild("AssetPreviewImage", size, false, ImGuiWindowFlags_NoScrollbar);      // Which is a parent with no scroll bar
            ImGui::SetScrollY(0.0f);                                                                              // And no scroll
            //ImGui assumes y up, the preview texture is y down. Flipped via uv0/uv1, not a negated size, since a
            //negated size inverts the item rect and breaks IsItemHovered below.
            ImGui::Image((ImTextureID)(intptr_t)assetPreviewWrapper, size, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f)); // So this doesn't scroll, it zooms
            if (ImGui::IsItemHovered() && ImGui::IsMouseDragging(ImGuiMouseButton_Right)) {
                ImVec2 mouseDelta = ImGui::GetIO().MouseDelta;
                previewRenderer->applyAssetPreviewOrbitDrag(mouseDelta.x, mouseDelta.y);
            }
            if (ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0.0f) {
                previewRenderer->applyAssetPreviewZoom(ImGui::GetIO().MouseWheel);
            }
            ImGui::Dummy(ImVec2(1.0f, 1.0f));
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::NewLine();
            ImGui::SliderFloat("Weight", &newObjectWeight, 0.0f, 100.0f);
            ImGui::NewLine();
            static bool addFlipX = false, addFlipY = false, addFlipZ = false;
            ImGui::Checkbox("Flip X##AddObject", &addFlipX);
            ImGui::SameLine();
            ImGui::Checkbox("Flip Y##AddObject", &addFlipY);
            ImGui::SameLine();
            ImGui::Checkbox("Flip Z##AddObject", &addFlipZ);
            ImGui::NewLine();
            if(selectedAsset == nullptr) {
                ImGui::Button("Add Object");
                ImGui::SameLine();
                ImGuiHelper::ShowHelpMarker("No Asset Selected!");
            } else {
                if (previewRenderer->updateAssetPreview(selectedAsset->fullPath, newObjectPosition, graphicsProgram)) {
                    ImGui::Text("Loading...");
                }
                if(ImGui::Button("Add Object")) {
                    std::string newFlipAxes;
                    if (addFlipX) newFlipAxes += 'X';
                    if (addFlipY) newFlipAxes += 'Y';
                    if (addFlipZ) newFlipAxes += 'Z';
                    Model* newModel = new Model(world->getNextObjectID(), world->assetManager, newObjectWeight,
                                                selectedAsset->fullPath, false, world->allocateCullingEntry(), newFlipAxes);
                    newModel->getTransformation()->setTranslate(newObjectPosition);
                    world->addModelToWorld(newModel);
                    newModel->getRigidBody()->activate();
                    if(this->pickedObject != nullptr ) {
                        this->pickedObject->removeTag(HardCodedTags::PICKED_OBJECT);
                    }
                    this->pickedObject = static_cast<GameObject*>(newModel);
                    this->pickedObject->addTag(HardCodedTags::PICKED_OBJECT);
                }
            }
        }
        if(this->pickedObject != nullptr && this->pickedObject->getTypeID() == GameObject::ObjectTypes::MODEL) {
            ImGui::Separator();
            static float copyOffsets[3] { 0.25f, 0.25f, 0.25f};
            ImGui::DragFloat3("Copy position offsets", copyOffsets, 0.1f);
            static bool copyRecursive = false;
            ImGui::Checkbox("Copy children too", &copyRecursive);
            ImGui::SameLine();
            if (ImGui::Button("Copy Selected object")) {
                if(this->pickedObject != nullptr ) {
                    this->pickedObject->removeTag(HardCodedTags::PICKED_OBJECT);
                }
                Model* pickedModel = dynamic_cast<Model*>(this->pickedObject);
                Model* newModel = dynamic_cast<Model*>(this->copyAttachable(pickedModel, copyRecursive));
                newModel->getTransformation()->addTranslate(glm::vec3(copyOffsets[0], copyOffsets[1], copyOffsets[2]));
                world->apiAccessor->refreshBroadphaseAabbs(newModel);//the copy joined the world before this move

                this->pickedObject = static_cast<GameObject*>(newModel);
                this->pickedObject->addTag(HardCodedTags::PICKED_OBJECT);
            }

        }
        // Generic attachment controls — available for any Attachable object type
        if(this->pickedObject != nullptr) {
            Attachable* pickedAttachable = world->findAttachableByID(this->pickedObject->getWorldObjectID());
            if(pickedAttachable != nullptr) {
                if(ImGui::Button("Attach this object to another")) {
                    this->objectToAttach = pickedAttachable;
                }
                GameObject* savedGO = dynamic_cast<GameObject*>(this->objectToAttach);
                if(savedGO != nullptr) {
                    ImGui::SameLine();
                    ImGuiHelper::ShowHelpMarker("Saved Object: " + savedGO->getName());
                }
                if(savedGO != nullptr && savedGO->getWorldObjectID() != this->pickedObject->getWorldObjectID()) {
                    std::string savedObjectName = savedGO->getName();
                    if(ImGui::Button("Attach saved object to current")) {
                        int32_t attachedBoneID = -1;
                        Model* pickedModel = dynamic_cast<Model*>(this->pickedObject);
                        if(pickedModel != nullptr) {
                            pickedModel->getAttachmentTransform(attachedBoneID);
                        }
                        world->apiAccessor->attach(this->objectToAttach, pickedAttachable, attachedBoneID, true, true);
                        this->objectToAttach = nullptr;
                    }
                    ImGui::SameLine();
                    ImGuiHelper::ShowHelpMarker("Saved Object: " + savedObjectName);
                    ImGui::SameLine();
                    ImGuiHelper::ShowHelpMarker("Current Object: " + this->pickedObject->getName());
                }
                if(pickedAttachable->getParentObject() != nullptr) {
                    if(ImGui::Button("Detach from parent")) {
                        world->apiAccessor->detach(pickedAttachable);
                    }
                }
            }
        }

        ImGui::Separator();
        if (ImGui::CollapsingHeader("Model Groups")) {
            static uint32_t selectedModelGroup = 0;

            if (ImGui::BeginCombo("Model Group##combobox", (selectedModelGroup == 0? "No Group Selected." : world->modelGroups[selectedModelGroup]->getName().c_str()))) {
                for (auto iterator = world->modelGroups.begin();
                     iterator != world->modelGroups.end(); ++iterator) {
                    bool isThisTypeSelected = iterator->first == selectedModelGroup;
                    if (ImGui::Selectable(iterator->second->getName().c_str(), isThisTypeSelected)) {
                        selectedModelGroup = iterator->first;
                    }
                    if (isThisTypeSelected) {
                        ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }
            PhysicalRenderable* pickedPhysicalRenderable = dynamic_cast<PhysicalRenderable*>(this->pickedObject);
            if(pickedPhysicalRenderable != nullptr && selectedModelGroup != 0 && this->pickedObject->getWorldObjectID() != selectedModelGroup) {
                //now prevent adding to self

                if(ImGui::Button("Add model to group")) {
                    world->apiAccessor->attach(pickedPhysicalRenderable, world->modelGroups[selectedModelGroup], -1, true, true);
                }
            } else {
                ImGui::Button("Add model to group");
                if(this->pickedObject == nullptr) {
                    ImGui::SameLine();
                    ImGuiHelper::ShowHelpMarker("No object Selected");
                }else {
                    if (this->pickedObject->getWorldObjectID() == selectedModelGroup) {
                        ImGui::SameLine();
                        ImGuiHelper::ShowHelpMarker("Group can't be added to self");
                    }
                    if(pickedPhysicalRenderable == nullptr) {
                        ImGui::SameLine();
                        ImGuiHelper::ShowHelpMarker("Selected object is not a model or model group");
                    }
                }
                if(selectedModelGroup == 0) {
                    ImGui::SameLine();
                    ImGuiHelper::ShowHelpMarker("No model group set to add.");
                }
            }
            ImGui::Separator();
            static char modelGroupNameBuffer[32] = {0};
            ImGui::InputText("Name of the Model Group: ", modelGroupNameBuffer, sizeof(modelGroupNameBuffer), ImGuiInputTextFlags_CharsNoBlank);
            if(modelGroupNameBuffer[0] != 0 ) {
                if(ImGui::Button("Create Group")) {
                    ModelGroup* modelGroup = new ModelGroup(world->graphicsWrapper, world->getNextObjectID(), std::string(modelGroupNameBuffer));
                    world->modelGroups[modelGroup->getWorldObjectID()] = modelGroup;

                }
            } else {
                ImGui::Button("Create Group");
                ImGui::SameLine();
                ImGuiHelper::ShowHelpMarker("Name is mandatory!");

            }
        }
        if(ImGui::Button("Add Trigger Volume")) {

            TriggerObject* to = new TriggerObject(world->getNextObjectID(), world->apiInstance);
            to->getTransformation()->setTranslate(newObjectPosition);
            world->dynamicsWorld->addCollisionObject(to->getGhostObject(), World::CollisionTypes::COLLIDE_TRIGGER_VOLUME | World::CollisionTypes::COLLIDE_EVERYTHING,
                                                    World::CollisionTypes::COLLIDE_PLAYER | World::CollisionTypes::COLLIDE_EVERYTHING);
            world->triggers[to->getWorldObjectID()] = to;
            if(this->pickedObject != nullptr ) {
                this->pickedObject->removeTag(HardCodedTags::PICKED_OBJECT);
            }
            this->pickedObject = static_cast<GameObject*>(to);
            this->pickedObject->addTag(HardCodedTags::PICKED_OBJECT);
        }

        if (ImGui::CollapsingHeader("Add New Light")) {

            if(ImGui::Button("Add Point Light")) {
                Light* newLight = new Light(world->graphicsWrapper, world->getNextObjectID(), Light::LightTypes::POINT, newObjectPosition, glm::vec3(0.5f, 0.5f, 0.5f));
                world->addLight(newLight);
                this->pickedObject = newLight;
            }
            if(world->directionalLightIndex == -1) {//Allow single directional light
                if(ImGui::Button("Add Directional Light")) {
                    Light* newLight = new Light(world->graphicsWrapper, world->getNextObjectID(), Light::LightTypes::DIRECTIONAL, newObjectPosition, glm::vec3(0.5f, 0.5f, 0.5f));
                    if(!world->addLight(newLight)) {
                        world->unusedIDs.push(newLight->getWorldObjectID());
                        delete newLight;
                    }
                }
            }

        }

        if (ImGui::CollapsingHeader("Add Sound##The header")) {
            ImGui::Indent(16.0f);
            static const AssetTreeManager::AvailableAssetsNode* selectedAddSoundAsset = nullptr;
            static char addSoundFilter[32] = {0};
            ImGui::InputText("Filter##AddSoundAssetFilter", addSoundFilter, sizeof(addSoundFilter), ImGuiInputTextFlags_CharsNoBlank);
            std::string addSoundFilterStr = addSoundFilter;
            std::transform(addSoundFilterStr.begin(), addSoundFilterStr.end(), addSoundFilterStr.begin(), ::tolower);
            const AssetTreeManager::AvailableAssetsNode* filteredSoundAssets = world->assetManager->getTree()->getAvailableAssetsTreeFiltered(
                    AssetTreeManager::Asset_type_SOUND, addSoundFilterStr);
            imgGuiHelper->buildTreeFromAssets(filteredSoundAssets, AssetTreeManager::Asset_type_SOUND, "SoundAsset", &selectedAddSoundAsset);

            if(selectedAddSoundAsset != nullptr) {
                if(ImGui::Button("Place Sound at cursor position")) {
                    Sound* newSound = new Sound(world->getNextObjectID(), world->assetManager, selectedAddSoundAsset->fullPath);
                    newSound->setWorldPosition(newObjectPosition, false);
                    world->addSound(newSound);
                    if(this->pickedObject != nullptr) {
                        this->pickedObject->removeTag(HardCodedTags::PICKED_OBJECT);
                    }
                    this->pickedObject = newSound;
                    this->pickedObject->addTag(HardCodedTags::PICKED_OBJECT);
                }
            } else {
                ImGui::Button("Place Sound at cursor position");
                ImGui::SameLine();
                ImGuiHelper::ShowHelpMarker("No sound asset selected");
            }
            ImGui::Unindent(16.0f);
        }

        if (ImGui::CollapsingHeader("Add GUI Elements##The header")) {
            ImGui::Indent( 16.0f );
            if (ImGui::CollapsingHeader("Add GUI Layer##The header")) {
                this->addGUILayerControls();
            }
            if (ImGui::CollapsingHeader("Add GUI Text##The header")) {
                this->addGUITextControls();
            }
            if (ImGui::CollapsingHeader("Add GUI Image##The header")) {
                this->addGUIImageControls();
            }
            if (ImGui::CollapsingHeader("Add GUI Button##The header")) {
                this->addGUIButtonControls();
            }
            if (ImGui::CollapsingHeader("Add GUI Animation##The header")) {
                this->addGUIAnimationControls();
            }
            ImGui::Unindent( 16.0f );
        }
        if (ImGui::CollapsingHeader("Add Particle Emitter ##The header")) {
            this->addParticleEmitterEditor(newObjectPosition);
        }

        if (ImGui::CollapsingHeader("Custom Animations")) {
            //list loaded animations
            int listbox_item_current = -1;//not static because I don't want user to select a item.
            ImGui::ListBox("Loaded animations", &listbox_item_current, getNameOfLoadedAnimation,
                           static_cast<void *>(&world->loadedAnimations), world->loadedAnimations.size(), 10);
            ImGui::Separator();


            ImGui::NewLine();
            static char loadAnimationNameBuffer[32];
            ImGui::Text("Load animation from file:");
            //double # because I don't want to show it
            ImGui::InputText("##LoadAnimationNameField", loadAnimationNameBuffer, sizeof(loadAnimationNameBuffer), ImGuiInputTextFlags_CharsNoBlank);
            if (ImGui::Button("load animation")) {
                AnimationCustom *animation = AnimationLoader::loadAnimation("./Data/Animations/" + std::string(loadAnimationNameBuffer) + ".xml");
                if (animation == nullptr) {
                    world->options->getLogger()->log(Logger::log_Subsystem_LOAD_SAVE, Logger::log_level_INFO, "Animation load failed");
                } else {
                    world->options->getLogger()->log(Logger::log_Subsystem_LOAD_SAVE, Logger::log_level_ERROR, "Animation loaded");
                    world->loadedAnimations.push_back(*animation);
                }
            }
        }
        ImGui::Separator();
        if(ImGui::CollapsingHeader("Player properties")) {
            if (ImGui::BeginCombo("Starting Type", world->startingPlayer.typeToString().c_str())) {
                for (auto iterator = World::PlayerInfo::typeNames.begin();
                     iterator != World::PlayerInfo::typeNames.end(); ++iterator) {
                    bool isThisTypeSelected = iterator->second == world->startingPlayer.typeToString();
                    if (ImGui::Selectable(iterator->second.c_str(), isThisTypeSelected)) {
                        world->startingPlayer.setType(iterator->second);
                    }
                    if (isThisTypeSelected) {
                        ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }
            static bool showError = false;
            //on first open, mirror the applied extension name into the combo buffer so its parameters reconcile immediately
            if(this->extensionNameBuffer[0] == '\0' && !world->startingPlayer.extensionName.empty()) {
                strncpy(this->extensionNameBuffer, world->startingPlayer.extensionName.c_str(), sizeof(this->extensionNameBuffer) - 1);
                this->extensionNameBuffer[sizeof(this->extensionNameBuffer) - 1] = '\0';
            }
            if (ImGui::BeginCombo("Extension Type", this->extensionNameBuffer)) {
                std::vector<std::string> extensionNames = PlayerExtensionInterface::getExtensionNames();
                for (const std::string &extensionName : extensionNames) {
                    bool isThisExtensionSelected = (extensionName == this->extensionNameBuffer);
                    if (ImGui::Selectable(extensionName.c_str(), isThisExtensionSelected)) {
                        strncpy(this->extensionNameBuffer, extensionName.c_str(), sizeof(this->extensionNameBuffer) - 1);
                        this->extensionNameBuffer[sizeof(this->extensionNameBuffer) - 1] = '\0';
                        showError = false;
                    }
                    if (isThisExtensionSelected) {
                        ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }

            //reconcile the shown parameters against the selected extension's current schema whenever the selection changes,
            //so newly added parameters appear without requiring an Apply, and saved values survive a schema extension
            std::string selectedExtensionName = this->extensionNameBuffer;
            if(selectedExtensionName != this->shownExtensionParametersName) {
                if(selectedExtensionName.empty()) {
                    world->startingPlayer.parameters.clear();
                } else {
                    PlayerExtensionInterface* schemaExtension = PlayerExtensionInterface::createExtension(selectedExtensionName, world->apiInstance);
                    if(schemaExtension != nullptr) {
                        std::vector<LimonTypes::GenericParameter> schema = schemaExtension->getParameters();
                        //only the currently applied extension has stored values worth overlaying; a switch starts from defaults
                        if(selectedExtensionName == world->startingPlayer.extensionName) {
                            for(size_t parameterIndex = 0; parameterIndex < schema.size() && parameterIndex < world->startingPlayer.parameters.size(); ++parameterIndex) {
                                schema[parameterIndex].value = world->startingPlayer.parameters[parameterIndex].value;
                                schema[parameterIndex].isSet = world->startingPlayer.parameters[parameterIndex].isSet;
                            }
                        }
                        world->startingPlayer.parameters = schema;
                        delete schemaExtension;
                    }
                }
                this->shownExtensionParametersName = selectedExtensionName;
            }

            //extension configuration widgets, edited in place on the startingPlayer descriptor (Actor-style)
            this->generateEditorElementsForParameters(world->startingPlayer.parameters, 200);

            if(ImGui::Button("Apply##PlayerExtensionUpdate")) {
                std::string tempName = this->extensionNameBuffer;
                //find the starting player, and apply this change to it:
                Player* playerToUpdate = nullptr;
                switch (world->startingPlayer.type) {
                    case World::PlayerInfo::Types::DEBUG_PLAYER: playerToUpdate = world->debugPlayer; break;
                    case World::PlayerInfo::Types::EDITOR_PLAYER: playerToUpdate = world->editorPlayer; break;
                    case World::PlayerInfo::Types::PHYSICAL_PLAYER: playerToUpdate = world->physicalPlayer; break;
                    case World::PlayerInfo::Types::MENU_PLAYER: playerToUpdate = world->menuPlayer; break;
                }
                if(playerToUpdate != nullptr && tempName != "") {
                    PlayerExtensionInterface* extension = PlayerExtensionInterface::createExtension(tempName, world->apiInstance);
                    if(extension != nullptr) {
                        world->startingPlayer.extensionName = tempName;
                        extension->setParameters(world->startingPlayer.parameters);
                        playerToUpdate->setPlayerExtension(extension);
                    } else {
                        showError = true;
                    }
                }
            }
            if(showError) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
                ImGui::Text("The name didn't match an extension. The info won't be saved!");
                ImGui::PopStyleColor();
            }
        }
        ImGui::Separator();
        if(ImGui::CollapsingHeader("Add Camera Rig")) {
           static bool showCameraError = false;
            if (ImGui::BeginCombo("Camera Rig Type", this->cameraExtensionNameBuffer[0] == '\0' ? "(Select type)" : this->cameraExtensionNameBuffer)) {
                for (const std::string &rigName : CameraExtensionInterface::getExtensionNames()) {
                    bool isThisRigSelected = (rigName == this->cameraExtensionNameBuffer);
                    if (ImGui::Selectable(rigName.c_str(), isThisRigSelected)) {
                        strncpy(this->cameraExtensionNameBuffer, rigName.c_str(), sizeof(this->cameraExtensionNameBuffer) - 1);
                        this->cameraExtensionNameBuffer[sizeof(this->cameraExtensionNameBuffer) - 1] = '\0';
                        showCameraError = false;
                    }
                    if (isThisRigSelected) {
                        ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }

            if(ImGui::Button("Add##CameraRigAdd")) {
                std::string rigTypeName = this->cameraExtensionNameBuffer;
                if(!rigTypeName.empty()) {
                    CameraExtensionInterface* heldAttachment = CameraExtensionInterface::createExtension(rigTypeName, world->apiInstance);
                    if(heldAttachment != nullptr) {
                        uint32_t rigID = world->getNextObjectID();
                        std::string rigName = rigTypeName + "_" + std::to_string(rigID);
                        CameraRig* newRig = new CameraRig(rigID, rigName, heldAttachment);
                        world->addCameraRig(std::unique_ptr<CameraRig>(newRig));
                        this->pickedObject = newRig;
                        showCameraError = false;
                    } else {
                        showCameraError = true;
                    }
                }
            }
            if(showCameraError) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
                ImGui::Text("The name didn't match a camera rig. Nothing was added.");
                ImGui::PopStyleColor();
            }
        }
        ImGui::Separator();
        if(ImGui::CollapsingHeader("World properties")) {
            ImGui::Indent( 16.0f );

            if (ImGui::CollapsingHeader("World statistics")) {
                drawWorldStatistics();
            }

            if (ImGui::CollapsingHeader("Add on load trigger")) {
                static size_t onLoadTriggerIndex = 0;//maximum size
                std::string selectedID = std::to_string(onLoadTriggerIndex);
                if (ImGui::BeginCombo("Current Triggers", selectedID.c_str())) {
                    for (size_t i = 0; i < world->onLoadActions.size(); i++) {
                        bool isTriggerSelected = selectedID == std::to_string(i);

                        if (ImGui::Selectable(std::to_string(i).c_str(), isTriggerSelected)) {
                            onLoadTriggerIndex = i;
                        }
                        if (isTriggerSelected) {
                            ImGui::SetItemDefaultFocus();
                        }
                    }
                    ImGui::EndCombo();
                }
                //currently any trigger object can have 3 elements, so this should be >2 to avoid collision on imgui tags. I am assigning 100 just to be safe
                GenerateEditorElementsCallback generateEditorElementsForParameters = [this](std::vector<LimonTypes::GenericParameter> &parameters, uint32_t index) {
                    return this->generateEditorElementsForParameters(parameters, index);
                };
                TriggerObject::PutTriggerInGui(world->apiInstance, generateEditorElementsForParameters, world->onLoadActions[onLoadTriggerIndex]->action,
                                               world->onLoadActions[onLoadTriggerIndex]->enabled, 100 + onLoadTriggerIndex);
                if (world->onLoadActions[world->onLoadActions.size() - 1]->enabled) {
                    //when user presses the enable button, add another and select it
                    onLoadTriggerIndex = world->onLoadActions.size();
                    world->onLoadActions.push_back(new World::ActionForOnload());
                }
            }

            if(ImGui::CollapsingHeader("Music")) {
                ImGui::Indent(16.0f);
                static const AssetTreeManager::AvailableAssetsNode *selectedSoundAsset = nullptr;
                static char musicAssetFilter[32] = {0};
                ImGui::InputText("Filter Assets ##MusicAssetTreeFilter", musicAssetFilter, sizeof(musicAssetFilter),
                                 ImGuiInputTextFlags_CharsNoBlank);
                std::string musicAssetFilterStr = musicAssetFilter;
                std::transform(musicAssetFilterStr.begin(), musicAssetFilterStr.end(), musicAssetFilterStr.begin(),
                               ::tolower);
                const AssetTreeManager::AvailableAssetsNode *filteredAssets = world->assetManager->getTree()->getAvailableAssetsTreeFiltered(
                        AssetTreeManager::Asset_type_SOUND, musicAssetFilterStr);
                imgGuiHelper->buildTreeFromAssets(filteredAssets, AssetTreeManager::Asset_type_SOUND,
                                                  "Music",
                                                  &selectedSoundAsset);

                // Drive music through the same API scripts use, so editor and runtime behaviour stay identical.
                std::string currentMusic = world->apiInstance->getMusicName();
                if (!currentMusic.empty()) {
                    ImGui::Text("Current Music: %s", currentMusic.c_str());
                } else {
                    ImGui::Text("No music set for level. ");
                }

                // Editor only authors which track is the level music (saved as the <Music> path).
                // Crossfade and channel volumes are runtime concerns and have no effect here, since
                // the editor player sets audioPlaying = false (the audio thread is paused).
                if (selectedSoundAsset != nullptr) {
                    if (ImGui::Button("Change Music")) {
                        world->apiAccessor->setMusic(selectedSoundAsset->fullPath, 0.0f, true);
                    }
                } else {
                    ImGui::Button("Change Music");
                    ImGui::SameLine();
                    ImGuiHelper::ShowHelpMarker("No sound asset selected");
                }
                ImGui::SameLine();
                if (ImGui::Button("Clear Music")) {
                    world->apiAccessor->setMusic("", 0.0f, true);
                }
            }
            if(ImGui::CollapsingHeader("Sound Settings")) {
                ImGui::Indent(16.0f);
                const char* distanceModelNames[] = {
                    "Linear (Clamped)",
                    "Inverse (Clamped)",
                    "Exponent (Clamped)",
                };
                const ALHelper::DistanceModel distanceModelValues[] = {
                    ALHelper::DistanceModel::LINEAR_CLAMPED,
                    ALHelper::DistanceModel::INVERSE_CLAMPED,
                    ALHelper::DistanceModel::EXPONENT_CLAMPED,
                };
                int currentIndex = 0;
                for (int i = 0; i < 3; ++i) {
                    if (distanceModelValues[i] == world->soundDistanceModel) {
                        currentIndex = i;
                        break;
                    }
                }
                if (ImGui::Combo("Distance Model", &currentIndex, distanceModelNames, 3)) {
                    world->soundDistanceModel = distanceModelValues[currentIndex];
                    world->alHelper->setDistanceModel(distanceModelValues[currentIndex]);
                }
                ImGui::Unindent(16.0f);
            }

            if(ImGui::CollapsingHeader("SkyBox")) {
                ImGui::Indent(16.0f);
                this->addSkyBoxControls();
            }
            if(ImGui::CollapsingHeader("LoadingImage")) {
                ImGui::Indent(16.0f);
                static const AssetTreeManager::AvailableAssetsNode* selectedLoadingImageAsset = nullptr;

                static char loadingImageAssetFilter[32] = {0};
                ImGui::InputText("Filter Assets ##TextureAssetTreeFilter", loadingImageAssetFilter, sizeof(loadingImageAssetFilter), ImGuiInputTextFlags_CharsNoBlank);
                std::string loadingImageAssetFilterStr = loadingImageAssetFilter;
                std::transform(loadingImageAssetFilterStr.begin(), loadingImageAssetFilterStr.end(), loadingImageAssetFilterStr.begin(), ::tolower);
                const AssetTreeManager::AvailableAssetsNode* filteredAssets = world->assetManager->getTree()->getAvailableAssetsTreeFiltered(AssetTreeManager::Asset_type_TEXTURE, loadingImageAssetFilterStr);
                imgGuiHelper->buildTreeFromAssets(filteredAssets, AssetTreeManager::Asset_type_TEXTURE, "LoadingImage", &selectedLoadingImageAsset, ImGuiHelper::PreviewMode::Preview);

                if(selectedLoadingImageAsset == nullptr) {
                    ImGui::Button("Set Loading Image");
                    ImGui::SameLine();
                    ImGuiHelper::ShowHelpMarker("No Asset Selected!");
                } else {
                    if (ImGui::Button("Set Loading Image")) {
                        world->loadingImage = selectedLoadingImageAsset->fullPath;
                    }
                }
                if(world->loadingImage != "" ) {
                    ImGui::Text("Current Loading Image: %s", world->loadingImage.c_str() );
                } else {
                    ImGui::Text("No loading image set");
                }
            }
            if(ImGui::CollapsingHeader("Textures##WorldTextures")) {
                ImGui::Indent(16.0f);
                ImGui::TextWrapped("Color or Data for each texture this map uses. It is the texture's setting for the whole map, every user of it gets a change. Saving the map keeps all of them.");
                const char *colorSpaceNames[] = {"Color", "Data"};
                int textureIndex = 0;
                for (const std::pair<const std::vector<std::string>, std::set<std::string>> &usedTexture : world->getUsedTextures()) {
                    TextureColorSpace colorSpace = world->assetManager->getTextureColorSpace(usedTexture.first);
                    TextureColorSpace chosen;
                    bool isChosen = world->assetManager->getChosenTextureColorSpace(usedTexture.first, chosen);
                    int selectedColorSpace = colorSpace == TextureColorSpace::DATA ? 1 : 0;
                    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.0f);
                    if (ImGui::Combo(("##WorldTextureColorSpace" + std::to_string(textureIndex++)).c_str(), &selectedColorSpace, colorSpaceNames, IM_ARRAYSIZE(colorSpaceNames))) {
                        world->assetManager->chooseTextureColorSpace(usedTexture.first, selectedColorSpace == 1 ? TextureColorSpace::DATA : TextureColorSpace::COLOR);
                    }
                    ImGui::SameLine();
                    ImGui::TextWrapped("%s%s", StringUtils::join(usedTexture.first, ",").c_str(), isChosen ? "" : " (rule default)");
                    ImGui::Indent(16.0f);
                    ImGui::TextDisabled("used by %s", StringUtils::join(std::vector<std::string>(usedTexture.second.begin(), usedTexture.second.end()), ", ").c_str());
                    ImGui::Unindent(16.0f);
                }
                ImGui::Unindent(16.0f);
            }


            if(ImGui::CollapsingHeader("ESC handling")) {
                ImGui::Indent(16.0f);
                ImGui::Text("By default, esc quits the game");

                if (ImGui::RadioButton("Quit Game", world->currentQuitResponse == World::QuitResponse::QUIT_GAME)) {
                    world->currentQuitResponse = World::QuitResponse::QUIT_GAME;
                }
                ImGui::SameLine();
                if (ImGui::RadioButton("Return Previous", world->currentQuitResponse == World::QuitResponse::RETURN_PREVIOUS)) {
                    world->currentQuitResponse = World::QuitResponse::RETURN_PREVIOUS;
                }
                ImGui::SameLine();
                if (ImGui::RadioButton("Load World", world->currentQuitResponse == World::QuitResponse::LOAD_WORLD)) {
                    world->currentQuitResponse = World::QuitResponse::LOAD_WORLD;
                }
                if (world->currentQuitResponse == World::QuitResponse::LOAD_WORLD) {
                    ImGui::InputText("Custom World file ", this->quitWorldNameBuffer, sizeof(this->quitWorldNameBuffer));
                    if (ImGui::Button("Apply##custom world file setting")) {
                        world->quitWorldName = this->quitWorldNameBuffer;
                    }
                }
            }

            ImGui::Unindent( 16.0f );

        }

        ImGui::Separator();

        ImGui::InputText("##save world name", this->worldSaveNameBuffer, sizeof(this->worldSaveNameBuffer));
        ImGui::SameLine();
        if(ImGui::Button("Save World")) {
            //runs at the next frame start, a limonmodel save bakes occluders that culling is reading now
            pendingWorldSaveName = this->worldSaveNameBuffer;
            worldSaveRequested = true;
        }
        if (ImGui::Button("Export Package")) {
            exportReleaseStartingWorld.clear();
            tinyxml2::XMLDocument releaseDocument;
            if (LimonFileSystem::loadXML(EngineDataFiles::RELEASE, releaseDocument) == tinyxml2::XML_SUCCESS && releaseDocument.FirstChildElement("Release") != nullptr &&
                releaseDocument.FirstChildElement("Release")->FirstChildElement("StartingWorld") != nullptr &&
                releaseDocument.FirstChildElement("Release")->FirstChildElement("StartingWorld")->GetText() != nullptr) {
                exportReleaseStartingWorld = releaseDocument.FirstChildElement("Release")->FirstChildElement("StartingWorld")->GetText();
            }
            exportFromCurrentWorld = exportReleaseStartingWorld.empty();//nothing else to start from
            ImGui::OpenPopup("Export Package##ExportConfirmation");
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(EXPORT_WINDOW_WIDTH, 0.0f), ImVec2(EXPORT_WINDOW_WIDTH, FLT_MAX));//wrapped text needs a width
        if (ImGui::BeginPopupModal("Export Package##ExportConfirmation", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            //worlds are packed from disk, an unsaved edit would be left out
            ImGui::Text("Exporting saves the world first, as %s", this->worldSaveNameBuffer);
            std::vector<std::string> unsavedModels = world->assetManager->getModelsWithUnsavedChanges();
            if (!unsavedModels.empty()) {
                ImGui::Text("These models are saved too:");
                for (const std::string &unsavedModel : unsavedModels) {
                    ImGui::BulletText("%s", unsavedModel.c_str());
                }
            }
            //the package is what its starting world reaches, the world open here is only in it if that one links to it
            if (exportReleaseStartingWorld.empty()) {
                ImGui::TextWrapped("%s has no StartingWorld, the package starts from this world.", EngineDataFiles::RELEASE.c_str());
            } else if (LimonFileSystem::normalizePath(exportReleaseStartingWorld) != LimonFileSystem::normalizePath(world->name)) {
                ImGui::TextWrapped("%s starts the game at %s, not at this world. This world is only packed if a world that one reaches links to it.",
                                   EngineDataFiles::RELEASE.c_str(), exportReleaseStartingWorld.c_str());
                if (ImGui::RadioButton(("Start from " + exportReleaseStartingWorld).c_str(), !exportFromCurrentWorld)) {
                    exportFromCurrentWorld = false;
                }
                if (ImGui::RadioButton(("Start from this world, the package's Release.xml points to " + world->name).c_str(), exportFromCurrentWorld)) {
                    exportFromCurrentWorld = true;
                }
            }
            ImGui::InputText("Output##ExportPath", exportPathBuffer, sizeof(exportPathBuffer));
            if (ImGui::Button("Save and Export")) {
                pendingWorldSaveName = this->worldSaveNameBuffer;
                worldSaveRequested = true;
                exportRequested = true;
                exportMessage = "Saving the world...";
                exportProblems.clear();
                exportSummary.clear();
                showExportWindow = true;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel##ExportConfirmation")) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        if(ImGui::Button("Save AI walk Grid")) {
            if(world->grid != nullptr) {
                std::string AIWalkName = world->name.substr(0, world->name.find_last_of(".")) + ".aiwalk";
                world->grid->serializeXML(AIWalkName);
            }
        }
#ifdef CEREAL_SUPPORT
        if(ImGui::Button("Save AI walk Grid Binary")) {
            if(world->grid != nullptr) {
                std::string AIWalkName = world->name.substr(0, world->name.find_last_of(".")) + ".aiwalkb";
                std::ofstream os(AIWalkName, std::ios::binary);
                cereal::BinaryOutputArchive archive( os );

                archive(*(world->grid));
            }
        }
#endif
        if(ImGui::Button("Convert models to binary")) {
            requestModelConversionToBinary();//baking every occluder LOD rewrites what culling reads
        }

        if(ImGui::Button("Change Render Pipeline")) {
            this->showNodeGraph = true;
        }
        if (ImGui::CollapsingHeader("Render Debugging")) {
            OptionsUtil::Options::Option<bool> occlusionCullingOption = world->options->getOption<bool>(world->options->getHash("occlusion_enabled"));
            bool occlusionCullingEnabled = occlusionCullingOption.getOrDefault(true);
            if (ImGui::Checkbox("Occlusion Culling", &occlusionCullingEnabled)) {
                if (occlusionCullingOption.isUsable()) {
                    occlusionCullingOption.set(occlusionCullingEnabled);
                }
            }
            bool debugReverseEnabled = occlusionDebugReverseOption.getOrDefault(false);
            if (ImGui::Checkbox("Reverse Occlusion (only occluded)", &debugReverseEnabled)) {
                if (occlusionDebugReverseOption.isUsable()) {
                    occlusionDebugReverseOption.set(debugReverseEnabled);
                }
            }
            if (!occlusionDebugReverseOption.isUsable() && ImGui::IsItemActivated()) {
                std::cerr << "occlusion_debugReverse is not in the loaded options, so Reverse Occlusion can't be toggled. Is Engine/Options.xml up to date?" << std::endl;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("The scene renders only what occlusion culling removed. Needs Occlusion Culling on. Applies on the next tick.");
            }
            float debugOverlayOpacityPercent = (float)(occlusionDebugOverlayOpacityOption.getOrDefault(0.25) * 100.0);
            if (ImGui::SliderFloat("Visible meshes opacity", &debugOverlayOpacityPercent, 0.0f, 100.0f, "%.0f%%")) {
                if (occlusionDebugOverlayOpacityOption.isUsable()) {
                    occlusionDebugOverlayOpacityOption.set((double)debugOverlayOpacityPercent / 100.0);
                }
            }
            if (!occlusionDebugOverlayOpacityOption.isUsable() && ImGui::IsItemActivated()) {
                std::cerr << "occlusion_debugOverlayOpacity is not in the loaded options, so the overlay opacity can't be changed. Is Engine/Options.xml up to date?" << std::endl;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Reverse Occlusion draws the meshes that passed occlusion over the occluded ones, with this opacity. 0 hides them, 100 draws them opaque.");
            }
            OptionsUtil::Options::Option<double> occluderSizePerspectiveOption = world->options->getOption<double>(world->options->getHash("occlusion_occluderSizePerspective"));
            float occluderSizePerspective = (float)occluderSizePerspectiveOption.getOrDefault(0.1);
            if (ImGui::SliderFloat("Occluder size (perspective)", &occluderSizePerspective, 0.0001f, 1.0f, "%.4f", ImGuiSliderFlags_Logarithmic)) {
                if (occluderSizePerspectiveOption.isUsable()) {
                    occluderSizePerspectiveOption.set((double)occluderSizePerspective);
                }
            }
            if (!occluderSizePerspectiveOption.isUsable() && ImGui::IsItemActivated()) {
                std::cerr << "occlusion_occluderSizePerspective is not in the loaded options, so the occluder size can't be changed. Is Engine/Options.xml up to date?" << std::endl;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Share of the screen a mesh has to cover to become an occluder for the player camera. 1 is the full screen. Applies on the next tick.");
            }
            OptionsUtil::Options::Option<double> occluderSizeOrthographicOption = world->options->getOption<double>(world->options->getHash("occlusion_occluderSizeOrthographic"));
            float occluderSizeOrthographic = (float)occluderSizeOrthographicOption.getOrDefault(0.01);
            if (ImGui::SliderFloat("Occluder size (orthographic)", &occluderSizeOrthographic, 0.0001f, 1.0f, "%.4f", ImGuiSliderFlags_Logarithmic)) {
                if (occluderSizeOrthographicOption.isUsable()) {
                    occluderSizeOrthographicOption.set((double)occluderSizeOrthographic);
                }
            }
            if (!occluderSizeOrthographicOption.isUsable() && ImGui::IsItemActivated()) {
                std::cerr << "occlusion_occluderSizeOrthographic is not in the loaded options, so the occluder size can't be changed. Is Engine/Options.xml up to date?" << std::endl;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("The same threshold for the directional shadow cascades, it changes shadow culling, not what the player camera culls. Applies on the next tick.");
            }
            OptionsUtil::Options::Option<long> occluderBakeLodOption = world->options->getOption<long>(world->options->getHash("occlusion_bakeLodLevel"));
            int occluderBakeLod = (int)occluderBakeLodOption.getOrDefault(-1L);
            if (ImGui::SliderInt("Occluder bake LOD", &occluderBakeLod, -1, (int)MeshAsset::LOD_MAX_LEVEL_COUNT - 1, occluderBakeLod < 0 ? "by distance" : "%d")) {
                if (occluderBakeLodOption.isUsable()) {
                    occluderBakeLodOption.set((long)occluderBakeLod);
                }
            }
            if (!occluderBakeLodOption.isUsable() && ImGui::IsItemActivated()) {
                std::cerr << "occlusion_bakeLodLevel is not in the loaded options, so the occluder bake LOD can't be changed. Is Engine/Options.xml up to date?" << std::endl;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Which LOD is rasterized as the occluder. By distance picks per occluder from the size of an occlusion buffer pixel at it, a number forces that level everywhere: 0 is the full mesh, higher is cheaper but culls more. A mesh with fewer levels uses its simplest one. Applies on the next tick, but a level that wasn't baked at load falls back to a finer one.");
            }
            OptionsUtil::Options::Option<bool> occluderSizeByGroupOption = world->options->getOption<bool>(world->options->getHash("occlusion_occluderSizeByGroup"));
            bool occluderSizeByGroup = occluderSizeByGroupOption.getOrDefault(true);
            if (ImGui::Checkbox("Occluder size by group", &occluderSizeByGroup)) {
                if (occluderSizeByGroupOption.isUsable()) {
                    occluderSizeByGroupOption.set(occluderSizeByGroup);
                }
            }
            if (!occluderSizeByGroupOption.isUsable() && ImGui::IsItemActivated()) {
                std::cerr << "occlusion_occluderSizeByGroup is not in the loaded options, so it can't be toggled. Is Engine/Options.xml up to date?" << std::endl;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("A model in a model group is an occluder when its nearest group's box passes the occluder size, instead of its own box. Applies on the next tick.");
            }
            OptionsUtil::Options::Option<double> occluderGroupMemberMinFractionOption = world->options->getOption<double>(world->options->getHash("occlusion_occluderGroupMemberMinFraction"));
            float occluderGroupMemberMinFraction = (float)occluderGroupMemberMinFractionOption.getOrDefault(0.1);
            if (ImGui::SliderFloat("Group member min fraction", &occluderGroupMemberMinFraction, 0.0f, 1.0f, "%.3f")) {
                if (occluderGroupMemberMinFractionOption.isUsable()) {
                    occluderGroupMemberMinFractionOption.set((double)occluderGroupMemberMinFraction);
                }
            }
            if (!occluderGroupMemberMinFractionOption.isUsable() && ImGui::IsItemActivated()) {
                std::cerr << "occlusion_occluderGroupMemberMinFraction is not in the loaded options, so it can't be changed. Is Engine/Options.xml up to date?" << std::endl;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("With occluder size by group, a member still has to cover this fraction of the occluder size itself, so small props of a big group are not rasterized. 1 is the old per model rule for grouped models. Applies on the next tick.");
            }
            static int listbox_item_current = -1;//not static because I don't want user to select a item.
            // This is a pointer because otherwise it would be destroyed at process exit, which clashes with asset manager,
            // deleting the texture by ref count
            static ImGuiImageWrapper* wrapper = new ImGuiImageWrapper();
            std::vector<std::shared_ptr<Texture>> allTextures = world->renderPipeline->getTextures();
            allTextures.emplace_back(previewRenderer->getBackgroundColorTexture());
            allTextures.emplace_back(previewRenderer->getBackgroundDepthTexture());
            allTextures.emplace_back(previewRenderer->getModelPreviewColorTexture());
            allTextures.emplace_back(previewRenderer->getModelPreviewDepthTexture());
            if (listbox_item_current >= (int)allTextures.size()) {
                listbox_item_current = -1;//pipeline changed under us
            }
            if (ImGui::BeginListBox("Current Textures##Render Debugging", ImVec2(-FLT_MIN, 10 * ImGui::GetTextLineHeightWithSpacing()))) {
                for (size_t textureIndex = 0; textureIndex < allTextures.size(); ++textureIndex) {
                    ImGui::PushID((int)textureIndex);//names are not unique
                    if (ImGui::Selectable(allTextures[textureIndex]->getName().c_str(), listbox_item_current == (int)textureIndex)) {
                        listbox_item_current = (int)textureIndex;
                        wrapper->layer = 0;
                        wrapper->rangeMin = 0.0f;
                        wrapper->rangeMax = 1.0f;
                        wrapper->channel = 0;
                    }
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip("%s", allTextures[textureIndex]->describe().c_str());
                    }
                    ImGui::PopID();
                }
                ImGui::EndListBox();
            }
            if(listbox_item_current != -1) {
                wrapper->texture = allTextures[listbox_item_current];
                wrapper->remapRange = true;//identity at 0..1 and all channels, apart from alpha being shown opaque
                static bool fitToWindow = true;
                float aspect = (float) wrapper->texture->getHeight() / (float)wrapper->texture->getWidth();
                ImVec2 size;
                size.x = fitToWindow ? std::max(ImGui::GetContentRegionAvail().x, 1.0f) : (float)wrapper->texture->getWidth();
                size.y = std::floor(size.x * aspect);
                ImGui::Text("%s", ("Texture id selected is: " + std::to_string(wrapper->texture->getTextureID())).c_str());
                ImGui::Checkbox("Fit to window##CurrentTextures", &fitToWindow);

                GraphicsInterface::TextureTypes selectedType = wrapper->texture->getType();
                if(selectedType == GraphicsInterface::TextureTypes::T2D_ARRAY ||
                   selectedType == GraphicsInterface::TextureTypes::TCUBE_MAP_ARRAY) {
                    bool isCubeArray = selectedType == GraphicsInterface::TextureTypes::TCUBE_MAP_ARRAY;
                    int layerCount = wrapper->texture->getTextureInfo().depth * (isCubeArray ? 6 : 1);//cube array depth counts cubes
                    if (layerCount > 0) {
                        ImGui::SliderInt("Layer##CurrentTextures", &wrapper->layer, 0, layerCount - 1);
                        if (isCubeArray) {
                            ImGui::SameLine();
                            ImGui::Text("cube %d, face %d", wrapper->layer / 6, wrapper->layer % 6);
                        }
                    } else {
                        ImGui::Text("Layer count is not known for this texture");
                    }
                }
                //normalized storage (8 bit color, depth) never leaves 0..1, float storage is unbounded
                bool unboundedRange = wrapper->texture->hasUnboundedRange();
                float rangeLimitMin = unboundedRange ? -FLT_MAX : 0.0f;
                float rangeLimitMax = unboundedRange ? FLT_MAX : 1.0f;
                const float MINIMUM_RANGE_WIDTH = 0.0001f;
                if (ImGui::DragFloat("Range min##CurrentTextures", &wrapper->rangeMin, 0.001f, rangeLimitMin, rangeLimitMax, "%.4f", ImGuiSliderFlags_AlwaysClamp)) {
                    wrapper->rangeMin = std::min(wrapper->rangeMin, wrapper->rangeMax - MINIMUM_RANGE_WIDTH);
                }
                if (ImGui::DragFloat("Range max##CurrentTextures", &wrapper->rangeMax, 0.001f, rangeLimitMin, rangeLimitMax, "%.4f", ImGuiSliderFlags_AlwaysClamp)) {
                    wrapper->rangeMax = std::max(wrapper->rangeMax, wrapper->rangeMin + MINIMUM_RANGE_WIDTH);
                }
                if (ImGui::Button("Reset range##CurrentTextures")) {
                    wrapper->rangeMin = 0.0f;
                    wrapper->rangeMax = 1.0f;
                }
                static const char* channelNames[] = {"All", "Red", "Green", "Blue", "Alpha"};
                ImGui::Combo("Channel##CurrentTextures", &wrapper->channel, channelNames, 5);
                //textures are stored y up, flip with uv. A negative size inverts the item rect and ImGui culls it unless it is fully visible
                ImGui::Image((ImTextureID)(intptr_t)wrapper, size, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
            }


        }

        if(ImGui::CollapsingHeader("List materials")) {
            ImGui::Indent();//a header doesn't indent what is under it, without this the Not in use header reads as a sibling of this one
            //listing
            static bool syncWithObjectSelection = true;
            ImGui::Checkbox("follow model material selection", &syncWithObjectSelection);
            if (selectedMeshMaterial != nullptr) {
                if (syncWithObjectSelection) {
                    selectedRegistrationID = selectedMeshMaterial->getRegistrationID();
                }
                selectedMeshMaterial = nullptr;
            }
            /*
             * A copy, because the background asset threads register materials while we walk this. Rebuilt
             * only when the registry actually changed, so browsing the list costs nothing per frame - the
             * vector keeps its capacity, so a rebuild does not go back to the heap either.
             */
            MaterialRegistry& materialRegistry = world->assetManager->getMaterialRegistry();
            bool materialsSnapshotRebuilt = false;
            if (materialsSnapshotVersion != materialRegistry.getMaterialsVersion()) {
                materialsSnapshotVersion = materialRegistry.getMaterialsVersion();
                materialRegistry.fillMaterialsSnapshot(materialsSnapshot);
                materialsSnapshotRebuilt = true;
            }
            const uint32_t assetListVersion = world->assetManager->getTree()->getAssetListVersion();
            if (materialsSnapshotRebuilt || materialListDirty || materialsAssetListVersion != assetListVersion) {
                materialListDirty = false;
                materialsAssetListVersion = assetListVersion;
                materialTextureProblems.clear();
                for (const std::pair<uint32_t, std::shared_ptr<Material>> &listedMaterial : materialsSnapshot) {
                    MaterialTextureProblem textureProblem;
                    textureProblem.missingFiles = listedMaterial.second->getMissingTextureFiles();
                    textureProblem.textureRepairs = listedMaterial.second->getTextureRepairs();
                    if (!textureProblem.missingFiles.empty() || !textureProblem.textureRepairs.empty()) {
                        materialTextureProblems[listedMaterial.first] = std::move(textureProblem);
                    }
                }
                std::unordered_set<uint32_t> materialsInUse;
                collectMaterialsInUse(materialsInUse);
                //sorted by what the row shows, case ignored. The id only breaks ties
                materialRowLabels.clear();
                std::vector<std::pair<std::string, std::pair<uint32_t, std::shared_ptr<Material>>>> orderedInUse;
                std::vector<std::pair<std::string, std::pair<uint32_t, std::shared_ptr<Material>>>> orderedNotInUse;
                for (const std::pair<uint32_t, std::shared_ptr<Material>> &listedMaterial : materialsSnapshot) {
                    //derived, not stored: the base is usually ModelAsset's own material, shared by every
                    //world and cached to disk, so it must not be renamed just because this world overrode it
                    std::string rowLabel = world->isOverriddenBase(*listedMaterial.second)
                                           ? "base_" + listedMaterial.second->getName()
                                           : listedMaterial.second->getName();
                    materialRowLabels[listedMaterial.first] = rowLabel;
                    std::string sortKey = rowLabel;
                    std::transform(sortKey.begin(), sortKey.end(), sortKey.begin(), ::tolower);
                    (materialsInUse.count(listedMaterial.first) != 0 ? orderedInUse : orderedNotInUse).emplace_back(sortKey, listedMaterial);
                }
                std::sort(orderedInUse.begin(), orderedInUse.end());
                std::sort(orderedNotInUse.begin(), orderedNotInUse.end());
                materialsInUseRows.clear();
                materialsNotInUseRows.clear();
                for (const std::pair<std::string, std::pair<uint32_t, std::shared_ptr<Material>>> &orderedRow : orderedInUse) {
                    materialsInUseRows.push_back(orderedRow.second);
                }
                for (const std::pair<std::string, std::pair<uint32_t, std::shared_ptr<Material>>> &orderedRow : orderedNotInUse) {
                    materialsNotInUseRows.push_back(orderedRow.second);
                }
            }
            ImGui::Text("Total material count is %lu", (unsigned long) materialsSnapshot.size());
            std::shared_ptr<Material> selectedMaterial = nullptr;
            ImGui::Text("In use by this world (%lu)", (unsigned long) materialsInUseRows.size());
            showMaterialRows(materialsInUseRows, "##MaterialsInUse", selectedMaterial);
            //collapsed by default. The ID after ### keeps it from closing again every time the count changes
            if (ImGui::CollapsingHeader(("Not in use (" + std::to_string(materialsNotInUseRows.size()) + ")###MaterialsNotInUse").c_str())) {
                showMaterialRows(materialsNotInUseRows, "##MaterialsNotInUse", selectedMaterial);
            } else if (selectedMaterial == nullptr) {
                //a selection in the hidden list is still the selection, the editor below needs it
                for (const std::pair<uint32_t, std::shared_ptr<Material>> &hiddenRow : materialsNotInUseRows) {
                    if (hiddenRow.first == selectedRegistrationID) {
                        selectedMaterial = hiddenRow.second;
                        break;
                    }
                }
            }
            if (selectedMaterial != snapshotSourceMaterial) {
                //snapshot before anything can be dragged, so an asset owned material can be put back exactly
                snapshotSourceMaterial = selectedMaterial;
                selectedMaterialSnapshot = (selectedMaterial != nullptr) ? std::make_shared<Material>(*selectedMaterial) : nullptr;
            }
            //editing writes its slot, one no mesh shows has none until we hold it
            holdSelectedMaterial(selectedMaterial);
            if(selectedMaterial != nullptr) {
                materialSelectedInList = selectedMaterial;//"Switch material" picks this up, no edit involved
                ImGuiResult materialEditorResult = selectedMaterial->addImGuiEditorElements(*this->request);
                if (materialEditorResult.materialDirty) {
                    /*
                     * The first changed value is where an asset owned material splits off into a world owned
                     * one. Nothing is provisional afterwards, so there is no commit to detect later, which is
                     * what every earlier attempt kept getting wrong.
                     */
                    selectedMaterial = ensureWorldOwnedMaterial(selectedMaterial);
                    holdSelectedMaterial(selectedMaterial);
                    selectedRegistrationID = selectedMaterial->getRegistrationID();
                    snapshotSourceMaterial = selectedMaterial;
                    //only the frames that changed something can have moved the content, and the last of them
                    //indexes the settled value. Doing it unconditionally took the registry lock every frame
                    materialRegistry.refreshContentIndex(selectedMaterial);
                    refreshTagsOfMaterialUsers(selectedMaterial);
                    materialListDirty = true;//name and textures are what the list shows
                }
            }
            ImGui::Unindent();
        }
        ImGui::EndDisabled();
        ImGui::End();

        //ImGui::SetNextWindowSize(ImVec2(0,0), false);//true means set it only once

        ImGui::Begin("Selected Object Properties");
        ImGui::BeginDisabled(isPacking());
        std::string selectedName;
        if(this->pickedObject == nullptr) {
            selectedName = "No object selected";
        } else {
            selectedName = this->pickedObject->getName().c_str();
        }

        buildTreeFromAllGameObjects();

        if(this->pickedObject != nullptr) {
            //search for the selected element in the rendered elements
            //only hand the copy down while the object that owns it is the one being drawn
            this->request->alteredMaterial = (alteredMaterialEdit.material != nullptr &&
                                              alteredMaterialEdit.objectID == this->pickedObject->getWorldObjectID())
                                             ? alteredMaterialEdit.material : nullptr;
            this->request->materialSelectedInList = materialSelectedInList;
            ImGuiResult objectEditorResult = this->pickedObject->addImGuiEditorElements(*this->request);
            this->request->alteredMaterial = nullptr;
            this->request->materialSelectedInList = nullptr;
            if (objectEditorResult.materialDirty) {
                materialListDirty = true;//the altered material is edited in this pane too
            }
            if (objectEditorResult.selectedMeshMaterial != nullptr) {
                //the list is drawn before this, so it picks this up next frame
                selectedMeshMaterial = objectEditorResult.selectedMeshMaterial;
            }
            if (objectEditorResult.revertAlteredMaterial && alteredMaterialEdit.material != nullptr) {
                EditorCommand revertCommand(EditorCommand::Kind::REVERT_ALTERED_MATERIAL);
                revertCommand.objectID = alteredMaterialEdit.objectID;
                revertCommand.meshIndex = alteredMaterialEdit.meshIndex;
                revertCommand.material = alteredMaterialEdit.material;
                revertCommand.sourceMaterial = alteredMaterialEdit.sourceMaterial;
                pendingCommands.push_back(revertCommand);
            }
            if (objectEditorResult.alterMaterialForMeshIndex >= 0) {
                EditorCommand alterCommand(EditorCommand::Kind::ALTER_MESH_MATERIAL);
                alterCommand.objectID = this->pickedObject->getWorldObjectID();
                alterCommand.meshIndex = objectEditorResult.alterMaterialForMeshIndex;
                pendingCommands.push_back(alterCommand);
            }
            if (objectEditorResult.resetModelMaterials) {
                EditorCommand resetCommand(EditorCommand::Kind::RESET_MODEL_MATERIALS);
                resetCommand.objectID = this->pickedObject->getWorldObjectID();
                pendingCommands.push_back(resetCommand);
            }
            if (objectEditorResult.switchMaterialForMeshIndex >= 0 && materialSelectedInList != nullptr) {
                EditorCommand switchCommand(EditorCommand::Kind::SWITCH_MESH_MATERIAL);
                switchCommand.objectID = this->pickedObject->getWorldObjectID();
                switchCommand.meshIndex = objectEditorResult.switchMaterialForMeshIndex;
                switchCommand.material = materialSelectedInList;
                pendingCommands.push_back(switchCommand);
            }
            //the player owns its camera, so the active camera rig's parameters are tuned here, under the player.
            //the rig is CHOSEN in the "Camera Extension" panel; this edits the live, already-active instance in place.
            if(this->pickedObject->getTypeID() == GameObject::ObjectTypes::CAMERA_RIG) {
                CameraRig* selectedRig = static_cast<CameraRig*>(this->pickedObject);
                ImGui::Separator();
                ImGui::Text("Type: %s", selectedRig->getRigTypeName().c_str());

                bool isActive = (world->activeCameraRig == selectedRig);
                ImGui::Text("Status: %s", isActive ? "ACTIVE (driving the player camera)" : "inactive");
                if(isActive) {
                    if(ImGui::Button("Deactivate##CameraRig")) {
                        world->activateCameraRig(nullptr);
                    }
                } else {
                    if(ImGui::Button("Activate##CameraRig")) {
                        world->activateCameraRig(selectedRig);
                    }
                }

                if(selectedRig->getHeldAttachment() != nullptr) {
                    std::vector<LimonTypes::GenericParameter> rigParameters = selectedRig->getHeldAttachment()->getParameters();
                    this->generateEditorElementsForParameters(rigParameters, 300);
                    selectedRig->getHeldAttachment()->setParameters(rigParameters);
                }
            }
            if (objectEditorResult.modelPreview.clicked && this->pickedObject->getTypeID() == GameObject::ObjectTypes::MODEL) {
                //previewRenderer's bone screen positions were refreshed this frame by the renderModelPreview() call
                //already made inside addImGuiEditorElements above, so this is hit-testing the pose actually shown.
                constexpr float hitRadius = 6.0f;
                int32_t closestBoneID = previewRenderer->findClosestBoneAtPixel(objectEditorResult.modelPreview.clickPixelX, objectEditorResult.modelPreview.clickPixelY, hitRadius);
                if (closestBoneID != -1) {
                    static_cast<Model*>(this->pickedObject)->setSelectedBoneID(closestBoneID);
                }
            }
            if (this->pickedObject->getTypeID() == GameObject::ObjectTypes::MODEL) {
                Model *selectedModel = static_cast<Model *>(this->pickedObject);
                if (objectEditorResult.lodPanel.saveChanges) {
                    requestAssetSave(selectedModel->getModelAsset());
                }
                if (objectEditorResult.lodPanel.triangleTargetLevel >= 0) {
                    //queued like the rest, it regenerates the meshes the render lists are pointing at
                    requestLodTriangleTarget(selectedModel->getModelAsset(),
                                                    (size_t) objectEditorResult.lodPanel.triangleTargetLevel,
                                                    objectEditorResult.lodPanel.triangleTargetRatio);
                }
                if (objectEditorResult.lodPanel.stepSettingsLevel >= 0) {
                    requestLodStepSettings(selectedModel->getModelAsset(),
                                           (size_t) objectEditorResult.lodPanel.stepSettingsLevel,
                                           objectEditorResult.lodPanel.stepPresence,
                                           objectEditorResult.lodPanel.stepLimits);
                }
                if (objectEditorResult.lodPanel.switchDistanceFactor > 0.0f) {
                    //selection reads it on the culling threads
                    requestLodSwitchDistanceFactor(selectedModel->getModelAsset(), objectEditorResult.lodPanel.switchDistanceFactor);
                }
                if (objectEditorResult.lodPanel.recalibrate || objectEditorResult.lodPanel.clearOverrides) {
                    //queued, not applied here: this is mid frame and the render lists in hand still index the old levels
                    requestLodRegeneration(selectedModel->getModelAsset(), objectEditorResult.lodPanel.clearOverrides);
                }
            }
            if (objectEditorResult.modelPreview.orbitDragging) {
                //One-frame-lag, same as click-to-select above: this drag was detected on the image displayed
                //this frame (rendered from last frame's orbit state), so it only takes effect next frame.
                previewRenderer->applyModelPreviewOrbitDrag(objectEditorResult.modelPreview.orbitDeltaX, objectEditorResult.modelPreview.orbitDeltaY);
            }
            if (objectEditorResult.modelPreview.zoomDelta != 0.0f) {
                previewRenderer->applyModelPreviewZoom(objectEditorResult.modelPreview.zoomDelta);
            }
            switch(this->pickedObject->getTypeID()) {
                case GameObject::ObjectTypes::MODEL: {
                    if (objectEditorResult.updated) {
                        Model *selectedObject = static_cast<Model *>(this->pickedObject);
                        if (objectEditorResult.putOnTop) {
                            bool wasDisconnected = selectedObject->isDisconnected();
                            selectedObject->disconnectFromPhysicsWorld(world->dynamicsWorld);
                            GameObject *gameObjectUnderSelected = nullptr;
                            std::unique_ptr<ClosestNotMeConvexResultCallback> resultCallback = convexSweepTestDown(selectedObject);
                            if (resultCallback->hasHit() && resultCallback->m_hitCollisionObject->getUserPointer()) {
                                gameObjectUnderSelected = static_cast<GameObject *>(resultCallback->m_hitCollisionObject->getUserPointer());
                            }
                            if (gameObjectUnderSelected != nullptr) {
                                glm::vec3 bodyMin, bodyMax;
                                selectedObject->getBodyAabb(bodyMin, bodyMax);
                                selectedObject->getTransformation()->addTranslate(glm::vec3(0.0f, resultCallback->m_hitPointWorld.y() - bodyMin.y, 0.0f));
                                selectedObject->updateAABB();

                            }
                            if (!wasDisconnected) {
                                world->apiAccessor->reconnectObjectToPhysics(selectedObject->getWorldObjectID());//multiple redirection but should be fine as this is single object in editor mode
                            }
                        }
                    }
                    uint32_t removedActorID = 0;
                    if (objectEditorResult.removeAI) {
                        //remove AI requested
                        if (dynamic_cast<Model *>(this->pickedObject)->getAIID() != 0) {
                            removedActorID = dynamic_cast<Model *>(this->pickedObject)->getAIID();
                            world->actors.erase(dynamic_cast<Model *>(this->pickedObject)->getAIID());
                            dynamic_cast<Model *>(this->pickedObject)->detachAI();
                        }
                    }

                    if (objectEditorResult.addAI) {
                        std::cout << "adding AI to model " << std::endl;
                        if (removedActorID == 0) {
                            removedActorID = world->getNextObjectID();
                        }
                        //if remove and add is called in same frame, it means the type is changed, reuse the ID
                        ActorInterface *newEnemy = ActorInterface::createActor(objectEditorResult.actorTypeName, removedActorID, world->apiInstance);
                        Model *model = dynamic_cast<Model *>(this->pickedObject);
                        if (model != nullptr) {
                            newEnemy->setModel(model->getWorldObjectID());
                            model->attachAI(newEnemy);
                        } else {
                            std::cerr << "ActorInterface Model setting failed, because picked object is not a model." << std::endl;
                        }
                        world->addActor(newEnemy);
                    } else {
                        if (removedActorID != 0) {
                            world->unusedIDs.push(removedActorID);
                        }
                    }
                    if (objectEditorResult.flipChanged) {
                        EditorCommand flipCommand(EditorCommand::Kind::FLIP_MODEL);
                        flipCommand.objectID = this->pickedObject->getWorldObjectID();
                        flipCommand.flipAxes = objectEditorResult.newFlipAxes;
                        pendingCommands.push_back(flipCommand);
                    }
                    if (objectEditorResult.massChanged) {
                        //the widget already stored the new value on the model; world reloads the shape and re-registers
                        //the body with the collision group matching its new static/dynamic state.
                        Model *selectedObject = static_cast<Model *>(this->pickedObject);
                        world->apiAccessor->changeModelMass(selectedObject->getWorldObjectID(), selectedObject->getMass());
                    }
                }
                    /* fall through */
/************** ATTENTION, NO BREAK ******************/
                case GameObject::ObjectTypes::GUI_TEXT:
                case GameObject::ObjectTypes::GUI_IMAGE:
                case GameObject::ObjectTypes::GUI_BUTTON:
                case GameObject::ObjectTypes::GUI_ANIMATION:
                {
                    Renderable* selectedObject = dynamic_cast<Renderable*>(this->pickedObject);
                    if(selectedObject != nullptr) {
                        //Now we are looking for animations
                        if (world->activeAnimations.find(selectedObject) != world->activeAnimations.end()) {
                            if (objectEditorResult.updated) {
                                world->activeAnimations[selectedObject]->originChange = true;
                            }

                            if (ImGui::Button(("Remove custom animation: " +
                                    world->loadedAnimations[world->activeAnimations[selectedObject]->animationIndex].getName()).c_str())) {
                                ImGui::OpenPopup("How To Remove Custom Animation");
                            }
                            ImGui::SameLine();
                            if (ImGui::Button("Edit##EditActiveCustomAnimation")) {
                                editActiveCustomAnimation(selectedObject);
                            }
                            if (ImGui::BeginPopupModal("How To Remove Custom Animation")) {
                                AnimationCustom &animationToRemove = world->loadedAnimations[world->activeAnimations[selectedObject]->animationIndex];
                                World::AnimationStatus *animationStatusToRemove = world->activeAnimations[selectedObject];
                                if (ImGui::Button("Set to Start##CustomAnimationRemoval")) {
                                    world->removeActiveCustomAnimation(animationToRemove, animationStatusToRemove, 0);
                                    ImGui::CloseCurrentPopup();
                                }

                                if (ImGui::Button("Set to End##CustomAnimationRemoval")) {
                                    world->removeActiveCustomAnimation(animationToRemove, animationStatusToRemove,
                                                                animationToRemove.getDuration());
                                    ImGui::CloseCurrentPopup();
                                }
                                static float customTime = 0.0f;
                                ImGui::DragFloat("##CustomAnimationRemovalCustomTime", &customTime, 0.1, 0.0,
                                                 animationToRemove.getDuration());
                                ImGui::SameLine();
                                if (ImGui::Button("Set to custom time##CustomAnimationRemoval")) {
                                    world->removeActiveCustomAnimation(animationToRemove, animationStatusToRemove, customTime);
                                    ImGui::CloseCurrentPopup();
                                }
                                if (ImGui::Button("Cancel##CustomAnimationRemoval")) {
                                    ImGui::CloseCurrentPopup();
                                }
                                ImGui::EndPopup();

                            }
                        } else {
                            addAnimationDefinitionToEditor();
                        }
                    } else {
                        std::cerr << "Editor Animation section has non renderable object selected, this shouldn't have happened!" << std::endl;
                    }
                }
                    break;
                default:
                    // Animation creation works on only model and gui elements, so rest is passed
                    break;

            }

            // A moved object shifts its group's center position, so we need to update group gizmo.
            // Recompute it once here (one-shot, non-reactive) walking up the parent chain innermost-first
            // so nested groups settle before their own parents. recenterOnChildren preserves every child's
            // world position, so it never feeds back into itself.
            if (objectEditorResult.updated) {
                Attachable* attachableAncestor = dynamic_cast<Attachable*>(this->pickedObject);
                if (attachableAncestor != nullptr) {
                    world->apiAccessor->refreshBroadphaseAabbs(attachableAncestor);
                    Attachable* parentAttachable = attachableAncestor->getParentObject();
                    while (parentAttachable != nullptr) {
                        ModelGroup* ancestorGroup = dynamic_cast<ModelGroup*>(parentAttachable);
                        if (ancestorGroup != nullptr) {
                            ancestorGroup->recenterOnChildren();
                            saveAnimationDefinitionPoseFor(ancestorGroup->getWorldObjectID());//recentering moves the group itself
                        }
                        parentAttachable = parentAttachable->getParentObject();
                    }
                }
                saveAnimationDefinitionPoseFor(this->pickedObject->getWorldObjectID());
            }

            // after this, remove and physics disconnect
            ImGui::NewLine();
            switch (this->pickedObject->getTypeID()) {
                case GameObject::ObjectTypes::MODEL: {
                    if (world->disconnectedModels.find(this->pickedObject->getWorldObjectID()) != world->disconnectedModels.end()) {
                        if (ImGui::Button("reconnect to physics")) {
                            world->apiAccessor->reconnectObjectToPhysicsRequest(static_cast<Model *>(this->pickedObject)->getWorldObjectID());//Request because that action will not be carried out on editor mode
                        }
                    } else {
                        if (ImGui::Button("Disconnect from physics")) {
                            world->apiAccessor->disconnectObjectFromPhysicsRequest(static_cast<Model *>(this->pickedObject)->getWorldObjectID());
                        }
                        ImGui::Text(
                                "If object is placed in trigger volume, \ndisconnecting drastically improve performance.");
                    }

                    if (ImGui::Button("Remove This Object")) {
                        EditorCommand removeCommand(EditorCommand::Kind::REMOVE_MODEL);
                        removeCommand.objectID = this->pickedObject->getWorldObjectID();
                        pendingCommands.push_back(removeCommand);
                        this->pickedObject = nullptr;//the panel closes now, the model stays until the tick
                    }
                }
                    break;
                case GameObject::ObjectTypes::TRIGGER: {
                    if (ImGui::Button("Remove This Trigger")) {
                        world->apiAccessor->removeTriggerObject(this->pickedObject->getWorldObjectID());
                        this->pickedObject = nullptr;
                    }
                }
                    break;
                case GameObject::ObjectTypes::GUI_TEXT:
                case GameObject::ObjectTypes::GUI_IMAGE:
                case GameObject::ObjectTypes::GUI_BUTTON:
                case GameObject::ObjectTypes::GUI_ANIMATION: {
                    if(objectEditorResult.remove) {
                        cancelAnimationDefinitionFor(this->pickedObject->getWorldObjectID());
                        world->guiElements.erase(this->pickedObject->getWorldObjectID());
                        world->unusedIDs.push(this->pickedObject->getWorldObjectID());
                        delete this->pickedObject;
                        this->pickedObject = nullptr;
                    }
                }
                    break;
                case GameObject::ObjectTypes::LIGHT: {
                    if(objectEditorResult.remove) {
                        uint32_t lightID = this->pickedObject->getWorldObjectID();
                        this->pickedObject = nullptr;
                        world->apiAccessor->removeLightAPI(lightID);
                    }
                }
                    break;
                case GameObject::ObjectTypes::SOUND: {
                    if(objectEditorResult.remove) {
                        uint32_t soundID = this->pickedObject->getWorldObjectID();
                        Sound* s = dynamic_cast<Sound*>(this->pickedObject);
                        this->pickedObject = nullptr;
                        if(s != nullptr) {
                            s->stop();
                            world->apiAccessor->detach(s);
                        }
                        world->unusedIDs.push(soundID);
                        world->sounds.erase(soundID);
                    }
                }
                    break;
                case GameObject::ObjectTypes::CAMERA_RIG: {
                    if (objectEditorResult.remove) {
                        uint32_t rigID = this->pickedObject->getWorldObjectID();
                        this->pickedObject = nullptr;
                        world->apiAccessor->removeCameraRig(rigID);
                    }
                }
                    break;
                default: {
                    //there is nothing for now
                }

            }
        }

        //out of picked object switch, so if nothing is selected, we can clear the line buffer
        renderSelectedObjectLineVisualization();

        ImGui::EndDisabled();
        ImGui::End();
    }

    renderAnimationDefinitionWindow();

    if (world->showProfilerOverlay) {
        ProfilerUI::DrawProfilerWindow(world->profilerSystem, world->frameTimeTracker, world->graphicsWrapper,
                                       &world->showProfilerOverlay);
    }

    previewRenderer->finalizeOffscreenModelPreviews(graphicsProgram);
    imgGuiHelper->RenderDrawLists(graphicsProgram);
}

void Editor::addAnimationDefinitionToEditor() {
    if (ImGui::CollapsingHeader("Custom animation properties")) {
        //If there is no animation setup ongoing, or there is one, but not for this model,
        //put start animation button.
        //else put time input, add and finalize buttons.
        if (world->animationInProgress == nullptr || world->animationInProgress->getAnimatingObjectID() != this->pickedObject->getWorldObjectID()) {

            static int listbox_item_current = 0;
            ImGui::Text("Loaded animations list");
            ImGui::ListBox("##Loaded animations listbox", &listbox_item_current, getNameOfLoadedAnimation,
                           static_cast<void *>(&world->loadedAnimations), world->loadedAnimations.size(), 10);

            if (ImGui::Button("Apply selected")) {
                world->apiAccessor->addAnimationToObject(this->pickedObject->getWorldObjectID(), listbox_item_current,
                                     true, true);
            }

            ImGui::SameLine();
            if (ImGui::Button("Edit selected") && listbox_item_current >= 0 && (size_t)listbox_item_current < world->loadedAnimations.size()) {
                startAnimationDefinition(new AnimationSequenceInterface(dynamic_cast<Renderable *>(this->pickedObject), this->pickedObject->getWorldObjectID(),
                                                                        world->loadedAnimations[listbox_item_current], listbox_item_current));
            }

            ImGui::SameLine();
            if (ImGui::Button("Create new")) {
                startAnimationDefinition(new AnimationSequenceInterface(
                        dynamic_cast<Renderable *>(this->pickedObject), this->pickedObject->getWorldObjectID()));
            }
        } else {
            ImGui::Text("Please use animation definition window.");
        }
    }
}

void Editor::editActiveCustomAnimation(Renderable *animatedObject) {
    World::AnimationStatus* animationStatus = world->activeAnimations[animatedObject];
    uint32_t animationIndex = animationStatus->animationIndex;
    bool looped = animationStatus->loop;
    bool startOnLoad = world->onLoadAnimations.count(animatedObject) != 0;
    std::string soundName = animationStatus->sound != nullptr ? animationStatus->sound->getName() : "";
    discardAnimationDefinition(true);//a sequence on another object gives that one its animation back
    //puts the object where the animation starts and deletes the status
    world->removeActiveCustomAnimation(world->loadedAnimations[animationIndex], animationStatus, 0);
    Attachable* animatedAttachable = dynamic_cast<Attachable*>(animatedObject);
    if (animatedAttachable != nullptr) {
        world->apiAccessor->refreshBroadphaseAabbs(animatedAttachable);
    }
    AnimationSequenceInterface* sequence = new AnimationSequenceInterface(animatedObject, this->pickedObject->getWorldObjectID(),
                                                                          world->loadedAnimations[animationIndex], animationIndex);
    sequence->setAppliedBeforeEdit(looped, startOnLoad, soundName);
    world->animationInProgress = sequence;
}

void Editor::startAnimationDefinition(AnimationSequenceInterface *sequence) {
    discardAnimationDefinition(true);
    world->animationInProgress = sequence;
}

//deleting puts the object back to where it started, an edited animation it was playing comes back only if reapply is set
void Editor::discardAnimationDefinition(bool reapply) {
    if (world->animationInProgress == nullptr) {
        return;
    }
    AnimationSequenceInterface* sequence = world->animationInProgress;
    world->animationInProgress = nullptr;
    Attachable* animatedAttachable = dynamic_cast<Attachable*>(sequence->getAnimatingObject());//null after finish or cancel
    uint32_t objectID = sequence->getAnimatingObjectID();
    bool reapplyEdited = reapply && sequence->isAppliedBeforeEdit();
    uint32_t editedIndex = sequence->getEditedAnimationIndex();
    bool looped = sequence->getReapplyLooped();
    bool startOnLoad = sequence->getReapplyStartOnLoad();
    std::string soundName = sequence->getReapplySound();
    delete sequence;
    if (animatedAttachable != nullptr) {
        world->apiAccessor->refreshBroadphaseAabbs(animatedAttachable);
    }
    if (reapplyEdited) {
        world->apiAccessor->addAnimationToObjectWithSound(objectID, editedIndex, looped, startOnLoad, soundName);
    }
}

//drawn outside the object window, picking something else must not hide it
void Editor::renderAnimationDefinitionWindow() {
    AnimationSequenceInterface* sequence = world->animationInProgress;
    if (sequence == nullptr) {
        return;
    }
    uint32_t editedIndex = sequence->getEditedAnimationIndex();
    bool nameTaken = false;
    if (editedIndex != AnimationSequenceInterface::NO_ANIMATION) {//new ones never checked names, kept that way
        std::string name = sequence->getAnimationName();
        for (size_t i = 0; i < world->loadedAnimations.size(); i++) {
            if (i != editedIndex && world->loadedAnimations[i].getName() == name) {
                nameTaken = true;
                break;
            }
        }
    }
    bool finished, savedAsNew, cancelled;
    Attachable* animatedAttachable = dynamic_cast<Attachable*>(sequence->getAnimatingObject());//null after finish or cancel
    ImGui::BeginDisabled(isPacking());
    bool objectMoved = sequence->addAnimationSequencerToEditor(nameTaken, finished, savedAsNew, cancelled);
    ImGui::EndDisabled();
    if (objectMoved && animatedAttachable != nullptr) {
        world->apiAccessor->refreshBroadphaseAabbs(animatedAttachable);//moved outside a tick, picking would miss it otherwise
    }
    if (cancelled) {
        discardAnimationDefinition(true);
        return;
    }
    if (!finished && !savedAsNew) {
        return;
    }
    uint32_t resultIndex;
    if (finished && editedIndex != AnimationSequenceInterface::NO_ANIMATION) {
        world->loadedAnimations[editedIndex] = sequence->buildAnimationFromCurrentItems();//everything playing it changes too
        resultIndex = editedIndex;
    } else {
        world->loadedAnimations.push_back(sequence->buildAnimationFromCurrentItems());
        resultIndex = world->loadedAnimations.size() - 1;
    }
    world->apiAccessor->addAnimationToObjectWithSound(sequence->getAnimatingObjectID(), resultIndex, sequence->getReapplyLooped(),
                                                      sequence->getReapplyStartOnLoad(), sequence->getReapplySound());
    discardAnimationDefinition(false);
}

void Editor::saveAnimationDefinitionPoseFor(uint32_t objectID) {
    if (world->animationInProgress != nullptr && world->animationInProgress->getAnimatingObjectID() == objectID) {
        world->animationInProgress->saveObjectToSelectedSection();
    }
}

//must run while the object is still alive, deleting the sequence puts it back to its original transform
void Editor::cancelAnimationDefinitionFor(uint32_t objectID) {
    if (world->animationInProgress != nullptr && world->animationInProgress->getAnimatingObjectID() == objectID) {
        discardAnimationDefinition(false);//it is going away, nothing to play on
    }
}

// This method is used to check if an object is attached to a model, model group or player. Those lists their childs, but others don't.
// That is intentional, because we don't actually allow in the editor others to be parents of attachment, but that is not what engine internals
// do, they can be parents internally.
bool Editor::isListedUnderParent(const Attachable *attachable) const {
    const Attachable* parent = attachable->getParentObject();
    return parent != nullptr && (dynamic_cast<const PhysicalRenderable*>(parent) != nullptr || parent == world->getStartingPlayer());
}

bool Editor::buildFilteredVisibleIDs(Attachable *attachable, const std::string& filterText,
                                     std::unordered_set<uint32_t>& visibleIDs) {
    GameObject* gameObject = dynamic_cast<GameObject*>(attachable);
    if (attachable == nullptr || gameObject == nullptr) {
        return false;
    }
    std::string lower = gameObject->getName();
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char character){ return std::tolower(character); });
    bool selfMatches = lower.find(filterText) != std::string::npos;

    bool childMatches = false;
    for (Attachable* child : attachable->getChildren()) {
        if (buildFilteredVisibleIDs(child, filterText, visibleIDs)) {
            childMatches = true;
        }
    }

    if (selfMatches || childMatches) {
        visibleIDs.insert(gameObject->getWorldObjectID());
        return true;
    }
    return false;
}

void Editor::buildCopyIDRemap(Attachable* source, bool recursive, std::unordered_map<uint32_t, uint32_t>& idRemap) {
    GameObject* sourceGameObject = dynamic_cast<GameObject*>(source);
    if (sourceGameObject == nullptr) {
        std::cerr << "Editor::buildCopyIDRemap: an Attachable that isn't a GameObject can't be copied, skipping." << std::endl;
        return;
    }
    idRemap[sourceGameObject->getWorldObjectID()] = world->getNextObjectID();
    if (recursive) {
        for (Attachable* child : source->getChildren()) {
            buildCopyIDRemap(child, true, idRemap);
        }
    }
}

Attachable* Editor::copyAttachableRecursive(Attachable* source, Attachable* newParent, bool recursive,
                                            const std::unordered_map<uint32_t, uint32_t>& idRemap) {
    GameObject* sourceGameObject = dynamic_cast<GameObject*>(source);
    if (sourceGameObject == nullptr) {
        return nullptr; // already warned by buildCopyIDRemap
    }
    uint32_t newObjectID = idRemap.at(sourceGameObject->getWorldObjectID());
    Attachable* newObj;
    if (sourceGameObject->getTypeID() == GameObject::ObjectTypes::MODEL) {
        //a model's copy takes its culling entry from this world, clone has no way to reach it
        newObj = new Model(*static_cast<Model*>(sourceGameObject), newObjectID, world->allocateCullingEntry());
    } else {
        newObj = source->clone(newObjectID, world->apiInstance, idRemap);
    }
    if (newObj == nullptr) {
        std::cerr << "Editor::copyAttachable: copying is not supported for object " << sourceGameObject->getWorldObjectID()
                   << " (" << sourceGameObject->getName() << "), skipping." << std::endl;
        world->unusedIDs.push(newObjectID);
        return nullptr;
    }

    // World registration is inherently type-specific — World stores each type in a different
    // container — this mirrors the exact call shape Editor already uses when creating each type
    // from scratch (see the "Add Object" panel handlers for Model/Light/Sound/CameraRig/Emitter,
    // and the trigger-add handler for TriggerObject).
    if (Model* newModel = dynamic_cast<Model*>(newObj)) {
        Model* sourceModel = dynamic_cast<Model*>(source);
        if (sourceModel->getAI() != nullptr) {
            uint32_t newAIID = world->getNextObjectID();
            ActorInterface* newActor = ActorInterface::createActor(sourceModel->getAI()->getName(), newAIID, world->apiInstance);
            if (newActor != nullptr) {
                std::vector<LimonTypes::GenericParameter> aiParameters = sourceModel->getAI()->getParameters();
                APISerializer::remapObjectReferenceParameters(aiParameters, idRemap);
                newActor->setParameters(aiParameters);
                newActor->setModel(newModel->getWorldObjectID());
                newModel->attachAI(newActor);
                world->addActor(newActor);
            } else {
                world->unusedIDs.push(newAIID);
            }
        }

        world->addModelToWorld(newModel);
        newModel->getRigidBody()->activate();

        if (world->onLoadAnimations.find(sourceModel) != world->onLoadAnimations.end() &&
                world->activeAnimations.find(sourceModel) != world->activeAnimations.end()) {
            world->apiAccessor->addAnimationToObject(newModel->getWorldObjectID(),
                                                     world->activeAnimations[sourceModel]->animationIndex, true, true);
        }
    } else if (Light* newLight = dynamic_cast<Light*>(newObj)) {
        if (!world->addLight(newLight)) {
            //copying the map's only directional light, World refuses a second one
            world->unusedIDs.push(newObjectID);
            delete newLight;
            return nullptr;
        }
    } else if (CameraRig* newRig = dynamic_cast<CameraRig*>(newObj)) {
        world->addCameraRig(std::unique_ptr<CameraRig>(newRig));
    } else if (Sound* newSound = dynamic_cast<Sound*>(newObj)) {
        world->addSound(newSound);
    } else if (Emitter* newEmitter = dynamic_cast<Emitter*>(newObj)) {
        world->emitters[newEmitter->getWorldObjectID()] = std::shared_ptr<Emitter>(newEmitter);
    } else if (GPUParticleEmitter* newGPUEmitter = dynamic_cast<GPUParticleEmitter*>(newObj)) {
        world->gpuParticleEmitters[newGPUEmitter->getWorldObjectID()] = std::shared_ptr<GPUParticleEmitter>(newGPUEmitter);
    } else if (TriggerObject* newTrigger = dynamic_cast<TriggerObject*>(newObj)) {
        world->triggers[newTrigger->getWorldObjectID()] = newTrigger;
        world->dynamicsWorld->addCollisionObject(newTrigger->getGhostObject(),
                                                 World::CollisionTypes::COLLIDE_TRIGGER_VOLUME | World::CollisionTypes::COLLIDE_EVERYTHING,
                                                 World::CollisionTypes::COLLIDE_PLAYER | World::CollisionTypes::COLLIDE_EVERYTHING);
    } else {
        std::cerr << "Editor::copyAttachable: object " << sourceGameObject->getName() << " has clone() but no registration path in the editor, it will leak." << std::endl;
    }

    if (newParent != nullptr) {
        //newObj currently sits at source's world position (from clone()); attachTo derives the local
        //offset from that, keeping the same world position under newParent.
        world->apiAccessor->attach(newObj, newParent, source->getParentBoneID(), true, true);
    }

    if (recursive) {
        for (Attachable* child : source->getChildren()) {
            copyAttachableRecursive(child, newObj, true, idRemap);
        }
    }

    return newObj;
}

Attachable* Editor::copyAttachable(Attachable* source, bool recursive) {
    std::unordered_map<uint32_t, uint32_t> idRemap;
    buildCopyIDRemap(source, recursive, idRemap);
    return copyAttachableRecursive(source, nullptr, recursive, idRemap);
}

void Editor::buildTreeFromAllGameObjects() {

    std::vector<uint32_t> parentageList;
    if(this->pickedObject != nullptr) {
        if(this->pickedObject->getTypeID() == GameObject::ObjectTypes::MODEL || this->pickedObject->getTypeID() == GameObject::ObjectTypes::MODEL_GROUP) {
            Attachable *selectedAttachable = dynamic_cast<Attachable *>(this->pickedObject);
            if(selectedAttachable != nullptr) {
                if (ImGui::Button("Find selected") || this->pickedObjectID != this->pickedObject->getWorldObjectID()) {//trigger find if selected object changes
                    while (selectedAttachable != nullptr) {
                        GameObject* gameObject = dynamic_cast<GameObject*>(selectedAttachable);
                        if(gameObject != nullptr) {
                            parentageList.push_back(gameObject->getWorldObjectID());
                        } else {
                            std::cerr << "Find non game object parentage while searching. This shouldn't have happened." << std::endl;
                            parentageList.clear();
                            break;
                        }
                        selectedAttachable = selectedAttachable->getParentObject();
                    }

                    std::reverse(std::begin(parentageList), std::end(parentageList));
                }
            }
        }
        this->pickedObjectID = this->pickedObject->getWorldObjectID();
    }

    ImGui::InputText("Filter##objectFilter", objectFilterBuffer, sizeof(objectFilterBuffer));
    std::string filterText = objectFilterBuffer;
    std::transform(filterText.begin(), filterText.end(), filterText.begin(), [](unsigned char character){ return std::tolower(character); });
    bool hasFilter = !filterText.empty();

    std::unordered_set<uint32_t> filteredVisibleIDs;
    if (hasFilter) {
        for (auto iterator = world->modelGroups.begin(); iterator != world->modelGroups.end(); ++iterator) {
            if (isListedUnderParent(iterator->second)) {
                continue;
            }
            buildFilteredVisibleIDs(iterator->second, filterText, filteredVisibleIDs);
        }
        for (auto iterator = world->objects.begin(); iterator != world->objects.end(); ++iterator) {
            if (isListedUnderParent(iterator->second)) {
                continue;
            }
            buildFilteredVisibleIDs(iterator->second, filterText, filteredVisibleIDs);
        }
        buildFilteredVisibleIDs(world->getStartingPlayer(), filterText, filteredVisibleIDs);
    }

    ImGui::BeginChild("Game Object Selector##treeMode", ImVec2(0, 200), true, ImGuiWindowFlags_HorizontalScrollbar);
    ImGuiTreeNodeFlags nodeFlags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick;
    ImGuiTreeNodeFlags leafFlags = nodeFlags | ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;//no recursion after this point

    if(!parentageList.empty()) {
        ImGui::SetNextItemOpen(true);
    }
    //objects
    if (ImGui::TreeNode("Objects##ObjectsTreeRoot")) {
        //ModelGroups
        for (auto iterator = world->modelGroups.begin(); iterator != world->modelGroups.end(); ++iterator) {
            if(isListedUnderParent(iterator->second)) {
                continue; //the parent will show this group
            }
            if(hasFilter) {
                GameObject* gameObject = dynamic_cast<GameObject*>(iterator->second);
                if(gameObject == nullptr || filteredVisibleIDs.count(gameObject->getWorldObjectID()) == 0) {
                    continue;
                }
            }
            createObjectTreeRecursive(iterator->second, this->pickedObjectID, nodeFlags, leafFlags, parentageList, filterText, filteredVisibleIDs);
        }
        //ModelGroups end

        //Objects recursive
        for (auto iterator = world->objects.begin(); iterator != world->objects.end(); ++iterator) {
            if(isListedUnderParent(iterator->second)) {
                continue; //the parent will show this group
            }
            if(iterator->second->hasChildren()) {
                if(hasFilter && filteredVisibleIDs.count(iterator->second->getWorldObjectID()) == 0) {
                    continue;
                }
                createObjectTreeRecursive(iterator->second, this->pickedObjectID, nodeFlags, leafFlags, parentageList, filterText, filteredVisibleIDs);
            } else {
                Model* currentObject = iterator->second;
                if(hasFilter && filteredVisibleIDs.count(currentObject->getWorldObjectID()) == 0) {
                    continue;
                }
                bool isSelected = currentObject->getWorldObjectID() == this->pickedObjectID;
                ImGui::TreeNodeEx(currentObject->getName().c_str(), leafFlags | (isSelected ? ImGuiTreeNodeFlags_Selected : 0));
                if(isSelected && !parentageList.empty()) {
                    ImGui::SetScrollHereY();
                }

                if (ImGui::IsItemClicked()) {
                    if(this->pickedObject != nullptr ) {
                        this->pickedObject->removeTag(HardCodedTags::PICKED_OBJECT);
                    }
                    this->pickedObject = currentObject;
                    this->pickedObject->addTag(HardCodedTags::PICKED_OBJECT);
                }
            }
        }
        ImGui::TreePop();
    }

    if(!parentageList.empty()) {
        ImGui::SetNextItemOpen(false);
    }
    //GUI elements
    if (ImGui::TreeNode("GUI Elements##guiElementsTreeRoot")) {
        for (auto iterator = world->guiLayers.begin(); iterator != world->guiLayers.end(); ++iterator) {
            std::vector<GameObject*> thisLayersElements = (*iterator)->getGuiElements();
            if (hasFilter) {
                bool layerHasMatch = false;
                for (GameObject* guiElement : thisLayersElements) {
                    std::string lower = guiElement->getName();
                    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char character){ return std::tolower(character); });
                    if (lower.find(filterText) != std::string::npos) {
                        layerHasMatch = true;
                        break;
                    }
                }
                if (!layerHasMatch) {
                    continue;
                }
            }
            if (ImGui::TreeNode((std::to_string((*iterator)->getLevel()) + "##guiLayerLevelTreeNode").c_str())) {
                for (auto guiElement = thisLayersElements.begin(); guiElement != thisLayersElements.end(); ++guiElement) {
                    if (hasFilter) {
                        std::string lower = (*guiElement)->getName();
                        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char character){ return std::tolower(character); });
                        if (lower.find(filterText) == std::string::npos) {
                            continue;
                        }
                    }
                    ImGui::TreeNodeEx((*guiElement)->getName().c_str(), leafFlags | (((*guiElement)->getWorldObjectID() == this->pickedObjectID) ? ImGuiTreeNodeFlags_Selected : 0));
                    if (ImGui::IsItemClicked()) {
                        if(this->pickedObject != nullptr ) {
                            this->pickedObject->removeTag(HardCodedTags::PICKED_OBJECT);
                        }
                        this->pickedObject = *guiElement;
                        this->pickedObject->addTag(HardCodedTags::PICKED_OBJECT);
                    }
                }
                ImGui::TreePop();
            }
        }
        ImGui::TreePop();
    }

    if(!parentageList.empty()) {
        ImGui::SetNextItemOpen(false);
    }
    //Lights
    if (ImGui::TreeNode("Lights##LightsTreeRoot")) {
        for (auto iterator = world->lights.begin(); iterator != world->lights.end(); ++iterator) {
            GameObject* currentObject = dynamic_cast<GameObject*>(*iterator);
            if(currentObject != nullptr) {
                if (hasFilter) {
                    std::string lower = currentObject->getName();
                    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char character){ return std::tolower(character); });
                    if (lower.find(filterText) == std::string::npos) {
                        continue;
                    }
                }
                ImGui::TreeNodeEx(currentObject->getName().c_str(), leafFlags | ((currentObject->getWorldObjectID() == this->pickedObjectID) ? ImGuiTreeNodeFlags_Selected : 0));
                if (ImGui::IsItemClicked()) {
                    if(this->pickedObject != nullptr ) {
                        this->pickedObject->removeTag(HardCodedTags::PICKED_OBJECT);
                    }
                    this->pickedObject = currentObject;
                    this->pickedObject->addTag(HardCodedTags::PICKED_OBJECT);
                }
            }
        }
        ImGui::TreePop();
    }

    if(!parentageList.empty()) {
        ImGui::SetNextItemOpen(false);
    }
    //Sounds
    if (ImGui::TreeNode("Sounds##SoundsTreeRoot")) {
        for(auto& kv : world->sounds) {
            Sound* currentSound = kv.second.get();
            if(currentSound->getParentObject() != nullptr) {
                continue; // shown under parent in the Objects tree
            }
            if (hasFilter) {
                std::string lower = currentSound->getName();
                std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char character){ return std::tolower(character); });
                if (lower.find(filterText) == std::string::npos) {
                    continue;
                }
            }
            bool isSelected = currentSound->getWorldObjectID() == this->pickedObjectID;
            ImGui::TreeNodeEx(currentSound->getName().c_str(), leafFlags | (isSelected ? ImGuiTreeNodeFlags_Selected : 0));
            if(ImGui::IsItemClicked()) {
                if(this->pickedObject != nullptr) {
                    this->pickedObject->removeTag(HardCodedTags::PICKED_OBJECT);
                }
                this->pickedObject = currentSound;
                this->pickedObject->addTag(HardCodedTags::PICKED_OBJECT);
            }
        }
        ImGui::TreePop();
    }

    if(!parentageList.empty()) {
        ImGui::SetNextItemOpen(false);
    }
    //Triggers
    if (ImGui::TreeNode("Trigger Volumes##TriggersTreeRoot")) {
        for (auto iterator = world->triggers.begin(); iterator != world->triggers.end(); ++iterator) {
            GameObject* currentObject = dynamic_cast<GameObject*>(iterator->second);
            if(currentObject != nullptr) {
                if (hasFilter) {
                    std::string lower = currentObject->getName();
                    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char character){ return std::tolower(character); });
                    if (lower.find(filterText) == std::string::npos) {
                        continue;
                    }
                }
                ImGui::TreeNodeEx(currentObject->getName().c_str(), leafFlags | ((currentObject->getWorldObjectID() == this->pickedObjectID) ? ImGuiTreeNodeFlags_Selected : 0));
                if (ImGui::IsItemClicked()) {
                    this->pickedObject = currentObject;
                }
            }
        }
        ImGui::TreePop();
    }

    if(!parentageList.empty()) {
        ImGui::SetNextItemOpen(false);
    }
    //Particles
    if (ImGui::TreeNode("Particle Emitters##ParticleEmittersTreeRoot")) {
        for (auto iterator = world->emitters.begin(); iterator != world->emitters.end(); ++iterator) {
            std::shared_ptr<GameObject> currentObject = std::dynamic_pointer_cast<GameObject>(iterator->second);
            if(currentObject != nullptr) {
                if (hasFilter) {
                    std::string lower = currentObject->getName();
                    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char character){ return std::tolower(character); });
                    if (lower.find(filterText) == std::string::npos) {
                        continue;
                    }
                }
                ImGui::TreeNodeEx(currentObject->getName().c_str(), leafFlags | ((currentObject->getWorldObjectID() == this->pickedObjectID) ? ImGuiTreeNodeFlags_Selected : 0));
                if (ImGui::IsItemClicked()) {
                    this->pickedObject = currentObject.get();//FIXME this is an unsafe use
                    this->pickedObjectID = this->pickedObject->getWorldObjectID();
                }
            }
        }
        ImGui::TreePop();
    }

    if(!parentageList.empty()) {
        ImGui::SetNextItemOpen(false);
    }
    //Cameras
    if (ImGui::TreeNode("Cameras##CamerasTreeRoot")) {
        for (const std::unique_ptr<CameraRig>& cameraRig : world->cameraRigs) {
            if (hasFilter) {
                std::string lower = cameraRig->getName();
                std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char character){ return std::tolower(character); });
                if (lower.find(filterText) == std::string::npos) {
                    continue;
                }
            }
            bool isActive = cameraRig.get() == world->activeCameraRig;
            if(isActive) {
                ImGui::BeginDisabled();
            }
            bool isSelected = !isActive && cameraRig->getWorldObjectID() == this->pickedObjectID;
            std::string label = cameraRig->getName() + (isActive ? " (active)" : "") + "##CamRig" + std::to_string(cameraRig->getWorldObjectID());
            ImGui::TreeNodeEx(label.c_str(), leafFlags | (isSelected ? ImGuiTreeNodeFlags_Selected : 0));
            if (ImGui::IsItemClicked()) {
                if(this->pickedObject != nullptr) {
                    this->pickedObject->removeTag(HardCodedTags::PICKED_OBJECT);
                }
                this->pickedObject = cameraRig.get();
                this->pickedObject->addTag(HardCodedTags::PICKED_OBJECT);
            }
            if(isActive) {
                ImGui::EndDisabled();
            }
        }
        ImGui::TreePop();
    }

    //player
    if(world->physicalPlayer == nullptr) {
        world->physicalPlayer = new PhysicalPlayer(world->options, world->cursor, world->startingPlayer.position, world->startingPlayer.orientation, 0);
    }
    Player* startingPlayerObject = world->getStartingPlayer();
    std::vector<uint32_t> playerChildParentage;
    if(!parentageList.empty()) {
        ImGui::SetNextItemOpen(parentageList[0] == startingPlayerObject->getWorldObjectID());
        playerChildParentage.assign(parentageList.begin() + 1, parentageList.end());
    }
    bool isOpen = ImGui::TreeNodeEx(startingPlayerObject->getName().c_str(), nodeFlags |
                                                               ((startingPlayerObject->getWorldObjectID() ==
                                                                 this->pickedObjectID) ? ImGuiTreeNodeFlags_Selected
                                                                                 : 0));
    if (ImGui::IsItemClicked()) {
        this->pickedObject = startingPlayerObject;
    }
    if(isOpen) {
        for(Attachable* child : startingPlayerObject->getChildren()) {
            GameObject* childObject = dynamic_cast<GameObject*>(child);
            if(childObject == nullptr || (hasFilter && filteredVisibleIDs.count(childObject->getWorldObjectID()) == 0)) {
                continue;
            }
            if(child->hasChildren()) {
                createObjectTreeRecursive(child, this->pickedObjectID, nodeFlags, leafFlags, playerChildParentage, filterText, filteredVisibleIDs);
            } else {
                bool isChildSelected = childObject->getWorldObjectID() == this->pickedObjectID;
                ImGui::TreeNodeEx((childObject->getName() + "##PlayerChild" + std::to_string(childObject->getWorldObjectID())).c_str(),
                                  leafFlags | (isChildSelected ? ImGuiTreeNodeFlags_Selected : 0));
                if(ImGui::IsItemClicked()) {
                    if(this->pickedObject != nullptr) {
                        this->pickedObject->removeTag(HardCodedTags::PICKED_OBJECT);
                    }
                    this->pickedObject = childObject;
                    this->pickedObject->addTag(HardCodedTags::PICKED_OBJECT);
                }
            }
        }
        if(world->activeCameraRig != nullptr) {
            bool rigSelected = world->activeCameraRig->getWorldObjectID() == this->pickedObjectID;
            std::string rigLabel = world->activeCameraRig->getName() + " (active)##PlayerCamRig" + std::to_string(world->activeCameraRig->getWorldObjectID());
            ImGui::TreeNodeEx(rigLabel.c_str(), leafFlags | (rigSelected ? ImGuiTreeNodeFlags_Selected : 0));
            if(ImGui::IsItemClicked()) {
                if(this->pickedObject != nullptr) {
                    this->pickedObject->removeTag(HardCodedTags::PICKED_OBJECT);
                }
                this->pickedObject = world->activeCameraRig;
                this->pickedObject->addTag(HardCodedTags::PICKED_OBJECT);
                this->pickedObjectID = this->pickedObject->getWorldObjectID();
            }
        } else {
            ImGui::TextDisabled("Default Camera");
        }
        ImGui::TreePop();
    }

    ImGui::EndChild();
}

void Editor::createObjectTreeRecursive(Attachable *attachable, uint32_t pickedObjectID,
                                      ImGuiTreeNodeFlags nodeFlags, ImGuiTreeNodeFlags leafFlags,
                                      std::vector<uint32_t> parentage,
                                      const std::string& filterText,
                                      const std::unordered_set<uint32_t>& filteredVisibleIDs) {
    GameObject* gameObjectOfSame = dynamic_cast<GameObject*>(attachable);
    if(attachable == nullptr || gameObjectOfSame == nullptr) {
        return;
    }
    bool hasFilter = !filterText.empty();
    if(hasFilter) {
        ImGui::SetNextItemOpen(true);
    } else if(!parentage.empty()) {
        if(gameObjectOfSame->getWorldObjectID() == parentage[0]) {
            ImGui::SetNextItemOpen(true);
        } else {
            ImGui::SetNextItemOpen(false);
        }
    }
    bool isSelected = gameObjectOfSame->getWorldObjectID() == pickedObjectID;
    bool isNodeOpen = ImGui::TreeNodeEx((gameObjectOfSame->getName() + "##ModelGroupsTreeElement" + std::to_string(gameObjectOfSame->getWorldObjectID())).c_str(),
           nodeFlags | ( isSelected ? ImGuiTreeNodeFlags_Selected: 0));
    if(isSelected && !parentage.empty()) {
        ImGui::SetScrollHereY();
    }
    if (ImGui::IsItemClicked()) {
        if(this->pickedObject != nullptr ) {
            this->pickedObject->removeTag(HardCodedTags::PICKED_OBJECT);
        }
        this->pickedObject = gameObjectOfSame;
        this->pickedObject->addTag(HardCodedTags::PICKED_OBJECT);
    }
    if(isNodeOpen){
       for (auto iterator = attachable->getChildren().begin(); iterator != attachable->getChildren().end(); ++iterator) {
           GameObject* currentObject = dynamic_cast<GameObject*>(*iterator);
           if(currentObject != nullptr) {
               if((*iterator)->hasChildren()) {
                   if(hasFilter && filteredVisibleIDs.count(currentObject->getWorldObjectID()) == 0) {
                       continue;
                   }
                   std::vector<uint32_t> childParentage = parentage;
                   if(!childParentage.empty()) {
                       childParentage.erase(childParentage.begin());
                   }
                   createObjectTreeRecursive(*iterator, pickedObjectID, nodeFlags,
                                             leafFlags, childParentage, filterText, filteredVisibleIDs);
               } else {
                   if(hasFilter && filteredVisibleIDs.count(currentObject->getWorldObjectID()) == 0) {
                       continue;
                   }
                   isSelected = currentObject->getWorldObjectID() == pickedObjectID;
                   ImGui::TreeNodeEx(currentObject->getName().c_str(), leafFlags |
                                                                       (isSelected ? ImGuiTreeNodeFlags_Selected
                                                                                         : 0));
                   if(isSelected && !parentage.empty()) {
                       ImGui::SetScrollHereY();
                   }
                   if (ImGui::IsItemClicked()) {
                       if(this->pickedObject != nullptr ) {
                           this->pickedObject->removeTag(HardCodedTags::PICKED_OBJECT);
                       }
                       this->pickedObject = currentObject;
                       this->pickedObject->addTag(HardCodedTags::PICKED_OBJECT);
                   }
               }
           }
       }
       ImGui::TreePop();
   }
}


void Editor::requestLodRegeneration(std::shared_ptr<ModelAsset> modelAsset, bool clearOverrides) {
    LodRegenerationRequest request;
    request.modelAsset = modelAsset;
    request.clearOverrides = clearOverrides;
    pendingLodRequests.push_back(request);
}

void Editor::requestLodTriangleTarget(std::shared_ptr<ModelAsset> modelAsset, size_t levelIndex, float targetRatio) {
    LodRegenerationRequest request;
    request.modelAsset = modelAsset;
    request.triangleTargetLevel = (int32_t) levelIndex;
    request.triangleTargetRatio = targetRatio;
    pendingLodRequests.push_back(request);
}

void Editor::requestLodStepSettings(std::shared_ptr<ModelAsset> modelAsset, size_t levelIndex, float presence,
                                    const LodPixels &limits) {
    LodRegenerationRequest request;
    request.modelAsset = modelAsset;
    request.stepSettingsLevel = (int32_t) levelIndex;
    request.stepPresence = presence;
    request.stepLimits = limits;
    pendingLodRequests.push_back(request);
}

void Editor::requestLodSwitchDistanceFactor(std::shared_ptr<ModelAsset> modelAsset, float factor) {
    LodRegenerationRequest request;
    request.modelAsset = modelAsset;
    request.switchDistanceFactor = factor;
    pendingLodRequests.push_back(request);
}

void Editor::requestAssetSave(std::shared_ptr<ModelAsset> modelAsset) {
    pendingAssetSaves.insert(modelAsset);
}

bool Editor::saveWorldFile(const std::string &worldName, bool allAssetsSaved) {
    for(auto animIt = world->loadedAnimations.begin(); animIt != world->loadedAnimations.end(); animIt++) {
        if(animIt->serializeAnimation("./Data/Animations/")) {
            world->options->getLogger()->log(Logger::log_Subsystem_LOAD_SAVE, Logger::log_level_INFO, "Animation saved");
        } else {
            world->options->getLogger()->log(Logger::log_Subsystem_LOAD_SAVE, Logger::log_level_ERROR, "Animation save failed");
        }
    }
    //before saving, set the connection state
    for (auto objectIt = world->disconnectedModels.begin(); objectIt != world->disconnectedModels.end(); ++objectIt) {
        world->apiAccessor->disconnectObjectFromPhysics(*objectIt);
    }

    bool worldSaved = WorldSaver::saveWorld(worldName, world);
    if (!worldSaved) {
        world->options->getLogger()->log(Logger::log_Subsystem_LOAD_SAVE, Logger::log_level_ERROR, "World save Failed");
    } else if (!allAssetsSaved) {
        world->options->getLogger()->log(Logger::log_Subsystem_LOAD_SAVE, Logger::log_level_ERROR, "World saved, but some of its assets failed, see above");
    } else {
        world->options->getLogger()->log(Logger::log_Subsystem_LOAD_SAVE, Logger::log_level_INFO, "World save successful");
    }
    //after save, set the states back
    for (auto objectIt = world->disconnectedModels.begin(); objectIt != world->disconnectedModels.end(); ++objectIt) {
        world->apiAccessor->reconnectObjectToPhysics(*objectIt);
    }
    return worldSaved && allAssetsSaved;
}

void Editor::startExport() {
    std::string refusalReason;
    activePackage = world->packagingCallbacks->start(exportPathBuffer, exportFromCurrentWorld ? world->name : std::string(), refusalReason);
    exportMessage = activePackage == nullptr ? refusalReason : "";
    showExportWindow = true;
}

void Editor::drawAabbText(const char *label, const glm::vec3 &aabbMin, const glm::vec3 &aabbMax) {
    if (aabbMin.x > aabbMax.x) {
        ImGui::Text("%s: empty", label);
        return;
    }
    const glm::vec3 aabbSize = aabbMax - aabbMin;
    ImGui::Text("%s min: %.2f, %.2f, %.2f", label, aabbMin.x, aabbMin.y, aabbMin.z);
    ImGui::Text("%s max: %.2f, %.2f, %.2f", label, aabbMax.x, aabbMax.y, aabbMax.z);
    ImGui::Text("%s size: %.2f, %.2f, %.2f", label, aabbSize.x, aabbSize.y, aabbSize.z);
}

void Editor::drawWorldStatistics() const {
    size_t animatedCount = 0;
    for (const std::pair<const uint32_t, Model *> &object : world->objects) {
        if (object.second->isAnimated()) {
            animatedCount++;
        }
    }
    ImGui::Text("Objects: %lu (%lu animated, %lu not animated)", (unsigned long) world->objects.size(), (unsigned long) animatedCount,
                (unsigned long) (world->objects.size() - animatedCount));
    ImGui::Text("Model groups: %lu", (unsigned long) world->modelGroups.size());
    ImGui::Text("Disconnected from physics: %lu", (unsigned long) world->disconnectedModels.size());

    size_t directionalCount = 0;
    size_t pointCount = 0;
    for (const Light *light : world->lights) {
        if (light->getLightType() == Light::LightTypes::DIRECTIONAL) {
            directionalCount++;
        } else if (light->getLightType() == Light::LightTypes::POINT) {
            pointCount++;
        }
    }
    ImGui::Text("Lights: %lu (%lu directional, %lu point)", (unsigned long) world->lights.size(), (unsigned long) directionalCount, (unsigned long) pointCount);
    ImGui::Text("Active lights: %lu of %ld", (unsigned long) world->activeLights.size(), world->maxLightsOption.getOrDefault(4));

    ImGui::Text("Triggers: %lu", (unsigned long) world->triggers.size());
    ImGui::Text("Actors: %lu", (unsigned long) world->actors.size());
    ImGui::Text("Sounds: %lu", (unsigned long) world->sounds.size());
    ImGui::Text("GUI elements: %lu in %lu layers", (unsigned long) world->guiElements.size(), (unsigned long) world->guiLayers.size());
    ImGui::Text("Particle emitters: %lu CPU, %lu GPU", (unsigned long) world->emitters.size(), (unsigned long) world->gpuParticleEmitters.size());
    ImGui::Text("Camera rigs: %lu", (unsigned long) world->cameraRigs.size());
    ImGui::Text("On load actions: %lu", (unsigned long) world->onLoadActions.size());
    ImGui::Text("Custom animations: %lu", (unsigned long) world->loadedAnimations.size());

    ImGui::Separator();
    drawAabbText("World AABB", world->worldAABBMin, world->worldAABBMax);

    ImGui::Separator();
    if (world->grid == nullptr) {
        ImGui::Text("AI walk grid: none");
        return;
    }
    ImGui::Text("AI walk grid nodes: %lu (%lu movable)", (unsigned long) world->grid->getNodeCount(), (unsigned long) world->grid->getMovableNodeCount());
    ImGui::Text("AI walk grid spacing: %.2f, step height: %.2f, floating height: %.2f",
                world->grid->getSpacing(), world->grid->getStepHeight(), world->grid->getFloatingHeight());
    drawAabbText("AI walk grid AABB", world->grid->getMin(), world->grid->getMax());
}

void Editor::drawExportWindow() {
    if (!showExportWindow) {
        return;
    }
    //a fixed width, auto resize alone collapses wrapped text to one column and follows every model name
    ImGui::SetNextWindowSizeConstraints(ImVec2(EXPORT_WINDOW_WIDTH, 0.0f), ImVec2(EXPORT_WINDOW_WIDTH, FLT_MAX));
    ImGui::Begin("Export Package", isPacking() ? nullptr : &showExportWindow, ImGuiWindowFlags_AlwaysAutoResize);
    if (isPacking()) {
        PackageBuilder::Progress progress = activePackage->getProgress();
        if (progress.step == PackageBuilder::Step::DONE) {
            exportProblems = activePackage->getProblems();
            exportSummary = activePackage->getSummary();
            bool succeeded = world->packagingCallbacks->finish();
            activePackage = nullptr;
            exportMessage = std::string(succeeded ? "Exported " : "Export failed, nothing was written to ") + exportPathBuffer;
        } else {
            ImGui::Text("%s", PackageBuilder::getStepName(progress.step));
            if (progress.step == PackageBuilder::Step::CONVERTING_MODELS) {
                std::string convertedText = std::to_string(progress.convertedModelCount) + " / " + std::to_string(progress.modelCount);
                float fraction = progress.modelCount == 0 ? 0.0f : static_cast<float>(progress.convertedModelCount) / static_cast<float>(progress.modelCount);
                ImGui::ProgressBar(fraction, ImVec2(-FLT_MIN, 0.0f), convertedText.c_str());
                ImGui::TextWrapped("%s", progress.currentModel.c_str());
            }
            ImGui::Text("Problems so far: %u", progress.problemCount);
            ImGui::Text("The editor is locked until the export finishes.");
        }
    }
    if (!isPacking()) {
        ImGui::TextWrapped("%s", exportMessage.c_str());
        for (const std::string &summaryLine : exportSummary) {
            ImGui::TextUnformatted(summaryLine.c_str());
        }
        if (!exportProblems.empty()) {
            ImGui::Text("Problems (%u)", static_cast<uint32_t>(exportProblems.size()));
            ImGui::BeginChild("ExportProblems", ImVec2(0.0f, 300.0f), true, ImGuiWindowFlags_HorizontalScrollbar);
            for (const std::string &problem : exportProblems) {
                ImGui::TextUnformatted(problem.c_str());
            }
            ImGui::EndChild();
        }
        std::string reportFile = std::string(exportPathBuffer) + ".report.txt";
        if (std::filesystem::exists(reportFile) && ImGui::Button("Open Report")) {
            SDL_OpenURL(("file:///" + std::filesystem::absolute(reportFile).generic_string()).c_str());
        }
    }
    ImGui::End();
}

void Editor::applyPendingCommands() {
    if (pendingCommands.empty()) {
        return;
    }
    std::vector<EditorCommand> commandsToApply;
    commandsToApply.swap(pendingCommands);//reseat can be queued while applying
    for (const EditorCommand &command : commandsToApply) {
        switch (command.kind) {
            case EditorCommand::Kind::REMOVE_MODEL:
                applyRemoveModel(command);
                break;
            case EditorCommand::Kind::ALTER_MESH_MATERIAL:
                if (alteredMaterialEdit.material != nullptr && alteredMaterialEdit.objectID == command.objectID &&
                    alteredMaterialEdit.meshIndex == command.meshIndex) {
                    break;//clicked twice before the tick, a second copy would be a copy of the first
                }
                beginAlteredMaterialEdit(world->findModelByID(command.objectID), command.meshIndex);
                break;
            case EditorCommand::Kind::REVERT_ALTERED_MATERIAL:
                applyRevertAlteredMaterial(command);
                break;
            case EditorCommand::Kind::RESET_MODEL_MATERIALS:
                resetModelMaterials(world->findModelByID(command.objectID));
                break;
            case EditorCommand::Kind::SWITCH_MESH_MATERIAL: {
                Model *model = world->findModelByID(command.objectID);
                if (model != nullptr) {
                    //this model now holds a reference of its own, released when the mesh is reseated again or the model dies
                    world->setModelMeshMaterial(model, command.meshIndex, command.material);
                    model->setDirtyForFrustum();
                }
            }
                break;
            case EditorCommand::Kind::RESEAT_WORLD_MESHES:
                reseatWorldMeshes(command.baseMaterial, command.material);
                break;
            case EditorCommand::Kind::FLIP_MODEL: {
                Model *model = world->findModelByID(command.objectID);
                if (model != nullptr) {
                    world->reloadModelWithFlip(model, command.flipAxes);
                    world->apiAccessor->refreshBroadphaseAabbs(model);//the shape changed while the body stayed in the world
                }
            }
                break;
        }
    }
}

void Editor::applyRemoveModel(const EditorCommand &command) {
    Model *model = world->findModelByID(command.objectID);
    if (model == nullptr) {
        return;
    }
    forgetRemovedModelTree(model);
    world->apiAccessor->removeObject(command.objectID);
}

void Editor::applyRevertAlteredMaterial(const EditorCommand &command) {
    if (alteredMaterialEdit.material == command.material) {
        revertAlteredMaterialEdit();
        return;
    }
    //the panel let go of the copy between the click and the tick, the mesh may still be on it
    Model *model = world->findModelByID(command.objectID);
    if (model != nullptr && command.meshIndex >= 0 && static_cast<size_t>(command.meshIndex) < model->getMeshMetaData().size() &&
        model->getMeshMetaData()[command.meshIndex]->material == command.material) {
        world->setModelMeshMaterial(model, command.meshIndex, command.sourceMaterial);
    }
}

//removeObject takes the model children along, the editor must not keep pointers to any of them
void Editor::forgetRemovedModelTree(Model *model) {
    cancelAnimationDefinitionFor(model->getWorldObjectID());
    //picked again between the click and the tick
    if (this->pickedObject != nullptr && this->pickedObject->getWorldObjectID() == model->getWorldObjectID()) {
        this->pickedObject = nullptr;
    }
    GameObject *objectToAttachAsGameObject = dynamic_cast<GameObject *>(this->objectToAttach);
    if (objectToAttachAsGameObject != nullptr && objectToAttachAsGameObject->getWorldObjectID() == model->getWorldObjectID()) {
        this->objectToAttach = nullptr;
    }
    for (Attachable *child : model->getChildren()) {
        Model *childModel = dynamic_cast<Model *>(child);
        if (childModel != nullptr) {
            forgetRemovedModelTree(childModel);
        }
    }
}

void Editor::applyDeferredAssetChanges() {
    //levels first: a save writes whatever the meshes hold, so anything queued for this frame has to be in
    //them before we write. Clicking the save button deactivates the triangle input, which commits a target in
    //this same frame, so the two really do arrive together
    std::set<std::shared_ptr<ModelAsset>> regeneratedAssets;
    for (size_t requestIndex = 0; requestIndex < pendingLodRequests.size(); ++requestIndex) {
        LodRegenerationRequest &request = pendingLodRequests[requestIndex];
        if (request.modelAsset == nullptr) {
            continue;
        }
        if (request.triangleTargetLevel >= 0) {
            request.modelAsset->getLodLadder().requestTriangleTarget((size_t) request.triangleTargetLevel,
                                                                     request.triangleTargetRatio);
            //the targets changed, so the cached meshes are for something else. Rebuild even if calibration is off
            request.modelAsset->regenerateLods(LodLadder::BuildMode::EDITOR_CHANGE);
        } else if (request.stepSettingsLevel >= 0) {
            request.modelAsset->getLodLadder().requestStepSettings((size_t) request.stepSettingsLevel,
                                                                   request.stepPresence, request.stepLimits);
            request.modelAsset->regenerateLods(LodLadder::BuildMode::EDITOR_CHANGE);
        } else if (request.switchDistanceFactor > 0.0f) {
            //the levels stay, only where they are used moves. Still marked regenerated, a static camera re-selects only dirty objects
            request.modelAsset->getLodLadder().requestSwitchDistanceFactor(request.switchDistanceFactor);
        } else if (request.clearOverrides) {
            request.modelAsset->getLodLadder().clearOverrides();
            request.modelAsset->regenerateLods(LodLadder::BuildMode::EDITOR_CHANGE);
        } else {
            //the Recalibrate button means measure it again, so the cache is ignored outright
            request.modelAsset->regenerateLods(LodLadder::BuildMode::FULL_RECALIBRATE);
        }
        regeneratedAssets.insert(request.modelAsset);
    }
    pendingLodRequests.clear();

    if (modelConversionRequested) {
        modelConversionRequested = false;
        //the bake it runs rewrites every mesh's occluder, which culling reads, so it waits for this point too
        std::set<std::vector<std::string>> convertedAssets;
        for (auto objectIt = world->objects.begin(); objectIt != world->objects.end(); ++objectIt) {
            objectIt->second->convertAssetToLimon(convertedAssets);
        }
    }
    bool worldSaveThisFrame = worldSaveRequested;
    worldSaveRequested = false;
    if (worldSaveThisFrame) {
        for (std::unordered_map<uint32_t, Model *>::iterator objectIt = world->objects.begin(); objectIt != world->objects.end(); ++objectIt) {
            if (objectIt->second->getModelAsset()->hasUnsavedChanges()) {
                pendingAssetSaves.insert(objectIt->second->getModelAsset());
            }
        }
    }
    bool allAssetsSaved = true;
    for (const std::shared_ptr<ModelAsset> &assetToSave : pendingAssetSaves) {
        if (!assetToSave->saveChanges()) {
            allAssetsSaved = false;
            world->options->getLogger()->log(Logger::log_Subsystem_LOAD_SAVE, Logger::log_level_ERROR,
                                             "Asset save failed: " + assetToSave->getAssetName());
        }
    }
    pendingAssetSaves.clear();
    if (worldSaveThisFrame) {
        bool worldSaved = saveWorldFile(pendingWorldSaveName, allAssetsSaved);
        if (exportRequested) {
            exportRequested = false;
            if (worldSaved) {
                startExport();
            } else {
                exportMessage = "Export stopped, the world or one of its models could not be saved. The log has why.";
            }
        }
    }

    //last, because a conversion above re-bakes every occluder level and culling reads those too
    if (!regeneratedAssets.empty()) {
        for (auto objectIt = world->objects.begin(); objectIt != world->objects.end(); ++objectIt) {
            if (regeneratedAssets.count(objectIt->second->getModelAsset()) == 0) {
                continue;
            }
            //same shape as the flip change path above: take the model out of every render list by id rather than
            //emptying the lists. Emptying them stranded static objects, because a camera that has not moved only
            //re-checks objects that have. Marking it dirty is what brings it back with the new levels
            objectIt->second->setDirtyForFrustum();
        }
    }
}
ImGuiImageWrapper* Editor::renderModelPreview(Model* model, int32_t forcedLodLevel, uint32_t width, uint32_t height, ModelPreviewPlayback &playback, std::shared_ptr<GraphicsProgram> graphicsProgram) {
    return previewRenderer->renderModelPreview(model, forcedLodLevel, width, height, playback, graphicsProgram);
}

LodComparisonImages Editor::renderLodComparison(Model* model, int32_t forcedLodLevel, uint32_t designSizePixels, std::shared_ptr<GraphicsProgram> graphicsProgram) {
    return previewRenderer->renderLodComparison(model, forcedLodLevel, designSizePixels, graphicsProgram);
}

void Editor::addGUITextControls() {
    /**
     * we need these set:
     * 1) font
     * 2) font size
     * 3) name
     *
     */

    static int fontSize = 32;

    std::set<std::pair<std::string, uint32_t>> loadedFonts = world->fontManager.getLoadedFonts();
    auto it = loadedFonts.begin();
    static std::string selectedFontName = it->first;
    if (ImGui::BeginCombo("Font to use", it->first.c_str())) {
        for (; it != loadedFonts.end(); it++) {//first element already set

            bool isThisFontSelected = it->first == selectedFontName;
            if (ImGui::Selectable(it->first.c_str(), isThisFontSelected)) {
                selectedFontName = it->first;
            }
            if (isThisFontSelected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }


    ImGui::DragInt("Font size", &fontSize, 1, 1, 128);
    static char GUITextName[32];
    ImGui::InputText("GUIText Name", GUITextName, sizeof(GUITextName), ImGuiInputTextFlags_CharsNoBlank);

    static size_t selectedLayerIndex = 0;
    if (world->guiLayers.size() == 0) {
        world->guiLayers.push_back(new GUILayer(world->graphicsWrapper, world->debugDrawer, 10));
    }
    if (ImGui::BeginCombo("Layer To add", std::to_string(selectedLayerIndex).c_str())) {
        for (size_t i = 0; i < world->guiLayers.size(); ++i) {
            bool isThisLayerSelected = selectedLayerIndex == i;
            if (ImGui::Selectable(std::to_string(i).c_str(), isThisLayerSelected)) {
                selectedLayerIndex = i;
            }
            if (isThisLayerSelected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    if (ImGui::Button("Add GUI Text")) {
        GUIText *guiText = new GUIText(world->graphicsWrapper, world->getNextObjectID(), GUITextName,
                                       world->fontManager.getFont(selectedFontName, fontSize), "New Text", glm::vec3(0, 0, 0));
        guiText->set2dWorldTransform(
                glm::vec2(world->options->getScreenWidth() / 2.0f, world->options->getScreenHeight() / 2.0f), 0.0f);
        world->guiElements[guiText->getWorldObjectID()] = guiText;
        world->guiLayers[selectedLayerIndex]->addGuiElement(guiText);
        if(this->pickedObject != nullptr ) {
            this->pickedObject->removeTag(HardCodedTags::PICKED_OBJECT);
        }
        this->pickedObject = guiText;
        this->pickedObject->addTag(HardCodedTags::PICKED_OBJECT);
    }
}

void Editor::addGUIImageControls() {
    /**
     * For a new GUI Image we need only name and filename
     */
    static const AssetTreeManager::AvailableAssetsNode* selectedAsset = nullptr;

    static char textureAssetFilter[32] = {0};
    ImGui::InputText("Filter Assets ##TextureAssetTreeFilter", textureAssetFilter, sizeof(textureAssetFilter), ImGuiInputTextFlags_CharsNoBlank);
    std::string textureAssetFilterStr = textureAssetFilter;
    std::transform(textureAssetFilterStr.begin(), textureAssetFilterStr.end(), textureAssetFilterStr.begin(), ::tolower);
    const AssetTreeManager::AvailableAssetsNode* filteredAssets = world->assetManager->getTree()->getAvailableAssetsTreeFiltered(AssetTreeManager::Asset_type_TEXTURE, textureAssetFilterStr);
    imgGuiHelper->buildTreeFromAssets(filteredAssets, AssetTreeManager::Asset_type_TEXTURE,
                                      "GUIImage",
                                      &selectedAsset, ImGuiHelper::PreviewMode::Preview);

    static size_t selectedLayerIndex = 0;
    if (world->guiLayers.size() == 0) {
        world->guiLayers.push_back(new GUILayer(world->graphicsWrapper, world->debugDrawer, 10));
    }
    static char GUIImageName[32];
    ImGui::InputText("GUI Image Name", GUIImageName, sizeof(GUIImageName), ImGuiInputTextFlags_CharsNoBlank);
    if (ImGui::BeginCombo("Layer To add", std::to_string(selectedLayerIndex).c_str())) {
        for (size_t i = 0; i < world->guiLayers.size(); ++i) {
            bool isThisLayerSelected = selectedLayerIndex == i;
            if (ImGui::Selectable(std::to_string(i).c_str(), isThisLayerSelected)) {
                selectedLayerIndex = i;
            }
            if (isThisLayerSelected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    if(selectedAsset == nullptr) {
        ImGui::Button("Add GUI Image");
        ImGui::SameLine();
        ImGuiHelper::ShowHelpMarker("No Asset Selected!");
    } else {
        if (ImGui::Button("Add GUI Image")) {
            GUIImage *guiImage = new GUIImage(world->getNextObjectID(), world->options, world->assetManager, std::string(GUIImageName),
                                              selectedAsset->fullPath);
            guiImage->set2dWorldTransform(
                    glm::vec2(world->options->getScreenWidth() / 2.0f, world->options->getScreenHeight() / 2.0f), 0.0f);
            world->guiElements[guiImage->getWorldObjectID()] = guiImage;
            world->guiLayers[selectedLayerIndex]->addGuiElement(guiImage);
            if(this->pickedObject != nullptr ) {
                this->pickedObject->removeTag(HardCodedTags::PICKED_OBJECT);
            }
            this->pickedObject = guiImage;
            this->pickedObject->addTag(HardCodedTags::PICKED_OBJECT);        }
    }
}

void Editor::addGUIButtonControls() {

    static char GUIButtonName[32];
    ImGui::InputText("GUI Button Name", GUIButtonName, sizeof(GUIButtonName), ImGuiInputTextFlags_CharsNoBlank);

    static const AssetTreeManager::AvailableAssetsNode* selectedAssetForGUIButton = nullptr;

    static char textureAssetFilter[32] = {0};
    ImGui::InputText("Filter Assets ##TextureButtonAssetTreeFilter", textureAssetFilter, sizeof(textureAssetFilter), ImGuiInputTextFlags_CharsNoBlank);
    std::string textureAssetFilterStr = textureAssetFilter;
    std::transform(textureAssetFilterStr.begin(), textureAssetFilterStr.end(), textureAssetFilterStr.begin(), ::tolower);
    const AssetTreeManager::AvailableAssetsNode* filteredAssets = world->assetManager->getTree()->getAvailableAssetsTreeFiltered(AssetTreeManager::Asset_type_TEXTURE, textureAssetFilterStr);
    imgGuiHelper->buildTreeFromAssets(filteredAssets, AssetTreeManager::Asset_type_TEXTURE,
                                      "GUIButton",
                                      &selectedAssetForGUIButton, ImGuiHelper::PreviewMode::Preview);

    static char GUIButtonNormalFileName[256] = {0};
    ImGui::InputText("Normal image", GUIButtonNormalFileName, sizeof(GUIButtonNormalFileName));
    ImGui::SameLine();
    if(selectedAssetForGUIButton != nullptr) {
        if(ImGui::Button("Set##GuiButN")) {
            strncpy(GUIButtonNormalFileName, selectedAssetForGUIButton->fullPath.c_str(), sizeof(GUIButtonNormalFileName)-1);
        }
    } else {
        ImGui::Button("Set##GuiButN");
        ImGui::SameLine();
        ImGuiHelper::ShowHelpMarker("No asset selected");
    }

    static char GUIButtonOnHoverFileName[256] = {0};
    ImGui::InputText("On hover image", GUIButtonOnHoverFileName, sizeof(GUIButtonOnHoverFileName));
    ImGui::SameLine();
    if(selectedAssetForGUIButton != nullptr) {
        if(ImGui::Button("Set##GuiButH")) {
            strncpy(GUIButtonOnHoverFileName, selectedAssetForGUIButton->fullPath.c_str(), sizeof(GUIButtonOnHoverFileName)-1);
        }
    } else {
        ImGui::Button("Set##GuiButN");
        ImGui::SameLine();
        ImGuiHelper::ShowHelpMarker("No asset selected");
    }

    static char GUIButtonOnClickFileName[256] = {0};
    ImGui::InputText("On click image", GUIButtonOnClickFileName, sizeof(GUIButtonOnClickFileName));
    ImGui::SameLine();
    if(selectedAssetForGUIButton != nullptr) {
        if(ImGui::Button("Set##GuiButC")) {
            strncpy(GUIButtonOnClickFileName, selectedAssetForGUIButton->fullPath.c_str(), sizeof(GUIButtonOnClickFileName)-1);
        }
    } else {
        ImGui::Button("Set##GuiButN");
        ImGui::SameLine();
        ImGuiHelper::ShowHelpMarker("No asset selected");
    }

    static char GUIButtonDisabledFileName[256] = {0};
    ImGui::InputText("Disabled image", GUIButtonDisabledFileName, sizeof(GUIButtonDisabledFileName));
    ImGui::SameLine();
    if(selectedAssetForGUIButton != nullptr) {
        if(ImGui::Button("Set##GuiButD")) {
            strncpy(GUIButtonDisabledFileName, selectedAssetForGUIButton->fullPath.c_str(), sizeof(GUIButtonDisabledFileName)-1);
        }
    } else {
        ImGui::Button("Set##GuiButN");
        ImGui::SameLine();
        ImGuiHelper::ShowHelpMarker("No asset selected");
    }

    static size_t selectedLayerIndex = 0;
    if (world->guiLayers.size() == 0) {
        world->guiLayers.push_back(new GUILayer(world->graphicsWrapper, world->debugDrawer, 10));
    }
    if (ImGui::BeginCombo("Layer To add", std::to_string(selectedLayerIndex).c_str())) {
        for (size_t i = 0; i < world->guiLayers.size(); ++i) {
            bool isThisLayerSelected = selectedLayerIndex == i;
            if (ImGui::Selectable(std::to_string(i).c_str(), isThisLayerSelected)) {
                selectedLayerIndex = i;
            }
            if (isThisLayerSelected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    if(strlen(GUIButtonNormalFileName) == 0) {
        ImGui::Button("Add GUI Button");
        ImGui::SameLine();
        ImGuiHelper::ShowHelpMarker("Normal image must be set");
    } else {
        if (ImGui::Button("Add GUI Button")) {
            std::vector<std::string> fileNames;

            fileNames.push_back(std::string(GUIButtonNormalFileName));
            if (strlen(GUIButtonOnHoverFileName) > 0) {
                fileNames.push_back(std::string(GUIButtonOnHoverFileName));
                if (strlen(GUIButtonOnClickFileName) > 0) {
                    fileNames.push_back(std::string(GUIButtonOnClickFileName));
                    if (strlen(GUIButtonDisabledFileName) > 0) {
                        fileNames.push_back(std::string(GUIButtonDisabledFileName));
                    }
                }
            }
            std::string name;
            if(strlen(GUIButtonName) != 0) {
                name = GUIButtonName;
            } else {
                name = "GuiButton";
            }

            GUIButton *guiButton = new GUIButton(world->getNextObjectID(), world->assetManager, world->apiInstance,
                                                 name,
                                                 fileNames);
            guiButton->set2dWorldTransform(
                    glm::vec2(world->options->getScreenWidth() / 2.0f, world->options->getScreenHeight() / 2.0f), 0.0f);
            world->guiElements[guiButton->getWorldObjectID()] = guiButton;
            world->guiLayers[selectedLayerIndex]->addGuiElement(guiButton);

            if(this->pickedObject != nullptr ) {
                this->pickedObject->removeTag(HardCodedTags::PICKED_OBJECT);
            }
            this->pickedObject = guiButton;
            this->pickedObject->addTag(HardCodedTags::PICKED_OBJECT);
        }
    }
}

void Editor::addGUIAnimationControls() {

    /**
     * For a new GUI Image we need only name and filename
     */

    static char GUIAnimationName[32];
    ImGui::InputText("GUI Animation Name", GUIAnimationName, sizeof(GUIAnimationName), ImGuiInputTextFlags_CharsNoBlank);

    static int32_t newAnimationFrameSpeed = TICK_PER_SECOND;
    ImGui::DragInt("FrameSpeed", &newAnimationFrameSpeed, 1.0f, TICK_PER_SECOND);

    static bool isLooped = false;
    ImGui::Checkbox("Is Animation Looped", &isLooped);

    static const AssetTreeManager::AvailableAssetsNode* selectedAsset = nullptr;

    static char textureAnimationAssetFilter[32] = {0};
    ImGui::InputText("Filter Assets ##TextureAnimationAssetTreeFilter", textureAnimationAssetFilter, sizeof(textureAnimationAssetFilter), ImGuiInputTextFlags_CharsNoBlank);
    std::string textureAssetFilterStr = textureAnimationAssetFilter;
    std::transform(textureAssetFilterStr.begin(), textureAssetFilterStr.end(), textureAssetFilterStr.begin(), ::tolower);
    const AssetTreeManager::AvailableAssetsNode* filteredAssets = world->assetManager->getTree()->getAvailableAssetsTreeFiltered(AssetTreeManager::Asset_type_TEXTURE, textureAssetFilterStr);

    imgGuiHelper->buildTreeFromAssets(filteredAssets,
                                      AssetTreeManager::AssetTypes::Asset_type_TEXTURE, "GUIAnimation",
                                      &selectedAsset, ImGuiHelper::PreviewMode::Preview);

    static size_t selectedLayerIndex = 0;
    if (world->guiLayers.size() == 0) {
        world->guiLayers.push_back(new GUILayer(world->graphicsWrapper, world->debugDrawer, 10));
    }
    if (ImGui::BeginCombo("Layer To add", std::to_string(selectedLayerIndex).c_str())) {
        for (size_t i = 0; i < world->guiLayers.size(); ++i) {
            bool isThisLayerSelected = selectedLayerIndex == i;
            if (ImGui::Selectable(std::to_string(i).c_str(), isThisLayerSelected)) {
                selectedLayerIndex = i;
            }
            if (isThisLayerSelected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
     }
     if(selectedAsset == nullptr) {
         ImGui::Button("Add GUI Animation");
         ImGui::SameLine();
         ImGuiHelper::ShowHelpMarker("No Asset Selected");
     } else {

         if (ImGui::Button("Add GUI Animation")) {

             std::vector<std::string> fileNames;
             fileNames.push_back(selectedAsset->fullPath);

             GUIAnimation *guiAnimation = new GUIAnimation(world->getNextObjectID(), world->assetManager,
                                                          std::string(GUIAnimationName),
                                                          fileNames, world->gameTime, newAnimationFrameSpeed, isLooped);
             guiAnimation->set2dWorldTransform(glm::vec2(world->options->getScreenWidth() / 2.0f, world->options->getScreenHeight() / 2.0f), 0.0f);
             world->guiElements[guiAnimation->getWorldObjectID()] = guiAnimation;
             world->guiLayers[selectedLayerIndex]->addGuiElement(guiAnimation);
             if(this->pickedObject != nullptr ) {
                 this->pickedObject->removeTag(HardCodedTags::PICKED_OBJECT);
             }
             this->pickedObject = guiAnimation;
             this->pickedObject->addTag(HardCodedTags::PICKED_OBJECT);
         }
     }
}

void Editor::addGUILayerControls() {
    static  int32_t levelSlider = 0;
    ImGui::DragInt("Layer level", &levelSlider, 1, 1, 128);
    if (ImGui::Button("Add GUI Layer")) {
        world->guiLayers.push_back(new GUILayer(world->graphicsWrapper, world->debugDrawer, (uint32_t)levelSlider));
    }
}

void Editor::addParticleEmitterEditor(const glm::vec3 &newObjectPosition) {
    /**
     * For a new GUI Image we need only name and filename
     */
    static const AssetTreeManager::AvailableAssetsNode* selectedAsset = nullptr;

    static char textureAssetFilter[32] = {0};
    ImGui::InputText("Filter Assets ##TextureAssetTreeEmitterFilter", textureAssetFilter, sizeof(textureAssetFilter), ImGuiInputTextFlags_CharsNoBlank);
    std::string textureAssetFilterStr = textureAssetFilter;
    std::transform(textureAssetFilterStr.begin(), textureAssetFilterStr.end(), textureAssetFilterStr.begin(), ::tolower);
    const AssetTreeManager::AvailableAssetsNode* filteredAssets = world->assetManager->getTree()->getAvailableAssetsTreeFiltered(AssetTreeManager::Asset_type_TEXTURE, textureAssetFilterStr);
    imgGuiHelper->buildTreeFromAssets(filteredAssets, AssetTreeManager::Asset_type_TEXTURE,
                                      "ParticleEmitter",
                                      &selectedAsset, ImGuiHelper::PreviewMode::Preview);
    static char particleEmitterName[32] = {0};
    ImGui::InputText("Particle Emitter Name", particleEmitterName, sizeof(particleEmitterName), ImGuiInputTextFlags_CharsNoBlank);
    //defaults matched to Model/Light/Sound/TriggerObject: spawn at newObjectPosition, reposition afterward via the gizmo.
    static float startSphereR = 1.0f;
    ImGui::DragFloat("Particle Emitter radius", &startSphereR, 0.1f, 0.0f, FLT_MAX);
    static int maxCount = 100;
    ImGui::DragInt("Maximum particle count", &maxCount, 1, 1, INT_MAX);
    static int lifeTime = 2000;
    ImGui::DragInt("Particle life time", &lifeTime, 10, 1, INT_MAX);
    static glm::vec2 size = glm::vec2(1.0f, 1.0f);
    ImGui::DragFloat2("Particle size", glm::value_ptr(size), 0.01f, 0.01f, FLT_MAX);

    if(selectedAsset == nullptr) {
        ImGui::Button("Add Particle Emitter");
        ImGui::SameLine();
        ImGuiHelper::ShowHelpMarker("No Asset Selected!");
    } else if(strlen(particleEmitterName) == 0) {
        ImGui::Button("Add Particle Emitter");
        ImGui::SameLine();
        ImGuiHelper::ShowHelpMarker("No Name Set!");
    } else {
        if (ImGui::Button("Add Particle Emitter")) {
            std::shared_ptr<Emitter> newEmitter = std::make_shared<Emitter>(world->getNextObjectID(), particleEmitterName, world->assetManager, selectedAsset->fullPath,
                                                                            newObjectPosition, glm::vec3(startSphereR, startSphereR, startSphereR), size, maxCount,
                                                                            lifeTime);
            world->emitters[newEmitter->getWorldObjectID()] = (newEmitter);
        }
    }
}

void Editor::addSkyBoxControls() {
    //first, build a tree for showing directories with textures in them.
    static const AssetTreeManager::AvailableAssetsNode* selectedSkyBoxAsset = nullptr;
    static const AssetTreeManager::AvailableAssetsNode* selectedAssetDirectory = nullptr;

    if(selectedAssetDirectory == nullptr) {
        static char skyBoxAssetFilter[32] = {0};
        ImGui::InputText("Filter Assets ##SkyBoxAssetTreeFilter", skyBoxAssetFilter, sizeof(skyBoxAssetFilter), ImGuiInputTextFlags_CharsNoBlank);
        std::string skyBoxAssetFilterStr = skyBoxAssetFilter;
        std::transform(skyBoxAssetFilterStr.begin(), skyBoxAssetFilterStr.end(), skyBoxAssetFilterStr.begin(),::tolower);
        const AssetTreeManager::AvailableAssetsNode *filteredAssets = world->assetManager->getTree()->getAvailableAssetsTreeFiltered(AssetTreeManager::Asset_type_TEXTURE, skyBoxAssetFilterStr);

        imgGuiHelper->buildTreeFromAssets(filteredAssets, AssetTreeManager::Asset_type_DIRECTORY, "SkyBox", &selectedSkyBoxAsset);

        if(ImGui::Button("Set Directory##SkyBox")) {
            selectedAssetDirectory = selectedSkyBoxAsset;
        }
    } else {
        imgGuiHelper->buildTreeFromAssets(selectedAssetDirectory, AssetTreeManager::Asset_type_TEXTURE, "SkyBox", &selectedSkyBoxAsset, ImGuiHelper::PreviewMode::Preview);
        if(ImGui::Button("Reset Directory##SkyBox")) {
            selectedAssetDirectory = nullptr;
            selectedSkyBoxAsset = nullptr;
        }

        static char skyBoxRightFileName[256] = {0};
        ImGui::InputText("Right image", skyBoxRightFileName, sizeof(skyBoxRightFileName));
        ImGui::SameLine();
        if(selectedSkyBoxAsset != nullptr) {
            if(ImGui::Button("Set##skyBoxRight")) {
                strncpy(skyBoxRightFileName, selectedSkyBoxAsset->name.c_str(), sizeof(skyBoxRightFileName)-1);
            }
        } else {
            ImGui::Button("Set##skyBoxRight");
            ImGui::SameLine();
            ImGuiHelper::ShowHelpMarker("No asset selected");
        }

        static char skyBoxLeftFileName[256] = {0};
        ImGui::InputText("Left image", skyBoxLeftFileName, sizeof(skyBoxLeftFileName));
        ImGui::SameLine();
        if(selectedSkyBoxAsset != nullptr) {
            if(ImGui::Button("Set##skyBoxLeft")) {
                strncpy(skyBoxLeftFileName, selectedSkyBoxAsset->name.c_str(), sizeof(skyBoxLeftFileName)-1);
            }
        } else {
            ImGui::Button("Set##skyBoxLeft");
            ImGui::SameLine();
            ImGuiHelper::ShowHelpMarker("No asset selected");
        }

        static char skyBoxTopFileName[256] = {0};
        ImGui::InputText("Top image", skyBoxTopFileName, sizeof(skyBoxTopFileName));
        ImGui::SameLine();
        if(selectedSkyBoxAsset != nullptr) {
            if(ImGui::Button("Set##skyBoxTop")) {
                strncpy(skyBoxTopFileName, selectedSkyBoxAsset->name.c_str(), sizeof(skyBoxTopFileName)-1);
            }
        } else {
            ImGui::Button("Set##skyBoxTop");
            ImGui::SameLine();
            ImGuiHelper::ShowHelpMarker("No asset selected");
        }

        static char skyBoxBottomFileName[256] = {0};
        ImGui::InputText("Bottom image", skyBoxBottomFileName, sizeof(skyBoxBottomFileName));
        ImGui::SameLine();
        if(selectedSkyBoxAsset != nullptr) {
            if(ImGui::Button("Set##skyBoxBottom")) {
                strncpy(skyBoxBottomFileName, selectedSkyBoxAsset->name.c_str(), sizeof(skyBoxBottomFileName)-1);
            }
        } else {
            ImGui::Button("Set##skyBoxBottom");
            ImGui::SameLine();
            ImGuiHelper::ShowHelpMarker("No asset selected");
        }

        static char skyBoxFrontFileName[256] = {0};
        ImGui::InputText("Front image", skyBoxFrontFileName, sizeof(skyBoxFrontFileName));
        ImGui::SameLine();
        if(selectedSkyBoxAsset != nullptr) {
            if(ImGui::Button("Set##skyBoxFront")) {
                strncpy(skyBoxFrontFileName, selectedSkyBoxAsset->name.c_str(), sizeof(skyBoxFrontFileName)-1);
            }
        } else {
            ImGui::Button("Set##skyBoxFront");
            ImGui::SameLine();
            ImGuiHelper::ShowHelpMarker("No asset selected");
        }

        static char skyBoxBackFileName[256] = {0};
        ImGui::InputText("Back image", skyBoxBackFileName, sizeof(skyBoxBackFileName));
        ImGui::SameLine();
        if(selectedSkyBoxAsset != nullptr) {
            if(ImGui::Button("Set##skyBoxBack")) {
                strncpy(skyBoxBackFileName, selectedSkyBoxAsset->name.c_str(), sizeof(skyBoxBackFileName)-1);
            }
        } else {
            ImGui::Button("Set##skyBoxBack");
            ImGui::SameLine();
            ImGuiHelper::ShowHelpMarker("No asset selected");
        }

        if(strlen(skyBoxRightFileName) != 0 &&
                strlen(skyBoxLeftFileName) != 0 &&
                strlen(skyBoxTopFileName) != 0 &&
                strlen(skyBoxBottomFileName) != 0 &&
                strlen(skyBoxFrontFileName) != 0 &&
                strlen(skyBoxBackFileName) != 0   ) {
            if(ImGui::Button("Change Sky Box")) {
                SkyBox* newSkyBox = new SkyBox(world->getNextObjectID(), world->assetManager, selectedAssetDirectory->fullPath, skyBoxRightFileName, skyBoxLeftFileName, skyBoxTopFileName, skyBoxBottomFileName, skyBoxBackFileName, skyBoxFrontFileName);
                delete world->sky;
                world->sky = newSkyBox;
            }
        } else {
            ImGui::Button("Change Sky Box");
            ImGui::SameLine();
            ImGuiHelper::ShowHelpMarker("Some Elements are empty");
        }


    }


}

void Editor::drawNodeEditor() {
    if(this->nodeGraph == nullptr) {
        this->createNodeGraph();
    }

    ImGui::SetNextWindowSize(ImVec2(700, 600), ImGuiCond_FirstUseEver);

    if (!ImGui::Begin("Render Pipeline Editor", &this->showNodeGraph)) {
        ImGui::End();
        return;
    }
    ImGui::BeginDisabled(isPacking());

    //shown while the fallback is what renders: Keep or the API replacing it hides this, Revert brings it back
    if (!this->fallbackPipeline.expired() && this->fallbackPipeline.lock() == world->renderPipeline) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.3f, 0.3f, 1.0f));
        ImGui::TextUnformatted("No render pipeline could be used, only the editor is rendered. Save a graph that builds and activate it.");
        for (const std::string &reason : this->fallbackReasons) {
            ImGui::TextUnformatted(reason.c_str());
        }
        ImGui::PopStyleColor();
    }
    this->nodeGraph->display();
    if (ImGui::IsKeyPressed(ImGuiKey_Delete) && !ImGui::GetIO().WantTextInput) {
        this->nodeGraph->deleteSelectedNode();
    }
    static long handleId = 0;
    if (handleId != 0) {
        ImGui::OpenPopup("Keep pipeline active");
    }
    if (ImGui::BeginPopupModal("Keep pipeline active", NULL, ImGuiWindowFlags_AlwaysAutoResize))
    {
        if(handleId == 0) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::Text("Do you want to keep the pipeline active?\n\nIt will revert automatically in 10 seconds.");
        ImGui::Separator();

        if (ImGui::Button("Keep", ImVec2(120, 0))) {
            world->apiAccessor->cancelTimedEventAPI(handleId);
            handleId = 0;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SetItemDefaultFocus();
        ImGui::SameLine();
        if (ImGui::Button("Revert", ImVec2(120, 0))) {
            world->apiAccessor->cancelTimedEventAPI(handleId);
            world->activateRenderPipeline(world->renderPipelineBackup);
            world->renderPipelineBackup = nullptr;
            handleId = 0;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if(this->pipelineExtension->isPipelineBuilt()) {
        if (ImGui::Button("Activate")) {
            std::shared_ptr<GraphicsPipeline> builtRenderPipeline = this->pipelineExtension->handOverBuiltPipeline();
            for(auto& stage:builtRenderPipeline->getStages()) {
                for(auto& method:stage.renderMethods) {
                    if(!method.getInitialized()) {
                        method.initialize();
                    }
                }
            }
            std::vector<LimonTypes::GenericParameter> empty;
            handleId = world->apiAccessor->addTimedEventAPI(10000, true,
                                        [&](const std::vector<LimonTypes::GenericParameter> &) {
                                            world->activateRenderPipeline(world->renderPipelineBackup);
                                            world->renderPipelineBackup = nullptr;
                                            handleId = 0;
                                        },
                                        empty);
            world->renderPipelineBackup = world->renderPipeline;
            world->activateRenderPipeline(builtRenderPipeline);
        }
    }

    //the file name field next to Save in the detail pane is what Load reads
    if(ImGui::Button("Load")) {
        this->loadNodeGraphFile(this->pipelineExtension->getFileName());
    }
    ImGui::SameLine();
    if(ImGui::Button("Cancel")){
        this->showNodeGraph = false;
    }
    ImGui::EndDisabled();
    ImGui::End();
}

static NodeGraph* deserializeNodeGraphOfRenderPipeline(const std::string &fileName,
                                                       const std::unordered_map<std::string, std::function<EditorExtension*()>> &possibleEditorExtensions,
                                                       const std::unordered_map<std::string, std::function<NodeExtension*(const NodeType*)>> &possibleNodeExtensions) {
    tinyxml2::XMLDocument document;
    tinyxml2::XMLError loadResult = LimonFileSystem::loadXML(fileName, document);
    if (loadResult != tinyxml2::XML_SUCCESS) {
        std::cerr << "Error loading render pipeline file " << fileName << ": " << tinyxml2::XMLDocument::ErrorIDToName(loadResult) << std::endl;
        return nullptr;
    }
    tinyxml2::XMLElement* renderPipelineElement = document.FirstChildElement("RenderPipeline");
    tinyxml2::XMLElement* nodeGraphElement = renderPipelineElement == nullptr ? nullptr : renderPipelineElement->FirstChildElement("NodeGraph");
    if (nodeGraphElement == nullptr) {
        std::cerr << fileName << " has no node graph in a RenderPipeline root." << std::endl;
        return nullptr;
    }
    return NodeGraph::deserialize(fileName, nodeGraphElement, possibleEditorExtensions, possibleNodeExtensions);
}

std::vector<NodeType*> Editor::buildAvailableNodeTypes() {
    std::vector<NodeType*> nodeTypeVector;

    //start with predefined types

    NodeType* screen = new NodeType{"Screen", false, "", nullptr,{}, {}, true, {}};
    screen->inputConnections.push_back(ConnectionDesc{"Color", "Texture"});
    screen->inputConnections.push_back(ConnectionDesc{"Depth", "Texture"});
    nodeTypeVector.push_back(screen);

    NodeType* iterate = new NodeType{"Iterate", false, "IterationExtension", [](const NodeType* nodeType[[gnu::unused]]) -> NodeExtension* {return new IterationExtension();},
                      {{"Input", "Texture"},},
                       {{"Output", "Texture"},},false, {}};
    nodeTypeVector.push_back(iterate);

    std::vector<std::shared_ptr<GraphicsProgram>> programs = world->getAllAvailablePrograms();

    for(auto program:programs) {
        std::string programName = program->getProgramName();
        size_t startof, endof;
        endof=programName.find_last_of("/\\");
        startof = programName.substr(0,endof).find_last_of("/\\") +1;
        std::string nodeName = programName.substr(startof, endof - startof);
        NodeType* type = new NodeType{nodeName.c_str(), false, "PipelineStageExtension", nullptr, {}, {}, true, {}};

        auto uniformMap = program->getUniformMap();
        for(auto uniform:uniformMap) {

            if (uniform.first.rfind("pre_", 0) != 0) {
                continue;
            }

            if (!(uniform.second->type == Uniform::VariableTypes::CUBEMAP ||
                  uniform.second->type == Uniform::VariableTypes::CUBEMAP_ARRAY ||
                  uniform.second->type == Uniform::VariableTypes::TEXTURE_2D ||
                  uniform.second->type == Uniform::VariableTypes::TEXTURE_2D_ARRAY)) {//if not texture
                continue;
            }

            ConnectionDesc desc;
            desc.name = uniform.first;
            switch (uniform.second->type) {
                case Uniform::VariableTypes::CUBEMAP           : desc.type = "Cubemap"; break;
                case Uniform::VariableTypes::CUBEMAP_ARRAY     : desc.type = "Cubemap array"; break;
                case Uniform::VariableTypes::TEXTURE_2D        : desc.type = "Texture"; break;
                case Uniform::VariableTypes::TEXTURE_2D_ARRAY  : desc.type = "Texture array"; break;
                case Uniform::VariableTypes::BOOL              : desc.type = "Boolean"; break;
                case Uniform::VariableTypes::INT               : desc.type = "Integer"; break;
                case Uniform::VariableTypes::FLOAT             : desc.type = "Float"; break;
                case Uniform::VariableTypes::FLOAT_VEC2        : desc.type = "Vector2"; break;
                case Uniform::VariableTypes::FLOAT_VEC3        : desc.type = "Vector3"; break;
                case Uniform::VariableTypes::FLOAT_VEC4        : desc.type = "Vector4"; break;
                case Uniform::VariableTypes::FLOAT_MAT4        : desc.type = "Matrix4"; break;
                case Uniform::VariableTypes::UNDEFINED         : desc.type = "Undefined"; break;
            }
            type->inputConnections.push_back(desc);
        }

        auto outputMap = program->getOutputMap();
        for(const auto& output:outputMap) {
            ConnectionDesc desc;
            desc.name = output.first;
            switch (output.second.first) {
                case Uniform::VariableTypes::CUBEMAP           : desc.type = "Cubemap"; break;
                case Uniform::VariableTypes::CUBEMAP_ARRAY     : desc.type = "Cubemap array"; break;
                case Uniform::VariableTypes::TEXTURE_2D        : desc.type = "Texture"; break;
                case Uniform::VariableTypes::TEXTURE_2D_ARRAY  : desc.type = "Texture array"; break;
                case Uniform::VariableTypes::BOOL              : desc.type = "Boolean"; break;
                case Uniform::VariableTypes::INT               : desc.type = "Integer"; break;
                case Uniform::VariableTypes::FLOAT             : desc.type = "Float"; break;
                case Uniform::VariableTypes::FLOAT_VEC2        : desc.type = "Vector2"; break;
                case Uniform::VariableTypes::FLOAT_VEC3        : desc.type = "Vector3"; break;
                case Uniform::VariableTypes::FLOAT_VEC4        : desc.type = "Vector4"; break;
                case Uniform::VariableTypes::FLOAT_MAT4        : desc.type = "Matrix4"; break;
                case Uniform::VariableTypes::UNDEFINED         : desc.type = "Undefined"; break;
            }
            type->outputConnections.push_back(desc);
        }
        PipelineStageExtension::ProgramNameInfo programNameInfo;
        programNameInfo.vertexShaderName = program->getVertexShaderFile();
        programNameInfo.geometryShaderName = program->getGeometryShaderFile();
        programNameInfo.fragmentShaderName = program->getFragmentShaderFile();
        programNameInfo.materialRequired = program->isMaterialRequired();
        programNameInfo.modelBoneTransformUsed = program->isModelBoneTransformUsed();
        programNameInfo.shadowDirectionalUsed = program->isShadowDirectionalUsed();
        programNameInfo.shadowPointUsed = program->isShadowPointUsed();

        type->nodeExtensionConstructor = [this, programNameInfo](const NodeType* nodeType[[gnu::unused]]) ->NodeExtension* {return new PipelineStageExtension(this->pipelineExtension, programNameInfo);};
        type->extraVariables["vertexShaderName"] = program->getVertexShaderFile();
        type->extraVariables["geometryShaderName"] = program->getGeometryShaderFile();
        type->extraVariables["fragmentShaderName"] = program->getFragmentShaderFile();

        nodeTypeVector.push_back(type);
    }
    return nodeTypeVector;
}

// we loaded an old nodegraph. What if the available programs changed? if user add new programs, we should add them. If user removed programs, we should mark the pipeline as invalid, and warn.
static void reconcileNodeTypes(NodeGraph* nodeGraph, PipelineExtension* pipelineExtension, const std::vector<NodeType*>& nodeTypeVector) {
    // First check if any node type we don't have is defined
    std::vector<const NodeType *> oldDefinedNodeTypes = nodeGraph->getNodeTypes();
    for(const NodeType* oldNodeType: oldDefinedNodeTypes) {
        bool nodeTypeFound = false;
        for(NodeType* newNodeType: nodeTypeVector) {
            if(newNodeType->isSameNodeType(*oldNodeType)) {
                nodeTypeFound = true;
                break;
            }
        }
        if(!nodeTypeFound) {
            // a node type that is unknown is found mark pipeline as invalid
            pipelineExtension->setNodeGraphValid(false);
            pipelineExtension->addError("Old Node type " + oldNodeType->name + " Not found, this graph is invalid");
        }
    }
    //now do it in reverse, and try to add new programs we found, to the nodeGraph
    for( NodeType* newNodeType: nodeTypeVector) {
        bool nodeTypeFound = false;
        for (const NodeType *oldNodeType: oldDefinedNodeTypes) {
            if (newNodeType->name == oldNodeType->name) {
                //TODO it is possible, that there is a node type that has the same name, but it is different. we need to replace them
                nodeTypeFound = true;
                break;
            }
        }
        if (!nodeTypeFound) {
            if (nodeGraph->addNodeType(newNodeType)) {
                std::cout << "New node type " << newNodeType->name << " added" << std::endl;
            } else {
                std::cerr << "New node type " << newNodeType->name << " should be added, but rejected!" << std::endl;
            }
        }
    }
}

void Editor::createNodeGraph() {
    this->iterationExtension = new IterationExtension();

    RenderMethods renderMethods = world->buildRenderMethods();

    GenerateEditorElementsCallback generateEditorElementsForParameters = [this](std::vector<LimonTypes::GenericParameter> &parameters, uint32_t index) {
        return this->generateEditorElementsForParameters(parameters, index);
    };
    this->pipelineExtension = new PipelineExtension(world->graphicsWrapper, generateEditorElementsForParameters, world->renderPipeline, world->assetManager, world->options, renderMethods);

    std::vector<NodeType*> nodeTypeVector = buildAvailableNodeTypes();

    std::unordered_map<std::string, std::function<EditorExtension*()>> possibleEditorExtensions;
    possibleEditorExtensions["PipelineExtension"] = [this]() ->EditorExtension* {return this->pipelineExtension;};

    std::unordered_map<std::string, std::function<NodeExtension*(const NodeType*)>> possibleNodeExtensions;
    possibleNodeExtensions["PipelineStageExtension"] = [this](const NodeType* nodeType) ->NodeExtension* {return new PipelineStageExtension(nodeType, this->pipelineExtension);};
    possibleNodeExtensions["IterationExtension"] = [](const NodeType*) -> NodeExtension* {return new IterationExtension();};

    //same order the world loads pipelines in, so a failed pipeline opens with the graph it was built from
    const std::string configuredFileName = world->options->getOption<std::string>(HASH("render_pipeline")).getOrDefault("");
    std::string loadedFileName = configuredFileName;
    this->nodeGraph = deserializeNodeGraphOfRenderPipeline(loadedFileName, possibleEditorExtensions, possibleNodeExtensions);

    bool freshNodeGraphCreated = false;
    if(this->nodeGraph == nullptr) {
        std::cerr << "No custom Nodegraph found, using the default." << std::endl;
        loadedFileName = "./Engine/renderPipeline.xml";
        this->nodeGraph = deserializeNodeGraphOfRenderPipeline(loadedFileName, possibleEditorExtensions, possibleNodeExtensions);
        if(this->nodeGraph == nullptr) {
            std::cerr << "Default Node deserialize failed too, using empty node graph" << std::endl;
            this->nodeGraph = new NodeGraph(nodeTypeVector, false, this->pipelineExtension);
            freshNodeGraphCreated = true;
            loadedFileName = configuredFileName;//so a fresh graph saves where the world will look for it
        }
    }
    this->pipelineExtension->setFileName(loadedFileName);

    if(!freshNodeGraphCreated) {
        reconcileNodeTypes(this->nodeGraph, this->pipelineExtension, nodeTypeVector);
    }
}

void Editor::showPipelineFallback(const std::shared_ptr<GraphicsPipeline> &fallbackPipeline, const std::vector<std::string> &reasons) {
    this->fallbackPipeline = fallbackPipeline;
    this->fallbackReasons = reasons;
    this->showNodeGraph = true;
}

void Editor::loadNodeGraphFile(const std::string &fileName) {
    std::vector<NodeType*> nodeTypeVector = buildAvailableNodeTypes();

    std::unordered_map<std::string, std::function<EditorExtension*()>> possibleEditorExtensions;
    possibleEditorExtensions["PipelineExtension"] = [this]() ->EditorExtension* {return this->pipelineExtension;};

    std::unordered_map<std::string, std::function<NodeExtension*(const NodeType*)>> possibleNodeExtensions;
    possibleNodeExtensions["PipelineStageExtension"] = [this](const NodeType* nodeType) ->NodeExtension* {return new PipelineStageExtension(nodeType, this->pipelineExtension);};
    possibleNodeExtensions["IterationExtension"] = [](const NodeType*) -> NodeExtension* {return new IterationExtension();};

    NodeGraph* newNodeGraph = deserializeNodeGraphOfRenderPipeline(fileName, possibleEditorExtensions, possibleNodeExtensions);
    if(newNodeGraph == nullptr) {
        std::cerr << "Failed to load node graph from \"" << fileName << "\"" << std::endl;
        if(this->nodeGraph != nullptr) {
            this->nodeGraph->addError("Failed to load node graph from \"" + fileName + "\"");
        }
        return;
    }
    pipelineExtension->setNodeGraphValid(true);//reconcile should decide if invalid
    reconcileNodeTypes(newNodeGraph, this->pipelineExtension, nodeTypeVector);

    delete this->nodeGraph;
    this->nodeGraph = newNodeGraph;
    this->pipelineExtension->setFileName(fileName);
}

void Editor::update(InputHandler &inputHandler) {
    if(!world->currentPlayersSettings->editorShown || inputHandler.getInputStates().getInputEvents(InputActions::EDITOR) || world->currentPlayer->prioritizesInput() || !imgGuiHelper->ProcessEvent(inputHandler)) {
        if(world->handlePlayerInput(inputHandler)) {
            world->handleQuitRequest();
            return;
        }
    }
}

void Editor::onEditorDisabled() {
    clearLightDebugBuffer();
    clearParticleEmitterDebugBuffer();
}

void Editor::collectKnownTags() {
    knownTagsCollected = true;
    for (const std::string &internalTag : HardCodedTags::ALL_INTERNAL_TAGS) {
        //camera tags name cameras, not objects
        if (internalTag != HardCodedTags::CAMERA_LIGHT_DIRECTIONAL && internalTag != HardCodedTags::CAMERA_LIGHT_POINT &&
            internalTag != HardCodedTags::CAMERA_PLAYER && internalTag != HardCodedTags::PICKED_OBJECT) {
            knownTags.insert(internalTag);
        }
    }
    for (const PipelineStageTags &stage : pipelineStageTags) {
        for (const HashUtil::HashedString &stageTag : stage.tags) {
            addKnownTag(stageTag.text);
        }
    }
    for (std::unordered_map<uint32_t, Model *>::const_iterator objectIt = world->objects.begin(); objectIt != world->objects.end(); ++objectIt) {
        for (const HashUtil::HashedString &tag : objectIt->second->getTags()) {
            addKnownTag(tag.text);
        }
        for (const TagEdit &tagEdit : objectIt->second->getTagEdits()) {
            addKnownTag(tagEdit.text);
        }
    }
    std::vector<std::pair<uint32_t, std::shared_ptr<Material>>> materials;
    world->assetManager->getMaterialRegistry().fillMaterialsSnapshot(materials);
    for (const std::pair<uint32_t, std::shared_ptr<Material>> &material : materials) {
        for (const TagEdit &tagEdit : material.second->getTagEdits()) {
            addKnownTag(tagEdit.text);
        }
    }
}

void Editor::extractPipelineStages(GraphicsPipeline &pipeline) {
    pipelineStageTags.clear();
    suggestedTags.clear();
    const std::vector<GraphicsPipeline::StageInfo> &stages = pipeline.getStages();
    for (size_t stageIndex = 0; stageIndex < stages.size(); ++stageIndex) {
        const GraphicsPipeline::StageInfo &stageInfo = stages[stageIndex];
        if (stageInfo.renderTags.empty()) {
            continue;
        }
        PipelineStageTags stage;
        //each stage has its own shader pair, the fragment shader's folder names it
        for (const RenderMethods::RenderMethod &renderMethod : stageInfo.renderMethods) {
            if (renderMethod.getGlslProgram() == nullptr) {
                continue;
            }
            const std::string &programName = renderMethod.getGlslProgram()->getProgramName();
            const size_t lastSeparator = programName.find_last_of('|');
            const std::string lastShader = programName.substr(lastSeparator == std::string::npos ? 0 : lastSeparator + 1);
            const size_t fileStart = lastShader.find_last_of('/');
            if (fileStart != std::string::npos && fileStart > 0) {
                const size_t folderSeparator = lastShader.find_last_of('/', fileStart - 1);
                const size_t folderStart = folderSeparator == std::string::npos ? 0 : folderSeparator + 1;
                stage.name = lastShader.substr(folderStart, fileStart - folderStart);
                break;
            }
        }
        if (stage.name.empty()) {
            if (stageInfo.stage != nullptr && !stageInfo.stage->getFoundName().empty()) {
                stage.name = stageInfo.stage->getFoundName();
            } else {
                stage.name = "stage " + std::to_string(stageIndex);
            }
        }
        for (const std::string &objectTag : stageInfo.renderTags) {
            stage.tags.emplace_back(objectTag);
            addKnownTag(objectTag);
        }
        pipelineStageTags.push_back(stage);
        if (std::find(stageInfo.cameraTags.begin(), stageInfo.cameraTags.end(), HardCodedTags::CAMERA_PLAYER) == stageInfo.cameraTags.end()) {
            continue;
        }
        //player attachment tags come from attaching, an object can't take them on its own
        for (const std::string &objectTag : stageInfo.renderTags) {
            if (objectTag == HardCodedTags::OBJECT_PLAYER_BASIC || objectTag == HardCodedTags::OBJECT_PLAYER_ANIMATED ||
                objectTag == HardCodedTags::OBJECT_PLAYER_TRANSPARENT || objectTag == HardCodedTags::PICKED_OBJECT) {
                continue;
            }
            if (std::find(suggestedTags.begin(), suggestedTags.end(), objectTag) == suggestedTags.end()) {
                suggestedTags.push_back(objectTag);
            }
        }
    }
}

void Editor::addKnownTag(const std::string &tag) {
    if (knownTagsCollected && tag != HardCodedTags::PICKED_OBJECT) {
        knownTags.insert(tag);
    }
}




void Editor::renderSelectedObjectLineVisualization() {
    if (pickedObject == nullptr) {
        clearParticleEmitterDebugBuffer();
        clearLightDebugBuffer();
        return;
    }
    switch (this->pickedObject->getTypeID()) {
        case GameObject::ObjectTypes::PARTICLE_EMITTER: {
            clearLightDebugBuffer();
            Emitter* pickedEmitter = static_cast<Emitter*>(this->pickedObject);
            pickedEmitter->renderDebugVisualization(world->options->getLogger(), this->particleEmitterDebugLineBufferId);
            return;
        }
        case GameObject::ObjectTypes::LIGHT: {
            clearParticleEmitterDebugBuffer();
            Light* pickedLight = static_cast<Light*>(this->pickedObject);
            pickedLight->renderLineVisualization(world->options->getLogger(), this->lightDebugLineBufferId);
            return;
        }
        default: {
            clearParticleEmitterDebugBuffer();
            clearLightDebugBuffer();

        }
    }
}

void Editor::clearParticleEmitterDebugBuffer() {
    if(particleEmitterDebugLineBufferId != 0) {
        world->options->getLogger()->clearLineBuffer(particleEmitterDebugLineBufferId);
        particleEmitterDebugLineBufferId = 0;
    }
}

void Editor::clearLightDebugBuffer() {
    if(lightDebugLineBufferId != 0) {
        world->options->getLogger()->clearLineBuffer(lightDebugLineBufferId);
        lightDebugLineBufferId = 0;
    }
}
