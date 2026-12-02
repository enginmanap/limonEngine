//
// Created by Engin Manap on 30/11/2026.
//

#ifndef LIMONENGINE_RENDERLISTITERATION_H
#define LIMONENGINE_RENDERLISTITERATION_H

#include <string>
#include "RenderListData.h"
#include "../limonAPI/Graphics/RenderListInterface.h"

namespace RenderListInternals {

//a second open iteration would overwrite the model index UBO batch under the first one, so it exits
class RenderListIteration final : public RenderListInterface {
    static const RenderListIteration* openIteration;//main thread only

    const RenderListData* data = nullptr;//nullptr until setSource
    GraphicsInterface* graphicsWrapper = nullptr;
    bool forceNotAnimated = false;

    struct IterationState {
        RenderGrouping renderGrouping = RenderGrouping::PER_MATERIAL;
        const std::vector<RenderListData::DrawDataListIndex>* drawOrder = nullptr;//nullptr means drawDataList as it is
        uint32_t batchCapacity = 0;

        //where the next batch starts
        uint32_t nextOrderPosition = 0;
        uint32_t consumedInstanceCount = 0;//of the draw at nextOrderPosition

        //the step
        size_t pendingDrawIndex = 0;
        uint32_t objectInPendingDraw = 0;//only moves for PER_OBJECT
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
    void exitIfNotOnStep() const;
    void exitIfNoMaterial() const;

    const RenderListData::PendingDraw& getPendingDraw() const {
        return data->pendingDraws[state.pendingDrawIndex];
    }

    const RenderListData::DrawData& getDrawData() const {
        return data->drawDataSet.drawDataList[getPendingDraw().drawIndex];
    }

public:
    RenderListIteration() = default;
    ~RenderListIteration() override;
    RenderListIteration(const RenderListIteration&) = delete;
    RenderListIteration& operator=(const RenderListIteration&) = delete;

    void setSource(const RenderListData &data, GraphicsInterface* graphicsWrapper, bool forceNotAnimated);
    void clearSource();//ends the walk too
    static void exitIfOpen(const char *operation);

    void begin(RenderOrder renderOrder, RenderGrouping renderGrouping) override;
    bool next() override;
    void end() override;
    void draw(GraphicsProgram *program) override;

    bool hasMaterial() const override;
    bool isMaterialChanged() const override;
    const char* getMaterialName() const override;
    uint32_t getMaterialIndex() const override;
    const char* getMeshName() const override;
    uint32_t getLod() const override;
    bool isAnimated() const override;
    uint32_t getObjectCount() const override;
    uint32_t getObjectID(uint32_t objectIndex) const override;
};

}

#endif //LIMONENGINE_RENDERLISTITERATION_H
