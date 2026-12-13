//
// Created by Engin Manap on 13.02.2016.
//

#include "Model.h"
#include <algorithm>
#include "../Assets/AssetTreeManager.h"

#include <array>

#include "Camera/Camera.h"
#include "limonAPI/ActorInterface.h"
#include "../ImGuiHelper.h"
#include "GamePlay/APISerializer.h"
#include "Utils/HardCodedTags.h"
#include <random>
#include <Editor/Editor.h>
#include <Occlusion/RenderList.h>
#include "ModelGroup.h"
#include "Players/Player.h"
#include "Editor/Widgets/TagInput.h"
#include "Editor/Widgets/StageCoverage.h"

#ifdef CEREAL_SUPPORT
#include <cereal/archives/binary.hpp>
#endif
Model::Model(uint32_t objectID,  std::shared_ptr<AssetManager> assetManager, const float mass, const std::string &modelFile,
             bool disconnected, CullingEntry* cullingEntry, const std::string &flipAxes) :
        PhysicalRenderable(assetManager->getGraphicsWrapper(), mass, disconnected), cullingEntry(cullingEntry),
        assetManager(assetManager), name(modelFile), flipAxes(flipAxes) {
    cullingEntry->model = this;
    cullingEntry->worldObjectID = objectID;

    //this is required because the shader has fixed size arrays
    boneTransforms.resize(128);
    std::string assetKey = flipAxes.empty() ? modelFile : modelFile + "?flip" + flipAxes;
    cullingEntry->modelAsset = assetManager->loadAsset<ModelAsset>({assetKey});
    collectUnskinnedBoneIDs();//before the first setupForTime below
    //set up the rigid body
    this->triangleCount = 0;
    this->vao = 0;
    this->ebo = 0;//these are not per Model, but per Mesh, and comes from ModelAsset->MeshAsset, shared between instances
    this->centerOffset = cullingEntry->modelAsset->getCenterOffset();
    this->centerOffsetMatrix = glm::translate(glm::mat4(1.0f), centerOffset);

    btTransform baseTransform;
    baseTransform.setIdentity();
    baseTransform.setOrigin(GLMConverter::GLMToBlt(-1.0f * centerOffset));
    cullingEntry->animated = cullingEntry->modelAsset->isAnimated();
    std::map<uint32_t, btConvexHullShape *> hullMap;

    std::map<uint32_t, btTransform> btTransformMap;

    MeshMeta *meshMeta;
    std::vector<std::shared_ptr<MeshAsset>> assetMeshes = cullingEntry->modelAsset->getMeshes();

    bool hasAmbientMapInAnyMesh = false;
    for (auto iter = assetMeshes.begin(); iter != assetMeshes.end(); ++iter) {
        meshMeta = new MeshMeta();
        meshMeta->mesh = (*iter);
        meshMeta->material = cullingEntry->modelAsset->getMeshMaterial((*iter));
        if (meshMeta->material->hasAmbientMap()) {
            hasAmbientMapInAnyMesh = true;
        }
        cullingEntry->meshMetaData.push_back(meshMeta);
    }

    compoundShape = cullingEntry->modelAsset->getCompoundShapeForMass(this->mass, this->boneIdCompoundChildMap, childrenPhysicsShapes);
    motionState = new btDefaultMotionState(
            btTransform(btQuaternion(0, 0, 0, 1), GLMConverter::GLMToBlt(centerOffset)));

    btVector3 fallInertia(0, 0, 0);
    compoundShape->calculateLocalInertia(mass, fallInertia);
    btRigidBody::btRigidBodyConstructionInfo *rigidBodyConstructionInfo = new btRigidBody::btRigidBodyConstructionInfo(
            mass, motionState, compoundShape, fallInertia);
    rigidBody = new btRigidBody(*rigidBodyConstructionInfo);
    delete rigidBodyConstructionInfo;

    rigidBody->setSleepingThresholds(0.1, 0.1);
    rigidBody->setUserPointer(static_cast<GameObject *>(this));

    if(isAnimated()) {
        rigidBody->setCollisionFlags(rigidBody->getCollisionFlags() | btCollisionObject::CF_KINEMATIC_OBJECT);
        rigidBody->setActivationState(DISABLE_DEACTIVATION);
        updateAnimationGhostPresence();//before the first pose, which writes the box
        //for animated bodies, setup the first frame
        this->setupForTime(0);
    }

    refreshTags();
}

void Model::addDerivedTags(std::vector<TagEdit> &tags, bool animated, bool ambient, bool transparent) {
    if (animated && !ambient) {
        TagEdits::addUnique(tags, HardCodedTags::OBJECT_MODEL_ANIMATED);
    }
    if (transparent) {
        TagEdits::addUnique(tags, HardCodedTags::OBJECT_MODEL_TRANSPARENT);
        TagEdits::addUnique(tags, HardCodedTags::OBJECT_MODEL_NON_OCCLUDER);
    }
    if (!animated && !transparent && !ambient) {
        TagEdits::addUnique(tags, HardCodedTags::OBJECT_MODEL_BASIC);
    }
    if (ambient) {
        TagEdits::addUnique(tags, HardCodedTags::OBJECT_MODEL_AMBIENT);
    }
}

bool Model::isPlayerAttachmentTag(uint64_t tagHash) {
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

void Model::resolveMeshTags(const Material *material, bool animated, bool underPlayer, std::vector<TagEdit> &meshTags) const {
    static const std::vector<TagEdit> noEdits;
    const std::vector<TagEdit> &materialEdits = material != nullptr ? material->getTagEdits() : noEdits;
    if (material != nullptr) {
        addDerivedTags(meshTags, animated, material->hasAmbientMap(), isMaterialTransparent(*material, animated));
        TagEdits::apply(materialEdits, meshTags);
    } else {
        addDerivedTags(meshTags, animated, false, false);
    }
    TagEdits::addUnique(meshTags, this->mass > 0 ? HardCodedTags::OBJECT_MODEL_PHYSICAL : HardCodedTags::OBJECT_MODEL_STATIC);
    TagEdits::apply(tagEdits, meshTags);
    addNonOccluderForTransparentTag(meshTags, materialEdits, tagEdits);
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
        TagEdits::apply(tagEdits, meshTags);//again, a player tag the object removed stays removed
    }
}

void Model::refreshTags() {
    const bool animated = isAnimated();
    const Attachable *root = this;
    while (root->getParentObject() != nullptr) {
        root = root->getParentObject();
    }
    //attaching only ever finds the starting player, so any player root is that one
    const bool underPlayer = dynamic_cast<const Player *>(root) != nullptr;
    std::vector<TagEdit> unionTags;
    std::vector<TagEdit> meshTags;
    cullingEntry->meshTagsUniform = true;
    for (MeshMeta *meshMeta : cullingEntry->meshMetaData) {
        meshTags.clear();
        resolveMeshTags(meshMeta->material.get(), animated, underPlayer, meshTags);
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
        resolveMeshTags(nullptr, animated, underPlayer, unionTags);//nothing to render, but the API still reads the tags
    }
    std::vector<HashUtil::HashedString> hashedTags;
    hashedTags.reserve(unionTags.size());
    for (const TagEdit &unionTag : unionTags) {
        hashedTags.emplace_back(unionTag.text);
    }
    replaceTags(hashedTags);
    refreshTagMasks();
    setDirtyForFrustum();
}

void Model::refreshTagMasks() {
    if (renderTagBits == nullptr) {
        cullingEntry->tagMask = TagMask();
        for (MeshMeta *meshMeta : cullingEntry->meshMetaData) {
            meshMeta->tagMask = TagMask();
        }
        return;
    }
    cullingEntry->tagMask = renderTagBits->maskOf(getTags());
    for (MeshMeta *meshMeta : cullingEntry->meshMetaData) {
        meshMeta->tagMask = renderTagBits->maskOf(meshMeta->tagHashes);
    }
}

void Model::addModelLevelDerivedTags(std::vector<TagEdit> &derivedTags) const {
    //what the model level rules gave before routing went per mesh, only for reading maps saved with <Tags>
    const bool animated = isAnimated();
    bool hasUntouchedMesh = false;
    bool hasEditedMesh = false;
    bool untouchedAmbient = false;
    bool untouchedTransparent = false;
    for (const MeshMeta *meshMeta : cullingEntry->meshMetaData) {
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
        addDerivedTags(meshTags, animated, material.hasAmbientMap(), meshTransparent);
        TagEdits::apply(material.getTagEdits(), meshTags);
        for (const TagEdit &meshTag : meshTags) {
            TagEdits::addUnique(derivedTags, meshTag.text, meshTag.hash);
        }
    }
    if (hasUntouchedMesh || !hasEditedMesh) {
        addDerivedTags(derivedTags, animated, untouchedAmbient, untouchedTransparent);
    }
    TagEdits::addUnique(derivedTags, this->mass > 0 ? HardCodedTags::OBJECT_MODEL_PHYSICAL : HardCodedTags::OBJECT_MODEL_STATIC);
}

void Model::convertSavedTags(const std::vector<std::string> &savedTags) {
    tagEdits.clear();
    //against the old rules, the new per mesh union of a mixed model has basic, and the saved list doesn't
    std::vector<TagEdit> derivedTags;
    addModelLevelDerivedTags(derivedTags);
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
    refreshTags();
}

void Model::copyTagEditsFrom(const Model &otherModel) {
    static const uint64_t pickedObjectTag = HashUtil::hashString(HardCodedTags::PICKED_OBJECT);
    tagEdits.clear();
    for (const TagEdit &otherEdit : otherModel.tagEdits) {
        if (otherEdit.hash != pickedObjectTag) {//the copy is not the selected object, the original is
            tagEdits.push_back(otherEdit);
        }
    }
    refreshTags();
}

void Model::setupForTime(uint32_t time) {
    advanceAnimationClock(time);
    posePhysicsBody();
}

void Model::advanceAnimationClock(uint32_t time) {
    if(isAnimated() && !animationLastFramePlayed) {
        animationTime = animationTime + (time - lastSetupTime) * animationTimeScale;
        if(animationBlend) {
            animationTimeOld = animationTimeOld + (time - lastSetupTime) * animationTimeScale;
            if((float)animationTime >= (float)animationBlendTime) {
                animationBlend = false; // no need to blend anymore, the pose is fully the new animation.
            }
            //getTransformBlended reports a missing name as not finished
            animationLastFramePlayed = animationNameOldHash != 0 && animationNameHash != 0 &&
                                       cullingEntry->modelAsset->isAnimationFinished(animationNameOldHash, animationTimeOld, animationLoopedOld) &&
                                       cullingEntry->modelAsset->isAnimationFinished(animationNameHash, animationTime, animationLooped);
        } else {
            animationLastFramePlayed = cullingEntry->modelAsset->isAnimationFinished(animationNameHash, animationTime, animationLooped);
        }
        poseState = PoseState::STALE;
    }
    lastSetupTime = time;
}

void Model::collectUnskinnedBoneIDs() {
    unskinnedBoneIDs.clear();
    for (uint32_t boneID : cullingEntry->modelAsset->getUnskinnedBoneIDs()) {
        if (boneID < boneTransforms.size()) {
            unskinnedBoneIDs.push_back(boneID);
        }
    }
}

void Model::poseBoneHull(btCompoundShape *compoundShape, int childIndex, const glm::mat4 &skinningMatrix) {
    //bullet takes child transforms as rigid, a scaled basis would scale the hull margin with it. Assets in other units carry their unit scale here
    const glm::vec3 boneScale(glm::length(glm::vec3(skinningMatrix[0])), glm::length(glm::vec3(skinningMatrix[1])), glm::length(glm::vec3(skinningMatrix[2])));
    //a child placed by hand skips what setLocalScaling does for the compound's own scale. Toggling the scale around
    //the updates instead rescans every hull's points twice per tick
    const btVector3 &compoundScale = compoundShape->getLocalScaling();
    glm::mat4 rigidMatrix = skinningMatrix;
    rigidMatrix[0] /= boneScale.x;
    rigidMatrix[1] /= boneScale.y;
    rigidMatrix[2] /= boneScale.z;
    btTransform transform;
    transform.setFromOpenGLMatrix(glm::value_ptr(rigidMatrix));
    transform.setOrigin(transform.getOrigin() * compoundScale);
    btCollisionShape *childShape = compoundShape->getChildShape(childIndex);
    const btVector3 childScale = compoundScale * GLMConverter::GLMToBlt(boneScale);
    //only when a clip keys scale, the hull rescans its points on every call
    if ((childShape->getLocalScaling() - childScale).length2() > 1e-8f * childScale.length2()) {
        childShape->setLocalScaling(childScale);
    }
    compoundShape->updateChildTransform(childIndex, transform, false);
}

