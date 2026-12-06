//
// Created by engin on 31.08.2016.
//

#ifndef LIMONENGINE_MODELASSET_H
#define LIMONENGINE_MODELASSET_H


#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <BulletCollision/CollisionShapes/btTriangleMesh.h>
#include <BulletCollision/CollisionShapes/btShapeHull.h>
#include <cstdint>
#include <map>
#include <set>
#include <unordered_map>
#ifdef CEREAL_SUPPORT
#include <cereal/access.hpp>
#include "../Utils/GLMCerealConverters.hpp"
#endif

#include "../Utils/AssimpUtils.h"
#include "../Material.h"
#include "Asset.h"
#include "Lod/LodLadder.h"
#include "MeshAsset.h"
#include "../Utils/GLMConverter.h"
#include "BoneNode.h"
#include "Animations/AnimationInterface.h"

class AnimationAssimp;

class ModelAsset : public Asset {
private:


    #ifdef ASSIMP_VALIDATE_WORKAROUND
    static constexpr unsigned int ASSIMP_FLAGS = (aiProcess_GlobalScale|aiProcess_GenBoundingBoxes | aiProcess_FlipUVs | aiProcessPreset_TargetRealtime_MaxQuality) & ~aiProcess_FindInvalidData & ~aiProcess_RemoveRedundantMaterials;
    #else
    static constexpr  unsigned int ASSIMP_FLAGS = (aiProcess_GlobalScale|aiProcess_GenBoundingBoxes | aiProcess_FlipUVs | aiProcessPreset_TargetRealtime_MaxQuality) & ~aiProcess_RemoveRedundantMaterials;
    #endif
    void loadCPUPart() override;
    void loadGPUPart() override;

    struct BoneInformation {
        glm::mat4 offset;
        glm::mat4 parentOffset;
        glm::mat4 globalMeshInverse;

        template<class Archive>
        void serialize( Archive & ar ) {
            ar( offset, parentOffset, globalMeshInverse);
        }
    };

    struct AnimationSection {
        std::string baseAnimationName;
        std::string animationName;
        float startTime;
        float endTime;

        AnimationSection(const std::string &sourceAnimationName, const std::string &animationName,
                         float startTime, float endTime) : baseAnimationName(
                sourceAnimationName), animationName(animationName), startTime(startTime), endTime(endTime) {}
        //cereal uses
        AnimationSection() : startTime(0), endTime(0){}
        template<class Archive>
        void serialize( Archive & ar ) {
            ar( baseAnimationName, animationName, startTime, endTime);
        }
    };

    std::string name;
    std::string sourcePath;//what embedded textures are keyed by, a limonmodel keeps its source's so the stored materials still find them
    bool flipX = false, flipY = false, flipZ = false;
    bool reverseWinding = false;

    std::map<std::string, std::shared_ptr<AnimationInterface>> animations;//shared for animation sections
    std::shared_ptr<BoneNode> rootNode = nullptr;//bones are shared with meshes
    int32_t boneIDCounter, boneIDCounterPerMesh;

    glm::vec3 boundingBoxMin;
    glm::vec3 boundingBoxMax;
    glm::vec3 centerOffset;

    std::unordered_map<std::string, std::shared_ptr<Material>> materialMap;//shared with model
    std::vector<std::shared_ptr<MeshAsset>> meshes;
    std::map<const std::shared_ptr<const MeshAsset>,std::shared_ptr<Material>> meshMaterialMap;
    std::vector<AnimationSection> animationSections;

    std::unordered_map<std::string, std::shared_ptr<MeshAsset>> simplifiedMeshes;//physics
    std::unordered_map<std::string, BoneInformation> boneInformationMap;

    std::vector<btCompoundShape *> shapeCopies;
    btCompoundShape *compoundShapeForConvex = nullptr; // used for non zero mass objects or animated objects
    std::map<uint32_t, btTransform> bulletTransformMap;
    std::map<uint32_t, btConvexHullShape *> bulletHullMap;
    btTransform baseTransform;
    std::map<uint32_t, uint32_t> boneIdCompoundChildMap;
    std::vector<btBvhTriangleMeshShape *>meshCollisionShapesForTriangle;
    std::vector<btTriangleMesh *> collisionTriangleMeshes;//the shapes above only point at these
    std::vector<btCollisionShape *> reusableMeshes;
    bool hasAnimation;
    LodLadder lodLadder;//this model LOD steps: what was asked, what came out, where each one is used
    bool customizationAfterSave = false;

