//
// Created by engin on 14.09.2016.
//

#ifndef LIMONENGINE_MESHASSET_H
#define LIMONENGINE_MESHASSET_H

#include <vector>
#include <map>
#include <string>
#include <limits>
#include <assimp/scene.h>
#include <glm/glm.hpp>

#include "../Material.h"
#include "BoneNode.h"
#include "Lod/LodLadder.h"
#include "../Utils/AlignedAllocator.hpp"
#ifdef CEREAL_SUPPORT
#include <cereal/access.hpp>
#include <cereal/types/memory.hpp>
#include <cereal/types/vector.hpp>
#include <cereal/types/map.hpp>
#include "../Utils/GLMCerealConverters.hpp"
#endif


class MeshAsset {
public:
    //a ceiling for anything that needs a bound, the level count itself comes from the options and is per model
    static constexpr uint32_t LOD_MAX_LEVEL_COUNT = 16;//RenderList packs the level into its keys, raising this past what fits stops the build in RenderListData.h
    static constexpr uint32_t NO_RENDER_LIST_ID = std::numeric_limits<uint32_t>::max();
private:
    uint32_t vao, ebo;
    uint32_t vertexCount;
    uint32_t renderListId = NO_RENDER_LIST_ID;//AssetManager hands it out with the GPU part, never serialized
    //index 0 is the original mesh and always exists, the rest are index ranges appended into faces
    std::vector<uint32_t> triangleCount;
    std::vector<uint32_t> offsets;
    //what the ranges above were built from. A model loaded from a binary arrives with both, so matching it is
    //how a converted model skips simplifying everything again at load
    std::vector<LodLadder::LevelPlan> builtPlan;
    glm::vec4 minAABB, maxAABB;

    std::vector<glm::vec3> vertices;
    std::vector<glm::vec3> normals;
    std::vector<glm::u16vec3> faces; //Possible reason for non portable data
    std::vector<glm::vec2> textureCoordinates;
    std::string name;

    std::shared_ptr<const BoneNode> skeleton;
    std::map<std::string, uint32_t> boneIdMap;

    bool bones;

    //below 2 elements are used for passing id-weight pairs to GPU
    std::vector<glm::lowp_uvec4> boneIDs;
    std::vector<glm::vec4> boneWeights;

    glm::mat4 parentTransform;
    bool isPartOfAnimated;


    bool reverseWinding = false;

    //one per LOD, so the occluder level is a runtime choice. SDOC reads bakes with SIMD loads, hence the alignment
    std::vector<std::vector<uint16_t, AlignedAllocator<uint16_t, 64>>> bakedOccluders;

    std::vector<uint32_t> bufferObjects;
    bool setTriangles(const aiMesh *currentMesh);
    //assimp splits on channels we never read, like a second uv set. Those copies leave seam vertices with extra
    //wedges, which meshopt locks, so the same model simplifies differently depending on what its file carried
    void weldIdenticalVertices();

    void normalizeTextureCoordinates(glm::vec2 &textureCoordinates) const;
#ifdef CEREAL_SUPPORT
    friend class cereal::access;
#endif
    MeshAsset(){}
public:
    MeshAsset(const aiMesh *currentMesh, std::string name, std::shared_ptr<const BoneNode> meshSkeleton,
              const glm::mat4 &parentTransform, const bool isPartOfAnimated, bool reverseWinding = false);
    //AssetManager keeps one of each, a copy would share the render list id
    MeshAsset(const MeshAsset&) = delete;
    MeshAsset& operator=(const MeshAsset&) = delete;

    /**
     * Builds the index ranges for the levels ModelAsset calibrated. Separate from the constructor because the
     * calibration that decides these needs every mesh of the model to exist first.
     */
    void buildLods(const LodGenerator *generator, const std::vector<LodLadder::LevelPlan> &plan);

    //true when the ranges this mesh holds were built from exactly this plan, so there is nothing to do
    bool hasLodsFor(const std::vector<LodLadder::LevelPlan> &plan) const;
    void bakeOccluderLod(uint32_t lodLevel);
    void bakeAllOccluderLods();
    /**
     * This method sets GPU side of the deserialization, and uses AssetManager to access GPU with getGraphicsWrapper
     *
     * @param assetManager
     */
    void loadGPUPart(AssetManager *assetManager);
    //after buildLods rebuilt the ranges, the GPU still holds the old ones until this runs. Positions go along
    //because the backend has no index only update, not because they changed
    void reuploadGeometryBuffers(AssetManager *assetManager);