bool Model::connectToPhysicsWorld(btDiscreteDynamicsWorld *dynamicsWorld, int collisionGroup, int collisionMask) {
    updateAnimationGhostPresence();//one left from a detach while connected goes here
    //a stale body joins masked off, World::updateAnimatedSleepStates gives the mask back once it is posed
    const int bodyMask = animationGhost != nullptr && !isPoseCurrent() ? 0 : collisionMask;
    if (!PhysicalRenderable::connectToPhysicsWorld(dynamicsWorld, collisionGroup, bodyMask)) {
        return false;
    }
    if (animationGhost != nullptr) {
        //static and kinematic masks lack the ghost group, so only dynamic bodies and the player pair with it
        animationGhost->setUserIndex(rigidBody->getUserIndex());//or an attachment's ghost pairs with the player carrying it
        dynamicsWorld->addCollisionObject(animationGhost, ANIMATION_GHOST_COLLISION_GROUP, collisionMask);
    }
    return true;
}

bool Model::isPoseCurrent() const {
    for (const Model *model = this; model != nullptr;
         model = model->parentBoneID != -1 ? dynamic_cast<const Model *>(model->parentObject) : nullptr) {
        if (model->poseState != PoseState::CURRENT) {
            return false;
        }
    }
    return true;
}

bool Model::needsPoseForPhysics() const {
    //one that is carried around pushes sleeping bodies too, one standing still would only wake them up for nothing
    bool carried = false;
    for (const Model *model = this; model != nullptr && !carried;
         model = model->parentBoneID != -1 ? dynamic_cast<const Model *>(model->parentObject) : nullptr) {
        carried = model->getCustomAnimation() || (model->parentObject != nullptr && model->parentBoneID == -1);
    }
    return isGhostTouched(!carried);
}

bool Model::isGhostTouched(bool byAwakeOnly) const {
    if (animationGhost != nullptr) {
        for (int objectIndex = 0; objectIndex < animationGhost->getNumOverlappingObjects(); ++objectIndex) {
            const btRigidBody *otherBody = btRigidBody::upcast(animationGhost->getOverlappingObject(objectIndex));
            if (otherBody != nullptr && !otherBody->isStaticOrKinematicObject() && otherBody->hasContactResponse() &&
                (!byAwakeOnly || otherBody->isActive())) {
                return true;
            }
        }
    }
    for (const Attachable *child : children) {
        const Model *childModel = dynamic_cast<const Model *>(child);
        if (childModel != nullptr && childModel->parentBoneID != -1 && childModel->isGhostTouched(byAwakeOnly)) {
            return true;
        }
    }
    return false;
}

bool Model::disconnectFromPhysicsWorld(btDiscreteDynamicsWorld *dynamicsWorld) {
    if (!PhysicalRenderable::disconnectFromPhysicsWorld(dynamicsWorld)) {
        return false;
    }
    if (animationGhost != nullptr) {
        dynamicsWorld->removeCollisionObject(animationGhost);
    }
    return true;
}

//an animated model, or one hanging from an animated model's bone, carries a ghost of the box all its poses fit in.
//Joining and leaving the world waits for the reconnect WorldAPIAccessor::attach and detach do
void Model::updateAnimationGhostPresence() {
    const Model *boneParentModel = parentBoneID != -1 ? dynamic_cast<const Model *>(parentObject) : nullptr;
    const bool needed = isAnimated() || (boneParentModel != nullptr && boneParentModel->isAnimated());
    if (needed == (animationGhost != nullptr)) {
        return;
    }
    if (needed) {
        animationGhostShape = new btBoxShape(btVector3(1, 1, 1));
        animationGhostShape->setMargin(0.0f);//scaled to the whole bound, a margin would grow it again
        animationGhost = new btGhostObject();
        animationGhost->setCollisionShape(animationGhostShape);
        animationGhost->setCollisionFlags(animationGhost->getCollisionFlags() | btCollisionObject::CF_NO_CONTACT_RESPONSE);
        animationGhost->setUserPointer(static_cast<GameObject *>(this));
        animationGhost->setCustomDebugColor(btVector3(1, 1, 1));//brighter than the hulls it surrounds in the debug draw
    } else if (animationGhost->getBroadphaseHandle() == nullptr) {//still in the world otherwise, deleting it would leave bullet a dangling pointer
        delete animationGhost;
        animationGhost = nullptr;
        delete animationGhostShape;
        animationGhostShape = nullptr;
    }
}

bool Model::computeAnimationGhostBox(const glm::vec3 &poseMin, const glm::vec3 &poseMax, glm::vec3 &outMin, glm::vec3 &outMax) const {
    glm::vec3 boxMin(std::numeric_limits<float>::max());
    glm::vec3 boxMax(std::numeric_limits<float>::lowest());
    if (isAnimated()) {
        const ClipBounds *clipBounds = cullingEntry->modelAsset->getClipBounds(animationNameHash);
        if (clipBounds == nullptr) {
            return false;
        }
        glm::mat4 compoundToWorld;
        rigidBody->getWorldTransform().getOpenGLMatrix(glm::value_ptr(compoundToWorld));
        //baked at scale 1 in the compound's own frame, the compound scales its children the same way
        const glm::vec3 scale = GLMConverter::BltToGLM(compoundShape->getLocalScaling());
        const float hullMargin = compoundShape->getNumChildShapes() > 0 ? compoundShape->getChildShape(0)->getMargin() : 0.0f;
        clipBounds->growByPoseBox(compoundToWorld, scale, hullMargin, boxMin, boxMax);
        if (animationBlend) {
            //a blend can leave both clips' boxes, the last pose covers the tick it was taken
            const ClipBounds *oldClipBounds = cullingEntry->modelAsset->getClipBounds(animationNameOldHash);
            if (oldClipBounds != nullptr) {
                oldClipBounds->growByPoseBox(compoundToWorld, scale, hullMargin, boxMin, boxMax);
            }
            boxMin = glm::min(boxMin, poseMin);
            boxMax = glm::max(boxMax, poseMax);
        }
    } else {
        const Model *parentModel = dynamic_cast<const Model *>(parentObject);
        if (parentModel == nullptr ||
            !parentModel->getBoneRangeBox(parentBoneID, glm::length(transformation.getTranslateSingle()), glm::length((poseMax - poseMin) * 0.5f), boxMin, boxMax)) {
            return false;
        }
        if (parentModel->animationBlend) {
            boxMin = glm::min(boxMin, poseMin);//a blend can leave both clips' ranges, the last pose covers the tick it was taken
            boxMax = glm::max(boxMax, poseMax);
        }
    }
    outMin = boxMin;
    outMax = boxMax;
    return true;
}

bool Model::getBoneRangeBox(int32_t boneID, float offsetFromBone, float attachmentRadius, glm::vec3 &outMin, glm::vec3 &outMax) const {
    const ClipBounds *clipBounds = cullingEntry->modelAsset->getClipBounds(animationNameHash);
    if (clipBounds == nullptr) {
        return false;
    }
    //the frame a bone attachment pivots on. poseBones gives centerOffset to hull and unskinned bones only
    glm::mat4 boneSpaceToWorld = transformation.getWorldTransform();
    if (boneIdCompoundChildMap.count((uint32_t) boneID) != 0 ||
        std::find(unskinnedBoneIDs.begin(), unskinnedBoneIDs.end(), (uint32_t) boneID) != unskinnedBoneIDs.end()) {
        boneSpaceToWorld = boneSpaceToWorld * centerOffsetMatrix;
    }
    glm::vec3 boxMin(std::numeric_limits<float>::max());
    glm::vec3 boxMax(std::numeric_limits<float>::lowest());
    if (!clipBounds->growByBoneRange(boneID, boneSpaceToWorld, boxMin, boxMax)) {
        return false;
    }
    if (animationBlend) {
        const ClipBounds *oldClipBounds = cullingEntry->modelAsset->getClipBounds(animationNameOldHash);
        if (oldClipBounds != nullptr) {
            oldClipBounds->growByBoneRange(boneID, boneSpaceToWorld, boxMin, boxMax);
        }
    }
    //it turns with the bone, so a sphere of its offset from the bone plus its own size covers every turn
    float boneScale = 1.0f;
    std::map<uint32_t, Transformation *>::const_iterator boneFrame = exposedBoneTransforms.find((uint32_t) boneID);
    if (boneFrame != exposedBoneTransforms.end()) {
        const glm::vec3 frameScale = glm::abs(boneFrame->second->getScale());
        boneScale = std::max(frameScale.x, std::max(frameScale.y, frameScale.z));
    }
    const float radius = offsetFromBone * boneScale + attachmentRadius;
    outMin = boxMin - glm::vec3(radius);
    outMax = boxMax + glm::vec3(radius);
    return true;
}

bool Model::hangsFromAnimatedBone() const {
    const Model* boneParentModel = parentBoneID != -1 ? dynamic_cast<const Model*>(parentObject) : nullptr;
    return boneParentModel != nullptr && boneParentModel->isAnimated();
}

void Model::posePhysicsBody() {
    Model* boneParentModel = parentBoneID != -1 ? dynamic_cast<Model*>(parentObject) : nullptr;
    if (boneParentModel != nullptr) {
        boneParentModel->posePhysicsBody();//writes this body too when its own changes
    }
    poseBones();
    if (poseState == PoseState::BONES_CURRENT) {
        writeOwnHulls();
        writeAttachmentBodies();
    }
    if (hangsFromAnimatedBone()) {
        PhysicalRenderable::updatePhysicsFromTransform();//an API or editor move of this one reaches its body only here
    }
}

void Model::writeOwnHulls() {
    if (poseState != PoseState::BONES_CURRENT) {
        return;
    }
    //poseBones keeps the bones with centerOffset in, bullet wants the skinning matrix itself
    const glm::mat4 withoutCenterOffset = glm::translate(glm::mat4(1.0f), -centerOffset);
    for (const std::pair<const uint32_t, uint32_t>& boneChild : boneIdCompoundChildMap) {
        if (boneChild.first >= boneTransforms.size()) {
            continue;
        }
        poseBoneHull(compoundShape, boneChild.second, withoutCenterOffset * boneTransforms[boneChild.first]);
    }
    compoundShape->recalculateLocalAabb();
    updateAABB();
    poseState = PoseState::CURRENT;
}

void Model::writeAttachmentBodies() {
    for (Attachable* child : children) {
        Model* childModel = dynamic_cast<Model*>(child);
        if (childModel == nullptr || childModel->parentBoneID == -1) {
            continue;
        }
        childModel->PhysicalRenderable::updatePhysicsFromTransform();
        childModel->poseBones();
        childModel->writeOwnHulls();
        childModel->writeAttachmentBodies();
    }
}

