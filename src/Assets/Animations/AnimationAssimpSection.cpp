//
// Created by engin on 11.09.2018.
//

#include <memory>
#include "AnimationAssimpSection.h"

AnimationAssimpSection::AnimationAssimpSection(std::shared_ptr<AnimationInterface> base, float startTime, float endTime) {
    this->baseAnimation = base;
    this->startTime = startTime;
    this->endTime = endTime;
}

bool AnimationAssimpSection::calculateNodeTransform(const std::string& nodeName, float time, glm::vec3& translate, glm::vec3& scale, glm::quat& orientation) const {
    time = startTime + time;
    return baseAnimation->calculateNodeTransform(nodeName, time, translate, scale, orientation);
}