    // one entry per LOD, level 0 is the original mesh
    const uint32_t *getTriangleCount() const {
        return triangleCount.data();
    }

    const uint32_t *getOffsets() const{
        return offsets.data();
    }

    //empty for animated meshes and for anything the baker rejected, those still go through the raw index range
    const std::vector<uint16_t, AlignedAllocator<uint16_t, 64>> &getBakedOccluder(uint32_t requestedLodLevel) const {
        uint32_t lodLevel = requestedLodLevel < bakedOccluders.size() ? requestedLodLevel : (uint32_t) bakedOccluders.size() - 1;
        while (lodLevel > 0 && bakedOccluders[lodLevel].empty()) {//a LOD can simplify to nothing, or the baker can refuse it
            uint32_t ownerLevel = getRangeOwner(lodLevel);
            if (ownerLevel != lodLevel) {
                lodLevel = ownerLevel;//never baked itself, the levels in between are other shapes
                continue;
            }
            lodLevel--;
        }
        return bakedOccluders[lodLevel];
    }

    //a level with a finer one's triangle count points at that range instead of a copy, this is the finest level drawing it.
    //Offset alone isn't enough, a level simplified to nothing starts where the next one does
    uint32_t getRangeOwner(uint32_t lodLevel) const {
        if (lodLevel >= offsets.size()) {
            return lodLevel;
        }
        for (uint32_t ownerLevel = 0; ownerLevel < lodLevel; ++ownerLevel) {
            if (offsets[ownerLevel] == offsets[lodLevel] && triangleCount[ownerLevel] == triangleCount[lodLevel]) {
                return ownerLevel;
            }
        }
        return lodLevel;
    }

    uint32_t getSimplestLodLevel(uint32_t requestedLodLevel) const {
        if (triangleCount.empty()) {
            return 0;
        }
        uint32_t lodLevel = requestedLodLevel < triangleCount.size() ? requestedLodLevel : (uint32_t) triangleCount.size() - 1;
        while (lodLevel > 0 && triangleCount[lodLevel] == 0) {//simplification can bottom out at zero triangles
            lodLevel--;
        }
        return lodLevel;
    }

    uint32_t getVao() const { return vao; }

    const std::vector<glm::vec3>& getVertices() {
        return vertices;
    }

    const std::vector<glm::u16vec3>& getFaces() {
        return faces;
    }

    const std::vector<glm::vec3>& getNormals() const {
        return normals;
    }

    const std::vector<glm::vec2>& getTextureCoordinates() const {
        return textureCoordinates;
    }

    //a mesh of an animated model keeps its vertices in its own space, this places them in the bind pose
    const glm::mat4 &getParentTransform() const {
        return parentTransform;
    }

    bool isAnimatedPart() const {
        return isPartOfAnimated;
    }

    const std::vector<glm::lowp_uvec4> &getBoneIDs() const {
        return boneIDs;
    }

    const std::vector<glm::vec4> &getBoneWeights() const {
        return boneWeights;
    }

    uint32_t getEbo() const { return ebo; }


    bool addWeightToVertex(uint32_t boneID, unsigned int vertex, float weight);

    bool hasBones() const;

    //a NaN or infinite position breaks everything the mesh feeds: rendering, LODs, occluders and physics
    bool hasNonFiniteVertex() const;

    const glm::vec4& getAabbMin() const {
        return minAABB;
    }

    const glm::vec4& getAabbMax() const {
        return maxAABB;
    }

    //NO_RENDER_LIST_ID until the GPU part loads, and again after AssetManager frees the model
    uint32_t getRenderListId() const {
        return renderListId;
    }

    void releaseRenderListId(AssetManager *assetManager);

    ~MeshAsset() {
        //FIXME buffer objects are not freed!
    }

    void fillBoneMap(std::shared_ptr<const BoneNode> boneNode);

    const std::string& getName() const {
        return name;
    }
#ifdef CEREAL_SUPPORT
    //a change here changes the .limonmodel layout, bump ModelAsset::LIMONMODEL_VERSION
    template<class Archive>
    void serialize(Archive & archive){
        archive( vertices, normals, textureCoordinates, faces, vertexCount, triangleCount, offsets, builtPlan, bakedOccluders, skeleton, bones, boneIDs, boneWeights, boneIdMap, name, isPartOfAnimated, parentTransform, minAABB, maxAABB);
    }
#endif
};


#endif //LIMONENGINE_MESHASSET_H
