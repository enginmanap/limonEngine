//
// Created by engin on 13/11/2026.
//

#ifndef LIMONENGINE_EDITORCOMMAND_H
#define LIMONENGINE_EDITORCOMMAND_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <glm/glm.hpp>
#include "GameObjects/GameObject.h"

class Material;

//applied at the start of the next tick, so objects are named by ID, never by pointer: it may be gone by then.
//Only the named constructors build one, each kind fills its own fields and some fields mean different things per kind
struct EditorCommand {
    enum class Kind {
        ADD_MODEL,
        ADD_POINT_LIGHT,
        ADD_DIRECTIONAL_LIGHT,
        ADD_SOUND,
        ADD_TRIGGER_VOLUME,
        ADD_PARTICLE_EMITTER,
        ADD_GUI_TEXT,
        ADD_GUI_IMAGE,
        ADD_GUI_BUTTON,
        ADD_GUI_ANIMATION,
        ADD_GUI_LAYER,
        ADD_MODEL_GROUP,
        SET_SKY_BOX,
        ADD_CAMERA_RIG,
        COPY_OBJECT,
        REMOVE_OBJECT,
        ATTACH,
        DETACH,
        SET_AI,
        SET_MASS,
        ACTIVATE_PIPELINE,
        KEEP_PIPELINE,
        REVERT_PIPELINE,
        ALTER_MESH_MATERIAL,
        REVERT_ALTERED_MATERIAL,
        RESET_MODEL_MATERIALS,
        SWITCH_MESH_MATERIAL,
        RESEAT_WORLD_MESHES,
        FLIP_MODEL
    };

    Kind kind;
    uint32_t objectID = 0;//attach: the child
    GameObject::ObjectTypes objectType = GameObject::ObjectTypes::MODEL;//remove only
    uint32_t parentID = 0;//attach only
    int32_t boneID = -1;//attach only
    int32_t meshIndex = -1;
    size_t guiLayerIndex = 0;//GUI elements: the layer they join. Add GUI layer: its level
    std::string flipAxes;//flip, add model
    std::string name;//add camera rig, set AI: the type, an empty one removes the AI. Named objects: the name
    std::string path;//the asset. GUI text: the font. Sky box: the directory
    std::vector<std::string> paths;//GUI button and animation: the images. Sky box: the six faces
    glm::vec3 position = glm::vec3(0.0f);//copy: the offset
    glm::vec3 extent = glm::vec3(0.0f);//particle emitter: how far from position particles start
    glm::vec2 size = glm::vec2(0.0f);//particle emitter: particle size
    uint32_t count = 0;//particle emitter: maximum particles. GUI text: font size. GUI animation: frame speed
    uint32_t lifeTime = 0;//particle emitter
    float mass = 0.0f;//add model, set mass
    bool recursive = false;//copy: the children too
    bool looped = false;//GUI animation
    bool select = false;//add, copy: pick the new object once it is in the world
    std::shared_ptr<Material> material;//switch: the new one, revert: the altered copy, reseat: the override
    std::shared_ptr<Material> sourceMaterial;//revert only
    std::shared_ptr<const Material> baseMaterial;//reseat only

    static EditorCommand addModel(const std::string &modelPath, float mass, const std::string &flipAxes, const glm::vec3 &position, bool select) {
        EditorCommand command(Kind::ADD_MODEL);
        command.path = modelPath;
        command.mass = mass;
        command.flipAxes = flipAxes;
        command.position = position;
        command.select = select;
        return command;
    }

    static EditorCommand addPointLight(const glm::vec3 &position, bool select) {
        EditorCommand command(Kind::ADD_POINT_LIGHT);
        command.position = position;
        command.select = select;
        return command;
    }

    static EditorCommand addDirectionalLight(const glm::vec3 &direction, bool select) {
        EditorCommand command(Kind::ADD_DIRECTIONAL_LIGHT);
        command.position = direction;
        command.select = select;
        return command;
    }

    static EditorCommand addSound(const std::string &soundPath, const glm::vec3 &position, bool select) {
        EditorCommand command(Kind::ADD_SOUND);
        command.path = soundPath;
        command.position = position;
        command.select = select;
        return command;
    }

    static EditorCommand addTriggerVolume(const glm::vec3 &position, bool select) {
        EditorCommand command(Kind::ADD_TRIGGER_VOLUME);
        command.position = position;
        command.select = select;
        return command;
    }

    static EditorCommand addParticleEmitter(const std::string &name, const std::string &texturePath, const glm::vec3 &position,
                                            const glm::vec3 &startExtent, const glm::vec2 &particleSize, uint32_t maxParticleCount,
                                            uint32_t particleLifeTime, bool select) {
        EditorCommand command(Kind::ADD_PARTICLE_EMITTER);
        command.name = name;
        command.path = texturePath;
        command.position = position;
        command.extent = startExtent;
        command.size = particleSize;
        command.count = maxParticleCount;
        command.lifeTime = particleLifeTime;
        command.select = select;
        return command;
    }

    static EditorCommand addGuiText(const std::string &fontPath, uint32_t fontSize, const std::string &name, size_t layerIndex, bool select) {
        EditorCommand command(Kind::ADD_GUI_TEXT);
        command.path = fontPath;
        command.count = fontSize;
        command.name = name;
        command.guiLayerIndex = layerIndex;
        command.select = select;
        return command;
    }

    static EditorCommand addGuiImage(const std::string &name, const std::string &imagePath, size_t layerIndex, bool select) {
        EditorCommand command(Kind::ADD_GUI_IMAGE);
        command.name = name;
        command.path = imagePath;
        command.guiLayerIndex = layerIndex;
        command.select = select;
        return command;
    }

