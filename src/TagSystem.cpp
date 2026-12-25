#include "TagSystem.h"

#include <algorithm>
#include <iostream>
#include "GameObjects/Model.h"
#include "GameObjects/Players/Player.h"
#include "Graphics/GraphicsPipeline.h"
#include "Utils/HardCodedTags.h"

bool TagSystem::isMaterialTransparent(const Material &material, bool animated) {
    if (animated) {
        return false;//no stage renders animated transparent models
    }
    if (material.hasOpacityMap()) {
        return true;
    }
    //no texels before admission, materialsLoaded resolves again
    return material.hasDiffuseMap() && material.isLoaded() && material.getDiffuseTexture()->hasTransparentTexels();
}

void TagSystem::addDerivedTags(std::vector<TagEdit> &tags, bool animated, bool ambient, bool specular, bool transparent) {
    //one kind tag per mesh, with two of them it is drawn by two stages
    if (animated && !ambient && !specular) {
        TagEdits::addUnique(tags, HardCodedTags::OBJECT_MODEL_ANIMATED);
    }
    if (transparent) {
        TagEdits::addUnique(tags, HardCodedTags::OBJECT_MODEL_TRANSPARENT);
        TagEdits::addUnique(tags, HardCodedTags::OBJECT_MODEL_NON_OCCLUDER);
    }
    if (!animated && !transparent && !ambient && !specular) {
        TagEdits::addUnique(tags, HardCodedTags::OBJECT_MODEL_BASIC);
    }
    //the ambient and specular stages have no alpha test, they would draw a transparent one solid
    if (specular && !transparent) {//with both maps too, the specular stage writes the ambient one as well
        TagEdits::addUnique(tags, HardCodedTags::OBJECT_MODEL_SPECULAR);
    } else if (ambient && !transparent) {
        TagEdits::addUnique(tags, HardCodedTags::OBJECT_MODEL_AMBIENT);
    }
}

bool TagSystem::isPlayerAttachmentTag(uint64_t tagHash) {
    static const uint64_t playerBasicTag = HashUtil::hashString(HardCodedTags::OBJECT_PLAYER_BASIC);
    static const uint64_t playerAnimatedTag = HashUtil::hashString(HardCodedTags::OBJECT_PLAYER_ANIMATED);
    static const uint64_t playerTransparentTag = HashUtil::hashString(HardCodedTags::OBJECT_PLAYER_TRANSPARENT);
    return tagHash == playerBasicTag || tagHash == playerAnimatedTag || tagHash == playerTransparentTag;
}

//a mesh made transparent by a tag edit, not by its texture, is seen through just the same, so it doesn't occlude
//either. Only an edit that removes non_occluder itself keeps it out
static void addNonOccluderForTransparentTag(std::vector<TagEdit> &meshTags, const std::vector<TagEdit> &materialEdits, const std::vector<TagEdit> &modelEdits) {
    static const uint64_t transparentTag = HashUtil::hashString(HardCodedTags::OBJECT_MODEL_TRANSPARENT);
    static const uint64_t nonOccluderTag = HashUtil::hashString(HardCodedTags::OBJECT_MODEL_NON_OCCLUDER);
    if (!TagEdits::contains(meshTags, transparentTag) || TagEdits::contains(meshTags, nonOccluderTag)) {
        return;
    }
    for (const std::vector<TagEdit>* edits : {&materialEdits, &modelEdits}) {
        for (const TagEdit &edit : *edits) {
            if (edit.hash == nonOccluderTag && !edit.added) {
                return;
            }
        }
    }
    TagEdits::addUnique(meshTags, HardCodedTags::OBJECT_MODEL_NON_OCCLUDER, nonOccluderTag);
}

