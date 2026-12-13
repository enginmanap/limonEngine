//
// Created by Engin Manap on 13.02.2016.
//

#ifndef LIMONENGINE_MODEL_H
#define LIMONENGINE_MODEL_H


#include <array>
#include <vector>
#include <set>
#include <unordered_set>
#include <glm/gtc/type_ptr.hpp>
#include <BulletCollision/CollisionDispatch/btGhostObject.h>

#include "../PhysicalRenderable.h"
#include "../CullingEntry.h"
#include "../Occlusion/RenderTagBits.h"
#include "../Assets/TextureAsset.h"
#include "../Material.h"
#include "../Assets/ModelAsset.h"
#include "../../libs/ImGui/imgui.h"
#include "GameObject.h"

#include "Sound.h"

class ActorInterface;
class RenderList;
//outside Model only so CullingEntry can declare it, Model::MeshMeta is the name to use
struct MeshMeta {
    std::shared_ptr<MeshAsset> mesh = nullptr;
    std::shared_ptr<const Material> material = nullptr;
    std::vector<uint64_t> tagHashes;//written by Model::refreshTags, culling reads tagMask instead
    TagMask tagMask;//culling reads it only for models whose meshes differ
};

class Model : public PhysicalRenderable, public GameObject {
public:
    typedef ::MeshMeta MeshMeta;
    static constexpr int ANIMATION_GHOST_COLLISION_GROUP = 1 << 8;
private:
    std::unordered_set<Model*>* pendingTransformUploads = nullptr;//only set while a world holds this model
    const RenderTagBits* renderTagBits = nullptr;//the world's, only set while a world holds this model
    CullingEntry* cullingEntry;//a world's entry, or a standalone one for models drawn outside a world. Valid for the model's whole life

    ActorInterface *AIActor = nullptr;
    std::shared_ptr<AssetManager> assetManager;
    std::string animationName;//as it was set, for the world save, the editor and the API. An unknown name plays the first animation but is kept as given, the hash can't give it back
    uint64_t animationNameHash = 0;//what the asset plays it by, 0 for the empty name. Hashed when the name is set, not per tick
    //float, not an integer type. animationTimeScale below can be 0.01, which truncates to a 0ms advance every tick
    float animationTime = 0.0f;
    bool animationLooped = true;

    uint64_t animationNameOldHash = 0;//0 for the bind pose, nothing needs the old name itself
    float animationTimeOld = 0.0f;
    bool animationLoopedOld = true;

    bool animationBlend = false;
    uint64_t animationBlendTime = 1000;

    bool animationLastFramePlayed = false;
    //drawing poses only the bones, the collision body stays at the older moment until physics needs it
    enum class PoseState : uint8_t { CURRENT, BONES_CURRENT, STALE };
    PoseState poseState = PoseState::CURRENT;
    uint32_t lastSetupTime = 0;
    float animationTimeScale = 1.0f;
    std::string name;
    std::string flipAxes;
    bool isAIParametersDirty = true;
    bool temporary = false;
    bool materialsLoaded = false;
    std::vector<LimonTypes::GenericParameter> aiParameters;
    std::string lastSelectedAIName;
    std::vector<glm::mat4> boneTransforms;
    std::map<uint32_t, uint32_t> boneIdCompoundChildMap;
    std::vector<uint32_t> unskinnedBoneIDs;
    std::vector<TagEdit> tagEdits;

    static bool isPlayerAttachmentTag(uint64_t tagHash);
    void resolveMeshTags(const Material *material, bool animated, bool underPlayer, std::vector<TagEdit> &meshTags) const;
    void addModelLevelDerivedTags(std::vector<TagEdit> &derivedTags) const;

    //asset materials are registered by the asset, so we only release the ones we swapped in ourselves
    void releaseOwnedMeshMaterial(size_t meshIndex);
    std::shared_ptr<Sound> stepOnSound = nullptr;

    btCompoundShape *compoundShape;
    btDefaultMotionState *motionState;
    std::vector<btCollisionShape *> childrenPhysicsShapes;

    uint32_t triangleCount;
    int32_t selectedBoneID = -1;
    bool boneTreeShouldFollowSelection = false; //FIXME this doesn't belong here, does it?
    std::map<uint32_t, Transformation*> exposedBoneTransforms;
    btGhostObject *animationGhost = nullptr;//joins and leaves the world with the body
    btBoxShape *animationGhostShape = nullptr;