void Model::poseBones() {
    // we might need to evaluate a pose, if an attachment to a bone exists. In that case, parent pose needs to be updated for child to actually follow
    Model* boneParentModel = parentBoneID != -1 ? dynamic_cast<Model*>(parentObject) : nullptr;
    if(boneParentModel != nullptr) {
        boneParentModel->poseBones();
    }
    if(poseState == PoseState::STALE) {
        if(animationBlend) {
            float blendFactor = std::min(1.0f, (float)animationTime / (float)animationBlendTime);
            if ((animationNameOldHash == 0) != (animationNameHash == 0)) {
                std::cerr << "Animation blend fail, " << (animationNameOldHash == 0 ? "old" : "new") << " animation not found" << std::endl;
            }
            cullingEntry->modelAsset->getTransformBlended(animationNameOldHash, animationTimeOld, animationLoopedOld,
                                            animationNameHash, animationTime, animationLooped,
                                            blendFactor, boneTransforms);
        } else {
            cullingEntry->modelAsset->getTransform(animationNameHash, animationTime, animationLooped, boneTransforms);
        }
        for (const std::pair<const uint32_t, uint32_t>& boneChild : boneIdCompoundChildMap) {
            if (boneChild.first >= boneTransforms.size()) {
                continue;
            }
            boneTransforms[boneChild.first] = centerOffsetMatrix * boneTransforms[boneChild.first];
        }
        for (uint32_t boneID : unskinnedBoneIDs) {
            boneTransforms[boneID] = centerOffsetMatrix * boneTransforms[boneID];//like the hull bones above, or a bone attachment pivots off by centerOffset
        }
        poseState = PoseState::BONES_CURRENT;
        placeAttachments();
    }
}

void Model::placeAttachments() {
    for (auto boneIterator = exposedBoneTransforms.begin();
         boneIterator != exposedBoneTransforms.end(); ++boneIterator) {
        glm::vec3 temp1;//these are not used
        glm::vec4 temp2;
        glm::vec3 translate, scale;
        glm::quat orientation;

        bool decomposed [[gnu::unused]] = glm::decompose(this->transformation.getWorldTransform() * boneTransforms[boneIterator->first] * glm::inverse(cullingEntry->modelAsset->getBoneBindOffset(boneIterator->first)), scale, orientation, translate, temp1, temp2);//the bone's own frame, see getAttachmentTransform
#ifndef NDEBUG
        if (!decomposed) {
            std::cerr << "Bone " << boneIterator->first << " of " << name << " has a singular frame, anything attached to it gets NaN." << std::endl;
        }
#endif
        exposedBoneTransforms[boneIterator->first]->setTransformations(translate,scale, orientation);
    }
}

void Model::renderWithProgram(std::shared_ptr<GraphicsProgram> program, uint32_t lodLevel) {
    for (auto iter = cullingEntry->meshMetaData.begin(); iter != cullingEntry->meshMetaData.end(); ++iter) {

        if (isAnimated()) {
            //set all of the bones to unitTransform for testing
            program->setUniformArray("boneTransformArray[0]", boneTransforms);
            program->setUniform("isAnimated", true);
        } else {
            program->setUniform("isAnimated", false);
        }
        if(program->isMaterialRequired()) {
            (*iter)->material->activateTextures(graphicsWrapper);
        }
        uint32_t meshLodLevel = (*iter)->mesh->getSimplestLodLevel(lodLevel);
        //every level sits in the same ebo, without the offset a level draws the start of LOD0. The pointer is a byte offset
        const uint16_t *levelStart = reinterpret_cast<const uint16_t *>((uintptr_t) ((*iter)->mesh->getOffsets()[meshLodLevel] * sizeof(uint16_t)));
        graphicsWrapper->render(program->getID(), (*iter)->mesh->getVao(), (*iter)->mesh->getEbo(), (*iter)->mesh->getTriangleCount()[meshLodLevel] * 3, levelStart);
    }
}

RenderList Model::convertSingleModelToRenderList(uint32_t lodLevel, float depth, int32_t rigIdOverride) const {
    RenderList renderList;

    for (auto iter = cullingEntry->meshMetaData.begin(); iter != cullingEntry->meshMetaData.end(); ++iter) {
        renderList.addMeshMaterial((*iter)->material, (*iter)->mesh, *cullingEntry, lodLevel, depth, rigIdOverride);
    }
    renderList.finalize();
    return renderList;
}

bool Model::fillObjects(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *objectsNode) const {
    if(this->temporary) {
        return false;//don't save objects if they are temporary
    }
    tinyxml2::XMLElement *objectElement = document.NewElement("Object");
    objectsNode->InsertEndChild(objectElement);

    tinyxml2::XMLElement *currentElement = document.NewElement("File");
    currentElement->SetText(name.c_str());
    objectElement->InsertEndChild(currentElement);

    if (!flipAxes.empty()) {
        currentElement = document.NewElement("Flip");
        currentElement->SetText(flipAxes.c_str());
        objectElement->InsertEndChild(currentElement);
    }

    if(isAnimated()) {
        currentElement = document.NewElement("Animation");
        currentElement->SetText(animationName.c_str());
        objectElement->InsertEndChild(currentElement);
    }
    currentElement = document.NewElement("Disconnected");
    if(disconnected) {
        currentElement->SetText("True");
    } else {
        currentElement->SetText("False");
    }
    objectElement->InsertEndChild(currentElement);
    if(AIActor != nullptr) {
        APISerializer::serializeActorInterface(*AIActor,document, objectElement);
    }

    currentElement = document.NewElement("Mass");
    currentElement->SetText(mass);
    objectElement->InsertEndChild(currentElement);

    currentElement = document.NewElement("ID");
    currentElement->SetText(getWorldObjectID());
    objectElement->InsertEndChild(currentElement);

    if(this->parentObject != nullptr) {
        GameObject* parent = dynamic_cast<GameObject*>(this->parentObject);
        if(parent != nullptr) {
            currentElement = document.NewElement("ParentID");
            currentElement->SetText(std::to_string(parent->getWorldObjectID()).c_str());
            objectElement->InsertEndChild(currentElement);
        }
        if(parentBoneID != -1) {
            currentElement = document.NewElement("ParentBoneID");
            currentElement->SetText(std::to_string(parentBoneID).c_str());
            objectElement->InsertEndChild(currentElement);
        }
    }

    if(stepOnSound) {
        currentElement = document.NewElement("StepOnSound");
        currentElement->SetText(stepOnSound->getName().c_str());
        objectElement->InsertEndChild(currentElement);
    }
    // We can save world transform, or transform relative to parent. But the decision is not as simple as
    // If parent -> local because we have 2 other concerns,
    // 1) Model groups don't actually have a parent, they are located by averaging all objects in group
    // 2) Custom animation is not a parent, but it changes the transform by acting as if
    const GameObject* parentGameObject = dynamic_cast<const GameObject*>(this->parentObject);
    const bool saveLocal = parentGameObject != nullptr && parentGameObject->getTypeID() != GameObject::ObjectTypes::MODEL_GROUP;
    //if part of custom animation, the original position is at the transform parent. Serialize that
    const Transformation* transformationToSave = customAnimation ? transformation.getParentTransform() : &transformation;
    if(saveLocal) {
        transformationToSave->serializeLocal(document, objectElement);
    } else {
        transformationToSave->serialize(document, objectElement);
    }

    //Material customizations
    const std::vector<MeshMaterialOverride> meshMaterialMap = getNewMeshMaterials();
    if (!meshMaterialMap.empty()) {
        tinyxml2::XMLElement *childrenNode = document.NewElement("MeshMaterialList");
        tinyxml2::XMLElement *childrenCountNode = document.NewElement("Count");
        childrenCountNode->SetText(std::to_string(meshMaterialMap.size()).c_str());
        childrenNode->InsertEndChild(childrenCountNode);
        objectElement->InsertEndChild(childrenNode);
        for (const MeshMaterialOverride& meshMaterial:meshMaterialMap) {
            tinyxml2::XMLElement *childNode = document.NewElement("MeshMaterial");
            childNode->SetAttribute("MeshName", meshMaterial.meshName.c_str());
            childNode->SetAttribute("BaseHash", static_cast<uint64_t>(meshMaterial.baseMaterialHash));
            childNode->SetAttribute("Ordinal", meshMaterial.ordinal);
            childNode->SetAttribute("MaterialKey", meshMaterial.materialKey.c_str());//content is in the world's <Materials>
            childrenNode->InsertEndChild(childNode);
        }
    }

    //only the edits, a resolved list can't tell a tag added to every mesh from one most meshes already had.
    //Written even when empty, an object without the element is read as an old map with <Tags>
    tinyxml2::XMLElement *tagEditsNode = document.NewElement("TagEdits");
    for (const TagEdit &tagEdit : tagEdits) {
        if (tagEdit.text != HardCodedTags::PICKED_OBJECT) {//editor selection, it is not part of the object
            tinyxml2::XMLElement *tagEditNode = document.NewElement("TagEdit");
            tagEditNode->SetAttribute("Added", tagEdit.added ? 1 : 0);
            tagEditNode->SetText(tagEdit.text.c_str());
            tagEditsNode->InsertEndChild(tagEditNode);
        }
    }
    objectElement->InsertEndChild(tagEditsNode);
    return true;
}

uint32_t Model::getAIID() {
    if(AIActor == nullptr) {
        return 0;
    }
    return this->AIActor->getWorldID();
}



//the same scale the visibility pass multiplies level distances with, so a distance printed here is the one it
//switches at
float Model::getLodObjectScale() const {
    glm::vec3 scale = this->transformation.getScale();
    return std::max(std::abs(scale.x), std::max(std::abs(scale.y), std::abs(scale.z)));
}

static const char *lodSkipReasonText(LodSkipReason reason) {
    switch (reason) {
        case LodSkipReason::NO_GAIN: return "not built: saves too few triangles over the step before it, or for a shadow level over this step's textured level";
        case LodSkipReason::NOTHING_FITS: return "not built: even the smallest simplification breaks a limit at this size";
        case LodSkipReason::EMPTY: return "not built: simplifies away to nothing";
        default: return "not built";
    }
}

//one model is edited at a time, so the preview shared by the LOD and bone sections keeps its state here. It
//starts over when another object is selected
struct ModelPreviewPanelState {
    uint32_t objectID = 0xFFFFFFFF;
    int32_t level = 0;
    bool openRequested = false;     //the LOD table picked a level
    bool boneSectionOpen = false;   //last frame's, the preview is drawn above the bone section
    ModelPreviewPlayback playback;
};
static ModelPreviewPanelState previewPanel;

//the name a mesh LOD index has everywhere in the panel, so the table rows and the preview slider read the same.
//Shadow levels come after every textured one, that is the order the meshes hold them in
static std::string lodMeshName(const LodLadder &ladder, uint32_t meshIndex) {
    if (meshIndex == 0) {
        return "Original";
    }
    const std::vector<LodStep> &steps = ladder.getSteps();
    for (size_t step = 0; step < steps.size(); ++step) {
        if (steps[step].structure.built && steps[step].structure.meshLodIndex == meshIndex) {
            return "LOD" + std::to_string(step + 1);
        }
        if (steps[step].welded.built && steps[step].welded.meshLodIndex == meshIndex) {
            return "LOD" + std::to_string(step + 1) + " shadow";
        }
    }
    return "LOD?";
}

//shapes, not colours, so they read for everyone. ImGuiHelper loads these glyphs, the font's default range stops at 0xFF
static const char *LOD_MARKER_STOPPED = "\xE2\x96\xB2";       //U+25B2 triangle, the limit that refused the next coarser candidate
static const char *LOD_MARKER_MESHES_REFUSED = "\xE2\x99\xA6";//U+2666 diamond, a limit that refused one of the meshes when none passed
static const char *LOD_MARKER_MESH_ALONE = "\xE2\x97\x8B";     //U+25CB circle, a value one mesh showed on its own

//the widest a measured value gets, a value and its two markers
static float lodValueSlotWidth() {
    const std::string stoppedSlot = std::string("000.0") + LOD_MARKER_MESH_ALONE + LOD_MARKER_STOPPED;
    const std::string refusedSlot = std::string("000.0") + LOD_MARKER_MESH_ALONE + LOD_MARKER_MESHES_REFUSED;
    return std::max(ImGui::CalcTextSize(stoppedSlot.c_str()).x, ImGui::CalcTextSize(refusedSlot.c_str()).x);
}