    bool transparentMaterialUsed = false;

    std::shared_ptr<Material> readMaterial(const aiMaterial *currentMaterial, const std::string &materialName);
    std::shared_ptr<Material> loadMaterials(const aiScene *scene, unsigned int materialIndex);
    //material name to the made up texture path it gets so it doesn't dedup with its twins. Only ModelAssetBuilder sets it, and clears it before it returns
    const std::map<std::string, std::string> *missingTextureStandIns = nullptr;

    void loadConvertedCPUPart();

    //null includedMeshes takes every mesh under the node, the pairs are a node and one of its mesh indices
    void createMeshes(const aiScene *scene, const aiNode *node, glm::mat4 parentTransform,
                      const std::set<std::pair<const aiNode *, uint32_t>> *includedMeshes = nullptr);//parent transform is not reference on purpose
    //if it was, then we would need a stack

    //null keptNodes takes the whole subtree
    std::shared_ptr<BoneNode> loadNodeTree(const aiNode *node, const std::set<const aiNode *> *keptNodes = nullptr);

    bool findNode(const std::string &nodeName, std::shared_ptr<BoneNode>& foundNode, std::shared_ptr<BoneNode> searchRoot) const;

    void traverseAndSetTransform(std::shared_ptr<const BoneNode> boneNode, const glm::mat4 &parentTransform, std::shared_ptr<const AnimationInterface> animation,
                                 float timeInTicks,
                                 std::vector<glm::mat4> &transforms) const;

    /**
    Used only by editor preview of bones/animations

    intentionally separate from the main transform calculation, as it is used in runtime

    Sets the matrices for joints, so editor can render them
    */
    void traverseAndSetJointTransform(std::shared_ptr<const BoneNode> boneNode, const glm::mat4 &parentTransform,
                                      std::shared_ptr<const AnimationInterface> animation, float timeInTicks,
                                      std::vector<glm::mat4> &outJointTransforms) const;
    /**
    Used only by editor preview of bones/animations

    Same as above, but for no-animation/t-pose case
    */
    void traverseAndSetBindPoseJointTransform(std::shared_ptr<const BoneNode> boneNode, const glm::mat4 &parentTransform,
                                              std::vector<glm::mat4> &outJointTransforms) const;

    void traverseAndSetUnskinnedBindPoseTransform(std::shared_ptr<const BoneNode> boneNode, const glm::mat4 &parentTransform,
                                                  std::vector<glm::mat4> &transforms) const;

    void traverseAndSetTransformBlended(std::shared_ptr<const BoneNode> boneNode, const glm::mat4 &parentTransform,
                                        std::shared_ptr<const AnimationInterface> animationOld,
                                        float timeInTicksOld,
                                        std::shared_ptr<const AnimationInterface> animationNew,
                                        float timeInTicksNew,
                                        float blendFactor,
                                        std::vector<glm::mat4> &transforms) const;

    const aiNodeAnim *findNodeAnimation(aiAnimation *pAnimation, std::string basic_string) const;

    void deserializeCustomizations();
    void computeBoundsFromVertices();
    void buildLodLevels(LodLadder::BuildMode buildMode);//measures or reuses, then hands each mesh its plan
    void buildLodGeometry(std::vector<LodLadder::MeshGeometry> &outGeometry) const;
    void loadMixamoAnimations();
    std::string getFlipAxes() const;

    int32_t buildEditorBoneTreeRecursive(std::shared_ptr<BoneNode> boneNode, int32_t selectedBoneNodeID, bool followSelection);

    void collectBoneHierarchyEdgesRecursive(const std::shared_ptr<BoneNode> &boneNode, std::vector<std::pair<uint32_t, uint32_t>> &edges) const;

    void collectUnskinnedBoneIDsRecursive(const std::shared_ptr<BoneNode> &boneNode, std::vector<uint32_t> &boneIDs) const;

