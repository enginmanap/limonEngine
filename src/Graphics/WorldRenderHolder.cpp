//
// Created by Engin Manap on 2/12/2026.
//

#include "WorldRenderHolder.h"

#include "../World.h"
#include "../BulletDebugDrawer.h"
#include "../Editor/Editor.h"
#include "../AI/AIMovementGrid.h"
#include "../GUI/GUILayer.h"
#include "../GUI/GUICursor.h"
#include "../GUI/GUITextDynamic.h"
#include "../GameObjects/GUIText.h"
#include "../Occlusion/RenderList.h"
#include "../Occlusion/VisibilityManager.h"
#include "../GameObjects/Light.h"
#include "../Utils/HardCodedTags.h"
#include "../Utils/GLMConverter.h"
#include "../Utils/FrameTimeTracker.h"
#include "../Profiler/ProfilerMacros.h"
#include "../Profiler/RenderProfileScope.h"
#include "PostProcess/QuadRender.h"
#include "limonAPI/util/Logger.h"
#include "limonAPI/Graphics/GraphicsProgram.h"

const RenderList* WorldRenderHolder::findRenderListForTags(const std::unordered_map<std::vector<uint64_t>, RenderList, VisibilityRequest::uint64_vector_hasher> &renderLists,
                                                           const std::vector<HashUtil::HashedString> &tags) {
    for (const std::pair<const std::vector<uint64_t>, RenderList>& renderListEntry: renderLists) {
        if (VisibilityRequest::vectorComparator(renderListEntry.first, tags)) {
            return &renderListEntry.second;
        }
    }
    return nullptr;
}

PipelineRenderContext& WorldRenderHolder::fillRenderContext(const std::string &cameraName, const std::vector<HashUtil::HashedString> &tags, RenderOrder renderOrder,
                                                            bool clearsOwnLayers, const std::shared_ptr<GraphicsProgram> &program,
                                                            GraphicsPipelineStage* stage) {
    renderContext.clear();
    renderContext.setMethodSettings(cameraName, tags, renderOrder, clearsOwnLayers, program, stage);
    uint64_t hashedCameraTag = HashUtil::hashString(cameraName);
    std::unordered_map<Camera*, std::unordered_map<std::vector<uint64_t>, RenderList, VisibilityRequest::uint64_vector_hasher>*>& cullingResults = world.visibilityManager->getCullingResults();
    //lights before the tag check: a method clearing its own layers clears an active light's even with nothing to draw
    if (cameraName == HardCodedTags::CAMERA_LIGHT_DIRECTIONAL || cameraName == HardCodedTags::CAMERA_LIGHT_POINT) {
        //walk the active lights, not the cameras: an inactive light's cameras are culled too, and the index is what the shaders know a light by
        const std::vector<Light*>& activeLights = world.activeLights;
        for (uint32_t lightIndex = 0; lightIndex < activeLights.size(); ++lightIndex) {
            const std::vector<Camera*>& lightCameras = activeLights[lightIndex]->getCameras();
            for (uint32_t lightLayer = 0; lightLayer < lightCameras.size(); ++lightLayer) {
                if (!lightCameras[lightLayer]->hasTag(hashedCameraTag)) {
                    continue;
                }
                std::unordered_map<Camera*, std::unordered_map<std::vector<uint64_t>, RenderList, VisibilityRequest::uint64_vector_hasher>*>::const_iterator cullingResult = cullingResults.find(lightCameras[lightLayer]);
                const RenderList* renderList = (tags.empty() || cullingResult == cullingResults.end()) ? nullptr : findRenderListForTags(*cullingResult->second, tags);
                renderContext.addCamera(lightCameras[lightLayer], renderList, activeLights[lightIndex], (int32_t)lightIndex, lightLayer);
            }
        }
        return renderContext;
    }
    if (tags.empty()) {
        return renderContext;//no object tags, no list to find
    }
    for (const std::pair<Camera *const, std::unordered_map<std::vector<uint64_t>, RenderList, VisibilityRequest::uint64_vector_hasher>*> &visibilityEntry: cullingResults) {
        if (visibilityEntry.first->hasTag(hashedCameraTag)) { //This is a request for this camera
            renderContext.addCamera(visibilityEntry.first, findRenderListForTags(*visibilityEntry.second, tags), nullptr, -1, 0);
        }
    }
    return renderContext;
}

