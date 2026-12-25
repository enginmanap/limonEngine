//
// Created by engin on 18/03/2026.
//

#include "SkyAfterOpaqueBeforeBlendRule.h"
#include <algorithm>

static const char* SKY_METHOD_NAME = "Render Sky";

bool SkyAfterOpaqueBeforeBlendRule::canShareStage(const std::string &firstMethodName, const std::string &secondMethodName) const {
    //joined with the lighting stage, the sky would run before opaque objects drawn after the lighting
    return (firstMethodName == SKY_METHOD_NAME) == (secondMethodName == SKY_METHOD_NAME);
}

void SkyAfterOpaqueBeforeBlendRule::apply(OrderedStages &orderedStages) const {
    std::vector<std::shared_ptr<GraphicsPipelineLayout::StageInfo>> skyStages;
    for (const std::pair<std::set<const Node*>, std::shared_ptr<GraphicsPipelineLayout::StageInfo>> &orderedStage : orderedStages) {
        for (const GraphicsPipelineLayout::RenderMethodDescription &method : orderedStage.second->methods) {
            if (method.name == SKY_METHOD_NAME) {
                skyStages.emplace_back(orderedStage.second);
                break;//We don't need to process same stage again.
            }
        }
    }

    for (const std::shared_ptr<GraphicsPipelineLayout::StageInfo> &skyStage : skyStages) {
        size_t skyIndex = 0;
        while (orderedStages[skyIndex].second != skyStage) {
            ++skyIndex;
        }
        size_t lastOpaqueIndex = skyIndex;
        for (size_t i = skyIndex + 1; i < orderedStages.size(); ++i) {
            const GraphicsPipelineLayout::StageInfo &stage = *orderedStages[i].second;
            //one that clears starts the target again, it isn't an opaque pass of the same image
            if (!stage.stage->isBlendEnabled() && !stage.clearsTarget() && stage.sharesTargetWith(*skyStage)) {
                lastOpaqueIndex = i;
            }
        }
        std::rotate(orderedStages.begin() + skyIndex, orderedStages.begin() + skyIndex + 1, orderedStages.begin() + lastOpaqueIndex + 1);
        skyIndex = lastOpaqueIndex;

        //from the closest to the sky backwards, each lands right behind it, so they keep their order
        for (size_t i = skyIndex; i-- > 0;) {
            const GraphicsPipelineLayout::StageInfo &stage = *orderedStages[i].second;
            if (stage.stage->isBlendEnabled() && stage.sharesTargetWith(*skyStage)) {
                std::rotate(orderedStages.begin() + i, orderedStages.begin() + i + 1, orderedStages.begin() + skyIndex + 1);
                --skyIndex;
            }
        }
    }
}