void TagSystem::resolveMeshTags(const Model &model, const Material *material, bool animated, bool underPlayer, std::vector<TagEdit> &meshTags) const {
    static const std::vector<TagEdit> noEdits;
    const std::vector<TagEdit> &materialEdits = material != nullptr ? material->getTagEdits() : noEdits;
    if (material != nullptr) {
        addDerivedTags(meshTags, animated, material->hasAmbientMap(), material->hasSpecularMap(), isMaterialTransparent(*material, animated));
        TagEdits::apply(materialEdits, meshTags);
    } else {
        addDerivedTags(meshTags, animated, false, false, false);
    }
    TagEdits::addUnique(meshTags, model.getMass() > 0 ? HardCodedTags::OBJECT_MODEL_PHYSICAL : HardCodedTags::OBJECT_MODEL_STATIC);
    TagEdits::apply(model.tagEdits, meshTags);
    addNonOccluderForTransparentTag(meshTags, materialEdits, model.tagEdits);
    if (underPlayer) {
        //mirrors the kind tag, so removing basic_model_object opts the mesh out of basic_player_attachment too
        if (TagEdits::contains(meshTags, HashUtil::hashString(HardCodedTags::OBJECT_MODEL_BASIC))) {
            TagEdits::addUnique(meshTags, HardCodedTags::OBJECT_PLAYER_BASIC);
        }
        if (TagEdits::contains(meshTags, HashUtil::hashString(HardCodedTags::OBJECT_MODEL_ANIMATED))) {
            TagEdits::addUnique(meshTags, HardCodedTags::OBJECT_PLAYER_ANIMATED);
        }
        if (TagEdits::contains(meshTags, HashUtil::hashString(HardCodedTags::OBJECT_MODEL_TRANSPARENT))) {
            TagEdits::addUnique(meshTags, HardCodedTags::OBJECT_PLAYER_TRANSPARENT);
        }
        TagEdits::apply(model.tagEdits, meshTags);//again, a player tag the object removed stays removed
    }
    if (static_cast<const GameObject *>(&model) == pickedObject) {
        TagEdits::addUnique(meshTags, HardCodedTags::PICKED_OBJECT);
    }
}

void TagSystem::resolve(GameObject &object) {
    Model *model = dynamic_cast<Model *>(&object);
    if (model != nullptr) {
        resolveModel(*model);
        return;
    }
    //nothing derives tags for other objects yet, they carry only their own edits
    std::vector<TagEdit> objectTags;
    TagEdits::apply(object.tagEdits, objectTags);
    if (&object == pickedObject) {
        TagEdits::addUnique(objectTags, HardCodedTags::PICKED_OBJECT);
    }
    std::vector<HashUtil::HashedString> hashedTags;
    hashedTags.reserve(objectTags.size());
    for (const TagEdit &objectTag : objectTags) {
        hashedTags.emplace_back(objectTag.text);
    }
    object.tags.swap(hashedTags);
}

void TagSystem::resolveModel(Model &model) {
    const bool animated = model.isAnimated();
    const Attachable *root = &model;
    while (root->getParentObject() != nullptr) {
        root = root->getParentObject();
    }
    //attaching only ever finds the starting player, so any player root is that one
    const bool underPlayer = dynamic_cast<const Player *>(root) != nullptr;
    CullingEntry *cullingEntry = model.getCullingEntry();
    std::vector<TagEdit> unionTags;
    std::vector<TagEdit> meshTags;
    cullingEntry->meshTagsUniform = true;
    for (MeshMeta *meshMeta : cullingEntry->meshMetaData) {
        meshTags.clear();
        resolveMeshTags(model, meshMeta->material.get(), animated, underPlayer, meshTags);
        meshMeta->tagHashes.clear();
        for (const TagEdit &meshTag : meshTags) {
            meshMeta->tagHashes.push_back(meshTag.hash);
            TagEdits::addUnique(unionTags, meshTag.text, meshTag.hash);
        }
        //same tags in another order counts as differing, that only costs the per mesh check
        if (meshMeta->tagHashes != cullingEntry->meshMetaData[0]->tagHashes) {
            cullingEntry->meshTagsUniform = false;
        }
    }
    if (cullingEntry->meshMetaData.empty()) {
        resolveMeshTags(model, nullptr, animated, underPlayer, unionTags);//nothing to render, but the API still reads the tags
    }
    std::vector<HashUtil::HashedString> hashedTags;
    hashedTags.reserve(unionTags.size());
    for (const TagEdit &unionTag : unionTags) {
        hashedTags.emplace_back(unionTag.text);
    }
    model.tags.swap(hashedTags);
    writeMasks(model);
    model.setDirtyForFrustum();
}

void TagSystem::writeMasks(Model &model) const {
    CullingEntry *cullingEntry = model.getCullingEntry();
    cullingEntry->tagMask = renderTagBits.maskOf(model.getTags());
    for (MeshMeta *meshMeta : cullingEntry->meshMetaData) {
        meshMeta->tagMask = renderTagBits.maskOf(meshMeta->tagHashes);
    }
}

void TagSystem::addModel(Model *model) {
    resolveModel(*model);
}