    int32_t findBoneIDByNameRecursive(const std::shared_ptr<BoneNode> &boneNode, const std::string &boneName) const;

    bool findBoneBindOffsetRecursive(const std::shared_ptr<BoneNode> &boneNode, int32_t boneID, glm::mat4 &offset) const;

#ifdef CEREAL_SUPPORT
    friend class cereal::access;
#endif
    friend class AssetManager;
    friend class ModelAssetBuilder;
    /**
     * This is used by cereal for deserialize
     */
    ModelAsset() : Asset(nullptr, 0, std::vector<std::string>()) {};

    //an empty asset ModelAssetBuilder fills from part of a scene
    ModelAsset(AssetManager *assetManager, const std::string &path);

public:
    //names the first empty slot of diffuse, ambient, specular. Normal and opacity are never used, a stand-in there breaks lighting or discards pixels. False when all three are taken
    static bool setStandInTexture(Material &material, const std::string &standInPath);

    void bakeAllOccluderLods();//the limonmodel export calls this, load only bakes the level the option asks for

    //the steps, where they are used, and everything the editor edits about them
    const LodLadder &getLodLadder() const {
        return lodLadder;
    }

    //editing a step is two steps of its own: say what is wanted here, then regenerateLods to act on it
    LodLadder &getLodLadder() {
        return lodLadder;
    }

    //the old ranges are gone the moment this returns, so it may only run between frames, never while a render
    //list is holding a level index. The Editor drains a queue for it
    void regenerateLods(LodLadder::BuildMode buildMode);

    bool hasUnsavedChanges() const {
        return customizationAfterSave || lodLadder.hasUnsavedChanges();
    }

    //a source asset writes its sidecar, a converted one rewrites its limonmodel. Bakes every occluder level for
    //the latter, so only between frames. Unsaved flags are cleared only for what was actually written
    bool saveChanges();

    //bakes every occluder level first, so only between frames
    bool writeBinary(const std::string &path);

    //the same .limonmodel bytes, for a writer that doesn't want a file, like the packer adding it to a zip
    bool writeBinary(std::ostream &stream);

    //what writing this asset as a .limonmodel changed, for whoever refers to it: its key, the owner its embedded
    //textures moved to, and each material's hash before and after
    struct LimonConversion {
        std::string assetKey;
        std::string fromOwner;
        std::string toOwner;
        std::unordered_map<uint64_t, uint64_t> materialHashes;
    };

    //targetKey is the key the file will be loaded by, it becomes the owner of its embedded textures. The asset in
    //memory is not changed. Bakes every occluder level first, so only between frames
    bool convertToLimon(const std::string &targetKey, std::ostream &stream, LimonConversion &conversion);
    bool convertToLimon(const std::string &targetKey, const std::string &path, LimonConversion &conversion);

    //written before the archive and checked before it is read, so a file in another layout is refused instead of parsed.
    //Any change to what the file stores bumps the version, in any class it holds: MeshAsset, LodLadder, LevelPlan...
    static constexpr uint32_t LIMONMODEL_MAGIC = 0x4C444D4C;//"LMDL" in file order
    static constexpr uint32_t LIMONMODEL_VERSION = 8;//2: embedded textures belong to the file itself, 4: materials keep the texture path the asset asked for, never the file a lookup found, 5: LOD steps judge filled openings, 6: bone hulls come from the vertex weights, the per bone vertex lists are gone, 7: LOD steps are sizes on screen with a switch distance factor, occluders baked from each level's own vertices, 8: a mesh judged alone may not fill an opening, LOD steps keep an error per mesh

    //true for an asset loaded from a limonmodel, where the file itself is the store rather than a sidecar
    bool isConvertedAsset() const;
    static std::string stripFlipSuffix(const std::string &path, bool &outFlipX, bool &outFlipY, bool &outFlipZ);

    ModelAsset(AssetManager *assetManager, uint32_t assetID, const std::vector<std::string> &fileList);

