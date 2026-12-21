//
// Created by Engin Manap on 30/11/2026.
//

#ifndef LIMONENGINE_RENDERLISTITERATION_H
#define LIMONENGINE_RENDERLISTITERATION_H

#include <string>
#include "RenderListData.h"
#include "../limonAPI/Graphics/RenderListInterface.h"

namespace RenderListInternals {

enum class RenderGrouping {
    BY_MESH_IGNORING_MATERIALS,
    BY_MESH_AND_MATERIAL,
    EACH_MESH_INSTANCE_SEPARATELY
};

//the walk itself, the group and sequence classes below only hand it out. a second open iteration would overwrite the model index UBO batch under the first one, so it exits
class RenderListIteration {
    static const RenderListIteration* openIteration;//main thread only

    const RenderListData* data = nullptr;//nullptr until setSource
    GraphicsInterface* graphicsWrapper = nullptr;
    bool forceNotAnimated = false;

    struct IterationState {
        RenderGrouping renderGrouping = RenderGrouping::BY_MESH_AND_MATERIAL;
        const std::vector<RenderListData::DrawDataListIndex>* drawOrder = nullptr;//nullptr means drawDataList as it is
        uint32_t batchCapacity = 0;

        //where the next batch starts
        uint32_t nextOrderPosition = 0;
        uint32_t consumedInstanceCount = 0;//of the draw at nextOrderPosition

        //the group
        size_t pendingDrawIndex = 0;
        uint32_t objectInPendingDraw = 0;//only moves for EACH_MESH_INSTANCE_SEPARATELY
        bool onStep = false;
        bool ended = true;
        const Material* previousStepMaterial = nullptr;

        //what is set on the program drawn last
        GraphicsProgram* lastProgram = nullptr;
        const Material* boundMaterial = nullptr;
        bool lastAnimationState = false;
        uint32_t materialSwitchCount = 0;
    };

    IterationState state;
    mutable std::string materialName;//what getMaterialName hands out, keeps its memory between walks

    bool fillNextBatch();
    void closeBatch();

    const RenderListData::PendingDraw& getPendingDraw() const {
        return data->pendingDraws[state.pendingDrawIndex];
    }

    const RenderListData::DrawData& getDrawData() const {
        return data->drawDataSet.drawDataList[getPendingDraw().drawIndex];
    }

public:
    RenderListIteration() = default;
    ~RenderListIteration();
    RenderListIteration(const RenderListIteration&) = delete;
    RenderListIteration& operator=(const RenderListIteration&) = delete;

    void setSource(const RenderListData &data, GraphicsInterface* graphicsWrapper, bool forceNotAnimated);
    void clearSource();//ends the walk too
    bool isSourceEmpty() const {
        return data == nullptr || data->drawDataSet.usedDrawDataCount == 0;
    }
    static void exitIfOpen(const char *operation);

    //only the group classes call the group methods, and they are only handed out between a next() that returned true and the following one
    void begin(RenderOrder renderOrder, RenderGrouping renderGrouping);
    bool next();
    void end();
    void draw(GraphicsProgram *program);

    bool isMaterialDifferentFromPreviousGroup() const;
    const char* getMaterialName() const;
    uint32_t getMaterialIndexInUBO() const;
    const char* getMeshName() const;
    uint32_t getLod() const;
    bool isAnimated() const;
    uint32_t getObjectCount() const;
    uint32_t getWorldObjectID(uint32_t objectIndex) const;
};

template<typename GroupInterface>
class MeshInstanceGroupForwarder : public GroupInterface {
protected:
    RenderListIteration& iteration;

public:
    explicit MeshInstanceGroupForwarder(RenderListIteration& iteration) : iteration(iteration) {}

    void draw(GraphicsProgram *program) override { iteration.draw(program); }
    const char* getMeshName() const override { return iteration.getMeshName(); }
    uint32_t getLod() const override { return iteration.getLod(); }
    bool isAnimated() const override { return iteration.isAnimated(); }
    uint32_t getObjectCount() const override { return iteration.getObjectCount(); }
    uint32_t getWorldObjectID(uint32_t objectIndex) const override { return iteration.getWorldObjectID(objectIndex); }
};

//final, so engine code holding these calls straight through
class MeshInstanceGroupImplementation final : public MeshInstanceGroupForwarder<MeshInstanceGroup> {
public:
    using MeshInstanceGroupForwarder<MeshInstanceGroup>::MeshInstanceGroupForwarder;
};

class MeshInstanceGroupWithMaterialImplementation final : public MeshInstanceGroupForwarder<MeshInstanceGroupWithMaterial> {
public:
    using MeshInstanceGroupForwarder<MeshInstanceGroupWithMaterial>::MeshInstanceGroupForwarder;