void TagSystem::removeObject(const GameObject *object) {
    if (pickedObject == object) {
        pickedObject = nullptr;
    }
}

void TagSystem::materialsLoaded(Model *model) {
    resolveModel(*model);
}

void TagSystem::meshMaterialChanged(Model *model) {
    resolveModel(*model);
}

void TagSystem::massChanged(Model *model) {
    resolveModel(*model);//static<->physical follow the mass
}

void TagSystem::flipChanged(Model *model) {
    resolveModel(*model);//the flip variant's meshes start on the asset's materials
}

void TagSystem::hierarchyChanged(Attachable *subtreeRoot) {
    Model *model = dynamic_cast<Model *>(subtreeRoot);
    if (model != nullptr) {
        resolveModel(*model);//the root changed for the whole subtree
    }
    for (Attachable *child : subtreeRoot->getChildren()) {
        hierarchyChanged(child);
    }
}

void TagSystem::materialEdited(const std::shared_ptr<const Material> &material) {
    for (std::unordered_map<uint32_t, Model *>::const_iterator objectIt = objects.begin(); objectIt != objects.end(); ++objectIt) {
        for (const MeshMeta *meshMeta : objectIt->second->getMeshMetaData()) {
            if (meshMeta->material == material) {
                resolveModel(*objectIt->second);
                break;
            }
        }
    }
}

void TagSystem::texturesReresolved() {
    //a request can find another diffuse texture now, and transparency comes from its texels
    for (std::unordered_map<uint32_t, Model *>::const_iterator objectIt = objects.begin(); objectIt != objects.end(); ++objectIt) {
        resolveModel(*objectIt->second);
    }
}

void TagSystem::pipelineChanged(const GraphicsPipeline &pipeline) {
    uint32_t tagCount = 0;
    if (!renderTagBits.rebuild(pipeline.getLayout().getCameraTagToRenderTagSetMap(), tagCount)) {
        std::cerr << "Render pipeline with " << tagCount << " object tags was activated, loading and building refuse more than " << RenderTagBits::MAX_TAG_COUNT << "." << std::endl;
        std::exit(-1);
    }
    //masks made before a rebuild mean nothing after it
    for (std::unordered_map<uint32_t, Model *>::const_iterator objectIt = objects.begin(); objectIt != objects.end(); ++objectIt) {
        writeMasks(*objectIt->second);
    }
}

void TagSystem::setPickedObject(GameObject *object) {
    GameObject *previousObject = pickedObject;
    pickedObject = object;
    if (previousObject == pickedObject) {
        return;
    }
    if (previousObject != nullptr) {
        resolve(*previousObject);
    }
    if (pickedObject != nullptr) {
        resolve(*pickedObject);
    }
}

void TagSystem::setTagEdit(GameObject *object, const std::string &text, bool added) {
    TagEdits::set(object->tagEdits, text, added);
    resolve(*object);
}

void TagSystem::applyEditorTagEdit(GameObject *object, const std::string &text, bool added) {
    //drop the edit first, so the object only keeps one if the meshes don't already give the wanted result
    const uint64_t tagHash = HashUtil::hashString(text);
    TagEdits::erase(object->tagEdits, tagHash);
    resolve(*object);
    uint32_t totalCount = 1;
    uint32_t countWithTag = object->hasTag(tagHash) ? 1 : 0;
    Model *model = dynamic_cast<Model *>(object);
    if (model != nullptr && !model->getMeshMetaData().empty()) {
        totalCount = static_cast<uint32_t>(model->getMeshMetaData().size());
        countWithTag = 0;
        for (const MeshMeta *meshMeta : model->getMeshMetaData()) {
            if (std::find(meshMeta->tagHashes.begin(), meshMeta->tagHashes.end(), tagHash) != meshMeta->tagHashes.end()) {
                countWithTag++;
            }
        }
    }
    if ((added && countWithTag < totalCount) || (!added && countWithTag > 0)) {
        setTagEdit(object, text, added);
    }
}

