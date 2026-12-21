//
// Created by Engin Manap on 30/11/2026.
//

#ifndef LIMONENGINE_PIPELINERENDERCONTEXT_H
#define LIMONENGINE_PIPELINERENDERCONTEXT_H

#include <string>
#include <vector>
#include <deque>
#include <memory>
#include "limonAPI/Graphics/RenderContext.h"
#include "../Occlusion/RenderListIteration.h"
#include "../Utils/HashUtil.h"

class RenderList;
class GraphicsInterface;
class GraphicsProgram;
class Camera;
class Light;
class WorldRenderHolder;
class GraphicsPipelineStage;

//kept by WorldRenderSource and refilled for every render method call, so a frame doesn't allocate
class PipelineRenderContext final : public RenderContext {
public:
    //one camera of the stage
    struct CameraEntry {
        Camera* camera;
        const RenderList* renderList;//nullptr if the camera has no list for the stage's tags
        Light* light;//nullptr for a camera that isn't a light's
        int32_t lightIndex;//renderLightIndex, -1 for a camera that isn't a light's
        uint32_t lightLayer;//renderLightLayer, the camera's position in the light's cameras
    };

private:
    GraphicsInterface* graphicsWrapper;
    const WorldRenderHolder* worldRenderSource;
    std::vector<CameraEntry> cameraEntries;
    uint32_t usedEntryCount = 0;//cameraEntries only grows, so a frame doesn't allocate
    mutable std::deque<RenderListInternals::RenderListAccess> renderListAccesses;//one per entry, a deque so growing never moves them. plugins walk them through a const context
    const std::string* cameraName = nullptr;//the render method's own, only valid during its call
    const std::vector<HashUtil::HashedString>* renderTags = nullptr;
    RenderOrder renderOrder = RenderOrder::FRONT_TO_BACK;
    bool clearsOwnLayers = false;
    const std::shared_ptr<GraphicsProgram>* program = nullptr;//a pointer, a copy would touch the refcount for every method every frame
    GraphicsPipelineStage* stage = nullptr;
    mutable bool singleLayersAttached = false;//clear() puts the stage's whole outputs back, or the next method draws into one layer

    int32_t getOwnLayer(const CameraEntry &cameraEntry, const Texture &output, uint32_t faceIndex) const;
    uint32_t getOwnLayerCount(const CameraEntry &cameraEntry, const Texture &output) const;
    void attachWholeOutputs() const;

public:
    PipelineRenderContext(GraphicsInterface* graphicsWrapper, const WorldRenderHolder* worldRenderSource)
            : graphicsWrapper(graphicsWrapper), worldRenderSource(worldRenderSource) {}

    void setMethodSettings(const std::string &cameraName, const std::vector<HashUtil::HashedString> &renderTags, RenderOrder renderOrder,
                           bool clearsOwnLayers, const std::shared_ptr<GraphicsProgram> &program, GraphicsPipelineStage* stage) {
        this->cameraName = &cameraName;
        this->renderTags = &renderTags;
        this->renderOrder = renderOrder;
        this->clearsOwnLayers = clearsOwnLayers;
        this->program = &program;
        this->stage = stage;
    }

    void addCamera(Camera* camera, const RenderList* renderList, Light* light, int32_t lightIndex, uint32_t lightLayer);
    void clear();//ends the walk a renderFrame left open, puts back attachments it changed

    //engine side, built-in methods read these
    const std::string& getCameraName() const {
        return *cameraName;
    }

    const std::vector<HashUtil::HashedString>& getRenderTags() const {
        return *renderTags;
    }

    uint32_t getCameraCount() const {
        return usedEntryCount;
    }

    const CameraEntry& getCameraEntry(uint32_t entryIndex) const {
        return cameraEntries[entryIndex];
    }

    uint32_t getRenderListCount() const override;
    RenderListInternals::RenderListAccess* getRenderList(uint32_t renderListIndex) const override;//the concrete type, so built-ins walk without virtual calls
    int32_t getLightIndex(uint32_t renderListIndex) const override;
    uint32_t getLightLayer(uint32_t renderListIndex) const override;

    RenderOrder getRenderOrder() const override {
        return renderOrder;
    }

    bool shouldClearOwnLayers() const override {
        return clearsOwnLayers;
    }

    void clearOwnLayers(uint32_t renderListIndex) const override;
    void attachOwnLayers(uint32_t renderListIndex) const override;

    bool hasSky() const override;
    bool hasParticleEmitters() const override;
    bool hasGPUParticleEmitters() const override;
    bool hasDebugInformation() const;//engine only, like drawEditor
    bool hasEditorWork() const;
    void drawSky() const override;
    void drawGUIImages() const override;
    void drawGUITexts() const override;
    void drawParticleEmitters() const override;
    void drawGPUParticleEmitters() const override;
    void drawDebugInformation() const override;
    void drawFullScreenQuad() const override;

    void drawEditor() const;//engine only, it changes the world
    void drawLight(uint32_t entryIndex) const;//engine only, sets renderLightIndex and renderLightLayer, draws the list and marks the camera clean
};

#endif //LIMONENGINE_PIPELINERENDERCONTEXT_H
