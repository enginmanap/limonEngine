#ifndef LIMONENGINE_TAGSYSTEM_H
#define LIMONENGINE_TAGSYSTEM_H

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include "Occlusion/RenderTagBits.h"
#include "Utils/TagEdits.h"

class Attachable;
class GameObject;
class GraphicsPipeline;
class Material;
class Model;

//every input that decides an object's tags comes through here, and is resolved right away. A change that skips it leaves stale tags
class TagSystem {
    const std::unordered_map<uint32_t, Model *> &objects;//the world's
    RenderTagBits renderTagBits;
    GameObject *pickedObject = nullptr;

    static bool isPlayerAttachmentTag(uint64_t tagHash);
    void resolveMeshTags(const Model &model, const Material *material, bool animated, bool underPlayer, std::vector<TagEdit> &meshTags) const;
    static void addModelLevelDerivedTags(const Model &model, std::vector<TagEdit> &derivedTags);
    void resolve(GameObject &object);
    void resolveModel(Model &model);
    void writeMasks(Model &model) const;

public:
    explicit TagSystem(const std::unordered_map<uint32_t, Model *> &objects) : objects(objects) {}

    //public for the editor's material panel, which shows what a material gives on its own
    static bool isMaterialTransparent(const Material &material, bool animated);
    static void addDerivedTags(std::vector<TagEdit> &tags, bool animated, bool ambient, bool specular, bool transparent);

    const RenderTagBits &getRenderTagBits() const {
        return renderTagBits;
    }

    void addModel(Model *model);
    void removeObject(const GameObject *object);//every removal path calls it, the selection may point at the object
    void materialsLoaded(Model *model);//texel transparency is known only after this
    void meshMaterialChanged(Model *model);
    void massChanged(Model *model);
    void flipChanged(Model *model);
    void hierarchyChanged(Attachable *subtreeRoot);
    void materialEdited(const std::shared_ptr<const Material> &material);
    void texturesReresolved();
    void pipelineChanged(const GraphicsPipeline &pipeline);
    void setPickedObject(GameObject *object);

    //an edit of the object, it stays over whatever the materials or the engine say later. A removal is recorded even when
    //nothing gives the tag yet, so a material that brings it later doesn't put it back
    void setTagEdit(GameObject *object, const std::string &text, bool added);
    //the editor's tag box, it only keeps an edit if the meshes don't already give the wanted result
    void applyEditorTagEdit(GameObject *object, const std::string &text, bool added);
    //a map saved before tag edits holds the whole list, what differs from the derived one becomes the object's edits.
    //Only after materialsLoaded, before it texel transparency is unknown and would turn into an edit
    void convertSavedTags(Model *model, const std::vector<std::string> &savedTags);
};

#endif //LIMONENGINE_TAGSYSTEM_H