void TagSystem::addModelLevelDerivedTags(const Model &model, std::vector<TagEdit> &derivedTags) {
    //what the model level rules gave before routing went per mesh, only for reading maps saved with <Tags>.
    //No specular tag back then, passing it here would save its absence as an edit and the object wouldn't be drawn
    const bool animated = model.isAnimated();
    bool hasUntouchedMesh = false;
    bool hasEditedMesh = false;
    bool untouchedAmbient = false;
    bool untouchedTransparent = false;
    for (const MeshMeta *meshMeta : model.getMeshMetaData()) {
        if (meshMeta->material == nullptr) {
            continue;
        }
        const Material &material = *meshMeta->material;
        const bool meshTransparent = isMaterialTransparent(material, animated);
        if (material.getTagEdits().empty()) {
            hasUntouchedMesh = true;
            untouchedAmbient = untouchedAmbient || material.hasAmbientMap();
            untouchedTransparent = untouchedTransparent || meshTransparent;
            continue;
        }
        hasEditedMesh = true;
        std::vector<TagEdit> meshTags;
        addDerivedTags(meshTags, animated, material.hasAmbientMap(), false, meshTransparent);
        if (material.hasAmbientMap()) {
            TagEdits::addUnique(meshTags, HardCodedTags::OBJECT_MODEL_AMBIENT);//transparent ones had it too when these were saved
        }
        TagEdits::apply(material.getTagEdits(), meshTags);
        for (const TagEdit &meshTag : meshTags) {
            TagEdits::addUnique(derivedTags, meshTag.text, meshTag.hash);
        }
    }
    if (hasUntouchedMesh || !hasEditedMesh) {
        addDerivedTags(derivedTags, animated, untouchedAmbient, false, untouchedTransparent);
        if (untouchedAmbient) {
            TagEdits::addUnique(derivedTags, HardCodedTags::OBJECT_MODEL_AMBIENT);
        }
    }
    TagEdits::addUnique(derivedTags, model.getMass() > 0 ? HardCodedTags::OBJECT_MODEL_PHYSICAL : HardCodedTags::OBJECT_MODEL_STATIC);
}

void TagSystem::convertSavedTags(Model *model, const std::vector<std::string> &savedTags) {
    std::vector<TagEdit> &tagEdits = model->tagEdits;
    tagEdits.clear();
    //against the old rules, the new per mesh union of a mixed model has basic, and the saved list doesn't
    std::vector<TagEdit> derivedTags;
    addModelLevelDerivedTags(*model, derivedTags);
    std::vector<TagEdit> saved;
    for (const std::string &savedTag : savedTags) {
        TagEdits::addUnique(saved, savedTag);
    }
    /*
     * The old loader moved basic<->transparent to what the materials say now, a removed one stayed removed.
     * Same here before the diff, or a list saved before the asset changed would pin the old kind as an edit
     */
    const uint64_t basicTag = HashUtil::hashString(HardCodedTags::OBJECT_MODEL_BASIC);
    const uint64_t transparentTag = HashUtil::hashString(HardCodedTags::OBJECT_MODEL_TRANSPARENT);
    const uint64_t ambientTag = HashUtil::hashString(HardCodedTags::OBJECT_MODEL_AMBIENT);
    const uint64_t nonOccluderTag = HashUtil::hashString(HardCodedTags::OBJECT_MODEL_NON_OCCLUDER);
    const bool transparent = TagEdits::contains(derivedTags, transparentTag);
    const bool savedBasic = TagEdits::contains(saved, basicTag);
    const bool savedTransparent = TagEdits::contains(saved, transparentTag);
    const bool savedAmbient = TagEdits::contains(saved, ambientTag);
    if (transparent && !savedTransparent && (savedBasic || savedAmbient)) {
        TagEdits::addUnique(saved, HardCodedTags::OBJECT_MODEL_TRANSPARENT);
        TagEdits::addUnique(saved, HardCodedTags::OBJECT_MODEL_NON_OCCLUDER);
        TagEdits::erase(saved, basicTag);
    } else if (!transparent && savedTransparent) {
        if (!savedAmbient) {
            TagEdits::addUnique(saved, HardCodedTags::OBJECT_MODEL_BASIC);
        }
        TagEdits::erase(saved, transparentTag);
        TagEdits::erase(saved, nonOccluderTag);
    }
    //player attachment tags were always rebuilt at attach, a saved one never stuck
    for (const TagEdit &savedTag : saved) {
        if (!isPlayerAttachmentTag(savedTag.hash) && !TagEdits::contains(derivedTags, savedTag.hash)) {
            TagEdits::set(tagEdits, savedTag.text, true);
        }
    }
    for (const TagEdit &derivedTag : derivedTags) {
        if (!isPlayerAttachmentTag(derivedTag.hash) && !TagEdits::contains(saved, derivedTag.hash)) {
            TagEdits::set(tagEdits, derivedTag.text, false);
        }
    }
    resolveModel(*model);
}
