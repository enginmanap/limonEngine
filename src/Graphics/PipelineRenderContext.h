//
// Created by Engin Manap on 30/11/2026.
//

#ifndef LIMONENGINE_PIPELINERENDERCONTEXT_H
#define LIMONENGINE_PIPELINERENDERCONTEXT_H

#include <string>
#include <vector>
#include <deque>
#include "limonAPI/Graphics/RenderContext.h"
#include "../Occlusion/RenderListIteration.h"
#include "../Utils/HashUtil.h"

class RenderList;
class GraphicsInterface;
class Camera;
class Light;

//kept by World and refilled for every render method call, so a frame doesn't allocate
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
    std::vector<CameraEntry> cameraEntries;
    uint32_t usedEntryCount = 0;//cameraEntries only grows, so a frame doesn't allocate
    mutable std::deque<RenderListInternals::RenderListIteration> renderListIterations;//one per entry, a deque so growing never moves them. plugins walk them through a const context
    const std::string* cameraName = nullptr;//the render method's own, only valid during its call
    const std::vector<HashUtil::HashedString>* renderTags = nullptr;
    RenderOrder renderOrder = RenderOrder::FRONT_TO_BACK;

public:
    explicit PipelineRenderContext(GraphicsInterface* graphicsWrapper) : graphicsWrapper(graphicsWrapper) {}

    void setMethodSettings(const std::string &cameraName, const std::vector<HashUtil::HashedString> &renderTags, RenderOrder renderOrder) {
        this->cameraName = &cameraName;
        this->renderTags = &renderTags;
        this->renderOrder = renderOrder;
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
    RenderListInterface* getRenderList(uint32_t renderListIndex) const override;
    int32_t getLightIndex(uint32_t renderListIndex) const override;
    uint32_t getLightLayer(uint32_t renderListIndex) const override;

    RenderOrder getRenderOrder() const override {
        return renderOrder;
    }
};

#endif //LIMONENGINE_PIPELINERENDERCONTEXT_H