    static EditorCommand addGuiButton(const std::string &name, const std::vector<std::string> &imagePaths, size_t layerIndex, bool select) {
        EditorCommand command(Kind::ADD_GUI_BUTTON);
        command.name = name;
        command.paths = imagePaths;
        command.guiLayerIndex = layerIndex;
        command.select = select;
        return command;
    }

    static EditorCommand addGuiAnimation(const std::string &name, const std::vector<std::string> &imagePaths, uint32_t frameSpeed,
                                         bool looped, size_t layerIndex, bool select) {
        EditorCommand command(Kind::ADD_GUI_ANIMATION);
        command.name = name;
        command.paths = imagePaths;
        command.count = frameSpeed;
        command.looped = looped;
        command.guiLayerIndex = layerIndex;
        command.select = select;
        return command;
    }

    static EditorCommand addGuiLayer(uint32_t level) {
        EditorCommand command(Kind::ADD_GUI_LAYER);
        command.guiLayerIndex = level;
        return command;
    }

    static EditorCommand addModelGroup(const std::string &name, bool select) {
        EditorCommand command(Kind::ADD_MODEL_GROUP);
        command.name = name;
        command.select = select;
        return command;
    }

    static EditorCommand setSkyBox(const std::string &directory, const std::string &right, const std::string &left, const std::string &top,
                                   const std::string &bottom, const std::string &back, const std::string &front) {
        EditorCommand command(Kind::SET_SKY_BOX);
        command.path = directory;
        command.paths = {right, left, top, bottom, back, front};
        return command;
    }

    static EditorCommand addCameraRig(const std::string &rigTypeName, bool select) {
        EditorCommand command(Kind::ADD_CAMERA_RIG);
        command.name = rigTypeName;
        command.select = select;
        return command;
    }

    static EditorCommand copyObject(uint32_t objectID, bool recursive, const glm::vec3 &offset, bool select) {
        EditorCommand command(Kind::COPY_OBJECT);
        command.objectID = objectID;
        command.recursive = recursive;
        command.position = offset;
        command.select = select;
        return command;
    }

    static EditorCommand removeObject(uint32_t objectID, GameObject::ObjectTypes objectType) {
        EditorCommand command(Kind::REMOVE_OBJECT);
        command.objectID = objectID;
        command.objectType = objectType;
        return command;
    }

    //boneID -1 attaches to the object itself
    static EditorCommand attach(uint32_t childID, uint32_t parentID, int32_t boneID) {
        EditorCommand command(Kind::ATTACH);
        command.objectID = childID;
        command.parentID = parentID;
        command.boneID = boneID;
        return command;
    }

    static EditorCommand detach(uint32_t objectID) {
        EditorCommand command(Kind::DETACH);
        command.objectID = objectID;
        return command;
    }

    static EditorCommand setAI(uint32_t modelID, const std::string &actorTypeName) {
        EditorCommand command(Kind::SET_AI);
        command.objectID = modelID;
        command.name = actorTypeName;
        return command;
    }

    static EditorCommand removeAI(uint32_t modelID) {
        return setAI(modelID, "");
    }

    static EditorCommand setMass(uint32_t modelID, float mass) {
        EditorCommand command(Kind::SET_MASS);
        command.objectID = modelID;
        command.mass = mass;
        return command;
    }

    //the scratch file. The editor draws inside the pipeline, changing it on the click would delete the stages being drawn
    static EditorCommand activatePipeline() {
        return EditorCommand(Kind::ACTIVATE_PIPELINE);
    }

    static EditorCommand keepPipeline(const std::string &pipelineFile) {
        EditorCommand command(Kind::KEEP_PIPELINE);
        command.path = pipelineFile;
        return command;
    }

    static EditorCommand revertPipeline() {
        return EditorCommand(Kind::REVERT_PIPELINE);
    }

    static EditorCommand alterMeshMaterial(uint32_t modelID, int32_t meshIndex) {
        EditorCommand command(Kind::ALTER_MESH_MATERIAL);
        command.objectID = modelID;
        command.meshIndex = meshIndex;
        return command;
    }

    static EditorCommand revertAlteredMaterial(uint32_t modelID, int32_t meshIndex, const std::shared_ptr<Material> &alteredMaterial,
                                               const std::shared_ptr<Material> &sourceMaterial) {
        EditorCommand command(Kind::REVERT_ALTERED_MATERIAL);
        command.objectID = modelID;
        command.meshIndex = meshIndex;
        command.material = alteredMaterial;
        command.sourceMaterial = sourceMaterial;
        return command;
    }

    static EditorCommand resetModelMaterials(uint32_t modelID) {
        EditorCommand command(Kind::RESET_MODEL_MATERIALS);
        command.objectID = modelID;
        return command;
    }

    static EditorCommand switchMeshMaterial(uint32_t modelID, int32_t meshIndex, const std::shared_ptr<Material> &material) {
        EditorCommand command(Kind::SWITCH_MESH_MATERIAL);
        command.objectID = modelID;
        command.meshIndex = meshIndex;
        command.material = material;
        return command;
    }

    static EditorCommand reseatWorldMeshes(const std::shared_ptr<const Material> &baseMaterial, const std::shared_ptr<Material> &overrideMaterial) {
        EditorCommand command(Kind::RESEAT_WORLD_MESHES);
        command.baseMaterial = baseMaterial;
        command.material = overrideMaterial;
        return command;
    }

    static EditorCommand flipModel(uint32_t modelID, const std::string &flipAxes) {
        EditorCommand command(Kind::FLIP_MODEL);
        command.objectID = modelID;
        command.flipAxes = flipAxes;
        return command;
    }

private:
    explicit EditorCommand(Kind kind) : kind(kind) {}
};

#endif //LIMONENGINE_EDITORCOMMAND_H