void WorldRenderHolder::drawLight(const PipelineRenderContext::CameraEntry &cameraEntry, const std::shared_ptr<GraphicsProgram> &renderProgram) const {
    PROFILE_RENDERING("WorldRenderSource::drawLight");
    RenderProfileScope lightScope(graphicsWrapper, *cameraEntry.light, cameraEntry.lightLayer);
    renderProgram->setUniform("renderLightIndex", cameraEntry.lightIndex);
    renderProgram->setUniform("renderLightLayer", (int) cameraEntry.lightLayer);
    if (cameraEntry.renderList != nullptr) {
        cameraEntry.renderList->render(graphicsWrapper, renderProgram);
    }
    cameraEntry.camera->clearDirty();
}

void WorldRenderHolder::drawWorldContent(WorldContent content, const std::shared_ptr<GraphicsProgram>& renderProgram) const {
    switch (content) {
        case WorldContent::SKY: {
            PROFILE_RENDERING("WorldRenderSource::drawSky");
            if (world.sky != nullptr) {
                world.sky->renderWithProgram(renderProgram, 0);
            }
            return;
        }
        case WorldContent::PARTICLE_EMITTERS: {
            PROFILE_RENDERING("WorldRenderSource::drawParticleEmitters");
            for (const std::pair<const uint32_t, std::shared_ptr<Emitter>>& emitter: world.emitters) {
                emitter.second->renderWithProgram(renderProgram, 0);
            }
            return;
        }
        case WorldContent::GPU_PARTICLE_EMITTERS: {
            PROFILE_RENDERING("WorldRenderSource::drawGPUParticleEmitters");
            for (const std::pair<const uint32_t, std::shared_ptr<GPUParticleEmitter>>& gpuParticleEmitter: world.gpuParticleEmitters) {
                gpuParticleEmitter.second->renderWithProgram(renderProgram, 0);
            }
            return;
        }
        case WorldContent::GUI_IMAGES: {
            PROFILE_RENDERING("WorldRenderSource::drawGUIImages");
            // We are assuming depth 0 - 0,019 would be close enough for GUI layers occupy the reserved depth zone [0, 0.019]; level 0 is furthest back.
            // 0 is the furthest back
            // This would work for perspective camera anyways, but for ortho,
            // you need to limit it to -20 (which means ortho can use roughly 98% of the depth
            for (auto it = world.guiLayers.begin(); it != world.guiLayers.end(); ++it) {
                float layerDepth = 0.019f * (1.0f - static_cast<float>((*it)->getLevel()) / 512.0f);
                renderProgram->setUniform("layerDepth", layerDepth);
                (*it)->renderImageWithProgram(renderProgram);
            }
            renderProgram->setUniform("layerDepth", 0.019f / 256.0f);
            world.apiGUILayer->renderImageWithProgram(renderProgram);
            renderProgram->setUniform("layerDepth", 0.019f / 512.0f);
            world.cursor->renderWithProgram(renderProgram, 0);
            return;
        }
        case WorldContent::GUI_TEXTS: {
            PROFILE_RENDERING("WorldRenderSource::drawGUITexts");
            for (auto it = world.guiLayers.begin(); it != world.guiLayers.end(); ++it) {
                float layerDepth = 0.019f * (1.0f - static_cast<float>((*it)->getLevel()) / 512.0f);
                renderProgram->setUniform("layerDepth", layerDepth);
                (*it)->renderTextWithProgram(renderProgram);
            }
            renderProgram->setUniform("layerDepth", 0.019f / 256.0f);
            world.apiGUILayer->renderTextWithProgram(renderProgram);

            bool renderInformations = world.renderInformationsOption.getOrDefault(false);
            renderProgram->setUniform("layerDepth", 0.019f / 512.0f);
            if (renderInformations) {
                char renderCountsText[32];
                snprintf(renderCountsText, sizeof(renderCountsText), "%4d fps, %8u tris",
                         (int)world.frameTimeTracker->getFramesPerSecond(), graphicsWrapper->getFrameStats().triangleCount);
                world.renderCounts->updateText(renderCountsText);
                world.renderCounts->renderWithProgram(renderProgram, 0);
                world.debugOutputGUI->renderWithProgram(renderProgram, 0);
            }
            return;
        }
        case WorldContent::DEBUG_INFORMATION: {
            PROFILE_RENDERING("WorldRenderSource::drawDebugInformation");
            world.dynamicsWorld->debugDrawWorld();
            for (const auto &drawLinePair: world.options->getLogger()->getDrawLines()) {
                if(!drawLinePair.second.empty()) {
                    for (const auto &line: drawLinePair.second) {
                        world.debugDrawer->drawLine(GLMConverter::GLMToBlt(line.from), GLMConverter::GLMToBlt(line.to), GLMConverter::GLMToBlt(line.fromColor), GLMConverter::GLMToBlt(line.toColor));
                    }
                }
            }
            if (world.dynamicsWorld->getDebugDrawer()->getDebugMode() != btIDebugDraw::DBG_NoDebug) {
                world.debugDrawer->drawLine(btVector3(0, 0, 0), btVector3(0, 250, 0), btVector3(1, 1, 1));
                //draw the ai-grid
                if (world.grid != nullptr) {
                    world.grid->debugDraw(world.debugDrawer, world.currentPlayer->getPosition(), static_cast<int>(world.aiGridDrawRadiusOption.getOrDefault(50)));
                }
            }
            world.debugDrawer->flushDraws();
            return;
        }
        case WorldContent::EDITOR:
            world.ImGuiFrameSetup(renderProgram);
            return;
    }
    std::cerr << "World content " << static_cast<int>(content) << " is unknown, a plugin built against a newer engine? Nothing drawn." << std::endl;
}

