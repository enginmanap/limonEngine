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
    const std::shared_ptr<GraphicsProgram>* program = nullptr;//a pointer, a copy would touch the refcount for every method every frame

public:
    PipelineRenderContext(GraphicsInterface* graphicsWrapper, const WorldRenderHolder* worldRenderSource)
            : graphicsWrapper(graphicsWrapper), worldRenderSource(worldRenderSource) {}

    void setMethodSettings(const std::string &cameraName, const std::vector<HashUtil::HashedString> &renderTags, RenderOrder renderOrder,
                           const std::shared_ptr<GraphicsProgram> &program) {
        this->cameraName = &cameraName;
        this->renderTags = &renderTags;
        this->renderOrder = renderOrder;
        this->program = &program;
    }

    void addCamera(Camera* camera, const RenderList* renderList, Light* light, int32_t lightIndex, uint32_t lightLayer);
    void clear();//ends the walk a renderFrame left open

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

    void drawSky() const override;
    void drawGUIImages() const override;
    void drawGUITexts() const override;
    void drawParticleEmitters() const override;
    void drawGPUParticleEmitters() const override;
    void drawDebugInformation() const override;
    void drawFullScreenQuad() const override;

    void drawEditor() const;//engine only, it changes the world
};

#endif //LIMONENGINE_PIPELINERENDERCONTEXT_H