    static ImGuiResult putAIonGUI(ActorInterface *actorInterface, std::vector<LimonTypes::GenericParameter> &parameters,
                                  const ImGuiRequest &request, std::string &lastSelectedAIName);
    void putPreviewInGui(const ImGuiRequest &request, ImGuiResult &result);
    void drawModelPreview(const ImGuiRequest &request, ImGuiResult &result, uint32_t previewWidth, uint32_t previewHeight);
    void putLodPanelInGui(ImGuiResult &result, const ImGuiRequest &request, bool isLimonModel);
    void putLodTableInGui(ImGuiResult &result, std::vector<float> &editedTrianglePercents,
                          std::vector<std::array<float, 7>> &editedStepSettings);
    //the context the engine would use for this object, so the panel and selection cannot drift apart
    float getLodObjectScale() const;

    void collectUnskinnedBoneIDs();
    static void poseBoneHull(btCompoundShape *compoundShape, int childIndex, const glm::mat4 &skinningMatrix);
    void updateAnimationGhostPresence();
    bool isGhostTouched(bool byAwakeOnly) const;
    //such a model never writes its own body when it moves, its parent's posePhysicsBody does
    bool hangsFromAnimatedBone() const;
    void placeAttachments();
    //written even while disconnected, reconnecting would otherwise bring back an old shape
    void writeOwnHulls();
    void writeAttachmentBodies();
    //false without clip bounds, the pose box stands then
    bool computeAnimationGhostBox(const glm::vec3 &poseMin, const glm::vec3 &poseMax, glm::vec3 &outMin, glm::vec3 &outMax) const;

public:

    //the <MeshMaterial> entries of a saved <Object> whose asset was converted: base hashes and embedded owners follow the file
    //changedKeys are the pool entries the same conversion renamed, an object naming one follows it to the renamed key
    static void updateSavedReferences(tinyxml2::XMLElement *objectNode, const ModelAsset::LimonConversion &conversion,
                                      const std::unordered_set<std::string> &changedKeys);

    //a material pool entry that a conversion changed is saved under this key from then on
    static std::string convertedMaterialKey(const std::string &key, const ModelAsset::LimonConversion &conversion);

    //halves of a split mesh share the node name, and a material name is whichever identical material loaded first,
    //so a mesh is told apart by name, base material content and ordinal
    struct MeshMaterialOverride {
        std::string meshName;
        uint64_t baseMaterialHash = 0;//0 for old files, they match by name only
        uint32_t ordinal = 0;
        std::shared_ptr<const Material> material;//null in a saved file until the loader resolves materialKey
        std::string materialKey;//names the entry in the world's material pool
    };

    /**
     * This method returns a list of the meshes that has been customized specifically for this model, that is not shared with the
     * ModelAsset. Model asset has a default material, and world has overrides for that asset. This method returns overrides for not the asset level,
     * but the model level.
     *
     * This method will check one by one all meshes and compare with the asset. That is because we don't want to make the Model object use more memory
     * for something thats expected to apply only a very small portion of the models.
     * Consider this a slow method.
     *
     * @return list of meshes that had different material than asset
     */
    std::vector<MeshMaterialOverride> getNewMeshMaterials() const;

    void loadOverriddenMeshMaterial(const std::vector<MeshMaterialOverride> &customisedMeshMaterialList);

    std::shared_ptr<Material> getAssetMeshMaterial(size_t meshIndex) const;

    //every path that changes a mesh material has to come through here, releaseOwnedMeshMaterial relies on
    //it. Returns what was installed, dedup can give back a different instance than the one passed in.
    //once the materials are loaded the old one's textures can go here, strip the model from the render lists or the next frame binds freed ones
    std::shared_ptr<const Material> setMeshMaterial(size_t meshIndex, std::shared_ptr<const Material> material);

    //nothing renders the model before this. The preview and the player placeholder aren't World's objects, they call it themselves
    std::vector<std::shared_ptr<const Material>> loadMaterials();
    void finishLoadingMaterials();

    void setRigId(uint32_t rigId) {
        cullingEntry->rigId = rigId;
    }

protected:
    void parentBoneChanged() override {
        cullingEntry->hangsFromBone = parentBoneID != -1;
        updateAnimationGhostPresence();
    }
public:

    uint32_t getRigId() const {
        return cullingEntry->rigId;
    }

    Model(uint32_t objectID,  std::shared_ptr<AssetManager> assetManager, const std::string &modelFile, CullingEntry* cullingEntry) :
            Model(objectID, assetManager, 0, modelFile, false, cullingEntry) {};

    Model(uint32_t objectID,  std::shared_ptr<AssetManager> assetManager, const float mass, const std::string &modelFile,
              bool disconnected, CullingEntry* cullingEntry, const std::string &flipAxes = "");

    Model(const Model& otherModel, uint32_t objectID, CullingEntry* cullingEntry); //kind of copy constructor, except ID

