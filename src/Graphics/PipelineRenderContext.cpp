//
// Created by Engin Manap on 30/11/2026.
//

#include "PipelineRenderContext.h"

#include "../Occlusion/RenderList.h"
#include <iostream>

void PipelineRenderContext::addCamera(Camera *camera, const RenderList *renderList, Light *light, int32_t lightIndex, uint32_t lightLayer) {
    if (usedEntryCount == cameraEntries.size()) {
        cameraEntries.push_back(CameraEntry{});
        renderListIterations.emplace_back();
    }
    cameraEntries[usedEntryCount] = CameraEntry{camera, renderList, light, lightIndex, lightLayer};
    if (renderList != nullptr) {
        renderList->setAsSource(renderListIterations[usedEntryCount], graphicsWrapper);
    }
    ++usedEntryCount;
}

void PipelineRenderContext::clear() {
    for (uint32_t entryIndex = 0; entryIndex < usedEntryCount; ++entryIndex) {
        renderListIterations[entryIndex].clearSource();
    }
    usedEntryCount = 0;
    cameraName = nullptr;
    renderTags = nullptr;
}

uint32_t PipelineRenderContext::getRenderListCount() const {
    return usedEntryCount;
}

RenderListInterface* PipelineRenderContext::getRenderList(uint32_t renderListIndex) const {
    if (renderListIndex >= usedEntryCount || cameraEntries[renderListIndex].renderList == nullptr) {
        return nullptr;
    }
    return &renderListIterations[renderListIndex];
}

int32_t PipelineRenderContext::getLightIndex(uint32_t renderListIndex) const {
    if (renderListIndex >= usedEntryCount) {
        return -1;
    }
    return cameraEntries[renderListIndex].lightIndex;
}

uint32_t PipelineRenderContext::getLightLayer(uint32_t renderListIndex) const {
    if (renderListIndex >= usedEntryCount) {
        return 0;
    }
    return cameraEntries[renderListIndex].lightLayer;
}