bool WorldRenderHolder::hasWorldContent(WorldContent content) const {
    switch (content) {
        case WorldContent::SKY:                     return world.sky != nullptr;
        case WorldContent::PARTICLE_EMITTERS:       return !world.emitters.empty();
        case WorldContent::GPU_PARTICLE_EMITTERS:   return !world.gpuParticleEmitters.empty();
        case WorldContent::GUI_IMAGES:              return true;//the cursor
        case WorldContent::GUI_TEXTS:               return true;
        case WorldContent::DEBUG_INFORMATION: {
            if (world.dynamicsWorld->getDebugDrawer()->getDebugMode() != btIDebugDraw::DBG_NoDebug) {
                return true;
            }
            if (world.debugDrawer->hasPendingLines()) {//GUI debug and trigger boxes add lines outside the debug draw, skipping would leave them unflushed
                return true;
            }
            for (const std::pair<const uint32_t, std::vector<Line>> &drawLinePair: world.options->getLogger()->getDrawLines()) {
                if (!drawLinePair.second.empty()) {
                    return true;
                }
            }
            return false;
        }
        case WorldContent::EDITOR:                  return world.editor->hasRenderWork();
    }
    std::cerr << "World content " << static_cast<int>(content) << " is unknown, a plugin built against a newer engine? Treated as empty." << std::endl;
    return false;
}

void WorldRenderHolder::drawFullScreenQuad(const std::shared_ptr<GraphicsProgram>& renderProgram) const {
    world.quadRender->render(renderProgram);
}
