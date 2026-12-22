//
// Created by Engin Manap on 30/11/2026.
//

#include "PipelineRenderContext.h"

#include "WorldRenderHolder.h"
#include "GraphicsPipelineStage.h"
#include "../Camera/Camera.h"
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
    clearsOwnLayers = false;
    program = nullptr;
    if (singleLayersAttached && stage != nullptr) {
        attachWholeOutputs();
    }
    stage = nullptr;
}

//0 means the camera owns all of the output
uint32_t PipelineRenderContext::getOwnLayerCount(const CameraEntry &cameraEntry, const Texture &output) const {
    if (cameraEntry.light == nullptr) {
        return 0;
    }
    switch (output.getType()) {
        case GraphicsInterface::TextureTypes::T2D_ARRAY:        return 1;
        case GraphicsInterface::TextureTypes::TCUBE_MAP_ARRAY:  return 6;
        default:                                                return 0;
    }
}

//the same numbers the shadow shaders write to: cascade renderLightLayer, cube face renderLightIndex*6+face
int32_t PipelineRenderContext::getOwnLayer(const CameraEntry &cameraEntry, const Texture &output, uint32_t faceIndex) const {
    if (output.getType() == GraphicsInterface::TextureTypes::TCUBE_MAP_ARRAY) {
        return cameraEntry.lightIndex * 6 + (int32_t)faceIndex;
    }
    return (int32_t)cameraEntry.lightLayer;
}

void PipelineRenderContext::attachWholeOutputs() const {
    for (const std::pair<const GraphicsInterface::FrameBufferAttachPoints, std::shared_ptr<Texture>> &output : stage->getOutputs()) {
        stage->attachOutputLayer(output.first, output.second, -1);
    }
    singleLayersAttached = false;
}

uint64_t PipelineRenderContext::getTick() const {
    return worldRenderSource->getTick();
}

int64_t PipelineRenderContext::getTicksSinceDrawn(uint32_t cameraIndex) const {
    if (cameraIndex >= usedEntryCount || !cameraEntries[cameraIndex].camera->wasDrawn()) {
        return -1;
    }
    return (int64_t)(worldRenderSource->getTick() - cameraEntries[cameraIndex].camera->getDrawnTick());
}

bool PipelineRenderContext::isDrawPending(uint32_t cameraIndex) const {
    if (cameraIndex >= usedEntryCount) {
        return false;
    }
    return cameraEntries[cameraIndex].camera->isDrawPending();
}

void PipelineRenderContext::clearOwnLayers(uint32_t cameraIndex) const {
    if (!clearsOwnLayers || stage == nullptr || cameraIndex >= usedEntryCount) {
        return;
    }
    const CameraEntry &cameraEntry = cameraEntries[cameraIndex];
    for (const std::pair<const GraphicsInterface::FrameBufferAttachPoints, std::shared_ptr<Texture>> &output : stage->getOutputs()) {
        uint32_t ownLayerCount = getOwnLayerCount(cameraEntry, *output.second);
        if (ownLayerCount == 0) {
            if (singleLayersAttached) {
                stage->attachOutputLayer(output.first, output.second, -1);
            }
            stage->clearAttachment(output.first);
            continue;
        }
        //a clear on a layered attachment hits every layer, so one layer at a time
        for (uint32_t faceIndex = 0; faceIndex < ownLayerCount; ++faceIndex) {
            stage->attachOutputLayer(output.first, output.second, getOwnLayer(cameraEntry, *output.second, faceIndex));
            stage->clearAttachment(output.first);
        }
        singleLayersAttached = true;
    }
}

void PipelineRenderContext::attachOwnLayers(uint32_t cameraIndex) const {
    if (stage == nullptr || cameraIndex >= usedEntryCount) {
        return;
    }
    const CameraEntry &cameraEntry = cameraEntries[cameraIndex];
    bool anySingleLayer = false;
    for (const std::pair<const GraphicsInterface::FrameBufferAttachPoints, std::shared_ptr<Texture>> &output : stage->getOutputs()) {
        //a cube array stays layered, the geometry shader picks the face
        if (getOwnLayerCount(cameraEntry, *output.second) == 1) {
            stage->attachOutputLayer(output.first, output.second, getOwnLayer(cameraEntry, *output.second, 0));
            anySingleLayer = true;
        } else if (singleLayersAttached) {
            stage->attachOutputLayer(output.first, output.second, -1);
        }
    }
    singleLayersAttached = anySingleLayer;
}

uint32_t PipelineRenderContext::getRenderListCount() const {
    return usedEntryCount;
}

RenderListInternals::RenderListAccess* PipelineRenderContext::getRenderList(uint32_t cameraIndex) const {
    if (cameraIndex >= usedEntryCount || cameraEntries[cameraIndex].renderList == nullptr) {
        return nullptr;
    }
    return &renderListAccesses[cameraIndex];
}

int32_t PipelineRenderContext::getLightIndex(uint32_t cameraIndex) const {
    if (cameraIndex >= usedEntryCount) {
        return -1;
    }
    return cameraEntries[cameraIndex].lightIndex;
}

uint32_t PipelineRenderContext::getLightLayer(uint32_t cameraIndex) const {
    if (cameraIndex >= usedEntryCount) {
        return 0;
    }
    return cameraEntries[cameraIndex].lightLayer;
}

bool PipelineRenderContext::hasWorldContent(WorldContent content) const {
    return worldRenderSource->hasWorldContent(content);
}

void PipelineRenderContext::drawWorldContent(WorldContent content) const {
    worldRenderSource->drawWorldContent(content, *program);
}

void PipelineRenderContext::drawFullScreenQuad() const {
    worldRenderSource->drawFullScreenQuad(*program);
}

void PipelineRenderContext::drawLight(uint32_t entryIndex) const {
    worldRenderSource->drawLight(cameraEntries[entryIndex], *program);
}
