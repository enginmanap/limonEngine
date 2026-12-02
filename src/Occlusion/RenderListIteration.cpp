//
// Created by Engin Manap on 30/11/2026.
//

#include "RenderListIteration.h"

#include "../Material.h"
#include "../Assets/MeshAsset.h"
#include "../limonAPI/Graphics/GraphicsProgram.h"
#include <algorithm>

namespace RenderListInternals {

//setUniform takes a std::string, passing the literal allocates one per draw
static const std::string IS_ANIMATED = "isAnimated";
static const std::string MODEL_INDEX_OFFSET = "modelIndexOffset";

RenderListIteration::RenderListIteration(const RenderListData &data, GraphicsInterface *graphicsWrapper, RenderOrder renderOrder, RenderGrouping renderGrouping, bool forceNotAnimated)
        : data(&data), graphicsWrapper(graphicsWrapper), forceNotAnimated(forceNotAnimated) {
    data.batchIndices.clear();
    data.pendingDraws.clear();
    state.renderGrouping = renderGrouping;
    state.batchCapacity = graphicsWrapper->getModelIndexBatchCapacity();
    if (data.drawDataSet.usedDrawDataCount != 0) {
        if (renderOrder == RenderOrder::BACK_TO_FRONT) {
            state.drawOrder = &data.getBackToFrontOrder();
        } else if (renderGrouping == RenderGrouping::MERGED_MATERIALS) {
            state.drawOrder = &data.getMaterialMergedOrder();
        }
    }
}

void RenderListIteration::closeBatch() {
    if (data->pendingDraws.empty()) {
        return;
    }
    graphicsWrapper->reportBatch(state.materialSwitchCount);
    state.materialSwitchCount = 0;
    data->pendingDraws.clear();
    data->batchIndices.clear();
}

// instead of updating the model indice ubo for each draw, we fill it with as many draws as fit and write once.
// otherwise each ubo write creates a flush/block.
bool RenderListIteration::fillNextBatch() {
    closeBatch();
    std::vector<glm::uvec4>& batchIndices = data->batchIndices;
    std::vector<RenderListData::PendingDraw>& pendingDraws = data->pendingDraws;
    while (state.nextOrderPosition < data->drawDataSet.usedDrawDataCount) {
        const RenderListData::DrawDataListIndex drawIndex = state.drawOrder == nullptr ? state.nextOrderPosition : (*state.drawOrder)[state.nextOrderPosition];
        const RenderListData::DrawData& draw = data->drawDataSet.drawDataList[drawIndex];
        const uint32_t remainingInstanceCount = draw.instanceCount - state.consumedInstanceCount;
        const uint32_t freeSlotCount = state.batchCapacity - (uint32_t)batchIndices.size();
        if (remainingInstanceCount > freeSlotCount && !batchIndices.empty()) {
            break;// This draw's instances don't fit the batch anymore, it starts the next one
        }
        //If the draw has more instances than a whole batch, this splits it into pieces that fit
        const uint32_t pieceInstanceCount = std::min(remainingInstanceCount, freeSlotCount);
        bool mergesWithPrevious = false;
        if (state.renderGrouping == RenderGrouping::MERGED_MATERIALS && !pendingDraws.empty()) {
            const RenderListData::DrawData& previousDraw = data->drawDataSet.drawDataList[pendingDraws.back().drawIndex];
            mergesWithPrevious = previousDraw.mesh == draw.mesh && previousDraw.lod == draw.lod;
        }
        if (mergesWithPrevious) {
            pendingDraws.back().instanceCount += pieceInstanceCount;//its instances end where this piece starts
            pendingDraws.back().isAnimated = pendingDraws.back().isAnimated || draw.isAnimated;
        } else {
            pendingDraws.push_back(RenderListData::PendingDraw{drawIndex, (uint32_t)batchIndices.size(), pieceInstanceCount, draw.isAnimated});
        }
        const std::vector<glm::uvec4>::const_iterator pieceStart = data->finalizedData.allDrawInstancesHolder.begin() + draw.firstInstance + state.consumedInstanceCount;
        batchIndices.insert(batchIndices.end(), pieceStart, pieceStart + pieceInstanceCount);
        state.consumedInstanceCount += pieceInstanceCount;
        if (state.consumedInstanceCount == draw.instanceCount) {
            ++state.nextOrderPosition;
            state.consumedInstanceCount = 0;
        }
    }
    if (pendingDraws.empty()) {
        return false;
    }
    graphicsWrapper->setModelIndexesUBO(batchIndices);
    state.pendingDrawIndex = 0;
    return true;
}

bool RenderListIteration::next() {
    if (state.onStep && state.pendingDrawIndex + 1 < data->pendingDraws.size()) {
        ++state.pendingDrawIndex;
        return true;
    }
    state.onStep = fillNextBatch();
    return state.onStep;
}

void RenderListIteration::draw(GraphicsProgram *program) {
    const RenderListData::PendingDraw& pendingDraw = getPendingDraw();
    const RenderListData::DrawData& draw = getDrawData();
    const bool animationState = !forceNotAnimated && pendingDraw.isAnimated;
    const bool programChanged = state.lastProgram != program;
    if (programChanged) {
        state.lastProgram = program;
        state.boundMaterial = nullptr;
    }
    if (programChanged || state.lastAnimationState != animationState) {
        program->setUniform(IS_ANIMATED, animationState);
        state.lastAnimationState = animationState;
    }
    if (program->isMaterialRequired() && state.boundMaterial != draw.material.get()) {
        draw.material->activateTextures(graphicsWrapper);
        state.boundMaterial = draw.material.get();
        ++state.materialSwitchCount;
    }
    program->setUniform(MODEL_INDEX_OFFSET, (int)pendingDraw.batchIndicesOffset);
    graphicsWrapper->renderInstanced(program->getID(), draw.mesh->getVao(), draw.mesh->getEbo(),
                                     draw.mesh->getTriangleCount()[draw.lod] * 3,
                                     draw.mesh->getOffsets()[draw.lod], pendingDraw.instanceCount);
}

}
