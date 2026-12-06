//
// Created by Engin Manap on 21/12/2024.
//

#include "RenderListData.h"
#include "RenderListIteration.h"

#include "../CullingEntry.h"
#include "../Assets/ModelAsset.h"
#include "../Assets/MeshAsset.h"
#include "../limonAPI/Graphics/GraphicsProgram.h"
#include <algorithm>
#include <iostream>

namespace RenderListInternals {

RenderListData::LodBand_MaterialSlot_MeshRenderListId RenderListData::pack_LodBand_MaterialSlot_MeshRenderListId(uint32_t lodBand, uint32_t materialSlot, uint32_t meshRenderListId) {
    return ((((uint64_t)lodBand << MATERIAL_SLOT_BITS) | materialSlot) << MESH_RENDER_LIST_ID_BITS) | meshRenderListId;
}

uint32_t RenderListData::drawOrderBand(uint32_t lod, bool neverSimplified) {
    static_assert(LOD_BAND_COUNT == MeshAsset::LOD_MAX_LEVEL_COUNT, "a LOD level with no band would index past the bands");
    return neverSimplified ? LOD_BAND_COUNT - 1 : lod;
}

void RenderListData::addMeshMaterial(const std::shared_ptr<const Material> &material, const std::shared_ptr<MeshAsset> &meshAsset, const CullingEntry &cullingEntry, uint32_t lod, float maxDepth, int32_t rigIdOverride) {
    if (meshAsset->getRenderListId() == MeshAsset::NO_RENDER_LIST_ID) {
        std::cerr << "Mesh of model " << cullingEntry.worldObjectID << " reached a render list without its GPU part, or after its model was freed!" << std::endl;
        exit(-1);
    }
    const bool neverSimplified = cullingEntry.modelAsset->getLodLadder().getMeshLodCount() <= 1;
    //a level sharing a finer level's range joins that level's draw, or the same triangles cost a second draw call
    const uint32_t meshLod = meshAsset->getRangeOwner(lod);
    const DrawDataListIndex drawIndex = findOrAppendDrawData(drawDataSet, buildData, meshLod, neverSimplified, material, meshAsset);
    updateDrawData(drawDataSet.drawDataList[drawIndex], cullingEntry, meshLod, maxDepth);
    const uint32_t rigId = rigIdOverride >= 0 ? (uint32_t)rigIdOverride : cullingEntry.rigId;
    appendDrawInstanceRequest(buildData, drawIndex, glm::uvec4(cullingEntry.worldObjectID, material->getMaterialIndex(), rigId, 0));
}

RenderListData::DrawDataListIndex RenderListData::findOrAppendDrawData(DrawDataSet &drawDataSet, BuildData &buildData, uint32_t lod, bool neverSimplified,
                                                              const std::shared_ptr<const Material> &material, const std::shared_ptr<MeshAsset> &meshAsset) {
    const uint32_t materialSlot = material->getMaterialIndex();
    const LodBand_MaterialSlot_MeshRenderListId drawKey = pack_LodBand_MaterialSlot_MeshRenderListId(drawOrderBand(lod, neverSimplified), materialSlot, meshAsset->getRenderListId());
    std::vector<DrawData>& drawDataList = drawDataSet.drawDataList;
    const DrawDataListIndex* existing = buildData.drawDataListIndexBy_LodBand_MaterialSlot_MeshRenderListId.find(drawKey);
    if (existing != nullptr) {
        if (drawDataList[*existing].material != material) {
            std::cerr << "Two materials share material slot " << materialSlot << " in one render list!" << std::endl;
            exit(-1);
        }
        if (drawDataList[*existing].mesh != meshAsset) {
            std::cerr << "Two meshes share render list id " << meshAsset->getRenderListId() << " in one render list!" << std::endl;
            exit(-1);
        }
        return *existing;
    }
    const DrawDataListIndex drawIndex = drawDataSet.usedDrawDataCount++;
    if (drawIndex == drawDataList.size()) {
        drawDataList.emplace_back();
    }
    DrawData& newDraw = drawDataList[drawIndex];
    newDraw = DrawData();
    newDraw.material = material;
    newDraw.mesh = meshAsset;
    newDraw.neverSimplified = neverSimplified;
    buildData.drawDataListIndexBy_LodBand_MaterialSlot_MeshRenderListId.insert(drawKey, drawIndex);
    return drawIndex;
}

void RenderListData::updateDrawData(DrawData &draw, const CullingEntry &cullingEntry, uint32_t lod, float maxDepth) {
    draw.lod = lod;
    draw.isAnimated = draw.isAnimated || cullingEntry.animated;
    draw.needsPose = draw.needsPose || cullingEntry.animated || cullingEntry.hangsFromBone;
    draw.depth = std::max(draw.depth, maxDepth);
}

void RenderListData::appendDrawInstanceRequest(BuildData &buildData, DrawDataListIndex drawIndex, const glm::uvec4 &instance) {
    buildData.drawInstanceRequests.push_back(DrawInstanceRequest{drawIndex, instance});
}

void RenderListData::collectModelsNeedingPose(std::vector<uint32_t> &modelIds) const {
    for (DrawDataListIndex drawIndex = 0; drawIndex < drawDataSet.usedDrawDataCount; ++drawIndex) {
        const DrawData& draw = drawDataSet.drawDataList[drawIndex];
        if (!draw.needsPose) {
            continue;
        }
        for (AllDrawInstancesHolderIndex instanceIndex = draw.firstInstance; instanceIndex < draw.firstInstance + draw.instanceCount; ++instanceIndex) {
            modelIds.emplace_back(finalizedData.allDrawInstancesHolder[instanceIndex].x);
        }
    }
}

//std::sort comparator
bool RenderListData::sameMeshTogether(const DrawOrderKey &left, const DrawOrderKey &right) {
    if (left.band != right.band) {
        return left.band < right.band;
    }
    return left.meshRenderListId < right.meshRenderListId;
}

//std::sort comparator
bool RenderListData::nearestFirst(const DrawOrderKey &left, const DrawOrderKey &right) {
    if (left.band != right.band) {
        return left.band < right.band;
    }
    if (left.depth != right.depth) {
        return left.depth > right.depth;
    }
    if (left.meshRenderListId != right.meshRenderListId) {
        return left.meshRenderListId < right.meshRenderListId;
    }
    return left.drawIndex < right.drawIndex;
}

//std::sort comparator
bool RenderListData::farthestFirst(const DrawOrderKey &left, const DrawOrderKey &right) {
    if (left.depth != right.depth) {
        return left.depth < right.depth;
    }
    if (left.meshRenderListId != right.meshRenderListId) {//meshes of one model tie, drawIndex alone would swap them as the camera moves
        return left.meshRenderListId < right.meshRenderListId;
    }
    return left.drawIndex < right.drawIndex;
}

const std::vector<RenderListData::DrawDataListIndex>& RenderListData::getMaterialMergedOrder() const {
    if (!materialMergedOrder.empty()) {
        return materialMergedOrder;
    }
    drawOrderKeys.clear();
    for (DrawDataListIndex drawIndex = 0; drawIndex < drawDataSet.usedDrawDataCount; ++drawIndex) {
        const DrawData& draw = drawDataSet.drawDataList[drawIndex];
        drawOrderKeys.push_back(DrawOrderKey{drawOrderBand(draw.lod, draw.neverSimplified), draw.mesh->getRenderListId(), draw.depth, drawIndex});
    }
    std::sort(drawOrderKeys.begin(), drawOrderKeys.end(), sameMeshTogether);
    size_t spanBegin = 0;
    while (spanBegin < drawOrderKeys.size()) {
        size_t spanEnd = spanBegin;
        float nearestDepth = std::numeric_limits<float>::lowest();
        while (spanEnd < drawOrderKeys.size() && !sameMeshTogether(drawOrderKeys[spanBegin], drawOrderKeys[spanEnd])) {
            nearestDepth = std::max(nearestDepth, drawOrderKeys[spanEnd].depth);
            ++spanEnd;
        }
        for (size_t position = spanBegin; position < spanEnd; ++position) {
            drawOrderKeys[position].depth = nearestDepth;
        }
        spanBegin = spanEnd;
    }
    std::sort(drawOrderKeys.begin(), drawOrderKeys.end(), nearestFirst);
    for (const DrawOrderKey& drawOrderKey : drawOrderKeys) {
        materialMergedOrder.push_back(drawOrderKey.drawIndex);
    }
    return materialMergedOrder;
}

const std::vector<RenderListData::DrawDataListIndex>& RenderListData::getBackToFrontOrder() const {
    if (!backToFrontOrder.empty()) {
        return backToFrontOrder;
    }
    drawOrderKeys.clear();
    for (DrawDataListIndex drawIndex = 0; drawIndex < drawDataSet.usedDrawDataCount; ++drawIndex) {
        const DrawData& draw = drawDataSet.drawDataList[drawIndex];
        //no band, never simplified models sit in the last one at any distance and a near window would be drawn first
        drawOrderKeys.push_back(DrawOrderKey{0, draw.mesh->getRenderListId(), draw.depth, drawIndex});
    }
    std::sort(drawOrderKeys.begin(), drawOrderKeys.end(), farthestFirst);
    for (const DrawOrderKey& drawOrderKey : drawOrderKeys) {
        backToFrontOrder.push_back(drawOrderKey.drawIndex);
    }
    return backToFrontOrder;
}

void RenderListData::render(GraphicsInterface *graphicsWrapper, const std::shared_ptr<GraphicsProgram> &renderProgram, bool forceNotAnimated, RenderOrder renderOrder) const {
    const RenderGrouping renderGrouping = renderProgram->isMaterialRequired() ? RenderGrouping::BY_MESH_AND_MATERIAL : RenderGrouping::BY_MESH_IGNORING_MATERIALS;
    RenderListIteration iteration;
    iteration.setSource(*this, graphicsWrapper, forceNotAnimated);
    iteration.begin(renderOrder, renderGrouping);
    while (iteration.next()) {
        iteration.draw(renderProgram.get());
    }
}

void RenderListData::clear() {
    //dropping the references lets an unloaded material or mesh go, the draw entries themselves are reused
    for (DrawDataListIndex drawIndex = 0; drawIndex < drawDataSet.usedDrawDataCount; ++drawIndex) {
        drawDataSet.drawDataList[drawIndex].material.reset();
        drawDataSet.drawDataList[drawIndex].mesh.reset();
    }
    drawDataSet.usedDrawDataCount = 0;
    buildData.drawDataListIndexBy_LodBand_MaterialSlot_MeshRenderListId.clear();
    buildData.drawInstanceRequests.clear();
    finalizedData.allDrawInstancesHolder.clear();
    materialMergedOrder.clear();
    backToFrontOrder.clear();
}

}