    void reloadWithFlip(const std::string &newFlipAxes);

    //final, so calls through a Model resolve without the virtual lookup
    bool connectToPhysicsWorld(btDiscreteDynamicsWorld *dynamicsWorld, int collisionGroup, int collisionMask) final;
    bool disconnectFromPhysicsWorld(btDiscreteDynamicsWorld *dynamicsWorld) final;

    //nullptr for a model that needs none
    btGhostObject *getAnimationGhost() const {
        return animationGhost;
    }

    /**
     * Rebuilds the rigid body's collision shape from the current mass: mass 0 uses the triangle mesh (static),
     * mass > 0 uses the convex hulls (dynamic). Also toggles CF_STATIC_OBJECT and flips the STATIC/PHYSICAL tags.
     * The rigid body pointer is preserved. The caller MUST remove the body from the dynamics world before calling
     * and re-add it afterwards (the collision filter group changes between static and dynamic) — see
     * WorldAPIAccessor::changeModelMass. Does not touch the dynamics world itself.
     */
    void reloadPhysicsShape();

    /**
     * This method returns a copy of compound shape, composed of convex shapes for sweep test. It is used for raycast and other sweep tests.
     * It is on caller's responsibility to delete the returned shape and every shape in childrenPhysicsShapes.
     *
     * @return compound shape with each children being convex
     */
    btCompoundShape *getCompoundShapeForSweepTest(std::vector<btCollisionShape *> &childrenPhysicsShapes) const {
        std::map<uint32_t, uint32_t> boneIdCompoundChildMapTemp;
        btCompoundShape *compoundShape = cullingEntry->modelAsset->getCompoundShapeForMass(1, boneIdCompoundChildMapTemp, childrenPhysicsShapes);
        for (const std::pair<const uint32_t, uint32_t>& boneChild : boneIdCompoundChildMapTemp) {//a new compound, still unscaled
            if (boneChild.first >= boneTransforms.size()) {
                continue;
            }
            poseBoneHull(compoundShape, boneChild.second, boneTransforms[boneChild.first]);
        }
        if(isScaled) {
            compoundShape->setLocalScaling(GLMConverter::GLMToBlt(this->getTransformation()->getScale()));
        }
        compoundShape->recalculateLocalAabb();
        compoundShape->createAabbTreeFromChildren();
        return compoundShape;
    }

    void transformChangeCallback() {
        if (!hangsFromAnimatedBone()) {
            PhysicalRenderable::updatePhysicsFromTransform();
        }
        markTransformChanged();
        if (!exposedBoneTransforms.empty()) {
            placeAttachments();//a skipped model moving would leave them behind otherwise
            if (poseState == PoseState::CURRENT) {
                writeAttachmentBodies();
            }
        }
    }

    void onTransformUpdated() noexcept override {
        transformChangeCallback();
    }

    void updateTransformFromPhysics() override {
        PhysicalRenderable::updateTransformFromPhysics();
        markTransformChanged();
    }

    //the world uploads the set in prepareFrame. A model outside a world is uploaded by whoever draws it
    // FIXME: I hate that the model updates a component of the world, but creating a cache coherent memory layout required this. I could not think a better pattern
    void setPendingTransformUploads(std::unordered_set<Model*>* pendingUploads) {
        this->pendingTransformUploads = pendingUploads;
    }

    //also how a pipeline change reaches the model, the bits are renumbered then
    void setRenderTagBits(const RenderTagBits* bits) {
        this->renderTagBits = bits;
        refreshTagMasks();
    }

    void markTransformChanged() {
        if (pendingTransformUploads != nullptr) {
            pendingTransformUploads->insert(this);
        }
    }

    bool setupRenderVariables(MeshMeta *meshMetaData);

    const std::vector<MeshMeta *> &getMeshMetaData() const { return cullingEntry->meshMetaData; }

    void setupForTime(uint32_t time) override;

    // A limited version of setup for time, doesn't calculate the bone transforms but determines if animation finished
    void advanceAnimationClock(uint32_t time);
    //bones for the current clock and the transforms of what hangs from them. Enough for drawing, physics never sees it
    void poseBones();
    //poseBones, then the collision shape, the box and the bodies of what hangs from the bones. Only gameplay asks for it
    void posePhysicsBody();

    bool isBlending() const {
        return animationBlend;
    }

    //every place something on this bone can reach in the current clip, without posing. False when the clip has no bounds
    bool getBoneRangeBox(int32_t boneID, float offsetFromBone, float attachmentRadius, glm::vec3 &outMin, glm::vec3 &outMax) const;

