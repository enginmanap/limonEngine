//
// Created by Engin Manap on 30/11/2026.
//

#ifndef LIMONENGINE_RENDERLISTITERATION_H
#define LIMONENGINE_RENDERLISTITERATION_H

#include "RenderListData.h"

namespace RenderListInternals {

//only one at a time, a second one would overwrite the model index UBO batch under the first
class RenderListIteration {
    const RenderListData* data;
    GraphicsInterface* graphicsWrapper;
    bool forceNotAnimated;

    struct IterationState {
        RenderGrouping renderGrouping = RenderGrouping::PER_MATERIAL;
        const std::vector<RenderListData::DrawDataListIndex>* drawOrder = nullptr;//nullptr means drawDataList as it is
        uint32_t batchCapacity = 0;

        //where the next batch starts
        uint32_t nextOrderPosition = 0;
        uint32_t consumedInstanceCount = 0;//of the draw at nextOrderPosition

        //the step
        size_t pendingDrawIndex = 0;
        bool onStep = false;

        //what is set on the program drawn last
        GraphicsProgram* lastProgram = nullptr;
        const Material* boundMaterial = nullptr;
        bool lastAnimationState = false;
        uint32_t materialSwitchCount = 0;
    };

    IterationState state;

    bool fillNextBatch();
    void closeBatch();

    const RenderListData::PendingDraw& getPendingDraw() const {
        return data->pendingDraws[state.pendingDrawIndex];
    }

    const RenderListData::DrawData& getDrawData() const {
        return data->drawDataSet.drawDataList[getPendingDraw().drawIndex];
    }

public:
    RenderListIteration(const RenderListData &data, GraphicsInterface* graphicsWrapper, RenderOrder renderOrder, RenderGrouping renderGrouping, bool forceNotAnimated);
    RenderListIteration(const RenderListIteration&) = delete;
    RenderListIteration& operator=(const RenderListIteration&) = delete;

    bool next();//call it before the first step too. Has to run until it returns false, the last batch is only reported then
    void draw(GraphicsProgram *program);
};

}

#endif //LIMONENGINE_RENDERLISTITERATION_H
