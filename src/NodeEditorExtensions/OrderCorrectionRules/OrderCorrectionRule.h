//
// Created by engin on 23/12/2026.
//

#ifndef LIMONENGINE_ORDERCORRECTIONRULE_H
#define LIMONENGINE_ORDERCORRECTIONRULE_H

#include <memory>
#include <set>
#include <string>
#include <vector>
#include "Graphics/GraphicsPipeline.h"

class Node;

/**
 * Moves stages for a reason that is neither a dependency nor a priority, like what a scene has to look like.
 * Runs after those two ordered the stages. A rule doesn't need to check dependencies, if it breaks one it is not applied.
 *
 * To add one, implement this and add it to orderCorrectionRules in PipelineExtension.h
 */
class OrderCorrectionRule {
public:
    typedef std::vector<std::pair<std::set<const Node*>, std::shared_ptr<GraphicsPipelineLayout::StageInfo>>> OrderedStages;

    virtual ~OrderCorrectionRule() = default;

    virtual std::string getName() const = 0;

    //only reorder, a rule that adds or removes a stage is not applied
    virtual void apply(OrderedStages &orderedStages) const = 0;

    //joined nodes can't be moved apart later, so a rule that has to place them separately refuses here
    virtual bool canShareStage(const std::string &firstMethodName [[gnu::unused]], const std::string &secondMethodName [[gnu::unused]]) const { return true; }
};

#endif //LIMONENGINE_ORDERCORRECTIONRULE_H
