//
// Created by engin on 18/03/2026.
//

#ifndef LIMONENGINE_SKYAFTEROPAQUEBEFOREBLENDRULE_H
#define LIMONENGINE_SKYAFTEROPAQUEBEFOREBLENDRULE_H

#include "OrderCorrectionRule.h"

//the sky only fills what opaque objects left empty, and transparent ones have to blend with it
class SkyAfterOpaqueBeforeBlendRule : public OrderCorrectionRule {
public:
    std::string getName() const override { return "Sky after opaque, before blend"; }
    void apply(OrderedStages &orderedStages) const override;
    bool canShareStage(const std::string &firstMethodName, const std::string &secondMethodName) const override;
};

#endif //LIMONENGINE_SKYAFTEROPAQUEBEFOREBLENDRULE_H