    //nullptr on failure, the scene lives as long as the importer
    static const aiScene *importScene(Assimp::Importer &assimpImporter, const std::string &path);
    static std::vector<std::shared_ptr<const AssetManager::EmbeddedTexture>> readEmbeddedTextures(const aiScene *scene);
    bool addAnimationAsSubSequence(const std::string &baseAnimationName, const std::string newAnimationName,
                                   float startTime, float endTime);

    bool isAnimated() const;
    //0 for a model with no animation. An unknown name gets the first clip, as playback does
    float getAnimationDurationMilliseconds(const std::string &animationName) const;

    /**
     * This method is used to request a specific animations transform array for a specific time. If looped is false,
     * it will return if the given time was after or equals final frame. It interpolates by time automatically.
     *
     * @param time Requested animation time in miliseconds.
     * @param looped if animation should loop or not. Effects return.
     * @param animationName name of animation to seek.
     * @param transformMatrix transform matrix list for bones
     *
     * @return if last frame of animation is played for not looped animation. Always true for looped ones.
     */
    bool getTransform(float time, bool looped, std::string animationName, std::vector<glm::mat4> &transformMatrix) const; //this method takes vector to avoid copying it

    // only returns if animation finished, without calculating animation itself. Used to skip getTransform which does calculate all bone transforms.
    // Why do we wanna skip it? because object might be out of view, so we might wanna only activate physics on object, if it is still animating
    bool isAnimationFinished(const std::string &animationName, float time, bool looped) const;

    bool getTransformBlended(std::string animationName1, float time1, bool looped1,
                                         std::string animationName2, float time2, bool looped2,
                                         float blendFactor, std::vector<glm::mat4> &transformMatrixVector) const;

    /**
     * Editor Only
     *
     * Computes each bone's own current joint transform (parent-chain accumulated, not the skinning matrix
     * getTransform produces -- see traverseAndSetJointTransform). Used by the bone-exposure
     * preview to visualize joint positions, entirely separate from the gameplay animation path.
     *
     * @param time Requested animation time in milliseconds. Ignored if animationName is empty (bind pose).
     * @param looped if animation should loop or not.
     * @param animationName name of animation to seek, or empty for bind pose.
     * @param outJointTransforms transform list for bones, pre-sized by the caller.
     */
    void getJointTransforms(float time, bool looped, const std::string &animationName, std::vector<glm::mat4> &outJointTransforms) const;

    const glm::vec3 &getBoundingBoxMin() const { return boundingBoxMin; }

    const glm::vec3 &getBoundingBoxMax() const { return boundingBoxMax; }

    const glm::vec3 &getCenterOffset() const { return centerOffset; }

    /*
     * FIXME: the materials should be const too
     */
    const std::unordered_map<std::string, std::shared_ptr<Material>> &getMaterialMap() const { return materialMap; };

    std::shared_ptr<Material> getMeshMaterial(const std::shared_ptr<MeshAsset> &mesh) const {
        auto iter = meshMaterialMap.find(mesh);
        if (iter == meshMaterialMap.end()) {
            return nullptr;
        }
        return meshMaterialMap.at(mesh);
    }

    ~ModelAsset() override;

    std::vector<std::shared_ptr<MeshAsset>> getMeshes() const {
        return meshes;
    }

    //among meshes with the same name and base material content
    uint32_t getMeshOrdinal(size_t meshIndex) const;

    //the packer matches with this too, so it packs what the loader applies. A 0 hash is an old file, matched by name only
    std::vector<size_t> findMeshesOfOverride(const std::string &meshName, uint64_t baseMaterialHash, uint32_t ordinal) const;

    /**
     * This method checks if there is a simplified mesh with same name, and there is, adds simplified one instead of original.
     * @return hybrid of original and simplified meshes
     */
    std::vector<std::shared_ptr<MeshAsset>> getPhysicsMeshes() const {
        if(simplifiedMeshes.size() == 0) {
            return meshes;
        }

        std::vector<std::shared_ptr<MeshAsset>> meshAssets = meshes;//shallow copy
        for (unsigned int i = 0; i < meshes.size(); ++i) {
            std::string meshName = "UCX_" + meshes[i]->getName();
            if(simplifiedMeshes.find(meshName) != simplifiedMeshes.end()) {
                meshAssets[i] = simplifiedMeshes.at(meshName);
            }
        }
        return meshAssets;
    }
    btCompoundShape * getCompoundShapeForMass(uint32_t mass, std::map<uint32_t, uint32_t> &boneIdCompoundChildMap, std::vector<btCollisionShape *>& childrenShapes);