//a number right aligned in a slot as wide as the widest value it can hold, so the boxes after it line up across
//rows. The default font is not monospaced, padding with spaces would not do it. Only relative steps: inside a
//table cell SameLine with an x adds the cell offset again and pushes the next item out of the cell
static void putAlignedValue(const char *text) {
    const float slotWidth = lodValueSlotWidth();
    const float textWidth = ImGui::CalcTextSize(text).x;
    ImGui::Dummy(ImVec2(std::max(0.0f, slotWidth - textWidth), 0.0f));
    ImGui::SameLine(0.0f, 0.0f);
    ImGui::TextUnformatted(text);
    ImGui::SameLine();
}

//wide enough for a four digit value. Every input in the table gets this, so a narrow panel scrolls the table
//rather than squeezing a box to nothing
static float lodInputWidth() {
    return ImGui::CalcTextSize("0000").x + ImGui::GetStyle().FramePadding.x * 2.0f;
}

//one limit of one level: what was measured with its markers, then the limit. refusalMarker is null when this limit refused nothing
static void putLodLimitCell(const char *inputId, float measured, bool measuredKnown, const char *refusalMarker,
                            const char *meshAloneTooltip, float currentLimit, float *editedLimit, bool &committed) {
    const char *refusalText = refusalMarker != nullptr ? refusalMarker : "";
    char text[32];
    if (!measuredKnown) {
        snprintf(text, sizeof(text), "-%s", refusalText);
    } else {
        snprintf(text, sizeof(text), "%.1f%s%s", measured, meshAloneTooltip != nullptr ? LOD_MARKER_MESH_ALONE : "", refusalText);
    }
    putAlignedValue(text);
    if (measuredKnown && meshAloneTooltip != nullptr && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", meshAloneTooltip);
    }
    if (editedLimit == nullptr) {
        //a shadow level is judged with its textured level's limits, they are edited on that row
        if (currentLimit < 0.0f) {
            ImGui::TextDisabled("off");
        } else {
            ImGui::TextDisabled("%.0f", currentLimit);
        }
        return;
    }
    ImGui::SetNextItemWidth(lodInputWidth());
    ImGui::InputFloat(inputId, editedLimit, 0.0f, 0.0f, currentLimit < 0.0f ? "off" : "%.0f");
    //only once the box is finished with. Committing on every keystroke rebuilds the model for the 3 of a 32
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        committed = true;
    } else if (!ImGui::IsItemActive()) {
        *editedLimit = currentLimit;//follow the asset while nobody is typing
    }
}

void Model::putLodTableInGui(ImGuiResult &result, std::vector<float> &editedTrianglePercents,
                             std::vector<std::array<float, 7>> &editedStepSettings) {
    const LodLadder &ladder = cullingEntry->modelAsset->getLodLadder();
    const std::vector<LodStep> &steps = ladder.getSteps();
    const uint32_t originalTriangleCount = ladder.getOriginalTriangleCount();
    //fixed widths sized to what a cell holds, and a horizontal scrollbar when the panel is narrower. Stretched
    //columns shrank the limit boxes to nothing in a narrow inspector
    const ImGuiStyle &style = ImGui::GetStyle();
    const float inputWidth = lodInputWidth();
    const float limitWidth = lodValueSlotWidth() + style.ItemSpacing.x + inputWidth;
    const uint32_t COLUMN_COUNT = 11;
    const char *headers[COLUMN_COUNT] = {"Level", "Size px", "Distance m", "Triangles", "Share %", "Surface", "Outline", "Holes", "Filled", "Texture", "Normal"};
    const float contentWidths[COLUMN_COUNT] = {ImGui::CalcTextSize("0: LOD3 shadow ~").x, inputWidth, inputWidth, ImGui::CalcTextSize("0000000").x,
                                               inputWidth + style.ItemSpacing.x + ImGui::CalcTextSize("forced").x,
                                               limitWidth, limitWidth, limitWidth, limitWidth, limitWidth, limitWidth};
    size_t rowCount = 2 + steps.size();//header and original
    for (size_t step = 0; step < steps.size(); ++step) {
        if (steps[step].welded.built || steps[step].welded.skipReason != LodSkipReason::NONE) {
            rowCount++;
        }
    }
    const float tableHeight = (float) rowCount * ImGui::GetFrameHeightWithSpacing() + style.ScrollbarSize + style.CellPadding.y * 2.0f;
    const ImGuiTableFlags flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit |
                                  ImGuiTableFlags_ScrollX;
    if (!ImGui::BeginTable("lodLevels", COLUMN_COUNT, flags, ImVec2(0.0f, tableHeight))) {
        return;
    }
    for (uint32_t column = 0; column < COLUMN_COUNT; ++column) {
        float width = std::max(contentWidths[column], ImGui::CalcTextSize(headers[column]).x);
        ImGui::TableSetupColumn(headers[column], ImGuiTableColumnFlags_WidthFixed, width);
    }
    ImGui::TableHeadersRow();

    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    if (ImGui::Selectable("0: Original", previewPanel.level == 0)) {
        previewPanel.level = 0;
        previewPanel.openRequested = true;
    }
    ImGui::TableSetColumnIndex(3);
    ImGui::Text("%u", originalTriangleCount);

    const float objectScale = getLodObjectScale() * ladder.getSwitchDistanceFactor();
    const uint32_t LIMIT_COUNT = 6;
    const uint32_t FIRST_SHADING_LIMIT = 4;//a shadow level is only judged on what a depth pass can show, the limits before this
    const LodLimitKind kinds[LIMIT_COUNT] = {LodLimitKind::SURFACE, LodLimitKind::OUTLINE, LodLimitKind::HOLES,
                                             LodLimitKind::FILLED, LodLimitKind::TEXTURE, LodLimitKind::NORMAL};
    const char *inputIds[LIMIT_COUNT] = {"##surface", "##outline", "##holes", "##filled", "##texture", "##normal"};
    //textured levels first and shadow levels after, the order the meshes hold them, so a row's number is the
    //preview's number. A step that could not be built keeps its row: it is worth seeing and worth retargeting
    for (size_t pass = 0; pass < 2; ++pass) {
        const bool shadowPass = pass == 1;
        for (size_t step = 0; step < steps.size(); ++step) {
            const LodStep &entry = steps[step];
            const LodStep::Outcome &outcome = shadowPass ? entry.welded : entry.structure;
            if (shadowPass && !outcome.built && outcome.skipReason == LodSkipReason::NONE) {
                continue;//never searched, this step has no shadow twin. Its settings live on the textured row
            }
            ImGui::PushID((int) (step + pass * steps.size()));
            ImGui::TableNextRow();

            ImGui::TableSetColumnIndex(0);
            std::string levelName = "LOD" + std::to_string(step + 1) + (shadowPass ? " shadow" : "");
            std::string label = outcome.built ? std::to_string(outcome.meshLodIndex) + ": " + levelName : levelName;
            if (outcome.clipped) {
                label += " ~";
            }
            if (outcome.built) {
                if (ImGui::Selectable(label.c_str(), previewPanel.level == (int32_t) outcome.meshLodIndex)) {
                    previewPanel.level = (int32_t) outcome.meshLodIndex;
                    previewPanel.openRequested = true;
                }
                if (outcome.clipped && ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Checked below its real screen size, LOD_calibrationMaxResolution capped the render.");
                }
            } else {
                ImGui::TextDisabled("%s", label.c_str());
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", lodSkipReasonText(outcome.skipReason));
                }
            }

            const std::array<float, 7> currentSettings = {entry.presence, entry.limits.surface, entry.limits.outline,
                                                          entry.limits.holes, entry.limits.filled, entry.limits.texture,
                                                          entry.limits.normal};
            if (!shadowPass && editedStepSettings.size() <= step) {
                editedStepSettings.resize(step + 1, currentSettings);
            }
            bool settingsCommitted = false;

            ImGui::TableSetColumnIndex(1);
            if (shadowPass) {
                ImGui::TextDisabled("%.1f", entry.presence);
            } else {
                ImGui::SetNextItemWidth(lodInputWidth());
                ImGui::InputFloat("##presence", &editedStepSettings[step][0], 0.0f, 0.0f, "%.1f");
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                    settingsCommitted = true;
                } else if (!ImGui::IsItemActive()) {
                    editedStepSettings[step][0] = currentSettings[0];
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Used once the model's largest side covers fewer pixels than this on the reference screen. The limits are judged at this size");
                }
            }

            ImGui::TableSetColumnIndex(2);
            if (shadowPass) {
                ImGui::TextDisabled("%.0f", entry.distance * objectScale);
            } else {
                ImGui::Text("%.0f", entry.distance * objectScale);
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Where this object, at its scale, switches. Change Size px or the switch distance factor to move it");
                }
            }

            ImGui::TableSetColumnIndex(3);
            if (outcome.built) {
                ImGui::Text("%u", outcome.triangleCount);
            } else {
                ImGui::TextDisabled("-");
            }

            ImGui::TableSetColumnIndex(4);
            if (shadowPass) {
                if (outcome.built) {
                    ImGui::Text("%.0f", outcome.achievedRatio * 100.0f);
                } else {
                    ImGui::TextDisabled("-");
                }
            } else {
                //each step has to stay between its neighbours, or the ladder would go backwards. The gain heuristic
                //does not apply to a number that was typed here, so the bounds are just the neighbours
                float currentPercent = outcome.built && originalTriangleCount != 0
                                       ? 100.0f * (float) outcome.triangleCount / (float) originalTriangleCount : 100.0f;
                float finerPercent = 100.0f;
                if (step > 0 && originalTriangleCount != 0 && steps[step - 1].structure.built) {
                    finerPercent = 100.0f * (float) steps[step - 1].structure.triangleCount / (float) originalTriangleCount;
                }
                float coarserPercent = 0.1f;
                if (step + 1 < steps.size() && originalTriangleCount != 0 && steps[step + 1].structure.built) {
                    coarserPercent = 100.0f * (float) steps[step + 1].structure.triangleCount / (float) originalTriangleCount;
                }
                if (editedTrianglePercents.size() <= step) {
                    editedTrianglePercents.resize(step + 1, currentPercent);
                }
                ImGui::SetNextItemWidth(lodInputWidth());
                ImGui::InputFloat("##share", &editedTrianglePercents[step], 0.0f, 0.0f, "%.0f");
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                    //clamped rather than refused, so a number typed past a neighbour still does something sensible
                    float requested = std::min(std::max(editedTrianglePercents[step], coarserPercent), finerPercent);
                    editedTrianglePercents[step] = requested;
                    result.lodPanel.triangleTargetLevel = (int32_t) step;
                    result.lodPanel.triangleTargetRatio = requested / 100.0f;
                } else if (!ImGui::IsItemActive()) {
                    editedTrianglePercents[step] = currentPercent;
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Typing a share forces this level to it, overriding its limits. Allowed %.1f%% to %.1f%%.",
                                      coarserPercent, finerPercent);
                }
                ImGui::SameLine();
                if (entry.userSet) {
                    ImGui::TextUnformatted("forced");
                } else {
                    ImGui::TextDisabled("/ %.0f", entry.triangleTarget * 100.0f);
                }
            }

            //a shadow level is only judged on what a depth pass can show
            const bool measuredKnown = outcome.built;
            const LodLimitKind stoppedBy = outcome.built || outcome.skipReason == LodSkipReason::NOTHING_FITS
                                           ? outcome.stoppedBy : LodLimitKind::NONE;
            const uint32_t meshRefusals = outcome.skipReason == LodSkipReason::NOTHING_FITS ? outcome.meshRefusals : 0;
            const float measuredValues[LIMIT_COUNT] = {outcome.measured.surface, outcome.measured.outline, outcome.measured.holes,
                                                       outcome.measured.filled, outcome.measured.texture, outcome.measured.normal};
            std::string meshAloneTooltip;
            const std::vector<std::shared_ptr<MeshAsset>> &modelMeshes = cullingEntry->modelAsset->getMeshes();
            if (outcome.filledByMesh >= 0 && (size_t) outcome.filledByMesh < modelMeshes.size()) {
                meshAloneTooltip = "Mesh " + modelMeshes[outcome.filledByMesh]->getName() + " fills this much on its own. "
                                   "In the whole model another mesh hides it, it shows once that one is transparent";
            }
            for (uint32_t limit = 0; limit < LIMIT_COUNT; ++limit) {
                ImGui::TableSetColumnIndex(5 + (int) limit);
                if (shadowPass && limit >= FIRST_SHADING_LIMIT) {
                    ImGui::TextDisabled("-");
                    continue;
                }
                const bool filledFromMesh = kinds[limit] == LodLimitKind::FILLED && !meshAloneTooltip.empty();
                const char *refusalMarker = nullptr;
                if (stoppedBy == kinds[limit]) {
                    refusalMarker = LOD_MARKER_STOPPED;
                } else if ((meshRefusals & (1u << (uint32_t) kinds[limit])) != 0) {
                    refusalMarker = LOD_MARKER_MESHES_REFUSED;
                }
                putLodLimitCell(inputIds[limit], measuredValues[limit], measuredKnown, refusalMarker,
                                filledFromMesh ? meshAloneTooltip.c_str() : nullptr,
                                currentSettings[limit + 1], shadowPass ? nullptr : &editedStepSettings[step][limit + 1],
                                settingsCommitted);
            }
            if (settingsCommitted) {
                //the whole step goes, so a request never mixes a typed value with one still being typed elsewhere
                result.lodPanel.stepSettingsLevel = (int32_t) step;
                result.lodPanel.stepPresence = editedStepSettings[step][0];
                result.lodPanel.stepLimits.surface = editedStepSettings[step][1];
                result.lodPanel.stepLimits.outline = editedStepSettings[step][2];
                result.lodPanel.stepLimits.holes = editedStepSettings[step][3];
                result.lodPanel.stepLimits.filled = editedStepSettings[step][4];
                result.lodPanel.stepLimits.texture = editedStepSettings[step][5];
                result.lodPanel.stepLimits.normal = editedStepSettings[step][6];
            }
            ImGui::PopID();
        }
    }
    ImGui::EndTable();
    ImGui::TextDisabled("Measured, then the limit, in pixels at the level's size. * marks the limit that stopped the level: raise it for more simplification. ~ means it was checked at reduced resolution. Click a level to preview it.");
}