    //false while this model or one up its bone chain shows an older moment than its clock
    bool isPoseCurrent() const;
    //a dynamic body or the player is in the ghost of this model or of anything on its bones
    bool needsPoseForPhysics() const;

    void renderWithProgram(std::shared_ptr<GraphicsProgram> program, uint32_t lodLevel) override;

    RenderList convertSingleModelToRenderList(uint32_t lodLevel, float depth, int32_t rigIdOverride = -1) const;
    void renderWithProgramInstanced(const std::vector<glm::uvec4> & modelIndices, GraphicsProgram &program, uint32_t lodLevel);

    bool isAnimated() const { return cullingEntry->animated;}

    void setAnimation(const std::string &animationName, bool looped = true) {
        this->animationName = animationName;
        this->animationNameHash = animationName.empty() ? 0 : hash(animationName);
        this->animationTime = 0;

        this->animationLooped = looped;
        this->animationLastFramePlayed = false;
        if (isAnimated()) {
            poseState = PoseState::STALE;
            posePhysicsBody();//the ghost is set from the clip, the body would keep the old clip's pose until the next tick
        }
    }

    void setAnimationWithBlend(const std::string &animationName, bool looped = true, uint64_t blendTime = 100) {
        this->animationNameOldHash = this->animationNameHash;
        this->animationTimeOld = this->animationTime;
        this->animationLoopedOld = this->animationLooped;

        this->animationName = animationName;
        this->animationNameHash = animationName.empty() ? 0 : hash(animationName);
        this->animationTime = 0;
        this->animationLooped = looped;

        this->animationBlendTime = blendTime;
        this->animationBlend = true;

        this->animationLastFramePlayed = false;
        updateAABB();//the ghost and culling box follow the clip
    }

    std::string getAnimationName() {
        return this->animationName;
    }

    const std::map<std::string, std::shared_ptr<AnimationInterface>>& getAnimations() const {
        return cullingEntry->modelAsset->getAnimations();
    }

    bool isAnimationFinished() {
        return animationLastFramePlayed;
    }

    float getAnimationTimeScale() const {
        return animationTimeScale;
    }

    void setAnimationTimeScale(float animationTimeScale) {
        Model::animationTimeScale = animationTimeScale;
    }

    //rebuilds each mesh's tags from the asset, mass, its material and this object's own edits, the object's list is their union.
    //Whoever changes one of them calls it
    void refreshTags();

    //public for the material panel, which shows what a material gives on its own
    static bool isMaterialTransparent(const Material &material, bool animated);
    static void addDerivedTags(std::vector<TagEdit> &tags, bool animated, bool ambient, bool transparent);

    //a map saved before tag edits holds the whole list, what differs from the derived one becomes this object's edits.
    //Only after finishLoadingMaterials, before it texel transparency is unknown and would turn into an edit
    void convertSavedTags(const std::vector<std::string> &savedTags);

    //picked_object stays with the original
    void copyTagEditsFrom(const Model &otherModel);

    ~Model() override;

    bool fillObjects(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *objectsNode) const override;

    std::shared_ptr<Sound> &getPlayerStepOnSound() {
        return stepOnSound;
    }

    void setPlayerStepOnSound(std::shared_ptr<Sound> stepOnSound) {
        this->stepOnSound = stepOnSound;

        this->stepOnSound->changeGain(0.125f);

        if (this->stepOnSound != nullptr) {
            this->stepOnSound->setLoop(true);
        }

    }

    /************Game Object methods **************/
    uint32_t getWorldObjectID() const override {
        return cullingEntry->worldObjectID;
    }
    ObjectTypes getTypeID() const override {
        return ObjectTypes::MODEL;
    }

     const std::vector<glm::mat4>* getBoneTransforms() const {return &boneTransforms;}

    std::string getName() const override {
        return name + "_" + std::to_string(cullingEntry->worldObjectID);
    }

    ImGuiResult addImGuiEditorElements(const ImGuiRequest &request) override;
    /************Game Object methods **************/

    void attachAI(ActorInterface *AIActor);

    uint32_t getAIID();

    ActorInterface* getAI() const {
        return AIActor;
    }

    void detachAI() {
        this->AIActor = nullptr;
    }

    uint32_t getAssetID() {
        return cullingEntry->modelAsset->getAssetID();
    }

    const std::shared_ptr<ModelAsset>& getModelAsset() const {
        return cullingEntry->modelAsset;
    }

    int32_t getSelectedBoneID() const {
        return selectedBoneID;
    }