    void fillAnimationSet(unsigned int numAnimation, aiAnimation **pAnimations, const std::string &animationNamePrefix = "");

    const std::map<std::string, std::shared_ptr<AnimationInterface>> &getAnimations() const {
        return animations;
    }

    bool serializeCustomizations();

    int32_t buildEditorBoneTree(int32_t selectedBoneNodeID, bool followSelection);

    /**
    This might be cached, but since it is used for rendering, and we already limit bone count to 128, there is
    virtually no chance this will become a measurable time spent.
    */
    //-1 if this model has no bone with that name, the names are the ones the editor lists
    int32_t getBoneIDByName(const std::string &boneName) const {
        return findBoneIDByNameRecursive(rootNode, boneName);
    }

    /**
     * The inverse bind matrix of the bone, identity for an unknown bone. A bone's skinning matrix is its pose times this,
     * so skinning matrix * inverse(this) is the bone's own frame in model space.
     */
    glm::mat4 getBoneBindOffset(int32_t boneID) const {
        glm::mat4 offset(1.0f);
        findBoneBindOffsetRecursive(rootNode, boneID, offset);
        return offset;
    }

    std::vector<std::pair<uint32_t, uint32_t>> getBoneHierarchyEdges() const {
        std::vector<std::pair<uint32_t, uint32_t>> edges;
        collectBoneHierarchyEdgesRecursive(rootNode, edges);
        return edges;
    }

    //nodes no vertex is weighted to, the pose writes their node frame instead of a skinning matrix
    std::vector<uint32_t> getUnskinnedBoneIDs() const {
        std::vector<uint32_t> boneIDs;
        collectUnskinnedBoneIDsRecursive(rootNode, boneIDs);
        return boneIDs;
    }
#ifdef CEREAL_SUPPORT
    template<class Archive>
    void save( Archive & ar ) const {
        //only the images a material uses, the rest stay empty so "*N" still points at the same index
        std::set<uint32_t> usedTextureIndices;
        for (const std::pair<const std::string, std::shared_ptr<Material>> &material : materialMap) {
            material.second->addEmbeddedTextureIndices(sourcePath, usedTextureIndices);
        }
        std::vector<std::shared_ptr<const AssetManager::EmbeddedTexture>> textures;
        if (!usedTextureIndices.empty()) {
            textures.resize(*usedTextureIndices.rbegin() + 1);
            for (uint32_t textureIndex : usedTextureIndices) {
                textures[textureIndex] = assetManager->getEmbeddedTextures(sourcePath, textureIndex);
            }
        }
        const Material::EmbeddedOwnerRename *ownerRename = Material::activeOwnerRename();
        std::string sourcePathToWrite = ownerRename != nullptr ? ownerRename->to : sourcePath;
        //in mesh order, the map is keyed by pointer and would write in allocation order, so the same model never gave the same bytes
        std::vector<std::shared_ptr<Material>> meshMaterials;
        for (const std::shared_ptr<MeshAsset> &mesh : meshes) {
            std::map<const std::shared_ptr<const MeshAsset>, std::shared_ptr<Material>>::const_iterator meshMaterial = meshMaterialMap.find(mesh);
            meshMaterials.push_back(meshMaterial == meshMaterialMap.end() ? nullptr : meshMaterial->second);
        }
        //the map is sorted, so a material this model knows by several names goes under the first of them
        std::map<const Material *, std::string> ownNames;
        for (const std::pair<const std::string, std::shared_ptr<Material>> &material : materialMap) {
            ownNames.emplace(material.second.get(), material.first);
        }
        const std::map<const Material *, std::string> *previousSaveNames = Material::activeSaveNames();
        Material::activeSaveNames() = &ownNames;
        ar(sourcePathToWrite, boneIDCounter, boneIDCounterPerMesh, textures,                   hasAnimation, rootNode, boundingBoxMax, boundingBoxMin, centerOffset, boneInformationMap, simplifiedMeshes, meshes, animations, animationSections, customizationAfterSave, materialMap, meshMaterials, transparentMaterialUsed, lodLadder);
        Material::activeSaveNames() = previousSaveNames;
    }