void Model::putLodPanelInGui(ImGuiResult &result, const ImGuiRequest &request, bool isLimonModel) {
    const LodLadder &ladder = cullingEntry->modelAsset->getLodLadder();
    const std::vector<LodStep> &steps = ladder.getSteps();
    if (steps.empty()) {
        ImGui::Text("No LOD step was configured, everything renders at the original.");
    }

    //the panel keeps its own copy, so a half typed number never reaches the asset
    static uint32_t editedObjectID = 0xFFFFFFFF;
    //what is in the triangle boxes while they are being typed into, so a half finished number never commits
    static std::vector<float> editedTrianglePercents;
    //the same for each step's presence, six limits and distance, in that order
    static std::vector<std::array<float, 7>> editedStepSettings;
    static float editedSwitchDistanceFactor = 1.0f;
    if (editedObjectID != this->getWorldObjectID()) {
        editedObjectID = this->getWorldObjectID();
        editedTrianglePercents.clear();
        editedStepSettings.clear();
    }

    ImGui::SetNextItemWidth(lodInputWidth());
    ImGui::InputFloat("Switch distance factor", &editedSwitchDistanceFactor, 0.0f, 0.0f, "%.2f");
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        if (editedSwitchDistanceFactor > 0.0f) {
            result.lodPanel.switchDistanceFactor = editedSwitchDistanceFactor;
        }
    } else if (!ImGui::IsItemActive()) {
        editedSwitchDistanceFactor = ladder.getSwitchDistanceFactor();
    }
    ImGui::SameLine();
    ImGuiHelper::ShowHelpMarker("Every level of this model is used this many times farther, as if the model was this much bigger on screen. Above 1 keeps it finer. The levels themselves don't change, and the project steps still apply.");

    if (ladder.hasOverrides()) {
        ImGui::TextWrapped("This model controls its own LOD settings, the project options don't apply to it.");
        if (ImGui::Button("Back to project defaults")) {
            result.lodPanel.clearOverrides = true;
            editedObjectID = 0xFFFFFFFF;//so the next frame re-reads what the asset ended up with
        }
    } else {
        ImGui::TextWrapped("Using the project LOD settings. Editing any value below makes this model control its own.");
    }
    putLodTableInGui(result, editedTrianglePercents, editedStepSettings);

    //the level next to the original at a size the developer picks, magnified so the difference is visible
    //without resampling it away
    static int32_t comparisonSize = 48;
    if (request.renderLodComparison && previewPanel.level > 0) {
        ImGui::SliderInt("Compare at px", &comparisonSize, 8, 256);
        LodComparisonImages comparison = request.renderLodComparison(this, previewPanel.level, (uint32_t) comparisonSize);
        float magnifiedSize = std::min(ImGui::GetContentRegionAvail().x * 0.45f, 220.0f);
        ImVec2 imageSize(magnifiedSize, magnifiedSize);
        ImGui::Text("Level %d and the original at %d px", previewPanel.level, comparisonSize);
        if (comparison.levelImage != nullptr && comparison.levelImage->texture != nullptr) {
            ImGui::Image((ImTextureID)(intptr_t)comparison.levelImage, imageSize, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
        }
        ImGui::SameLine();
        if (comparison.originalImage != nullptr && comparison.originalImage->texture != nullptr) {
            ImGui::Image((ImTextureID)(intptr_t)comparison.originalImage, imageSize, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
        }
    }

    //edits stay in memory until saved here or by a world save. A converted model rewrites its limonmodel
    if (cullingEntry->modelAsset->hasUnsavedChanges()) {
        ImGui::TextWrapped("Unsaved changes, lost on reload unless saved here or with the world.");
    }
    //keyed by object, not reset with editedObjectID: that one is also cleared to re-read after a triangle commit
    static uint32_t savePendingObjectID = 0xFFFFFFFF;
    if (savePendingObjectID != this->getWorldObjectID()) {
        if (ImGui::Button("Save changes to disk")) {
            if (isLimonModel) {
                savePendingObjectID = this->getWorldObjectID();
            } else {
                result.lodPanel.saveChanges = true;
            }
        }
    } else {
        ImGui::TextWrapped("Overwrites the model in the game data. There is no undo.");
        if (ImGui::Button("Overwrite the file")) {
            result.lodPanel.saveChanges = true;
            savePendingObjectID = 0xFFFFFFFF;
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            savePendingObjectID = 0xFFFFFFFF;
        }
    }

    if (ImGui::Button("Recalibrate")) {
        result.lodPanel.recalibrate = true;
    }
    ImGui::SameLine();
    ImGuiHelper::ShowHelpMarker("Rebuilds the steps and rewrites the cached result beside the asset. The map picks them up on the next frame.");
}

void Model::putPreviewInGui(const ImGuiRequest &request, ImGuiResult &result) {
    //drawn before the LOD and bone sections, so this is the first to see a new selection
    if (previewPanel.objectID != this->getWorldObjectID()) {
        previewPanel = ModelPreviewPanelState();
        previewPanel.objectID = this->getWorldObjectID();
    }
    if (previewPanel.openRequested) {
        ImGui::SetNextItemOpen(true);
        previewPanel.openRequested = false;
    }
    if (!ImGui::CollapsingHeader("Preview")) {
        return;
    }
    //the live map switches levels by distance, this is how one level is judged on its own
    const LodLadder &ladder = cullingEntry->modelAsset->getLodLadder();
    int32_t maximumLevel = std::max((int32_t) ladder.getMeshLodCount() - 1, 0);
    previewPanel.level = std::min(std::max(previewPanel.level, 0), maximumLevel);//a recalibration can leave fewer levels
    //the number with the table's name for it, so 4 reads as the shadow level it is
    std::string previewFormat = "%d: " + lodMeshName(ladder, (uint32_t) previewPanel.level);
    ImGui::SliderInt("Level##Preview", &previewPanel.level, 0, maximumLevel, previewFormat.c_str());

    //bone picking needs the skeleton, judging a level needs it out of the way
    previewPanel.playback.showSkeleton = previewPanel.boneSectionOpen;
    if (isAnimated()) {
        ImGui::Checkbox("Pause##Preview", &previewPanel.playback.paused);
        ImGui::SameLine();
        ImGui::BeginDisabled(!previewPanel.playback.paused);
        float durationSeconds = previewPanel.playback.durationMilliseconds / 1000.0f;
        float timeSeconds = previewPanel.playback.timeMilliseconds / 1000.0f;
        if (ImGui::SliderFloat("Time##Preview", &timeSeconds, 0.0f, durationSeconds, "%.2f s")) {
            previewPanel.playback.timeMilliseconds = timeSeconds * 1000.0f;
        }
        ImGui::EndDisabled();
    }
    uint32_t previewWidth = (uint32_t) std::max(ImGui::GetContentRegionAvail().x, 128.0f);
    drawModelPreview(request, result, previewWidth, (previewWidth * 3) / 4);
}

void Model::drawModelPreview(const ImGuiRequest &request, ImGuiResult &result, uint32_t previewWidth, uint32_t previewHeight) {
    if (!request.renderModelPreview) {
        return;
    }
    ImGuiImageWrapper* previewWrapper = request.renderModelPreview(this, previewPanel.level, previewWidth, previewHeight, previewPanel.playback);
    if (previewWrapper == nullptr || previewWrapper->texture == nullptr) {
        return;
    }
    ImVec2 size(static_cast<float>(previewWrapper->texture->getWidth()), static_cast<float>(previewWrapper->texture->getHeight()));
    //flipped via uv0/uv1, not a negated size, that would invert the item rect and IsItemClicked
    //would never fire
    //Child + oversized dummy claims the wheel from the panel, same trick as FlameGraph::HandleInput's canvas.
    //SetScrollY(0) every frame cancels the scroll that trick would otherwise leave on the image.
    //No border/padding: a child adds both by default, and this should sit flush like before the wrapper.
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::BeginChild("ModelPreviewImage", size, false, ImGuiWindowFlags_NoScrollbar);
    ImGui::SetScrollY(0.0f);
    ImGui::Image((ImTextureID)(intptr_t)previewWrapper, size, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
    if (ImGui::IsItemClicked()) {
        //raw local pixel only, Editor owns bone screen positions and does the hit-test
        ImVec2 rectMin = ImGui::GetItemRectMin();
        ImVec2 mouse = ImGui::GetMousePos();
        result.modelPreview.clicked = true;
        result.modelPreview.clickPixelX = mouse.x - rectMin.x;
        result.modelPreview.clickPixelY = mouse.y - rectMin.y;
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDragging(ImGuiMouseButton_Right)) {
        //orbits the preview camera, raw delta only, PreviewRenderer applies it
        ImVec2 mouseDelta = ImGui::GetIO().MouseDelta;
        result.modelPreview.orbitDragging = true;
        result.modelPreview.orbitDeltaX = mouseDelta.x;
        result.modelPreview.orbitDeltaY = mouseDelta.y;
    }
    if (ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0.0f) {
        result.modelPreview.zoomDelta = ImGui::GetIO().MouseWheel;
    }
    ImGui::Dummy(ImVec2(1.0f, 1.0f));
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

ImGuiResult Model::addImGuiEditorElements(const ImGuiRequest &request) {
    ImGuiResult result;

    //Allow transformation editing.
    if(transformation.addImGuiEditorElements(request.perspectiveCameraMatrix, request.perspectiveMatrix, false, parentObject != nullptr)) {
        //true means transformation changed, activate rigid body
        rigidBody->activate();
        result.updated = true;
    }
    static bool usePutOnTop = false;
    result.putOnTop = usePutOnTop;
    ImGui::Checkbox("On Top##PuthOnTopCheckBox", &usePutOnTop);
    if(ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ImGui::Text("This will automatically put the object on top of what is found under:");
        ImGui::Text("shortcut T");
        ImGui::EndTooltip();
    }
    ImGui::NewLine();
    static const uint64_t pickedObjectTag = HashUtil::hashString(HardCodedTags::PICKED_OBJECT);//selection state, the next click sets it again anyway
    ImGui::Text("Tags");
    if (ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ImGui::Text("Render stages pick meshes by these tags, edits here apply to every mesh of the object.");
        ImGui::Text("Filled ones this object added, outlined ones come from the engine or the materials, struck through ones this object removed.");
        ImGui::Text("A count shows a tag only some meshes have. Edit one mesh through its material.");
        ImGui::EndTooltip();
    }
    const uint32_t totalMeshCount = std::max<uint32_t>(1, static_cast<uint32_t>(cullingEntry->meshMetaData.size()));
    std::vector<TagChip> chips;
    for (const HashUtil::HashedString &currentTag : getTags()) {
        if (currentTag.hash == pickedObjectTag) {
            continue;
        }
        TagChip chip{currentTag.text, TagChip::Kind::INHERITED, "Set by the engine"};
        chip.meshCount = cullingEntry->meshMetaData.empty() ? 1 : 0;
        chip.totalMeshCount = totalMeshCount;
        std::string meshesWithTag;
        for (const MeshMeta *meshMeta : cullingEntry->meshMetaData) {
            if (std::find(meshMeta->tagHashes.begin(), meshMeta->tagHashes.end(), currentTag.hash) != meshMeta->tagHashes.end()) {
                chip.meshCount++;
                meshesWithTag += "\n  " + meshMeta->mesh->getName();
            }
        }
        if (TagEdits::contains(tagEdits, currentTag.hash)) {
            chip.kind = TagChip::Kind::ADDED;
            chip.tooltip = "Added by this object";
        } else {
            for (const MeshMeta *meshMeta : cullingEntry->meshMetaData) {
                if (meshMeta->material != nullptr && TagEdits::contains(meshMeta->material->getTagEdits(), currentTag.hash)) {
                    chip.tooltip = "From material " + meshMeta->material->getName();
                    break;
                }
            }
        }
        if (chip.meshCount < chip.totalMeshCount) {
            chip.tooltip += "\nOnly on:" + meshesWithTag;
        }
        chips.push_back(chip);
    }
    for (const TagEdit &tagEdit : tagEdits) {
        if (!tagEdit.added && tagEdit.hash != pickedObjectTag) {
            chips.push_back(TagChip{tagEdit.text, TagChip::Kind::REMOVED, "Removed by this object"});
        }
    }
    TagInputResult tagResult = TagInput::draw("##ModelTags", chips, request.knownTags);
    if (tagResult.action != TagInputResult::Action::NONE) {
        //drop the edit first, so the object only keeps one if the meshes don't already give the wanted result
        const uint64_t tagHash = HashUtil::hashString(tagResult.tag);
        TagEdits::erase(tagEdits, tagHash);
        refreshTags();
        uint32_t meshCountWithTag = cullingEntry->meshMetaData.empty() && hasTag(tagHash) ? 1 : 0;
        for (const MeshMeta *meshMeta : cullingEntry->meshMetaData) {
            if (std::find(meshMeta->tagHashes.begin(), meshMeta->tagHashes.end(), tagHash) != meshMeta->tagHashes.end()) {
                meshCountWithTag++;
            }
        }
        if (tagResult.action == TagInputResult::Action::ADD && meshCountWithTag < totalMeshCount) {
            addTag(tagResult.tag);
        } else if (tagResult.action == TagInputResult::Action::REMOVE && meshCountWithTag > 0) {
            removeTag(tagResult.tag);
        }
    }
    int32_t meshToSelect = -1;//the material section below opens with this mesh picked
    if (request.pipelineStages != nullptr) {
        std::vector<std::string> modelLabels;
        std::vector<size_t> meshesRenderingNowhere;
        std::string perMeshTooltip;
        for (size_t meshIndex = 0; meshIndex < cullingEntry->meshMetaData.size(); ++meshIndex) {
            const MeshMeta *meshMeta = cullingEntry->meshMetaData[meshIndex];
            std::vector<std::string> meshLabels;
            StageCoverage::collectStageLabels(meshMeta->tagHashes, *request.pipelineStages, meshLabels);
            if (meshLabels.empty()) {
                meshesRenderingNowhere.push_back(meshIndex);
            }
            for (const std::string &meshLabel : meshLabels) {
                if (std::find(modelLabels.begin(), modelLabels.end(), meshLabel) == modelLabels.end()) {
                    modelLabels.push_back(meshLabel);
                }
            }
            if (cullingEntry->meshMetaData.size() > 1) {
                perMeshTooltip += meshMeta->mesh->getName() + ": " + (meshLabels.empty() ? std::string("nowhere") : StageCoverage::joinLabels(meshLabels)) + "\n";
            }
        }
        StageCoverage::drawLine(modelLabels, perMeshTooltip);
        if (!meshesRenderingNowhere.empty()) {
            ImGui::Indent();
            if (cullingEntry->meshMetaData.size() == 1) {
                if (ImGui::SmallButton("Select mesh")) {
                    meshToSelect = 0;
                }
            } else {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
                ImGui::TextWrapped("%u of %u meshes render nowhere in the current pipeline, their materials decide:",
                                   static_cast<uint32_t>(meshesRenderingNowhere.size()), static_cast<uint32_t>(cullingEntry->meshMetaData.size()));
                ImGui::PopStyleColor();
                for (size_t meshIndex : meshesRenderingNowhere) {
                    ImGui::PushID(static_cast<int>(meshIndex));
                    ImGui::BulletText("%s", cullingEntry->meshMetaData[meshIndex]->mesh->getName().c_str());
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Select mesh")) {
                        meshToSelect = static_cast<int32_t>(meshIndex);
                    }
                    ImGui::PopID();
                }
            }
            ImGui::Unindent();
        }
    }

    if (isAnimated()) {
        ImGui::TextDisabled("Mass: animated objects are kinematic");
    } else {
        float editMass = this->mass;
        if (ImGui::DragFloat("Mass##ForModelObject", &editMass, 0.1f, 0.0f, 1000.0f)) {
            if (editMass < 0.0f) {
                editMass = 0.0f;
            }
            //store the value live (single home for mass, cheap); the actual physics reload is applied on release
            //below, since switching between 0 and >0 removes/re-adds the body and shouldn't run every drag frame.
            this->setMassValue(editMass);
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            result.massChanged = true;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("0 = static (triangle mesh), >0 = dynamic (convex hull). Applied on release.");
        }
    }
    bool isLimonModel = name.substr(name.find_last_of(".") + 1) == "limonmodel";
    static int32_t selectedIndex = -1;
    static uint32_t selectedModel = 0;
    if (this->getWorldObjectID() != selectedModel) {
        selectedIndex = -1;
        selectedModel = this->getWorldObjectID();
    }
    if (meshToSelect >= 0) {
        ImGui::SetNextItemOpen(true);
        if (selectedIndex != meshToSelect) {//same as picking it in the list, the editor shows its material
            result.selectedMeshMaterial = cullingEntry->meshMetaData[meshToSelect]->material;
        }
        selectedIndex = meshToSelect;
    }

    if (ImGui::CollapsingHeader("Material properties")) {
        //add material listing
        bool isSelected = false;
        if(ImGui::BeginListBox("Meshes##ModelObject")) {
            for (size_t i = 0; i < cullingEntry->meshMetaData.size(); ++i) {
                isSelected = selectedIndex == static_cast<int32_t>(i);
                //assimp keeps the source name on both halves of a split mesh, so only the index keeps the ids apart
                if (ImGui::Selectable((cullingEntry->meshMetaData[i]->mesh->getName() + " -> " + cullingEntry->meshMetaData[i]->material->getName() + "##meshMaterial" + std::to_string(i)).c_str(), isSelected)) {
                    if (selectedIndex != static_cast<int32_t>(i)) { //means selection changed, trigger material change on main window
                        result.selectedMeshMaterial = cullingEntry->meshMetaData[i]->material;
                    }
                    selectedIndex = static_cast<int32_t>(i);
                }
            }
            ImGui::EndListBox();
            if (selectedIndex == -1) {
                ImGui::BeginDisabled();
            }
            if (request.materialSelectedInList == nullptr) {
                ImGui::BeginDisabled();
            }
            if (ImGui::Button("Switch material")) {
                result.switchMaterialForMeshIndex = selectedIndex;
            }
            if (request.materialSelectedInList == nullptr) {
                ImGui::EndDisabled();
            }
            ImGui::SameLine();

            ImGuiHelper::ShowHelpMarker("This will switch the material to the one selected in world editor");
            ImGui::SameLine();
            //altering an alteration would chain copies, and Revert would then land on the previous copy
            //rather than on the material the mesh started with
            if (request.alteredMaterial != nullptr) {
                ImGui::BeginDisabled();
            }
            if (ImGui::Button("Alter material for this model")) {
                //the copy and its edit window belong to the Editor, it outlives this panel and this object
                result.alterMaterialForMeshIndex = selectedIndex;
            }
            if (request.alteredMaterial != nullptr) {
                ImGui::EndDisabled();
            }
            if (request.alteredMaterial != nullptr) {
                if (request.alteredMaterial->addImGuiEditorElements(request).materialDirty) {
                    refreshTags();
                    result.materialDirty = true;
                }
                if (ImGui::Button("Revert##materialAlterInModel")) {
                    result.revertAlteredMaterial = true;
                }
            }
            if (selectedIndex == -1) {
                ImGui::EndDisabled();
            }
        }
        //not inside the list box block, a collapsed list would hide it
        if (ImGui::Button("Reset model")) {
            result.resetModelMaterials = true;
        }
        ImGui::SameLine();
        ImGuiHelper::ShowHelpMarker("Removes switched materials and per-model overrides from this model. Materials the world overrides globally stay overridden");
    }

    if (ImGui::CollapsingHeader("LOD levels")) {
        putLodPanelInGui(result, request, isLimonModel);
    }
    putPreviewInGui(request, result);

    if (isAnimated()) {
        if (ImGui::CollapsingHeader("Model animation properties")) {
            if (ImGui::BeginCombo("Animation Name", animationName.c_str())) {
                for (auto it = cullingEntry->modelAsset->getAnimations().begin(); it != cullingEntry->modelAsset->getAnimations().end(); it++) {
                    bool isThisAnimationCurrent = this->getAnimationName() == it->first;
                    if (ImGui::Selectable((it->first + "##AnimationName").c_str(), isThisAnimationCurrent)) {
                        setAnimation(it->first, true);
                    }
                    if (isThisAnimationCurrent) {
                        ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SliderFloat("Animation time scale", &(this->animationTimeScale), 0.01f, 2.0f);

            ImGui::Text("Separate selected animation by time");
            static char newAnimationName[256] = {0};
            static float times[2] = {0};
            ImGui::InputText("New animation Name", newAnimationName, sizeof(newAnimationName) - 1 );
            ImGui::InputFloat2("Animation start and end times", times);
            if(ImGui::Button("CreateSection")){
                cullingEntry->modelAsset->addAnimationAsSubSequence(this->animationName, std::string(newAnimationName), times[0], times[1]);
            }
        }
        previewPanel.boneSectionOpen = ImGui::CollapsingHeader("Expose Bone for attachment");
        if (previewPanel.boneSectionOpen) {
            //bones are picked on the Preview above, which shows the skeleton while this is open
            ImGui::BeginChild("BoneTreeScrollRegion", ImVec2(0.0f, 200.0f), true);
            int32_t newSelectedBoneID = cullingEntry->modelAsset->buildEditorBoneTree(selectedBoneID, boneTreeShouldFollowSelection);
            boneTreeShouldFollowSelection = false;//consumed for this frame regardless of whether it found a target
            if (newSelectedBoneID != -1 && newSelectedBoneID != selectedBoneID) {
                selectedBoneID = newSelectedBoneID;
                std::cout << "selected bone is " << selectedBoneID << std::endl;
            }
            ImGui::EndChild();
        } else {
            selectedBoneID = -1;
        }
    }
    if (ImGui::CollapsingHeader("AI properties")) {
        if(isAIParametersDirty) {
            if(this->AIActor != nullptr) {
                this->aiParameters = this->AIActor->getParameters();
            } else {
                this->aiParameters.clear();
            }
            isAIParametersDirty = false;
        }
        result = putAIonGUI(this->AIActor, this->aiParameters, request, lastSelectedAIName);//ATTENTION is somehow user manages to update transform and AI at the same frame, this will override transform.
        if(result.removeAI || result.addAI) {
            isAIParametersDirty = true;
        }
    }
    if (ImGui::CollapsingHeader("Sound properties")) {
        ImGui::Indent(16.0f);
        static const AssetTreeManager::AvailableAssetsNode *selectedSoundAsset = nullptr;
        static char stepOnSoundFilter[32] = {0};
        ImGui::InputText("Filter Assets ##StepOnSoundAssetTreeFilter", stepOnSoundFilter, sizeof(stepOnSoundFilter),
                         ImGuiInputTextFlags_CharsNoBlank);
        std::string stepOnSoundFilterStr = stepOnSoundFilter;
        std::transform(stepOnSoundFilterStr.begin(), stepOnSoundFilterStr.end(), stepOnSoundFilterStr.begin(),
                       ::tolower);
        const AssetTreeManager::AvailableAssetsNode *filteredAssets = assetManager->getTree()->getAvailableAssetsTreeFiltered(
                AssetTreeManager::Asset_type_SOUND, stepOnSoundFilterStr);
        if(request.imgGuiHelper != nullptr) {
            request.imgGuiHelper->buildTreeFromAssets(filteredAssets, AssetTreeManager::Asset_type_SOUND,
                                                      "StepOnSound",
                                                      &selectedSoundAsset);
        }

        if (this->stepOnSound != nullptr) {
            ImGui::Text("step On Sound: %s", this->stepOnSound->getName().c_str());
        } else {
            ImGui::Text("No step on sound set.");
        }

        if (selectedSoundAsset != nullptr) {
            if (ImGui::Button("Set Step On Sound")) {
                if (this->stepOnSound != nullptr) {
                    this->stepOnSound->stop();
                }
                this->stepOnSound = std::make_shared<Sound>(0, assetManager, selectedSoundAsset->fullPath);
                this->stepOnSound->changeGain(0.125f);
                this->stepOnSound->setLoop(true);
            }
        } else {
            ImGui::Button("Set Step On Sound");
            ImGui::SameLine();
            ImGuiHelper::ShowHelpMarker("No sound asset selected");
        }
        ImGui::Unindent();
    }
    if (!isAnimated() && !isLimonModel) {//a limonmodel carries its flip in the vertices, there is nothing left to toggle
        if (ImGui::CollapsingHeader("Flip axes")) {
            bool flipX = flipAxes.find('X') != std::string::npos;
            bool flipY = flipAxes.find('Y') != std::string::npos;
            bool flipZ = flipAxes.find('Z') != std::string::npos;
            bool flipChanged = false;
            flipChanged |= ImGui::Checkbox("Flip X##ModelFlip", &flipX);
            ImGui::SameLine();
            flipChanged |= ImGui::Checkbox("Flip Y##ModelFlip", &flipY);
            ImGui::SameLine();
            flipChanged |= ImGui::Checkbox("Flip Z##ModelFlip", &flipZ);
            if (flipChanged) {
                std::string newFlipAxes;
                if (flipX) newFlipAxes += 'X';
                if (flipY) newFlipAxes += 'Y';
                if (flipZ) newFlipAxes += 'Z';
                result.flipChanged = true;
                result.newFlipAxes = newFlipAxes;
            }
        }
    }
    return result;
}

void Model::setAabb(const glm::vec3 &newAabbMin, const glm::vec3 &newAabbMax) {
    glm::vec3 boxMin = newAabbMin;
    glm::vec3 boxMax = newAabbMax;
    if (animationGhost != nullptr) {
        //culling decides what gets posed, so it reads the box every pose fits in, never the last pose's
        computeAnimationGhostBox(newAabbMin, newAabbMax, boxMin, boxMax);
        animationGhostShape->setLocalScaling(GLMConverter::GLMToBlt(glm::max((boxMax - boxMin) * 0.5f, glm::vec3(0.0001f))));
        btTransform ghostTransform;
        ghostTransform.setIdentity();
        ghostTransform.setOrigin(GLMConverter::GLMToBlt((boxMin + boxMax) * 0.5f));
        animationGhost->setWorldTransform(ghostTransform);//the broadphase follows at the next step, or WorldAPIAccessor::refreshBroadphaseAabbs
    }
    cullingEntry->aabbMin = boxMin;
    cullingEntry->aabbMax = boxMax;
    const glm::vec3 scale = transformation.getScale();//every transform change comes through here
    //level distances are set for the model as authored, so a model scaled up is used at proportionally further distances
    cullingEntry->lodScale = std::max(std::abs(scale.x), std::max(std::abs(scale.y), std::abs(scale.z)));
    if (cullingEntry->nearestModelGroup != nullptr) {
        cullingEntry->nearestModelGroup->markAabbStale();
    }
    for (Attachable *child : children) {
        Model *childModel = dynamic_cast<Model *>(child);
        if (childModel != nullptr && childModel->animationGhost != nullptr && !childModel->isAnimated()) {
            childModel->updateAABB();//its box hangs from this model's clip and transform, not its own placement
        }
    }
}

Model::~Model() {
    //leaving the parent below would run the transform update, which only matters for a model that lives on
    transformation.setUpdateCallback([]() noexcept {});
    if(this->transformation.getParentTransform() != nullptr) {
        this->transformation.removeParentTransform();
    }
    if(this->parentObject != nullptr) {
        this->parentObject->removeChild(this);
    }

    delete motionState;
    delete rigidBody;
    delete animationGhost;//out of the world with the body, see disconnectFromPhysicsWorld
    delete animationGhostShape;
    delete compoundShape;
    for (btCollisionShape* shape:childrenPhysicsShapes) {
        delete shape;
    }
    delete AIActor;

    for (size_t i = 0; i < cullingEntry->meshMetaData.size(); ++i) {
        //a material this model overrode to belongs to this model, so it goes away with it
        releaseOwnedMeshMaterial(i);
        delete cullingEntry->meshMetaData[i];
    }

    // Null out children's parent pointer so they don't dangle; their own
    // destructors will handle transform cleanup.
    for (size_t i = 0; i < children.size(); ++i) {
        children[i]->setParentObject(nullptr);
    }
    assetManager->freeAsset({cullingEntry->modelAsset->getAssetName()});
    //the entry outlives this in ~World, holding the asset there would free it after the asset manager
    cullingEntry->modelAsset.reset();
    cullingEntry->meshMetaData.clear();
}

Model::Model(const Model &otherModel, uint32_t objectID, CullingEntry* cullingEntry) :
        Model(objectID, otherModel.assetManager, otherModel.mass, otherModel.name, otherModel.disconnected, cullingEntry, otherModel.flipAxes) {
    //we have constructed the object, now set the properties that might have been changed
    this->transformation.setTransformationsNotPropagate(
            otherModel.transformation.getTranslate(),
            otherModel.transformation.getOrientation(),
            otherModel.transformation.getScale()
            );
    this->updateAABB();

    this->animationName = otherModel.animationName;
    this->animationNameHash = otherModel.animationNameHash;
    this->animationTime = otherModel.animationTime;
    this->animationLooped = otherModel.animationLooped;

    this->animationNameOldHash = otherModel.animationNameOldHash;
    this->animationTimeOld = otherModel.animationTimeOld;
    this->animationLoopedOld = otherModel.animationLoopedOld;

    this->animationBlend = otherModel.animationBlend;
    this->animationBlendTime = otherModel.animationBlendTime;

    this->animationLastFramePlayed = otherModel.animationLastFramePlayed;
    this->animationTimeScale = otherModel.animationTimeScale;
    this->lastSetupTime = otherModel.lastSetupTime;
    if (isAnimated()) {
        poseState = PoseState::STALE;
        posePhysicsBody();//same as setAnimation, the constructor above left the body in the bind pose
    }

    this->temporary = otherModel.temporary;

    //own Sound instance for the same file, so playback state (soundHandleID) isn't shared with the original
    if (otherModel.stepOnSound != nullptr) {
        this->setPlayerStepOnSound(std::make_shared<Sound>(0, assetManager, otherModel.stepOnSound->getName()));
    }

    this->copyTagEditsFrom(otherModel);

    //same asset means same mesh order, so the index is exact. Names are not unique
    if (cullingEntry->meshMetaData.size() != otherModel.cullingEntry->meshMetaData.size()) {
        std::cerr << "Copy of " << name << " has " << cullingEntry->meshMetaData.size() << " meshes but the original has "
                  << otherModel.cullingEntry->meshMetaData.size() << ", mesh materials are not copied." << std::endl;
    } else {
        for (size_t meshIndex = 0; meshIndex < otherModel.cullingEntry->meshMetaData.size(); ++meshIndex) {
            if (otherModel.cullingEntry->meshMetaData[meshIndex]->material != cullingEntry->meshMetaData[meshIndex]->material) {
                //the copy holds its own reference to the override, it does not share the original's
                this->setMeshMaterial(meshIndex, otherModel.cullingEntry->meshMetaData[meshIndex]->material);
            }
        }
    }

    //AI and parent/child attachment are intentionally not copied here: AI needs a world-registered
    //ID and children need their own copies. See Editor::copyAttachableRecursive, which builds on
    //this constructor via clone().
}

ImGuiResult Model::putAIonGUI(ActorInterface *actorInterface,
                                          std::vector<LimonTypes::GenericParameter> &parameters,
                                          const ImGuiRequest &request, std::string &lastSelectedAIName) {
    ImGuiResult result;
    std::string currentAIName;
    if (actorInterface == nullptr && lastSelectedAIName == "") {
        currentAIName = "Not selected";
    } else {
        if(lastSelectedAIName == "") {
            currentAIName = actorInterface->getName();
        } else {
            currentAIName = lastSelectedAIName;
        }
    }
    //let user select what kind of Actor required
    std::vector<std::string> actorNames = ActorInterface::getActorNames();

    if (ImGui::BeginCombo("Actor type##AI", currentAIName.c_str())) {
        for (auto it = actorNames.begin(); it != actorNames.end(); it++) {
            bool isThisActorSelected = (lastSelectedAIName == *it);
            if (ImGui::Selectable(it->c_str(), isThisActorSelected)) {
                if (!isThisActorSelected) {//if this is not the previously selected Actor type
                    lastSelectedAIName = *it;
                }
            }
            if(isThisActorSelected) {
                ImGui::SetItemDefaultFocus();
            }

        }
        ImGui::EndCombo();
    }
    if (actorInterface != nullptr) {
        if(actorInterface->getName() != lastSelectedAIName) {
            if(ImGui::Button("Change Actor type##AI")) {
                result.addAI = true;
                result.removeAI = true;
                result.actorTypeName = lastSelectedAIName;
            }

        } else {//if actor is set, and not modified
            bool isSet = request.generateEditorElementsForParameters(parameters, 0);
            if(isSet) {
                if(ImGui::Button("Apply changes##AI")) {
                    actorInterface->setParameters(parameters);

                }
            }
        }
        ImGui::SameLine();
        if(ImGui::Button("Remove AI##AI")) {
            result.removeAI = true;
        }
    } else {//if no actor is set
        if(lastSelectedAIName != "") {
            if(ImGui::Button("Add AI##AI")) {
                result.addAI = true;
                result.actorTypeName = lastSelectedAIName;
            }
        }
    }

    return result;
}

std::string Model::convertedMaterialKey(const std::string &key, const ModelAsset::LimonConversion &conversion) {
    return key + "@" + conversion.toOwner;
}

void Model::updateSavedReferences(tinyxml2::XMLElement *objectNode, const ModelAsset::LimonConversion &conversion,
                                  const std::unordered_set<std::string> &changedKeys) {
    tinyxml2::XMLElement *meshMaterialList = objectNode->FirstChildElement("MeshMaterialList");
    if (meshMaterialList == nullptr) {
        return;
    }
    for (tinyxml2::XMLElement *meshMaterial = meshMaterialList->FirstChildElement("MeshMaterial"); meshMaterial != nullptr;
         meshMaterial = meshMaterial->NextSiblingElement("MeshMaterial")) {
        uint64_t baseHash = 0;
        if (meshMaterial->QueryUnsigned64Attribute("BaseHash", &baseHash) == tinyxml2::XML_SUCCESS) {
            std::unordered_map<uint64_t, uint64_t>::const_iterator renamedHash = conversion.materialHashes.find(baseHash);
            if (renamedHash != conversion.materialHashes.end()) {
                meshMaterial->SetAttribute("BaseHash", static_cast<uint64_t>(renamedHash->second));
            }
        }
        const char *materialKey = meshMaterial->Attribute("MaterialKey");
        if (materialKey != nullptr && changedKeys.count(materialKey) != 0) {
            meshMaterial->SetAttribute("MaterialKey", convertedMaterialKey(materialKey, conversion).c_str());
        }
    }
}

std::vector<Model::MeshMaterialOverride> Model::getNewMeshMaterials() const{
    std::vector<MeshMaterialOverride> meshMaterialList;

    for (size_t meshIndex = 0; meshIndex < cullingEntry->meshMetaData.size(); ++meshIndex) {
        const MeshMeta* thisMeshMaterial = cullingEntry->meshMetaData[meshIndex];
        std::shared_ptr<Material> material = cullingEntry->modelAsset->getMeshMaterial(thisMeshMaterial->mesh);
        if (material == nullptr) {
            std::cerr << "Model has a mesh that is not part of asset. This should not happen. " << std::endl;
            continue;
        }
        //an identical copy is not a difference, opening the material panel leaves one on the mesh until it is edited
        if (material != thisMeshMaterial->material && material->getHash() != thisMeshMaterial->material->getHash()) {
            /*
             * A world override is named here as well as saved under <Materials>. That is only a key per mesh, and
             * on load both resolve to the same pool entry. Filtering on originalHash instead would give that field
             * a second meaning and collide with the "is this world owned" test in Editor::ensureWorldOwnedMaterial.
             */
            MeshMaterialOverride meshOverride;
            meshOverride.meshName = thisMeshMaterial->mesh->getName();
            meshOverride.baseMaterialHash = material->getHash();
            meshOverride.ordinal = cullingEntry->modelAsset->getMeshOrdinal(meshIndex);//cullingEntry->meshMetaData follows the asset's mesh order
            meshOverride.material = thisMeshMaterial->material;
            meshOverride.materialKey = thisMeshMaterial->material->getSaveKey();
            meshMaterialList.push_back(meshOverride);
        }
    }
    return meshMaterialList;
}

void Model::releaseOwnedMeshMaterial(size_t meshIndex) {
    MeshMeta* meshMeta = cullingEntry->meshMetaData[meshIndex];
    if (meshMeta->material == nullptr) {
        return;
    }
    if (materialsLoaded) {
        assetManager->getMaterialRegistry().unloadMaterial(meshMeta->material);
    }
    //the asset's own is borrowed, ~ModelAsset releases it
    if (meshMeta->material != cullingEntry->modelAsset->getMeshMaterial(meshMeta->mesh)) {
        assetManager->getMaterialRegistry().unregisterMaterial(meshMeta->material);
    }
    meshMeta->material = nullptr;
}

std::shared_ptr<const Material> Model::setMeshMaterial(size_t meshIndex, std::shared_ptr<const Material> material) {
    if (meshIndex >= cullingEntry->meshMetaData.size()) {
        std::cerr << "Mesh index " << meshIndex << " is out of range for model " << this->name << std::endl;
        return nullptr;
    }
    MeshMeta* meshMeta = cullingEntry->meshMetaData[meshIndex];
    if (meshMeta->material == material) {
        return material;
    }

    std::shared_ptr<const Material> materialToUse = material;
    if (material != nullptr && material != cullingEntry->modelAsset->getMeshMaterial(meshMeta->mesh)) {
        //const_pointer_cast because registering may rename. Install what comes back, not what
        //we asked for, dedup can hand us a different instance
        materialToUse = assetManager->getMaterialRegistry().registerMaterial(std::const_pointer_cast<Material>(material));
    }
    //new before old, two materials sharing a texture would free it and load it again
    if (materialsLoaded && materialToUse != nullptr) {
        assetManager->getMaterialRegistry().loadMaterial(materialToUse);
    }
    releaseOwnedMeshMaterial(meshIndex);
    meshMeta->material = materialToUse;
    refreshTags();
    return materialToUse;
}

std::vector<std::shared_ptr<const Material>> Model::loadMaterials() {
    std::vector<std::shared_ptr<const Material>> meshMaterials;
    if (materialsLoaded) {
        return meshMaterials;
    }
    materialsLoaded = true;
    for (const MeshMeta *meshMeta : cullingEntry->meshMetaData) {
        if (meshMeta->material != nullptr) {
            meshMaterials.push_back(meshMeta->material);//one per mesh, releaseOwnedMeshMaterial gives back one per mesh
        }
    }
    return meshMaterials;
}

void Model::finishLoadingMaterials() {
    refreshTags();//the texels are loaded now
}

std::shared_ptr<Material> Model::getAssetMeshMaterial(size_t meshIndex) const {
    return cullingEntry->modelAsset->getMeshMaterial(cullingEntry->meshMetaData[meshIndex]->mesh);
}

void Model::loadOverriddenMeshMaterial(const std::vector<MeshMaterialOverride> &customisedMeshMaterialList) {
    for (const MeshMaterialOverride& thisMeshMaterial:customisedMeshMaterialList) {
        std::vector<size_t> meshIndices = cullingEntry->modelAsset->findMeshesOfOverride(thisMeshMaterial.meshName, thisMeshMaterial.baseMaterialHash, thisMeshMaterial.ordinal);
        for (size_t meshIndex : meshIndices) {
            setMeshMaterial(meshIndex, thisMeshMaterial.material);
        }
        bool found = !meshIndices.empty();
        if (!found) {
            std::cerr << "Model " << this->name << " has no mesh " << thisMeshMaterial.meshName << " with base material hash "
                      << thisMeshMaterial.baseMaterialHash << " number " << thisMeshMaterial.ordinal << ", its material is not applied. The source model changed since this was saved." << std::endl;
        }
    }
}

void Model::attachAI(ActorInterface *AIActor) {
    //after this, clearing the AI is job of the model.
    this->AIActor = AIActor;
    lastSelectedAIName = AIActor->getName();
}

void Model::reloadWithFlip(const std::string &newFlipAxes) {
    if (isAnimated()) {
        std::cerr << "WARNING: flip change requested for animated model " << name << " — flip is not supported for animated meshes, ignoring." << std::endl;
        return;
    }

    std::string oldKey = cullingEntry->modelAsset->getAssetName();
    std::string newKey = newFlipAxes.empty() ? name : name + "?flip" + newFlipAxes;
    flipAxes = newFlipAxes;

    std::shared_ptr<ModelAsset> newModelAsset = assetManager->loadAsset<ModelAsset>({newKey});

    //new before old, a flip variant has the same material objects so nothing reloads
    std::vector<MeshMeta *> newMeshMetaData;
    std::vector<std::shared_ptr<const Material>> newMeshMaterials;
    for (const std::shared_ptr<MeshAsset> &mesh : newModelAsset->getMeshes()) {
        MeshMeta *meshMeta = new MeshMeta();
        meshMeta->mesh = mesh;
        meshMeta->material = newModelAsset->getMeshMaterial(mesh);
        newMeshMetaData.push_back(meshMeta);
        newMeshMaterials.push_back(meshMeta->material);
    }
    if (materialsLoaded) {
        assetManager->getMaterialRegistry().loadMaterial(newMeshMaterials);
    }
    //release before cullingEntry->modelAsset is swapped below, after that we can't tell which of these we registered
    for (size_t i = 0; i < cullingEntry->meshMetaData.size(); ++i) {
        releaseOwnedMeshMaterial(i);
        delete cullingEntry->meshMetaData[i];
    }
    cullingEntry->meshMetaData = newMeshMetaData;
    cullingEntry->modelAsset = newModelAsset;
    assetManager->freeAsset({oldKey});
    collectUnskinnedBoneIDs();

    this->centerOffset = cullingEntry->modelAsset->getCenterOffset();
    this->centerOffsetMatrix = glm::translate(glm::mat4(1.0f), centerOffset);
    this->transformation.markDirty();

    reloadPhysicsShape();

    setDirtyForFrustum();
    markTransformChanged();
}

void Model::reloadPhysicsShape() {
    delete compoundShape;
    for (btCollisionShape *shape : childrenPhysicsShapes) { delete shape; }
    childrenPhysicsShapes.clear();
    boneIdCompoundChildMap.clear();

    compoundShape = cullingEntry->modelAsset->getCompoundShapeForMass(this->mass, this->boneIdCompoundChildMap, childrenPhysicsShapes);
    rigidBody->setCollisionShape(compoundShape);
    glm::vec3 currentScale = transformation.getScale();
    rigidBody->getCollisionShape()->setLocalScaling(btVector3(currentScale.x, currentScale.y, currentScale.z));

    btVector3 fallInertia(0, 0, 0);
    if (this->mass > 0) {
        compoundShape->calculateLocalInertia(this->mass, fallInertia);
        //became (or stayed) dynamic: clear the static flag and make sure the body is awake
        rigidBody->setCollisionFlags(rigidBody->getCollisionFlags() & ~btCollisionObject::CF_STATIC_OBJECT);
    } else {
        //became (or stayed) static: Bullet decides static-ness by this flag, the group selection on re-add reads it
        rigidBody->setCollisionFlags(rigidBody->getCollisionFlags() | btCollisionObject::CF_STATIC_OBJECT);
    }
    rigidBody->setMassProps(this->mass, fallInertia);
    rigidBody->updateInertiaTensor();
    rigidBody->activate();

    refreshTags();//static<->physical follow the mass
}

bool Model::isMaterialTransparent(const Material &material, bool animated) {
    if (animated) {
        return false;//no stage renders animated transparent models
    }
    if (material.hasOpacityMap()) {
        return true;
    }
    //no texels before admission, finishLoadingMaterials refreshes again
    return material.hasDiffuseMap() && material.isLoaded() && material.getDiffuseTexture()->hasTransparentTexels();
}

void Model::convertAssetToLimon(std::set<std::vector<std::string>> &convertedModels [[gnu::unused]]) {
#ifdef CEREAL_SUPPORT
    std::vector<std::string> nameVector;
    nameVector.push_back(name);
    nameVector.push_back(flipAxes);//each flip is different geometry, so it gets its own file
    std::string newName = name.substr(0, name.find_last_of("."));
    if (!flipAxes.empty()) {
        newName += "_flip" + flipAxes;//windows filenames can not hold the ?flip the asset key uses
    }
    newName += ".limonmodel";
    bool written = convertedModels.find(nameVector) != convertedModels.end();
    if (!written && cullingEntry->modelAsset->writeBinary(newName)) {
        convertedModels.insert(nameVector);
        written = true;
    }
    if (written) {//renaming to a file that was not written would make the next world load exit
        this->name = newName;
        this->flipAxes.clear();//the mirror is in the exported vertices now, flipping again would undo it
    }

    for (auto childIt = children.begin(); childIt != children.end(); ++childIt) {
        Model* modelChild = dynamic_cast<Model*>(*childIt);
        if(modelChild != nullptr) {
            modelChild->convertAssetToLimon(convertedModels);
        }
    }
#else
    std::cerr << "Cereal support disabled" << std::endl;
#endif
}