    //Used by Editor to apply a click-to-select hit-test result from the bone preview; same field the
    //"Expose Bone for attachment" tree widget already mutates internally.
    void setSelectedBoneID(int32_t newSelectedBoneID) {
        selectedBoneID = newSelectedBoneID;
        boneTreeShouldFollowSelection = true;
    }

    void convertAssetToLimon(std::set<std::vector<std::string>>& convertedAssetsSet);

    /**
     * This method allows attachment to a specific bone of the model, if a bone is selected. If no bone is selected, world transform is returned.
     * If a bone is returned, bone id is set to the parameter attachedBone. If no bone is selected and world transform is returned,
     * parameter will contain -1
     *
     * If the selected bone is not exposed, it creates a transform to expose.
     * @param attachedBone -1 is no bone is selected, bone id if bone is selected
     * @return pointer to selected bones transform or world transform of the object
     */
    Transformation* getAttachmentTransform(int32_t &attachedBone) {
        if(selectedBoneID == -1) {
            attachedBone = -1;
            return &(this->transformation);
        }
        //return bones transformation, create expose transform if there is none.
        if(exposedBoneTransforms.find(selectedBoneID) == exposedBoneTransforms.end()) {
            exposedBoneTransforms[selectedBoneID] = new Transformation();
            glm::vec3 temp1;//these are not used
            glm::vec4 temp2;
            glm::vec3 translate, scale;
            glm::quat orientation;

            bool decomposed [[gnu::unused]] = glm::decompose(this->transformation.getWorldTransform() * boneTransforms[selectedBoneID] * glm::inverse(cullingEntry->modelAsset->getBoneBindOffset(selectedBoneID)), scale, orientation, translate, temp1, temp2);//the bone's own frame, not its skinning matrix, so an offset of zero is the joint
#ifndef NDEBUG
            if (!decomposed) {
                std::cerr << "Bone " << selectedBoneID << " of " << name << " has a singular frame, anything attached to it gets NaN." << std::endl;
            }
#endif

            exposedBoneTransforms[selectedBoneID]->setTranslate(translate);
            exposedBoneTransforms[selectedBoneID]->setScale(scale);
            exposedBoneTransforms[selectedBoneID]->setOrientation(orientation);
        }
        attachedBone = selectedBoneID;
        return exposedBoneTransforms[selectedBoneID];
    }

    /**
     * This method is only to be used by WorldLoader, and even it is not proper, and should be removed.
     * @param attachedBone
     * @return
     */
    Transformation* getAttachmentTransformForKnownBone(int32_t attachmentBoneID) {
        selectedBoneID = attachmentBoneID;
        return getAttachmentTransform(attachmentBoneID);
    }

    // Attachable override: routes to the bone-aware transform selection.
    Transformation* getAttachmentTransformFor(int32_t boneID) override {
        return getAttachmentTransformForKnownBone(boneID);
    }

    bool isTemporary() const {
        return temporary;
    }

    void setTemporary(bool temporary) {
        this->temporary = temporary;
    }

    std::vector<std::shared_ptr<Material>> getMaterials() const override {
        std::vector<std::shared_ptr<Material>> materials;
        for(const auto& element:cullingEntry->modelAsset->getMaterialMap()){
            materials.emplace_back(element.second);
        }
        return materials;
    }

    void setDirtyForFrustum() override {
        cullingEntry->dirtyForFrustum = true;
    }

    bool isDirtyForFrustum() override {
        return cullingEntry->dirtyForFrustum;
    }

    void setCleanForFrustum() override {
        cullingEntry->dirtyForFrustum = false;
    }

    const glm::vec3 &getAabbMax() const override {
        return cullingEntry->aabbMax;
    }

    const glm::vec3 &getAabbMin() const override {
        return cullingEntry->aabbMin;
    }

    void setAabb(const glm::vec3 &newAabbMin, const glm::vec3 &newAabbMax) override;

    CullingEntry* getCullingEntry() const {
        return cullingEntry;
    }

    void refreshTagMasks();

    //World moves the last entry into a released one, the model whose entry moved is pointed at its new place
    void setCullingEntry(CullingEntry* newCullingEntry) {
        this->cullingEntry = newCullingEntry;
    }

    //an edit of this object, it stays over whatever the materials or the engine say later
    bool addTag(const std::string& text) override {
        TagEdits::set(tagEdits, text, true);
        refreshTags();
        return true;
    }

    //recorded even when nothing gives the tag yet, so a material that brings it later doesn't put it back
    bool removeTag(const std::string& text) override {
        TagEdits::set(tagEdits, text, false);
        refreshTags();
        return true;
    }

    const std::vector<TagEdit> &getTagEdits() const {
        return tagEdits;
    }
};

#endif //LIMONENGINE_MODEL_H