    template<class Archive>
    void load( Archive & ar ) {
        std::vector<std::shared_ptr<Material>> meshMaterials;
        std::vector<std::shared_ptr<const AssetManager::EmbeddedTexture>> embeddedTextures;
        ar(sourcePath, boneIDCounter, boneIDCounterPerMesh, embeddedTextures, hasAnimation, rootNode, boundingBoxMax, boundingBoxMin, centerOffset, boneInformationMap, simplifiedMeshes, meshes, animations, animationSections, customizationAfterSave, materialMap, meshMaterials, transparentMaterialUsed, lodLadder);
        if (meshMaterials.size() != meshes.size()) {
            AssetManager::failLoad(name + " has " + std::to_string(meshes.size()) + " meshes but " + std::to_string(meshMaterials.size()) +
                                   " mesh materials, the file is broken. Re-export it from its source model.");
            materialMap.clear();//not registered yet, the destructor would unregister them
            return;//everything is read by now, so cereal has nothing left to continue with
        }
        for (const std::shared_ptr<MeshAsset> &mesh : meshes) {
            if (mesh->hasNonFiniteVertex()) {
                AssetManager::failLoad(name + " mesh " + mesh->getName() + " has a vertex position that is not a finite number. Re-export it from its source model.");
                materialMap.clear();//not registered yet, the destructor would unregister them
                return;
            }
        }
        for (const std::pair<const std::string, std::shared_ptr<MeshAsset>> &simplifiedMesh : simplifiedMeshes) {
            if (simplifiedMesh.second->hasNonFiniteVertex()) {
                AssetManager::failLoad(name + " mesh " + simplifiedMesh.first + " has a vertex position that is not a finite number. Re-export it from its source model.");
                materialMap.clear();//not registered yet, the destructor would unregister them
                return;
            }
        }
        //now update embedded textures to assetManager
        for (size_t meshIndex = 0; meshIndex < meshes.size(); ++meshIndex) {
            meshMaterialMap[meshes[meshIndex]] = meshMaterials[meshIndex];
        }
        //before afterLoad, it requests the embedded textures by these images
        if (!embeddedTextures.empty()) {
            assetManager->addEmbeddedTextures(this->sourcePath, embeddedTextures);
        }

        for (auto& materialPair:materialMap) {

            std::vector<std::map<const std::shared_ptr<const MeshAsset>,std::shared_ptr<Material>>::iterator> meshMaterialToUpdateItList;
            for (std::map<const std::shared_ptr<const MeshAsset>,std::shared_ptr<Material>>::iterator it = meshMaterialMap.begin(); it != meshMaterialMap.end(); ++it) {
                if(it->second == materialPair.second) {
                    meshMaterialToUpdateItList.emplace_back(it);
                }
            }
            //textures while the material is still only ours, as the assimp path does. Registered first, it could be dedup'ed
            //into another model loading on another thread, and both would attach at once
            materialPair.second->afterLoad(assetManager);
            //asset's own materials, not overrides, so register like the fresh assimp path does. As
            //overrides they would each install a forwarding rule and replace their own base everywhere
            materialPair.second = assetManager->getMaterialRegistry().registerMaterial(materialPair.second);
            for (auto& meshMaterialToUpdateIt: meshMaterialToUpdateItList) {
                meshMaterialMap[meshMaterialToUpdateIt->first] = materialPair.second;
            }
        }
        buildPhysicsMeshes();
    }
#endif

    void buildPhysicsMeshes();
private:
    //nullptr for no points
    btConvexHullShape *buildConvexHull(const std::vector<glm::vec3> &points, const std::string &partName) const;
    bool isHullInsidePoints(const btShapeHull *hull, const glm::vec3 &pointsMin, const glm::vec3 &pointsMax, float margin) const;
};


#endif //LIMONENGINE_MODELASSET_H
