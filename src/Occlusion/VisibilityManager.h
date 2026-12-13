#ifndef LIMONENGINE_VISIBILITYMANAGER_H
#define LIMONENGINE_VISIBILITYMANAGER_H

#include <vector>
#include <unordered_map>
#include <memory>
#include <set>
#include "SDL3Helper.h"
#include "VisibilityRequest.h"
#include "glm/glm.hpp"

class World;
class Camera;
class ModelGroup;
class LodLadder;
class RenderList;
class GraphicsPipeline;
class VisibilityManager {

    World* world;

    /**
     * this variable is used as camera and tag list. Outer map is camera, inner map is tag list. Neither should be removed from this map,
     * unless a camera is removed, or render pipeline change, as tags come from the pipeline.
     *
     * This map is also used as a list of Cameras, and Hashes, so if a camera is removed, it should be removed from this map
     * In case of a clear, we should not clear the hashes, as it is basically meaningless.
     *
     * RenderList is a custom container of meshes to render for that camera + tag, materials and order of rendering.
     */
    std::unordered_map<Camera*, std::unordered_map<std::vector<uint64_t>, RenderList, VisibilityRequest::uint64_vector_hasher>*> cullingResults;
    bool multiThreadedCulling = true;

    void fillVisibleObjectsUsingTags();
    std::map<VisibilityRequest*, SDL2MultiThreading::InternalThread*> occlusionThreadManager();
    void resetVisibilityBufferForRenderPipelineChange();
    void resetCameraTagsFromPipeline(const std::map<std::string, std::vector<std::set<std::string>>> &cameraRenderTagListMap);
    void resetTagsAndRefillCulling();

    static void fillVisibleObjectPerCamera(const VisibilityRequest* request);
    //a mesh goes in where the list's tags match its own, all of them when the model's meshes share their tags. Both return how many they added
    static uint32_t addMeshesMatching(const CullingEntry& cullingEntry, const TagMask& listTagMask, uint32_t lod, float depth, RenderList* renderList);
    static uint32_t addToMatchingLists(const CullingEntry& cullingEntry, const VisibilityRequest* visibilityRequest, uint32_t lod, float depth);
    static bool passesOccluderSize(const VisibilityRequest* visibilityRequest, const ModelGroup* group, float ownScreenSize, const glm::mat4& cameraProjectionMatrix, float occluderSize, float groupMemberMinSize);
    static float groupScreenSize(const VisibilityRequest* visibilityRequest, const ModelGroup* group, const glm::mat4& cameraProjectionMatrix);
    static void staticOcclusionThread(VisibilityRequest* request);
    static bool isSkippedByLodDistance(float skipRenderDistance, float skipRenderSize, float maxSkipRenderSize, const glm::mat4 &cameraProjectionMatrix, const glm::vec3& playerPosition, glm::vec3 minAABB, glm::vec3 maxAABB, float &objectAverageDepth, float &objectScreenSize, float &objectDistance);
    static bool hasNonOccluderTag(const Model::MeshMeta& meshMeta);

    static uint32_t selectOccluderLod(const LodLadder& ladder, int32_t forcedFullLadderLevel, float occluderPixelSizeAtObject,
                                      float objectScale, float filledPixels);
    void setPlayerPixel(VisibilityRequest *request) const;
    //nearest point of the box, zero inside it
    static float distanceToBox(const glm::vec3 &point, const glm::vec3 &minAABB, const glm::vec3 &maxAABB);

    std::map<VisibilityRequest*, SDL2MultiThreading::InternalThread*> visibilityThreadPool;
    /*
     * Barrier for waiting until all culling threads are finished. If somehow the registers and releases are not
     * the same number, it logs an error
     */
    SDL2MultiThreading::Barrier cullingBarrier{"culling"};

public:
    explicit VisibilityManager(World* world);
    ~VisibilityManager();

    void stop();
    void start();

    void update();
    void onPipelineChange();
    std::unordered_map<Camera*, std::unordered_map<std::vector<uint64_t>, RenderList, VisibilityRequest::uint64_vector_hasher>*>& getCullingResults();
    //what occlusion_debugReverse left out of the normal lists for the player camera, null if there is no player camera request
    const RenderList* getDebugOverlayRenderList() const;
    //for a model removed between culling passes, a frame without a tick draws the last lists again. The scene draws nothing until the next tick rebuilds them
    void clearAllRenderLists();
    //main thread only, between culling passes. from == to is a removed last entry
    void moveCullingEntrySlots(size_t from, size_t to);
    void addCamera(Camera* camera);
    void removeCamera(Camera* camera);
    void removeCameras(const std::vector<Camera*>& cameras);
};

#endif //LIMONENGINE_VISIBILITYMANAGER_H