    bool isMaterialDifferentFromPreviousGroup() const override { return iteration.isMaterialDifferentFromPreviousGroup(); }
    const char* getMaterialName() const override { return iteration.getMaterialName(); }
    uint32_t getMaterialIndexInUBO() const override { return iteration.getMaterialIndexInUBO(); }
};

class MeshInstanceGroupSequenceImplementation final : public MeshInstanceGroupSequence {
    RenderListIteration& iteration;
    MeshInstanceGroupImplementation group;

public:
    explicit MeshInstanceGroupSequenceImplementation(RenderListIteration& iteration) : iteration(iteration), group(iteration) {}

    MeshInstanceGroupImplementation* next() override {
        return iteration.next() ? &group : nullptr;
    }

    void end() override {
        iteration.end();
    }
};

class MeshInstanceGroupWithMaterialSequenceImplementation final : public MeshInstanceGroupWithMaterialSequence {
    RenderListIteration& iteration;
    MeshInstanceGroupWithMaterialImplementation group;

public:
    explicit MeshInstanceGroupWithMaterialSequenceImplementation(RenderListIteration& iteration) : iteration(iteration), group(iteration) {}

    MeshInstanceGroupWithMaterialImplementation* next() override {
        return iteration.next() ? &group : nullptr;
    }

    void end() override {
        iteration.end();
    }
};

//what the render context hands out for one list. The helpers hide the base ones, so engine code gets ranges over the final classes
class RenderListAccess final : public RenderListInterface {
    RenderListIteration iteration;
    MeshInstanceGroupSequenceImplementation sequenceIgnoringMaterials;
    MeshInstanceGroupWithMaterialSequenceImplementation sequenceWithMaterials;
    RenderOrder stageRenderOrder = RenderOrder::FRONT_TO_BACK;

protected:
    MeshInstanceGroupSequenceImplementation* beginGroupByMeshIgnoringMaterials(RenderOrder renderOrder) override {
        iteration.begin(renderOrder, RenderGrouping::BY_MESH_IGNORING_MATERIALS);
        return &sequenceIgnoringMaterials;
    }

    MeshInstanceGroupWithMaterialSequenceImplementation* beginGroupByMeshAndMaterial(RenderOrder renderOrder) override {
        iteration.begin(renderOrder, RenderGrouping::BY_MESH_AND_MATERIAL);
        return &sequenceWithMaterials;
    }

    MeshInstanceGroupWithMaterialSequenceImplementation* beginGroupEachMeshInstanceSeparately(RenderOrder renderOrder) override {
        iteration.begin(renderOrder, RenderGrouping::EACH_MESH_INSTANCE_SEPARATELY);
        return &sequenceWithMaterials;
    }

    RenderOrder getStageRenderOrder() const override {
        return stageRenderOrder;
    }

public:
    RenderListAccess() : sequenceIgnoringMaterials(iteration), sequenceWithMaterials(iteration) {}
    RenderListAccess(const RenderListAccess&) = delete;
    RenderListAccess& operator=(const RenderListAccess&) = delete;

    RenderListIteration& getIteration() {
        return iteration;
    }

    bool isEmpty() const override {
        return iteration.isSourceEmpty();
    }

    void setStageRenderOrder(RenderOrder renderOrder) {
        stageRenderOrder = renderOrder;
    }

    InstanceGroupRange<MeshInstanceGroupSequenceImplementation, MeshInstanceGroupImplementation> groupByMeshIgnoringMaterials() {
        return InstanceGroupRange<MeshInstanceGroupSequenceImplementation, MeshInstanceGroupImplementation>(beginGroupByMeshIgnoringMaterials(stageRenderOrder));
    }

    InstanceGroupRange<MeshInstanceGroupWithMaterialSequenceImplementation, MeshInstanceGroupWithMaterialImplementation> groupByMeshAndMaterial() {
        return InstanceGroupRange<MeshInstanceGroupWithMaterialSequenceImplementation, MeshInstanceGroupWithMaterialImplementation>(beginGroupByMeshAndMaterial(stageRenderOrder));
    }

    InstanceGroupRange<MeshInstanceGroupWithMaterialSequenceImplementation, MeshInstanceGroupWithMaterialImplementation> groupEachMeshInstanceSeparately() {
        return InstanceGroupRange<MeshInstanceGroupWithMaterialSequenceImplementation, MeshInstanceGroupWithMaterialImplementation>(beginGroupEachMeshInstanceSeparately(stageRenderOrder));
    }
};

}

#endif //LIMONENGINE_RENDERLISTITERATION_H
