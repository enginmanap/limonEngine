//
// Created by Engin Manap on 30/11/2026.
//

#include "PipelineRenderContext.h"

#include "WorldRenderHolder.h"
#include "../Occlusion/RenderList.h"
#include <iostream>

void PipelineRenderContext::addCamera(Camera *camera, const RenderList *renderList, Light *light, int32_t lightIndex, uint32_t lightLayer) {
    if (usedEntryCount == cameraEntries.size()) {
        cameraEntries.push_back(CameraEntry{});
        renderListAccesses.emplace_back();
    }
    cameraEntries[usedEntryCount] = CameraEntry{camera, renderList, light, lightIndex, lightLayer};
    if (renderList != nullptr) {
        renderList->setAsSource(renderListAccesses[usedEntryCount].getIteration(), graphicsWrapper);
        renderListAccesses[usedEntryCount].setStageRenderOrder(renderOrder);//setMethodSettings runs before the cameras are added
    }
    ++usedEntryCount;
}

void PipelineRenderContext::clear() {
    for (uint32_t entryIndex = 0; entryIndex < usedEntryCount; ++entryIndex) {
        renderListAccesses[entryIndex].getIteration().clearSource();
    }
    usedEntryCount = 0;
    cameraName = nullptr;
    renderTags = nullptr;
    program = nullptr;
}

uint32_t PipelineRenderContext::getRenderListCount() const {
    return usedEntryCount;
}

RenderListInternals::RenderListAccess* PipelineRenderContext::getRenderList(uint32_t renderListIndex) const {
    if (renderListIndex >= usedEntryCount || cameraEntries[renderListIndex].renderList == nullptr) {
        return nullptr;
    }
    return &renderListAccesses[renderListIndex];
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

void PipelineRenderContext::drawSky() const {
    worldRenderSource->drawSky(*program);
}

void PipelineRenderContext::drawGUIImages() const {
    worldRenderSource->drawGUIImages(*program);
}

void PipelineRenderContext::drawGUITexts() const {
    worldRenderSource->drawGUITexts(*program);
}

void PipelineRenderContext::drawParticleEmitters() const {
    worldRenderSource->drawParticleEmitters(*program);
}

void PipelineRenderContext::drawGPUParticleEmitters() const {
    worldRenderSource->drawGPUParticleEmitters(*program);
}

void PipelineRenderContext::drawDebugInformation() const {
    worldRenderSource->drawDebugInformation(*program);
}

void PipelineRenderContext::drawFullScreenQuad() const {
    worldRenderSource->drawFullScreenQuad(*program);
}

void PipelineRenderContext::drawEditor() const {
    worldRenderSource->drawEditor(*program);
}
